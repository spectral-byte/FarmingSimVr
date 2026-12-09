#include "luau_test_runner.h"
#include "lua.h"
#include "lualib.h"
#include "luacode.h"
#include <cstdlib>
#include <fstream>
#include <memory>
#include <mutex>
#include <regex>
#include <sstream>
#include <string_view>
#include <unordered_map>

namespace {

struct CompiledBytecodeResult {
    std::shared_ptr<const std::string> cached;
    std::string uncachedErrorBytecode;
    bool allocFailed = false;
};

CompiledBytecodeResult CompileUncachedOrCacheable(std::string_view code) {
    size_t bytecodeSize = 0;
    char* raw = luau_compile(code.data(), code.size(), nullptr, &bytecodeSize);
    if (!raw) {
        return { {}, {}, true };
    }
    if (bytecodeSize == 0 || static_cast<unsigned char>(raw[0]) == 0) {
        std::string errBytes(raw, bytecodeSize);
        std::free(raw);
        return { {}, std::move(errBytes), false };
    }
    auto compiled = std::make_shared<const std::string>(raw, bytecodeSize);
    std::free(raw);
    return { std::move(compiled), {}, false };
}

int LoadBytecodeResult(lua_State* L, const char* chunkName, const CompiledBytecodeResult& compiled) {
    if (compiled.allocFailed) {
        return -1;
    }
    if (compiled.cached) {
        return luau_load(L, chunkName, compiled.cached->data(), compiled.cached->size(), 0);
    }
    return luau_load(L, chunkName, compiled.uncachedErrorBytecode.data(), compiled.uncachedErrorBytecode.size(), 0);
}

std::string CanonicalPathKey(const std::filesystem::path& path) {
    std::error_code ec;
    auto canonical = std::filesystem::weakly_canonical(path, ec);
    if (!ec && !canonical.empty()) {
        return canonical.lexically_normal().string();
    }
    auto abs = std::filesystem::absolute(path, ec);
    if (!ec && !abs.empty()) {
        return abs.lexically_normal().string();
    }
    return path.lexically_normal().string();
}

struct BytecodeCacheMap {
    std::mutex mutex;
    std::unordered_map<std::string, std::shared_ptr<const std::string>> entries;
};

BytecodeCacheMap& SourceBytecodeCache() {
    static BytecodeCacheMap cache;
    return cache;
}

BytecodeCacheMap& FileBytecodeCache() {
    static BytecodeCacheMap cache;
    return cache;
}

struct FileTextCacheMap {
    std::mutex mutex;
    std::unordered_map<std::string, std::string> entries;
};

FileTextCacheMap& ProjectFileTextCache() {
    static FileTextCacheMap cache;
    return cache;
}

enum class FileLoadOutcome {
    Loaded,
    NotReadable,
    EmptyFile,
    CompileAllocFailed,
};

template <typename LoadSource>
bool GetOrCompileCachedBytecode(
    BytecodeCacheMap& cache,
    const std::string& key,
    LoadSource&& loadSource,
    CompiledBytecodeResult* out) {
    {
        std::lock_guard<std::mutex> lock(cache.mutex);
        if (auto it = cache.entries.find(key); it != cache.entries.end()) {
            out->cached = it->second;
            return true;
        }
    }
    std::string_view code;
    if (!loadSource(&code)) {
        return false;
    }
    *out = CompileUncachedOrCacheable(code);
    if (out->cached) {
        std::lock_guard<std::mutex> lock(cache.mutex);
        auto [it, _] = cache.entries.emplace(key, out->cached);
        out->cached = it->second;
    }
    return true;
}

FileLoadOutcome LoadFileBytecode(
    const std::filesystem::path& path,
    const std::string& cacheKey,
    bool rejectEmpty,
    CompiledBytecodeResult* out) {
    FileLoadOutcome failure = FileLoadOutcome::Loaded;
    std::string fileStorage;
    const bool produced = GetOrCompileCachedBytecode(
        FileBytecodeCache(),
        cacheKey,
        [&](std::string_view* codeOut) {
            std::ifstream file(path, std::ios::binary);
            if (!file.is_open()) {
                failure = FileLoadOutcome::NotReadable;
                return false;
            }
            std::stringstream buffer;
            buffer << file.rdbuf();
            fileStorage = buffer.str();
            if (rejectEmpty && fileStorage.empty()) {
                failure = FileLoadOutcome::EmptyFile;
                return false;
            }
            *codeOut = fileStorage;
            return true;
        },
        out);
    if (!produced) {
        return failure;
    }
    if (out->allocFailed) {
        return FileLoadOutcome::CompileAllocFailed;
    }
    return FileLoadOutcome::Loaded;
}

}

LuauTestRunner::LuauTestRunner() {
    InitializeEnvironment();
}

LuauTestRunner::~LuauTestRunner() {
    if (L_) {
        lua_close(L_);
        L_ = nullptr;
    }
}

static int LuauCollectGarbage(lua_State* L) {
    std::string_view option = luaL_optstring(L, 1, "collect");
    if (option == "collect") {
        lua_gc(L, LUA_GCCOLLECT, 0);
        return 0;
    }
    if (option == "count") {
        lua_pushnumber(L, lua_gc(L, LUA_GCCOUNT, 0) + lua_gc(L, LUA_GCCOUNTB, 0) / 1024.0);
        return 1;
    }
    if (option == "stop") {
        lua_gc(L, LUA_GCSTOP, 0);
        return 0;
    }
    if (option == "restart") {
        lua_gc(L, LUA_GCRESTART, 0);
        return 0;
    }
    luaL_error(L, "collectgarbage: unsupported option '%s'", option.data());
    return 0;
}

void LuauTestRunner::InitializeEnvironment() {
    L_ = luaL_newstate();
    if (!L_) return;

    luaL_openlibs(L_);

    lua_pushlightuserdata(L_, this);
    lua_pushcclosure(L_, &LuauPrint, "print", 1);
    lua_setglobal(L_, "print");

    // expectHookError(substring): a suite that expects the core to log a hook error containing `substring` says so, or the run fails
    lua_pushlightuserdata(L_, this);
    lua_pushcclosure(L_, &LuauExpectHookError, "expectHookError", 1);
    lua_setglobal(L_, "expectHookError");

    lua_pushcfunction(L_, &LuauCollectGarbage, "collectgarbage");
    lua_setglobal(L_, "collectgarbage");

    lua_pushcfunction(L_, &LuauLoadString, "loadstring");
    lua_setglobal(L_, "loadstring");

    lua_pushcfunction(L_, &LuauLoadCompanionMod, "loadCompanionMod");
    lua_setglobal(L_, "loadCompanionMod");

    lua_pushlightuserdata(L_, this);
    lua_pushcclosure(L_, &LuauRequire, "require", 1);
    lua_setglobal(L_, "require");
}

int LuauTestRunner::LuauPrint(lua_State* L) {
    auto* runner = static_cast<LuauTestRunner*>(lua_touserdata(L, lua_upvalueindex(1)));
    int n = lua_gettop(L);
    std::string line;
    for (int i = 1; i <= n; ++i) {
        if (i > 1) line += "\t";
        const char* s = lua_tostring(L, i);
        line += (s ? s : "nil");
    }
    if (runner) {
        runner->capturedLogs_.push_back(line);
        if (IsHookErrorLine(line)) {
            bool expected = false;
            for (const auto& substring : runner->expectedHookErrors_) {
                if (line.find(substring) != std::string::npos) { expected = true; break; }
            }
            if (!expected) runner->unexpectedHookErrors_.push_back(line);
        }
    }
    return 0;
}

int LuauTestRunner::LuauExpectHookError(lua_State* L) {
    auto* runner = static_cast<LuauTestRunner*>(lua_touserdata(L, lua_upvalueindex(1)));
    const char* substring = luaL_checkstring(L, 1);
    if (runner) runner->expectedHookErrors_.emplace_back(substring);
    return 0;
}

int LuauTestRunner::LuauLoadString(lua_State* L) {
    size_t len = 0;
    const char* str = luaL_checklstring(L, 1, &len);
    const char* chunkName = luaL_optstring(L, 2, "=(loadstring)");

    int loadResult = LuauLoadCachedSource(L, std::string(str, len), chunkName);
    if (loadResult < 0) {
        lua_pushnil(L);
        lua_pushstring(L, "Failed to compile chunk (allocation failure)");
        return 2;
    }
    if (loadResult != 0) {
        lua_pushnil(L);
        lua_insert(L, -2);
        return 2;
    }
    return 1;
}

int LuauTestRunner::LuauRequire(lua_State* L) {
    auto* runner = static_cast<LuauTestRunner*>(lua_touserdata(L, lua_upvalueindex(1)));
    const char* mod = luaL_checkstring(L, 1);
    if (std::string_view(mod) == "@lune/fs") {
        lua_newtable(L);
        lua_pushlightuserdata(L, runner);
        lua_pushcclosure(L, &LuauFsReadFile, "readFile", 1);
        lua_setfield(L, -2, "readFile");
        return 1;
    }
    luaL_error(L, "module '%s' not found", mod);
    return 0;
}

int LuauTestRunner::LuauFsReadFile(lua_State* L) {
    auto* runner = static_cast<LuauTestRunner*>(lua_touserdata(L, lua_upvalueindex(1)));
    const char* path = luaL_checkstring(L, 1);
    if (!runner) {
        luaL_error(L, "LuauTestRunner not available");
        return 0;
    }
    auto resolved = runner->ResolvePath(path);
    if (resolved.empty() || !std::filesystem::exists(resolved)) {
        luaL_error(L, "File not found: %s", path);
        return 0;
    }
    std::string content = runner->ReadFile(path);
    lua_pushlstring(L, content.data(), content.size());
    return 1;
}

int LuauTestRunner::LuauTracebackHandler(lua_State* L) {
    const char* msg = lua_tostring(L, 1);
    lua_getglobal(L, "debug");
    if (lua_istable(L, -1)) {
        lua_getfield(L, -1, "traceback");
        if (lua_isfunction(L, -1)) {
            lua_pushvalue(L, 1);
            lua_pushinteger(L, 2);
            if (lua_pcall(L, 2, 1, 0) == 0) {
                return 1;
            }
        }
    }
    lua_pushstring(L, msg ? msg : "unknown error");
    return 1;
}

std::filesystem::path ResolveProjectPath(const std::string& relativePath) {
    std::filesystem::path p(relativePath);
    if (std::filesystem::exists(p)) {
        return p;
    }
#ifdef PROJECT_ROOT_DIR
    auto rootP = std::filesystem::path(PROJECT_ROOT_DIR) / relativePath;
    if (std::filesystem::exists(rootP)) {
        return rootP;
    }
#endif
    auto parentP = std::filesystem::path("..") / relativePath;
    if (std::filesystem::exists(parentP)) {
        return parentP;
    }
    return {};
}

std::filesystem::path LuauTestRunner::ResolvePath(const std::string& relativePath) const {
    return ResolveProjectPath(relativePath);
}

std::vector<std::string> ParseModDescSourceFiles(const std::string& modDescXml) {
    std::vector<std::string> files;
    static const std::regex re(R"re(<sourceFile\s+filename\s*=\s*"([^"]+)")re");
    for (auto it = std::sregex_iterator(modDescXml.begin(), modDescXml.end(), re);
         it != std::sregex_iterator(); ++it) {
        files.push_back((*it)[1].str());
    }
    return files;
}

int LuauLoadCachedSource(lua_State* L, const std::string& code, const char* chunkName) {
    CompiledBytecodeResult compiled;
    GetOrCompileCachedBytecode(
        SourceBytecodeCache(),
        code,
        [&](std::string_view* codeOut) {
            *codeOut = code;
            return true;
        },
        &compiled);
    return LoadBytecodeResult(L, chunkName, compiled);
}

bool ReadCachedProjectFile(const std::filesystem::path& resolvedPath, std::string* contentOut) {
    std::error_code ec;
    if (resolvedPath.empty() || !std::filesystem::is_regular_file(resolvedPath, ec)) {
        return false;
    }
    const std::string key = CanonicalPathKey(resolvedPath);
    auto& cache = ProjectFileTextCache();
    {
        std::lock_guard<std::mutex> lock(cache.mutex);
        if (auto it = cache.entries.find(key); it != cache.entries.end()) {
            if (contentOut) *contentOut = it->second;
            return true;
        }
    }
    std::ifstream file(resolvedPath);
    if (!file.is_open()) {
        return false;
    }
    std::stringstream buffer;
    buffer << file.rdbuf();
    std::string text = buffer.str();
    {
        std::lock_guard<std::mutex> lock(cache.mutex);
        auto [it, _] = cache.entries.emplace(key, std::move(text));
        if (contentOut) *contentOut = it->second;
    }
    return true;
}

int LoadCompanionMod(lua_State* L, std::string* errorOut) {
    auto fail = [&](int status, const std::string& msg) {
        if (errorOut) *errorOut = msg;
        lua_pushstring(L, msg.c_str());
        return status;
    };
    const std::string modDescRel = std::string(kCompanionModDir) + "modDesc.xml";
    const auto modDescPath = ResolveProjectPath(modDescRel);
    if (modDescPath.empty()) return fail(-1, "Companion Mod not found: " + modDescRel);
    const std::filesystem::path modRoot(CanonicalPathKey(modDescPath.parent_path()));
    for (const auto& rel : CompanionModLoadOrder()) {
        const std::string repoRel = std::string(kCompanionModDir) + rel;
        const auto path = (modRoot / rel).lexically_normal();
        CompiledBytecodeResult compiled;
        const auto outcome = LoadFileBytecode(path, path.string(), true, &compiled);
        if (outcome == FileLoadOutcome::NotReadable) return fail(-1, "Companion Mod file not readable: " + repoRel);
        if (outcome == FileLoadOutcome::EmptyFile) return fail(-1, "Companion Mod file is empty: " + repoRel);
        if (outcome == FileLoadOutcome::CompileAllocFailed) return fail(-1, "luau_compile failed for " + repoRel);
        const std::string chunkName = "=" + path.filename().string();
        int loadResult = LoadBytecodeResult(L, chunkName.c_str(), compiled);
        if (loadResult != 0) {
            std::string err = lua_tostring(L, -1) ? lua_tostring(L, -1) : "load error";
            lua_pop(L, 1);
            return fail(loadResult, repoRel + ": " + err);
        }
        int status = lua_pcall(L, 0, 0, 0);
        if (status != 0) {
            std::string err = lua_tostring(L, -1) ? lua_tostring(L, -1) : "runtime error";
            lua_pop(L, 1);
            return fail(status, repoRel + ": " + err);
        }
    }
    return 0;
}

int LuauTestRunner::LuauLoadCompanionMod(lua_State* L) {
    std::string err;
    if (LoadCompanionMod(L, &err) != 0) {
        lua_pop(L, 1);
        luaL_error(L, "loadCompanionMod failed: %s", err.c_str());
    }
    return 0;
}
std::string LuauTestRunner::ReadFile(const std::string& relativePath) const {
    auto path = ResolvePath(relativePath);
    if (path.empty()) return "";
    std::ifstream file(path, std::ios::binary);
    if (!file.is_open()) return "";
    std::stringstream buffer;
    buffer << file.rdbuf();
    return buffer.str();
}

LuauExecutionResult LuauTestRunner::ExecuteLoadedChunk(int loadResult, int errFuncIdx) {
    if (loadResult < 0) {
        lua_pop(L_, 1);
        return LuauExecutionResult{
            .success = false,
            .exitCode = -1,
            .errorMessage = "luau_compile failed to allocate memory",
            .capturedLogs = capturedLogs_
        };
    }

    if (loadResult != 0) {
        std::string err = lua_tostring(L_, -1) ? lua_tostring(L_, -1) : "Failed to load chunk";
        lua_pop(L_, 2);
        return LuauExecutionResult{
            .success = false,
            .exitCode = loadResult,
            .errorMessage = err,
            .capturedLogs = capturedLogs_
        };
    }

    int status = lua_pcall(L_, 0, 0, errFuncIdx);
    if (status != 0) {
        std::string err = lua_tostring(L_, -1) ? lua_tostring(L_, -1) : "Runtime error";
        lua_pop(L_, 2);
        std::string msg = err;
        std::string tb;
        auto newlinePos = err.find('\n');
        if (newlinePos != std::string::npos) {
            msg = err.substr(0, newlinePos);
            tb = err.substr(newlinePos + 1);
        }
        return LuauExecutionResult{
            .success = false,
            .exitCode = status,
            .errorMessage = msg,
            .traceback = tb,
            .capturedLogs = capturedLogs_
        };
    }

    lua_pop(L_, 1);

    bool hasFailures = false;
    for (const auto& log : capturedLogs_) {
        if (log.starts_with("  [FAIL] ") || log.starts_with("[FAIL] ")) {
            hasFailures = true;
            break;
        }
    }

    std::string errorMessage = hasFailures ? "One or more assertions failed in captured test output" : "";
    if (!unexpectedHookErrors_.empty()) {
        hasFailures = true;
        errorMessage = "A Companion Mod hook raised and no expectHookError() covers it: " + unexpectedHookErrors_.front();
        capturedLogs_.push_back("  [FAIL] " + errorMessage);
    }

    return LuauExecutionResult{
        .success = !hasFailures,
        .exitCode = hasFailures ? 1 : 0,
        .errorMessage = errorMessage,
        .capturedLogs = capturedLogs_
    };
}

bool LuauTestRunner::PrepareExecution(LuauExecutionResult* failureOut) {
    capturedLogs_.clear();
    unexpectedHookErrors_.clear();
    expectedHookErrors_.clear();

    if (!L_) {
        *failureOut = LuauExecutionResult{
            .success = false,
            .errorMessage = "Lua state not initialized"
        };
        return false;
    }
    return true;
}

LuauExecutionResult LuauTestRunner::ExecuteCode(const std::string& code, const std::string& chunkName) {
    LuauExecutionResult failure;
    if (!PrepareExecution(&failure)) {
        return failure;
    }

    lua_pushcfunction(L_, &LuauTracebackHandler, "traceback_handler");
    int errFuncIdx = lua_gettop(L_);
    int loadResult = LuauLoadCachedSource(L_, code, chunkName.c_str());
    return ExecuteLoadedChunk(loadResult, errFuncIdx);
}

LuauExecutionResult LuauTestRunner::ExecuteFile(const std::string& relativePath) {
    auto path = ResolvePath(relativePath);
    if (path.empty() || !std::filesystem::exists(path)) {
        return LuauExecutionResult{
            .success = false,
            .errorMessage = "File not found: " + relativePath,
            .capturedLogs = capturedLogs_
        };
    }

    LuauExecutionResult failure;
    if (!PrepareExecution(&failure)) {
        return failure;
    }

    const std::string cacheKey = CanonicalPathKey(path);
    CompiledBytecodeResult compiled;
    const auto outcome = LoadFileBytecode(path, cacheKey, false, &compiled);
    if (outcome == FileLoadOutcome::NotReadable) {
        return LuauExecutionResult{
            .success = false,
            .exitCode = -1,
            .errorMessage = "File not readable: " + relativePath,
            .capturedLogs = capturedLogs_
        };
    }
    if (outcome == FileLoadOutcome::CompileAllocFailed) {
        return LuauExecutionResult{
            .success = false,
            .exitCode = -1,
            .errorMessage = "luau_compile failed to allocate memory",
            .capturedLogs = capturedLogs_
        };
    }

    const std::string chunkName = "=" + path.filename().string();
    lua_pushcfunction(L_, &LuauTracebackHandler, "traceback_handler");
    int errFuncIdx = lua_gettop(L_);
    int loadResult = LoadBytecodeResult(L_, chunkName.c_str(), compiled);
    return ExecuteLoadedChunk(loadResult, errFuncIdx);
}
