#pragma once

#include "core/logger.h"
#include "proxy/system_dxgi.h"
#include "test_temp_dir.h"
#include <windows.h>
#include <array>
#include <cstring>
#include <filesystem>
#include <string>

#ifndef INJECTOR_DLL_PATH
#error INJECTOR_DLL_PATH must be defined by the build
#endif

namespace fs25vr {

inline std::string InjectorPathA() {
    std::string path = INJECTOR_DLL_PATH;
    for (char& c : path) {
        if (c == '/') c = '\\';
    }
    return path;
}

inline std::wstring InjectorPath() {
    const std::string narrow = InjectorPathA();
    return std::wstring(narrow.begin(), narrow.end());
}

class IsolatedInjectorCopy {
public:
    IsolatedInjectorCopy() : m_dllPath(m_dir.File(L"version.dll")) {
        std::filesystem::copy_file(InjectorPath(), m_dllPath, std::filesystem::copy_options::overwrite_existing);
    }

    const std::filesystem::path& Dir() const { return m_dir.Path(); }
    const std::filesystem::path& DllPath() const { return m_dllPath; }
    std::wstring WString() const { return m_dllPath.wstring(); }
    std::string String() const { return m_dllPath.string(); }
    std::filesystem::path LogPath() const { return m_dir.File(L"fs25_vr.log"); }
    std::filesystem::path DumpPath() const { return m_dir.File(L"fs25_vr_crash.dmp"); }

private:
    UniqueTempDir m_dir;
    std::filesystem::path m_dllPath;
};

inline HMODULE LoadedSystemDxgi() {
    HMODULE module = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, SystemDxgiPath().c_str(), &module);
    return module;
}

inline std::array<unsigned char, 16> FirstBytes(const void* function) {
    std::array<unsigned char, 16> bytes{};
    std::memcpy(bytes.data(), function, bytes.size());
    return bytes;
}

inline LPTOP_LEVEL_EXCEPTION_FILTER TopUnhandledExceptionFilter() {
    LPTOP_LEVEL_EXCEPTION_FILTER top = SetUnhandledExceptionFilter(nullptr);
    SetUnhandledExceptionFilter(top);
    return top;
}

class RestoreTheUnhandledExceptionFilter {
public:
    RestoreTheUnhandledExceptionFilter() : m_found(TopUnhandledExceptionFilter()) {}
    ~RestoreTheUnhandledExceptionFilter() { SetUnhandledExceptionFilter(m_found); }

private:
    LPTOP_LEVEL_EXCEPTION_FILTER m_found;
};

inline LONG WINAPI PreviousFilter(EXCEPTION_POINTERS*) { return EXCEPTION_CONTINUE_SEARCH; }
inline LONG WINAPI LaterFilter(EXCEPTION_POINTERS*) { return EXCEPTION_EXECUTE_HANDLER; }

}
