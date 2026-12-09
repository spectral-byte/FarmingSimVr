#include "vr_bridge.h"
#include "core/logger.h"
#include "core/perf_trace.h"
#include "core/thread_trace.h"
#include "ngx/ngx_interceptor.h"
#include "fidelityfx/fidelityfx_interceptor.h"
#include "input/virtual_gamepad.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <vector>

namespace fs25vr {

static bool ParseRenderingMode(const char* s, VRRenderingMode& outMode) {
    if (!s) return false;
    if (_stricmp(s, "sequentialdualpass") == 0 || _stricmp(s, "dualpass") == 0 ||
        _stricmp(s, "dual_pass") == 0 || _stricmp(s, "dual") == 0 ||
        _stricmp(s, "sequential") == 0 || _stricmp(s, "sdp") == 0 ||
        _stricmp(s, "1") == 0) {
        outMode = VRRenderingMode::SequentialDualPass;
        return true;
    }
    if (_stricmp(s, "afr") == 0 || _stricmp(s, "alternate") == 0 ||
        _stricmp(s, "alternateframe") == 0 || _stricmp(s, "0") == 0) {
        outMode = VRRenderingMode::AFR;
        return true;
    }
    return false;
}

static bool ParseRenderingModeArg(lua_State* L, int index, VRRenderingMode& outMode) {
    const int type = lua_type(L, index);
    if (type == LUA_TNUMBER) {
        const double value = lua_tonumber(L, index);
        if (value == 0.0) {
            outMode = VRRenderingMode::AFR;
            return true;
        }
        if (value == 1.0) {
            outMode = VRRenderingMode::SequentialDualPass;
            return true;
        }
        return false;
    }
    if (type == LUA_TSTRING) {
        return ParseRenderingMode(lua_tostring(L, index), outMode);
    }
    return false;
}

namespace {

class CollectorHold {
public:
    explicit CollectorHold(lua_State* L) : m_L(L), m_wasRunning(lua_gc(L, LUA_GCISRUNNING, 0) != 0) {
        if (m_wasRunning) lua_gc(m_L, LUA_GCSTOP, 0);
    }
    ~CollectorHold() {
        if (m_wasRunning) lua_gc(m_L, LUA_GCRESTART, 0);
    }
    CollectorHold(const CollectorHold&) = delete;
    CollectorHold& operator=(const CollectorHold&) = delete;

private:
    lua_State* m_L;
    bool m_wasRunning;
};

constexpr const char* kRenderingModeNames[] = {"AFR", "SequentialDualPass"};
static_assert(std::size(kRenderingModeNames) == static_cast<size_t>(VRRenderingMode::SequentialDualPass) + 1,
              "every rendering mode needs a name in kRenderingModeNames");

constexpr const char* RenderingModeName(VRRenderingMode mode) {
    return kRenderingModeNames[static_cast<size_t>(mode)];
}

const std::vector<const char*>& AnchoredStrings() {
    static const std::vector<const char*> strings = [] {
        std::vector<const char*> all(std::begin(kRenderingModeNames), std::end(kRenderingModeNames));
        all.insert(all.end(), VirtualGamepad::Reasons().begin(), VirtualGamepad::Reasons().end());
        return all;
    }();
    return strings;
}

const char* StringArgument(lua_State* L, int index) {
    return lua_type(L, index) == LUA_TSTRING ? lua_tostring(L, index) : nullptr;
}

enum class DualBackendCombine {
    ActiveAnyInactiveAll,
    ActiveAllInactiveAny,
};

struct ActiveUpscalers {
    bool ngx;
    bool ffx;
    bool inUse;
};

ActiveUpscalers FindActiveUpscalers(const NgxInterceptor* ngx, const FidelityFxInterceptor* ffx) {
    const bool ngxInUse = ngx && ngx->GetActiveVirtualHandleCount() > 0;
    const bool ffxInUse = ffx && ffx->GetActiveVirtualContextCount() > 0;
    if (ngxInUse || ffxInUse) return {ngxInUse, ffxInUse, true};
    return {ngx && ngx->IsAttached(), ffx && ffx->IsAttached(), false};
}

bool CombineUpscalerBackends(const NgxInterceptor* ngx, const FidelityFxInterceptor* ffx,
                             bool ngxValue, bool ffxValue, DualBackendCombine combine) {
    const ActiveUpscalers active = FindActiveUpscalers(ngx, ffx);
    const bool ngxActive = active.ngx;
    const bool ffxActive = active.ffx;

    if (ngxActive && !ffxActive) return ngxValue;
    if (ffxActive && !ngxActive) return ffxValue;
    if (ngxActive && ffxActive) {
        return combine == DualBackendCombine::ActiveAnyInactiveAll ? (ngxValue || ffxValue) : (ngxValue && ffxValue);
    }
    if (ngx && ffx) {
        return combine == DualBackendCombine::ActiveAnyInactiveAll ? (ngxValue && ffxValue) : (ngxValue || ffxValue);
    }
    if (ngx) return ngxValue;
    if (ffx) return ffxValue;
    return false;
}

template <typename Backend>
void FillCorrectionState(VRBridge::UpscalerStatus& status, const Backend& backend) {
    const bool disabledForSession = backend.IsMvFixDisabledForSession();
    status.correctionActive = backend.IsMvFixEnabled() && !disabledForSession;
    if (!status.correctionActive) {
        status.correctionReason = disabledForSession ? backend.GetMvFixDisableReason() : "turned off with vrDlssMvFix";
    }
}

}

VRBridge& VRBridge::FromUpvalue(lua_State* L) {
    auto* self = static_cast<VRBridge*>(lua_touserdata(L, lua_upvalueindex(kBridgeUpvalue)));
    if (!self) luaL_error(L, "VRBridge: bridge upvalue is missing");
    return *self;
}

VRBridge::VRBridge(std::shared_ptr<OpenXrManager> openXrManager,
                   std::shared_ptr<NgxInterceptor> ngxInterceptor,
                   std::string version,
                   std::shared_ptr<FidelityFxInterceptor> ffxInterceptor)
    : m_openXrManager(std::move(openXrManager)),
      m_ngxInterceptor(std::move(ngxInterceptor)),
      m_ffxInterceptor(std::move(ffxInterceptor)),
      m_version(std::move(version)) {
}

FidelityFxInterceptor* VRBridge::ResolveFidelityFxInterceptor() const {
    if (m_ffxInterceptor) return m_ffxInterceptor.get();
    return m_ngxInterceptor ? m_ngxInterceptor->GetFidelityFxInterceptor() : nullptr;
}

bool VRBridge::SetMvFixEnabled(bool enabled) {
    FidelityFxInterceptor* ffx = ResolveFidelityFxInterceptor();
    const bool ngxOk = m_ngxInterceptor ? (m_ngxInterceptor->SetMvFixEnabled(enabled) == enabled) : false;
    const bool ffxOk = ffx ? (ffx->SetMvFixEnabled(enabled) == enabled) : false;
    return CombineUpscalerBackends(m_ngxInterceptor.get(), ffx, ngxOk, ffxOk,
                                   DualBackendCombine::ActiveAnyInactiveAll);
}

bool VRBridge::IsMvFixEnabled() const {
    FidelityFxInterceptor* ffx = ResolveFidelityFxInterceptor();
    const bool ngxEnabled = m_ngxInterceptor ? m_ngxInterceptor->IsMvFixEnabled() : false;
    const bool ffxEnabled = ffx ? ffx->IsMvFixEnabled() : false;
    return CombineUpscalerBackends(m_ngxInterceptor.get(), ffx, ngxEnabled, ffxEnabled,
                                   DualBackendCombine::ActiveAnyInactiveAll);
}

bool VRBridge::IsMvFixDisabledForSession() const {
    FidelityFxInterceptor* ffx = ResolveFidelityFxInterceptor();
    const bool ngxDisabled = m_ngxInterceptor ? m_ngxInterceptor->IsMvFixDisabledForSession() : false;
    const bool ffxDisabled = ffx ? ffx->IsMvFixDisabledForSession() : false;
    return CombineUpscalerBackends(m_ngxInterceptor.get(), ffx, ngxDisabled, ffxDisabled,
                                   DualBackendCombine::ActiveAllInactiveAny);
}

void VRBridge::SetObjectMotionEnabled(bool enabled) {
    if (m_ngxInterceptor) m_ngxInterceptor->SetObjectMotionEnabled(enabled);
    if (FidelityFxInterceptor* ffx = ResolveFidelityFxInterceptor()) ffx->SetObjectMotionEnabled(enabled);
}

bool VRBridge::IsObjectMotionActive() const {
    FidelityFxInterceptor* ffx = ResolveFidelityFxInterceptor();
    const bool ngxActive = m_ngxInterceptor ? m_ngxInterceptor->IsObjectMotionActive() : false;
    const bool ffxActive = ffx ? ffx->IsObjectMotionActive() : false;
    return CombineUpscalerBackends(m_ngxInterceptor.get(), ffx, ngxActive, ffxActive,
                                   DualBackendCombine::ActiveAnyInactiveAll);
}

const char* VRBridge::DescribeMvFixState() const {
    if (!m_ngxInterceptor && !ResolveFidelityFxInterceptor()) return "unavailable";
    if (IsMvFixDisabledForSession()) return "failed";
    return IsMvFixEnabled() ? "on" : "off";
}

VRBridge::UpscalerStatus VRBridge::DescribeUpscaler() const {
    const NgxInterceptor* ngx = m_ngxInterceptor.get();
    const FidelityFxInterceptor* ffx = ResolveFidelityFxInterceptor();
    const ActiveUpscalers active = FindActiveUpscalers(ngx, ffx);

    UpscalerStatus status;
    if (!active.inUse) return status;

    status.hasCorrection = true;
    if (active.ngx) {
        status.upscaler = "DLSS";
        FillCorrectionState(status, *ngx);
        status.autoNear = ngx->GetAutoNearEstimate();
    } else {
        status.upscaler = "FSR3";
        FillCorrectionState(status, *ffx);
    }
    return status;
}

bool VRBridge::IsInjected(lua_State* L) {
    if (!L) return false;
    int origTop = lua_gettop(L);
    lua_getglobal(L, "VRBridge");
    bool exists = (lua_type(L, -1) == LUA_TTABLE);
    lua_settop(L, origTop);
    return exists;
}

bool VRBridge::Inject(lua_State* L) {
    if (!L) {
        LogError("VRBridge::Inject: lua_State pointer is null.");
        return false;
    }

    if (IsInjected(L)) {
        return true;
    }

    int origTop = lua_gettop(L);

    {
        CollectorHold collectorHold(L);

        const std::vector<const char*>& anchoredStrings = AnchoredStrings();
        lua_createtable(L, 0, static_cast<int>(anchoredStrings.size()));
        const int anchors = lua_gettop(L);
        for (size_t i = 0; i < anchoredStrings.size(); ++i) {
            char key[24];
            std::snprintf(key, sizeof(key), "s%zu", i);
            lua_pushstring(L, anchoredStrings[i]);
            lua_setfield(L, anchors, key);
        }

        lua_createtable(L, 0, kExposedFieldCount);

        lua_pushstring(L, m_version.c_str());
        lua_setfield(L, -2, "version");

        for (const LuaFunctionEntry& entry : kFunctionTable) {
            lua_pushlightuserdata(L, this);
            lua_pushvalue(L, anchors);
            if (entry.kind == CallKind::PerFrame) {
                lua_pushcclosure(L, entry.fn, entry.name, kAnchorsUpvalue);
            } else {
                lua_pushlightuserdata(L, const_cast<LuaFunctionEntry*>(&entry));
                lua_pushcclosure(L, &VRBridge::RunOccasional, entry.name, kEntryUpvalue);
            }
            lua_setfield(L, -2, entry.name);
        }
        lua_createtable(L, 0, 1);
        lua_pushlightuserdata(L, this);
        lua_pushvalue(L, anchors);
        lua_pushcclosure(L, &VRBridge::Lua_Index, "__index", kAnchorsUpvalue);
        lua_setfield(L, -2, "__index");
        lua_setmetatable(L, -2);

        lua_setglobal(L, "VRBridge");

        lua_settop(L, origTop);
    }

    LogInfo("VRBridge: Successfully injected global VRBridge table into Luau environment.");
    return true;
}

void VRBridge::PushAnchoredString(lua_State* L, int anchorsIndex, const char* text) {
    if (lua_type(L, anchorsIndex) == LUA_TTABLE) {
        const std::vector<const char*>& strings = AnchoredStrings();
        for (size_t i = 0; i < strings.size(); ++i) {
            if (std::strcmp(strings[i], text) == 0) {
                char key[24];
                std::snprintf(key, sizeof(key), "s%zu", i);
                lua_rawgetfield(L, anchorsIndex, key);
                return;
            }
        }
    }
    lua_pushstring(L, text);
}

int VRBridge::RunOccasional(lua_State* L) {
    const auto* entry = static_cast<const LuaFunctionEntry*>(lua_touserdata(L, lua_upvalueindex(kEntryUpvalue)));
    if (!entry) luaL_error(L, "VRBridge: function upvalue is missing");
    CollectorHold collectorHold(L);
    return entry->fn(L);
}

bool VRBridge::IsReady() const {
    return m_openXrManager ? m_openXrManager->IsActive() : false;
}

bool VRBridge::PerformHandshake() {
    m_handshakeCompleted.store(true);
    m_subPassIndex.store(0);
    SetFrameParity(0);
    LogInfo("[VRBridge] Native-to-Luau handshake completed successfully. SubPassIndex and FrameParity aligned to 0.");
    return true;
}

void VRBridge::LogVersions(const char* companionVersion) const {
    if (companionVersion == nullptr) {
        LogWarn("[VRBridge] Handshake: Injector " + m_version + "; the Companion Mod reported no version (one from before it passed it).");
    } else if (m_version != companionVersion) {
        LogWarn("[VRBridge] Handshake: Injector " + m_version + " and Companion Mod " + companionVersion +
                " are from different releases; both files should come from the same release.");
    } else {
        LogInfo("[VRBridge] Handshake: Injector " + m_version + ", Companion Mod " + companionVersion + ".");
    }
}

int VRBridge::Lua_IsReady(lua_State* L) {
    VRBridge* self = &FromUpvalue(L);

    lua_pushboolean(L, self->IsReady() ? 1 : 0);
    return 1;
}

int VRBridge::Lua_Handshake(lua_State* L) {
    VRBridge* self = &FromUpvalue(L);

    if (lua_gettop(L) >= 1 && !lua_isnil(L, 1)) {
        VRRenderingMode parsedMode;
        if (ParseRenderingModeArg(L, 1, parsedMode)) {
            self->SetRenderingMode(parsedMode);
        } else {
            LogWarn("[VRBridge] Handshake: ignoring unknown rendering mode argument.");
        }
    }

    const char* companionVersion = StringArgument(L, 2);

    self->PerformHandshake();
    self->LogVersions(companionVersion);

    lua_createtable(L, 0, 5);

    lua_pushboolean(L, 1);
    lua_setfield(L, -2, "success");

    lua_pushstring(L, self->GetVersion().c_str());
    lua_setfield(L, -2, "version");

    const char* modeStr = self->IsReady() ? "Active" : "PassThrough";
    lua_pushstring(L, modeStr);
    lua_setfield(L, -2, "mode");

    lua_pushstring(L, RenderingModeName(self->GetRenderingMode()));
    lua_setfield(L, -2, "renderingMode");

    lua_pushinteger(L, static_cast<int>(self->GetRenderingMode()));
    lua_setfield(L, -2, "renderingModeIndex");

    return 1;
}

int VRBridge::Lua_IsCompanionActive(lua_State* L) {
    VRBridge* self = &FromUpvalue(L);

    lua_pushboolean(L, self->IsCompanionActive() ? 1 : 0);
    return 1;
}

int VRBridge::Lua_OnMapUnload(lua_State* L) {
    VRBridge* self = &FromUpvalue(L);

    FS25VR_TRACE_THREAD("VRBridge.onMapUnload");
    self->SetCompanionActive(false);
    self->SetFrameParity(0);
    self->ResetSubPass();
    self->SetMenuVisible(false);
    self->Set2DViewActive(false);
    self->SetDesktopMirrorEnabled(true);
    self->SetMouseConfinementEnabled(true);
    self->SetFovOverscan(0.0f);
    LogInfo("[VRBridge] Companion Mod map unloaded; reverted to Menu Quad layer mode.");
    return 0;
}

HeadPose VRBridge::GetHeadPose() {
    return GetHeadPoseForEye(GetFrameParity());
}

HeadPose VRBridge::GetHeadPoseForEye(uint32_t eyeIndex) {
    if (m_openXrManager) {
        HeadPose pose = m_openXrManager->PollHeadPose();
        m_openXrManager->RecordRenderPose(eyeIndex, pose);
        return pose;
    }
    return {};
}

HandState VRBridge::GetHandState(uint32_t hand) {
    if (m_openXrManager) {
        return m_openXrManager->GetHandState(hand);
    }
    return {};
}

bool VRBridge::PulseHaptic(uint32_t hand, float durationMs, float strength) {
    if (m_openXrManager) {
        const bool played = m_openXrManager->PulseHaptic(hand, durationMs / 1000.0, strength);
        if (played) m_virtualGamepad.NoteCompanionPulse(hand, durationMs);
        return played;
    }
    return false;
}

PanelHit VRBridge::GetPanelHit(uint32_t hand) {
    if (m_openXrManager && (m_menuVisible.load() || m_2dViewActive.load())) {
        return m_openXrManager->GetPanelHit(hand);
    }
    return {};
}

PanelHit VRBridge::GetPanelHitAlongRay(uint32_t hand, const Vector3& origin, const Vector3& direction) {
    if (m_openXrManager && (m_menuVisible.load() || m_2dViewActive.load())) {
        return m_openXrManager->GetPanelHitAlongRay(hand, origin, direction);
    }
    return {};
}

void VRBridge::SetMenuCursor(bool active, float u, float v) {
    if (m_openXrManager) {
        m_openXrManager->SetPointerCursorOverride(active, u, v);
    }
}

void VRBridge::Recenter() {
    if (m_openXrManager) {
        m_openXrManager->Recenter();
    }
    SignalDiscontinuity();
    LogInfo("VRBridge: Recenter triggered.");
}

static int ParseEyeAndOutputArgs(lua_State* L, uint32_t& eyeIndex) {
    int outIndex = 0;
    const int argc = lua_gettop(L);
    bool eyeSeen = false;
    for (int i = 1; i <= argc; ++i) {
        if (lua_type(L, i) == LUA_TTABLE) {
            if (outIndex == 0) outIndex = i;
        } else if (!eyeSeen) {
            if (lua_isnumber(L, i)) {
                eyeIndex = (lua_tointeger(L, i) == 1) ? 1 : 0;
                eyeSeen = true;
            } else if (lua_isstring(L, i)) {
                const char* s = lua_tostring(L, i);
                eyeIndex = (s && (_stricmp(s, "right") == 0 || _stricmp(s, "r") == 0)) ? 1 : 0;
                eyeSeen = true;
            }
        }
    }
    return outIndex;
}

static bool HasAllFields(lua_State* L, int tableIndex, const char* const* names, size_t count) {
    tableIndex = lua_absindex(L, tableIndex);
    for (size_t i = 0; i < count; ++i) {
        lua_rawgetfield(L, tableIndex, names[i]);
        const bool present = lua_type(L, -1) != LUA_TNIL;
        lua_pop(L, 1);
        if (!present) return false;
    }
    return true;
}

static const char* const kPoseFields[] = {
    "x", "y", "z", "pitch", "yaw", "roll", "qx", "qy", "qz", "qw",
    "isValid", "isPositionTracked", "isOrientationTracked", "eye"
};
static constexpr size_t kHeadPoseFieldCount = 13;  // kPoseFields without the trailing "eye"
static constexpr size_t kEyePoseFieldCount = 14;

static const char* const kEyeProjectionFields[] = {
    "fovY", "fovX", "xOffset", "yOffset", "tanLeft", "tanRight", "tanUp", "tanDown",
    "angleLeft", "angleRight", "angleUp", "angleDown", "aspectRatio", "isValid", "eye"
};
static constexpr size_t kEyeProjectionFieldCount = 15;

static const char* const kHandStateFields[] = {
    "tracked",
    "x", "y", "z", "pitch", "yaw", "roll", "qx", "qy", "qz", "qw",
    "isValid", "isPositionTracked", "isOrientationTracked",
    "trigger", "grip", "thumbX", "thumbY", "thumbClick", "buttonLower", "buttonUpper", "menu",
    "trackpadTouch", "trackpadX", "trackpadY", "trackpadPress",
    "gripPoseTracked",
    "gripPoseX", "gripPoseY", "gripPoseZ", "gripPosePitch", "gripPoseYaw", "gripPoseRoll",
    "gripPoseQx", "gripPoseQy", "gripPoseQz", "gripPoseQw"
};
static constexpr size_t kHandStateFieldCount = 37;

static constexpr uint32_t kInvalidHand = 0xFFFFFFFFu;

static int ParseHandAndOutputArgs(lua_State* L, uint32_t& hand) {
    int outIndex = 0;
    bool handSeen = false;
    hand = kInvalidHand;
    const int argc = lua_gettop(L);
    for (int i = 1; i <= argc; ++i) {
        if (lua_type(L, i) == LUA_TTABLE) {
            if (outIndex == 0) outIndex = i;
        } else if (!handSeen) {
            if (lua_type(L, i) == LUA_TNUMBER) {
                const double value = lua_tonumber(L, i);
                hand = (value == 0.0) ? 0u : (value == 1.0) ? 1u : kInvalidHand;
                handSeen = true;
            } else if (lua_type(L, i) == LUA_TSTRING) {
                const char* s = lua_tostring(L, i);
                if (s && (_stricmp(s, "left") == 0 || _stricmp(s, "l") == 0)) hand = 0;
                else if (s && (_stricmp(s, "right") == 0 || _stricmp(s, "r") == 0)) hand = 1;
                handSeen = true;
            }
        }
    }
    return outIndex;
}

void VRBridge::PushPoseTable(lua_State* L, const HeadPose& pose, int eyeIndex) {
    lua_createtable(L, 0, eyeIndex >= 0 ? 14 : 13);
    FillPoseTable(L, -1, pose, eyeIndex);
}

void VRBridge::FillPoseTable(lua_State* L, int tableIndex, const HeadPose& pose, int eyeIndex) {
    tableIndex = lua_absindex(L, tableIndex);
    lua_pushvalue(L, tableIndex);

    lua_pushnumber(L, pose.position.x); lua_setfield(L, -2, "x");
    lua_pushnumber(L, pose.position.y); lua_setfield(L, -2, "y");
    lua_pushnumber(L, pose.position.z); lua_setfield(L, -2, "z");
    const EulerAngles rotation = pose.Rotation();
    lua_pushnumber(L, rotation.pitch); lua_setfield(L, -2, "pitch");
    lua_pushnumber(L, rotation.yaw); lua_setfield(L, -2, "yaw");
    lua_pushnumber(L, rotation.roll); lua_setfield(L, -2, "roll");
    lua_pushnumber(L, pose.orientation.x); lua_setfield(L, -2, "qx");
    lua_pushnumber(L, pose.orientation.y); lua_setfield(L, -2, "qy");
    lua_pushnumber(L, pose.orientation.z); lua_setfield(L, -2, "qz");
    lua_pushnumber(L, pose.orientation.w); lua_setfield(L, -2, "qw");
    lua_pushboolean(L, pose.isValid ? 1 : 0); lua_setfield(L, -2, "isValid");
    lua_pushboolean(L, pose.positionTracked ? 1 : 0); lua_setfield(L, -2, "isPositionTracked");
    lua_pushboolean(L, pose.orientationTracked ? 1 : 0); lua_setfield(L, -2, "isOrientationTracked");
    if (eyeIndex >= 0) {
        lua_pushinteger(L, eyeIndex); lua_setfield(L, -2, "eye");
    }
    lua_pop(L, 1);
}

int VRBridge::Lua_GetHeadPose(lua_State* L) {
    VRBridge* self = &FromUpvalue(L);

    FS25VR_TRACE_THREAD("VRBridge.getHeadPose");
    HeadPose pose = self->GetHeadPose();

    uint32_t unusedEye = 0;
    int outIndex = ParseEyeAndOutputArgs(L, unusedEye);
    if (outIndex != 0 && HasAllFields(L, outIndex, kPoseFields, kHeadPoseFieldCount)) {
        FillPoseTable(L, outIndex, pose);
        lua_pushvalue(L, outIndex);
    } else {
        CollectorHold collectorHold(L);
        PushPoseTable(L, pose);
    }
    return 1;
}

void VRBridge::PushHandStateTable(lua_State* L, const HandState& hand) {
    lua_createtable(L, 0, static_cast<int>(kHandStateFieldCount));
    FillHandStateTable(L, -1, hand);
}

void VRBridge::FillHandStateTable(lua_State* L, int tableIndex, const HandState& hand) {
    tableIndex = lua_absindex(L, tableIndex);
    FillPoseTable(L, tableIndex, hand.aim);
    lua_pushvalue(L, tableIndex);

    lua_pushboolean(L, hand.tracked ? 1 : 0); lua_setfield(L, -2, "tracked");
    lua_pushnumber(L, hand.trigger); lua_setfield(L, -2, "trigger");
    lua_pushnumber(L, hand.grip); lua_setfield(L, -2, "grip");
    lua_pushnumber(L, hand.thumbX); lua_setfield(L, -2, "thumbX");
    lua_pushnumber(L, hand.thumbY); lua_setfield(L, -2, "thumbY");
    lua_pushboolean(L, hand.thumbClick ? 1 : 0); lua_setfield(L, -2, "thumbClick");
    lua_pushboolean(L, hand.buttonLower ? 1 : 0); lua_setfield(L, -2, "buttonLower");
    lua_pushboolean(L, hand.buttonUpper ? 1 : 0); lua_setfield(L, -2, "buttonUpper");
    lua_pushboolean(L, hand.menu ? 1 : 0); lua_setfield(L, -2, "menu");
    lua_pushboolean(L, hand.trackpadTouch ? 1 : 0); lua_setfield(L, -2, "trackpadTouch");
    lua_pushnumber(L, hand.trackpadX); lua_setfield(L, -2, "trackpadX");
    lua_pushnumber(L, hand.trackpadY); lua_setfield(L, -2, "trackpadY");
    lua_pushboolean(L, hand.trackpadPress ? 1 : 0); lua_setfield(L, -2, "trackpadPress");

    const HeadPose& grip = hand.gripPose;
    const EulerAngles gripRotation = grip.Rotation();
    lua_pushboolean(L, hand.gripTracked ? 1 : 0); lua_setfield(L, -2, "gripPoseTracked");
    lua_pushnumber(L, grip.position.x); lua_setfield(L, -2, "gripPoseX");
    lua_pushnumber(L, grip.position.y); lua_setfield(L, -2, "gripPoseY");
    lua_pushnumber(L, grip.position.z); lua_setfield(L, -2, "gripPoseZ");
    lua_pushnumber(L, gripRotation.pitch); lua_setfield(L, -2, "gripPosePitch");
    lua_pushnumber(L, gripRotation.yaw); lua_setfield(L, -2, "gripPoseYaw");
    lua_pushnumber(L, gripRotation.roll); lua_setfield(L, -2, "gripPoseRoll");
    lua_pushnumber(L, grip.orientation.x); lua_setfield(L, -2, "gripPoseQx");
    lua_pushnumber(L, grip.orientation.y); lua_setfield(L, -2, "gripPoseQy");
    lua_pushnumber(L, grip.orientation.z); lua_setfield(L, -2, "gripPoseQz");
    lua_pushnumber(L, grip.orientation.w); lua_setfield(L, -2, "gripPoseQw");
    lua_pop(L, 1);
}

int VRBridge::Lua_GetHandState(lua_State* L) {
    VRBridge* self = &FromUpvalue(L);

    FS25VR_TRACE_THREAD("VRBridge.getHandState");
    uint32_t hand = kInvalidHand;
    const int outIndex = ParseHandAndOutputArgs(L, hand);
    const HandState state = self->GetHandState(hand);

    if (outIndex != 0 && HasAllFields(L, outIndex, kHandStateFields, kHandStateFieldCount)) {
        FillHandStateTable(L, outIndex, state);
        lua_pushvalue(L, outIndex);
    } else {
        CollectorHold collectorHold(L);
        PushHandStateTable(L, state);
    }
    return 1;
}

int VRBridge::Lua_PulseHaptic(lua_State* L) {
    VRBridge* self = &FromUpvalue(L);

    FS25VR_TRACE_THREAD("VRBridge.pulseHaptic");
    uint32_t hand = kInvalidHand;
    const int firstType = lua_type(L, 1);
    if (firstType == LUA_TNUMBER || firstType == LUA_TSTRING) {
        ParseHandAndOutputArgs(L, hand);
    }
    const float durationMs = lua_isnumber(L, 2) ? static_cast<float>(lua_tonumber(L, 2)) : 0.0f;
    const float strength = lua_isnumber(L, 3) ? static_cast<float>(lua_tonumber(L, 3)) : 0.0f;
    lua_pushboolean(L, self->PulseHaptic(hand, durationMs, strength) ? 1 : 0);
    return 1;
}

int VRBridge::Lua_SetVirtualGamepad(lua_State* L) {
    VRBridge* self = &FromUpvalue(L);

    FS25VR_TRACE_THREAD("VRBridge.setVirtualGamepad");
    const bool enabled = lua_toboolean(L, 1) != 0;
    const bool live = lua_isnoneornil(L, 2) || lua_toboolean(L, 2) != 0;
    self->m_virtualGamepad.Configure(enabled, live);
    return 0;
}

int VRBridge::Lua_SetVirtualGamepadOptions(lua_State* L) {
    VRBridge* self = &FromUpvalue(L);

    FS25VR_TRACE_THREAD("VRBridge.setVirtualGamepadOptions");
    VirtualGamepad::Options options;
    if (lua_isnumber(L, 1)) options.rumbleScale = static_cast<float>(lua_tonumber(L, 1));
    if (lua_isboolean(L, 3)) options.indexTrackpadStartBack = lua_toboolean(L, 3) != 0;
    if (lua_type(L, 2) == LUA_TSTRING) {
        const std::string_view stick = lua_tostring(L, 2);
        if (stick == "left") options.dpadStick = VirtualGamepad::Options::DpadStick::Left;
        else if (stick == "off") options.dpadStick = VirtualGamepad::Options::DpadStick::Off;
    }
    self->m_virtualGamepad.SetOptions(options);
    return 0;
}

int VRBridge::Lua_GetVirtualGamepad(lua_State* L) {
    VRBridge* self = &FromUpvalue(L);

    FS25VR_TRACE_THREAD("VRBridge.getVirtualGamepad");
    const VirtualGamepad::Status status = self->m_virtualGamepad.GetStatus();
    lua_pushboolean(L, status.present ? 1 : 0);
    if (status.present) {
        lua_pushinteger(L, status.slot);
    } else {
        lua_pushnil(L);
    }
    PushAnchoredString(L, lua_upvalueindex(kAnchorsUpvalue), status.reason);
    lua_pushboolean(L, status.gripHeld[0] ? 1 : 0);
    lua_pushboolean(L, status.gripHeld[1] ? 1 : 0);
    return 5;
}

// VRBridge.setVirtualGamepadUse(leftInputs, rightInputs): which inputs of each hand the Companion Mod is using itself
// right now (bit set: 1 trigger, 2 grip, 4 thumbstick, 8 thumbstick click, 16 lower face button, 32 upper face button,
// 64 menu button, 128 trackpad press). Those inputs read as released or centred on the Virtual Gamepad. Sent each update; a missing mask is 0.
int VRBridge::Lua_SetVirtualGamepadUse(lua_State* L) {
    VRBridge* self = &FromUpvalue(L);

    FS25VR_TRACE_THREAD("VRBridge.setVirtualGamepadUse");
    for (uint32_t hand = 0; hand < 2; ++hand) {
        const double mask = lua_isnumber(L, static_cast<int>(hand) + 1) ? lua_tonumber(L, static_cast<int>(hand) + 1) : 0.0;
        self->m_virtualGamepad.SetInputsInUse(hand, static_cast<uint32_t>(mask > 0.0 ? mask : 0.0));
    }
    return 0;
}

int VRBridge::Lua_Recenter(lua_State* L) {
    VRBridge* self = &FromUpvalue(L);

    FS25VR_TRACE_THREAD("VRBridge.recenter");
    self->Recenter();

    lua_createtable(L, 0, 1);
    lua_pushboolean(L, 1);
    lua_setfield(L, -2, "success");
    return 1;
}

EyeProjection VRBridge::GetEyeProjection(uint32_t eyeIndex) {
    if (m_openXrManager) {
        return m_openXrManager->PollEyeProjection(eyeIndex);
    }
    return {};
}

void VRBridge::PushEyeProjectionTable(lua_State* L, const EyeProjection& proj, uint32_t eyeIndex) {
    lua_createtable(L, 0, 15);
    FillEyeProjectionTable(L, -1, proj, eyeIndex);
}

void VRBridge::FillEyeProjectionTable(lua_State* L, int tableIndex, const EyeProjection& proj, uint32_t eyeIndex) {
    tableIndex = lua_absindex(L, tableIndex);
    lua_pushvalue(L, tableIndex);

    lua_pushnumber(L, proj.fovY);
    lua_setfield(L, -2, "fovY");

    lua_pushnumber(L, proj.fovX);
    lua_setfield(L, -2, "fovX");

    lua_pushnumber(L, proj.xOffset);
    lua_setfield(L, -2, "xOffset");

    lua_pushnumber(L, proj.yOffset);
    lua_setfield(L, -2, "yOffset");

    lua_pushnumber(L, proj.tanLeft);
    lua_setfield(L, -2, "tanLeft");

    lua_pushnumber(L, proj.tanRight);
    lua_setfield(L, -2, "tanRight");

    lua_pushnumber(L, proj.tanUp);
    lua_setfield(L, -2, "tanUp");

    lua_pushnumber(L, proj.tanDown);
    lua_setfield(L, -2, "tanDown");

    lua_pushnumber(L, proj.angleLeft);
    lua_setfield(L, -2, "angleLeft");

    lua_pushnumber(L, proj.angleRight);
    lua_setfield(L, -2, "angleRight");

    lua_pushnumber(L, proj.angleUp);
    lua_setfield(L, -2, "angleUp");

    lua_pushnumber(L, proj.angleDown);
    lua_setfield(L, -2, "angleDown");

    lua_pushnumber(L, proj.aspectRatio);
    lua_setfield(L, -2, "aspectRatio");

    lua_pushboolean(L, proj.isValid ? 1 : 0);
    lua_setfield(L, -2, "isValid");

    lua_pushinteger(L, static_cast<int>(eyeIndex));
    lua_setfield(L, -2, "eye");
    lua_pop(L, 1);
}

int VRBridge::Lua_GetEyeProjection(lua_State* L) {
    VRBridge* self = &FromUpvalue(L);

    uint32_t eyeIndex = self->GetFrameParity();
    int outIndex = ParseEyeAndOutputArgs(L, eyeIndex);

    FS25VR_TRACE_THREAD("VRBridge.getEyeProjection");
    EyeProjection proj = self->GetEyeProjection(eyeIndex);
    if (outIndex != 0 && HasAllFields(L, outIndex, kEyeProjectionFields, kEyeProjectionFieldCount)) {
        FillEyeProjectionTable(L, outIndex, proj, eyeIndex);
        lua_pushvalue(L, outIndex);
    } else {
        CollectorHold collectorHold(L);
        PushEyeProjectionTable(L, proj, eyeIndex);
    }
    return 1;
}

void VRBridge::ResetSubPassAndParity() {
    if (m_renderingMode.load() == VRRenderingMode::SequentialDualPass) {
        m_frameParity.store(0);
    } else {
        m_frameParity.store(static_cast<uint32_t>(m_frameIndex % 2));
    }
    m_subPassIndex.store(0);
}

void VRBridge::AdvanceFrame() {
    m_frameIndex++;
    ResetSubPassAndParity();
}

void VRBridge::SetFrameIndex(uint64_t index) {
    m_frameIndex = index;
    ResetSubPassAndParity();
}

void VRBridge::SetRenderingMode(VRRenderingMode mode) {
    m_renderingMode.store(mode);
    m_cameraRecords.Clear();
    m_subPassIndex.store(0);
    SetFrameParity(0);
    LogInfo(std::string("VRBridge: Rendering mode set to: ") +
            (mode == VRRenderingMode::SequentialDualPass ? "SequentialDualPass" : "AFR"));
}

std::optional<VRRenderingMode> VRBridge::GetPendingRenderingMode() const {
    int pending = m_pendingRenderingMode.load();
    if (pending == kNoPendingMode) return std::nullopt;
    return static_cast<VRRenderingMode>(pending);
}

bool VRBridge::LatchPendingRenderingMode() {
    int pending = m_pendingRenderingMode.exchange(kNoPendingMode);
    if (pending == kNoPendingMode) return false;
    auto newMode = static_cast<VRRenderingMode>(pending);
    SetRenderingMode(newMode);
    LogInfo("[VRBridge] Latched pending rendering mode on completed compositor frame boundary: " +
            std::string(newMode == VRRenderingMode::SequentialDualPass ? "SequentialDualPass" : "AFR"));
    return true;
}

void VRBridge::SetFrameParity(uint32_t parity) {
    const uint32_t normalized = parity % 2;
    m_frameParity.store(normalized);
    if (static_cast<uint32_t>(m_frameIndex % 2) != normalized) {
        m_frameIndex++;
    }
}

float VRBridge::GetIpd() const {
    if (m_hasCustomIpd) {
        return m_simulatedIpd;
    }
    return m_openXrManager ? m_openXrManager->GetIpd() : 0.064f;
}

void VRBridge::SetIpd(float ipd) {
    m_simulatedIpd = ipd;
    m_hasCustomIpd = true;
    if (m_openXrManager) {
        m_openXrManager->SetIpd(ipd);
    }
}

HeadPose VRBridge::GetEyePose(uint32_t eyeIndex) {
    HeadPose pose = GetHeadPoseForEye(eyeIndex);
    return OpenXrManager::ComputeEyePose(pose, GetIpd(), eyeIndex);
}

int VRBridge::Lua_RequiresAfrFallback(lua_State* L) {
    VRBridge* self = &FromUpvalue(L);
    lua_pushboolean(L, self->RequiresAfrFallback() ? 1 : 0);
    return 1;
}

int VRBridge::Lua_GetFrameParity(lua_State* L) {
    VRBridge* self = &FromUpvalue(L);
    lua_pushinteger(L, self->GetFrameParity());
    return 1;
}

int VRBridge::Lua_GetFrameIndex(lua_State* L) {
    VRBridge* self = &FromUpvalue(L);
    lua_pushinteger(L, static_cast<int>(self->GetFrameIndex()));
    return 1;
}

int VRBridge::Lua_GetIpd(lua_State* L) {
    VRBridge* self = &FromUpvalue(L);
    lua_pushnumber(L, self->GetIpd());
    return 1;
}

int VRBridge::Lua_GetEyePose(lua_State* L) {
    VRBridge* self = &FromUpvalue(L);

    uint32_t eyeIndex = 0;
    int outIndex = ParseEyeAndOutputArgs(L, eyeIndex);

    FS25VR_TRACE_THREAD("VRBridge.getEyePose");
    HeadPose pose = self->GetEyePose(eyeIndex);
    if (outIndex != 0 && HasAllFields(L, outIndex, kPoseFields, kEyePoseFieldCount)) {
        FillPoseTable(L, outIndex, pose, static_cast<int>(eyeIndex));
        lua_pushvalue(L, outIndex);
    } else {
        CollectorHold collectorHold(L);
        PushPoseTable(L, pose, static_cast<int>(eyeIndex));
    }
    return 1;
}

void VRBridge::UpdateFovOverscanSuspension() {
    if (m_openXrManager) {
        m_openXrManager->SetFovOverscanSuspended(m_menuVisible.load() || m_2dViewActive.load());
    }
}

void VRBridge::SetMenuVisible(bool visible) {
    if (m_menuVisible.exchange(visible) != visible) {
        UpdateFovOverscanSuspension();
        SetMenuCursor(false, 0.0f, 0.0f);
        SetFrameParity(0);
        ResetSubPass();
        SignalDiscontinuity();
        if (visible) {
            if (m_openXrManager) {
                m_openXrManager->AlignMenuQuadToHeadPose();
            }
            LogInfo("[VRBridge] In-game menu opened (isMenuVisible=true); switched to 6DOF Quad layer.");
        } else {
            LogInfo("[VRBridge] In-game menu closed (isMenuVisible=false); restored stereoscopic 3D projection.");
        }
    }
}

void VRBridge::AlignMenuQuad() {
    if (m_openXrManager) {
        m_openXrManager->AlignMenuQuadToHeadPose();
    }
}

int VRBridge::Lua_AlignMenuQuad(lua_State* L) {
    VRBridge* self = &FromUpvalue(L);

    FS25VR_TRACE_THREAD("VRBridge.alignMenuQuad");
    self->AlignMenuQuad();
    return 0;
}

static const char* const kPanelHitFields[] = { "hit", "u", "v", "distance" };
static constexpr size_t kPanelHitFieldCount = 4;

static void FillPanelHitTable(lua_State* L, int tableIndex, const PanelHit& hit) {
    tableIndex = lua_absindex(L, tableIndex);
    lua_pushvalue(L, tableIndex);
    lua_pushboolean(L, hit.hit ? 1 : 0); lua_setfield(L, -2, "hit");
    lua_pushnumber(L, hit.u); lua_setfield(L, -2, "u");
    lua_pushnumber(L, hit.v); lua_setfield(L, -2, "v");
    lua_pushnumber(L, hit.distance); lua_setfield(L, -2, "distance");
    lua_pop(L, 1);
}

int VRBridge::Lua_GetPanelHit(lua_State* L) {
    VRBridge* self = &FromUpvalue(L);

    FS25VR_TRACE_THREAD("VRBridge.getPanelHit");
    uint32_t hand = kInvalidHand;
    const int outIndex = ParseHandAndOutputArgs(L, hand);
    const PanelHit hit = self->GetPanelHit(hand);

    if (outIndex != 0 && HasAllFields(L, outIndex, kPanelHitFields, kPanelHitFieldCount)) {
        FillPanelHitTable(L, outIndex, hit);
        lua_pushvalue(L, outIndex);
    } else {
        CollectorHold collectorHold(L);
        lua_createtable(L, 0, static_cast<int>(kPanelHitFieldCount));
        FillPanelHitTable(L, -1, hit);
    }
    return 1;
}

int VRBridge::Lua_GetPanelHitAlongRay(lua_State* L) {
    VRBridge* self = &FromUpvalue(L);

    FS25VR_TRACE_THREAD("VRBridge.getPanelHitAlongRay");
    uint32_t hand = kInvalidHand;
    const int outIndex = ParseHandAndOutputArgs(L, hand);
    double ray[6] = {};
    int found = 0;
    bool handPassed = false;
    const int argc = lua_gettop(L);
    for (int i = 1; i <= argc && found < 6; ++i) {
        const int type = lua_type(L, i);
        if (type == LUA_TTABLE) continue;
        if (!handPassed) { handPassed = true; continue; }
        if (type != LUA_TNUMBER) break;
        ray[found++] = lua_tonumber(L, i);
    }
    PanelHit hit;
    if (found == 6) {
        hit = self->GetPanelHitAlongRay(hand,
            Vector3(static_cast<float>(ray[0]), static_cast<float>(ray[1]), static_cast<float>(ray[2])),
            Vector3(static_cast<float>(ray[3]), static_cast<float>(ray[4]), static_cast<float>(ray[5])));
    }

    if (outIndex != 0 && HasAllFields(L, outIndex, kPanelHitFields, kPanelHitFieldCount)) {
        FillPanelHitTable(L, outIndex, hit);
        lua_pushvalue(L, outIndex);
    } else {
        CollectorHold collectorHold(L);
        lua_createtable(L, 0, static_cast<int>(kPanelHitFieldCount));
        FillPanelHitTable(L, -1, hit);
    }
    return 1;
}

int VRBridge::Lua_SetMenuCursor(lua_State* L) {
    VRBridge* self = &FromUpvalue(L);

    FS25VR_TRACE_THREAD("VRBridge.setMenuCursor");
    const bool active = lua_gettop(L) >= 1 && lua_toboolean(L, 1) != 0;
    const float u = lua_isnumber(L, 2) ? static_cast<float>(lua_tonumber(L, 2)) : 0.0f;
    const float v = lua_isnumber(L, 3) ? static_cast<float>(lua_tonumber(L, 3)) : 0.0f;
    self->SetMenuCursor(active, u, v);
    return 0;
}

int VRBridge::Lua_SetMenuVisible(lua_State* L) {
    VRBridge* self = &FromUpvalue(L);

    bool visible = false;
    if (lua_gettop(L) >= 1) {
        visible = (lua_toboolean(L, 1) != 0);
    }
    FS25VR_TRACE_THREAD("VRBridge.setMenuVisible");
    self->SetMenuVisible(visible);
    return 0;
}

int VRBridge::Lua_GetIsMenuVisible(lua_State* L) {
    VRBridge* self = &FromUpvalue(L);

    lua_pushboolean(L, self->IsMenuVisible() ? 1 : 0);
    return 1;
}

void VRBridge::Set2DViewActive(bool active) {
    if (m_2dViewActive.exchange(active) != active) {
        UpdateFovOverscanSuspension();
        SetMenuCursor(false, 0.0f, 0.0f);
        SetFrameParity(0);
        ResetSubPass();
        SignalDiscontinuity();
        if (active) {
            if (m_openXrManager) {
                m_openXrManager->AlignMenuQuadToHeadPose();
            }
            LogInfo("[VRBridge] 2D Floating Window View enabled (is2DViewActive=true); switched to 6DOF Quad layer.");
        } else {
            LogInfo("[VRBridge] 2D Floating Window View disabled (is2DViewActive=false); restored stereoscopic 3D projection.");
        }
    }
}

int VRBridge::Lua_Set2DViewActive(lua_State* L) {
    VRBridge* self = &FromUpvalue(L);

    bool active = false;
    if (lua_gettop(L) >= 1) {
        active = (lua_toboolean(L, 1) != 0);
    }
    FS25VR_TRACE_THREAD("VRBridge.set2DViewActive");
    self->Set2DViewActive(active);
    return 0;
}

int VRBridge::Lua_GetIs2DViewActive(lua_State* L) {
    VRBridge* self = &FromUpvalue(L);

    lua_pushboolean(L, self->Is2DViewActive() ? 1 : 0);
    return 1;
}

int VRBridge::Lua_SetDesktopMirror(lua_State* L) {
    VRBridge* self = &FromUpvalue(L);

    FS25VR_TRACE_THREAD("VRBridge.setDesktopMirror");
    self->SetDesktopMirrorEnabled(lua_gettop(L) < 1 || lua_toboolean(L, 1) != 0);
    return 0;
}

int VRBridge::Lua_GetDesktopMirror(lua_State* L) {
    VRBridge* self = &FromUpvalue(L);

    lua_pushboolean(L, self->IsDesktopMirrorEnabled() ? 1 : 0);
    return 1;
}

void VRBridge::SetFovOverscan(float percent) {
    percent = OpenXrManager::ClampFovOverscan(percent);
    m_fovOverscan = percent;
    if (m_openXrManager) {
        m_openXrManager->SetFovOverscan(percent);
    }
}

int VRBridge::Lua_SetFovOverscan(lua_State* L) {
    VRBridge* self = &FromUpvalue(L);

    FS25VR_TRACE_THREAD("VRBridge.setFovOverscan");
    self->SetFovOverscan(lua_gettop(L) >= 1 ? static_cast<float>(lua_tonumber(L, 1)) : 0.0f);
    return 0;
}

int VRBridge::Lua_GetFovOverscan(lua_State* L) {
    VRBridge* self = &FromUpvalue(L);

    lua_pushnumber(L, self->GetFovOverscan());
    return 1;
}

void VRBridge::SetMenuDistance(float metres) {
    metres = OpenXrManager::ClampMenuQuadDistance(metres);
    m_menuDistance = metres;
    if (m_openXrManager) {
        m_openXrManager->SetMenuQuadDistance(metres);
    }
}

int VRBridge::Lua_SetMenuDistance(lua_State* L) {
    VRBridge* self = &FromUpvalue(L);

    FS25VR_TRACE_THREAD("VRBridge.setMenuDistance");
    self->SetMenuDistance(lua_isnumber(L, 1) ? static_cast<float>(lua_tonumber(L, 1)) : OpenXrManager::kDefaultMenuQuadDistance);
    return 0;
}

int VRBridge::Lua_GetMenuDistance(lua_State* L) {
    VRBridge* self = &FromUpvalue(L);

    lua_pushnumber(L, self->GetMenuDistance());
    return 1;
}

int VRBridge::Lua_SnapshotEyes(lua_State* L) {
    VRBridge* self = &FromUpvalue(L);

    FS25VR_TRACE_THREAD("VRBridge.snapshotEyes");
    const std::time_t now = std::time(nullptr);
    std::tm local{};
    localtime_s(&local, &now);
    const uint64_t stamp = (local.tm_year + 1900ull) * 10000000000ull + (local.tm_mon + 1ull) * 100000000ull +
                           local.tm_mday * 1000000ull + local.tm_hour * 10000ull + local.tm_min * 100ull +
                           static_cast<uint64_t>(local.tm_sec);
    self->RequestEyeSnapshot(stamp);
    LogInfo("[VRBridge] Eye snapshot requested: the next stereo frame of each eye is written next to fs25_vr.log as " +
            EyeSnapshotFileName(0, stamp) + " and " + EyeSnapshotFileName(1, stamp) + ".");
    const std::string text = EyeSnapshotStampText(stamp);
    lua_pushlstring(L, text.data(), text.size());
    return 1;
}

std::string VRBridge::EyeSnapshotStampText(uint64_t stamp) {
    char text[32];
    std::snprintf(text, sizeof(text), "%08llu-%06llu", static_cast<unsigned long long>(stamp / 1000000ull),
                  static_cast<unsigned long long>(stamp % 1000000ull));
    return text;
}

std::string VRBridge::EyeSnapshotFileName(uint32_t eyeIndex, uint64_t stamp) {
    return "fs25_vr_eye" + std::to_string(eyeIndex & 1u) + "_" + EyeSnapshotStampText(stamp) + ".bmp";
}

int VRBridge::Lua_SetMouseConfinement(lua_State* L) {
    VRBridge* self = &FromUpvalue(L);

    FS25VR_TRACE_THREAD("VRBridge.setMouseConfinement");
    self->SetMouseConfinementEnabled(lua_gettop(L) < 1 || lua_toboolean(L, 1) != 0);
    return 0;
}

int VRBridge::Lua_GetMouseConfinement(lua_State* L) {
    VRBridge* self = &FromUpvalue(L);

    lua_pushboolean(L, self->IsMouseConfinementEnabled() ? 1 : 0);
    return 1;
}

int VRBridge::Lua_GetRenderingMode(lua_State* L) {
    VRBridge* self = &FromUpvalue(L);

    VRRenderingMode mode = self->GetRenderingMode();
    const char* str = RenderingModeName(mode);
    int intVal = static_cast<int>(mode);

    const char* fmt = StringArgument(L, 1);
    if (fmt && (_stricmp(fmt, "int") == 0 || _stricmp(fmt, "number") == 0 || _stricmp(fmt, "index") == 0)) {
        lua_pushinteger(L, intVal);
        return 1;
    }

    PushAnchoredString(L, lua_upvalueindex(kAnchorsUpvalue), str);
    lua_pushinteger(L, intVal);
    return 2;
}

int VRBridge::Lua_SetRenderingMode(lua_State* L) {
    VRBridge* self = &FromUpvalue(L);

    FS25VR_TRACE_THREAD("VRBridge.setRenderingMode");
    if (lua_gettop(L) < 1) {
        return 0;
    }

    VRRenderingMode targetMode = VRRenderingMode::SequentialDualPass;
    bool hasTarget = false;
    if (const char* s = StringArgument(L, 1); s && _stricmp(s, "toggle") == 0) {
        targetMode = self->IsSequentialDualPass() ? VRRenderingMode::AFR : VRRenderingMode::SequentialDualPass;
        hasTarget = true;
    } else {
        hasTarget = ParseRenderingModeArg(L, 1, targetMode);
    }

    if (!hasTarget) {
        LogWarn("[VRBridge] setRenderingMode: ignoring unknown rendering mode argument.");
        return 0;
    }

    if (self->m_openXrManager && self->m_openXrManager->IsActive()) {
        self->SetPendingRenderingMode(targetMode);
    } else {
        self->SetRenderingMode(targetMode);
    }
    return 0;
}

int VRBridge::Lua_GetSubPassIndex(lua_State* L) {
    VRBridge* self = &FromUpvalue(L);

    lua_pushinteger(L, static_cast<int>(self->GetSubPassIndex()));
    return 1;
}

int VRBridge::Lua_SetSubPassIndex(lua_State* L) {
    VRBridge* self = &FromUpvalue(L);

    if (lua_gettop(L) >= 1 && lua_isnumber(L, 1)) {
        self->SetSubPassIndex(static_cast<uint32_t>(lua_tointeger(L, 1)));
    }
    return 0;
}

int VRBridge::Lua_AdvanceSubPass(lua_State* L) {
    VRBridge* self = &FromUpvalue(L);

    uint32_t next = self->AdvanceSubPass();
    lua_pushinteger(L, static_cast<int>(next));
    return 1;
}

int VRBridge::Lua_GetActiveEye(lua_State* L) {
    VRBridge* self = &FromUpvalue(L);

    lua_pushinteger(L, static_cast<int>(self->GetActiveEye()));
    return 1;
}

int VRBridge::Lua_Index(lua_State* L) {
    VRBridge* self = &FromUpvalue(L);

    if (const char* key = StringArgument(L, 2)) {
        if (strcmp(key, "requiresAfrFallback") == 0) {
            lua_pushboolean(L, self->RequiresAfrFallback() ? 1 : 0);
            return 1;
        }
        if (strcmp(key, "frameParity") == 0) {
            lua_pushinteger(L, self->GetFrameParity());
            return 1;
        }
        if (strcmp(key, "frameIndex") == 0) {
            lua_pushinteger(L, static_cast<int>(self->GetFrameIndex()));
            return 1;
        }
        if (strcmp(key, "renderingMode") == 0) {
            const char* str = RenderingModeName(self->GetRenderingMode());
            PushAnchoredString(L, lua_upvalueindex(kAnchorsUpvalue), str);
            return 1;
        }
        if (strcmp(key, "renderingModeIndex") == 0) {
            lua_pushinteger(L, static_cast<int>(self->GetRenderingMode()));
            return 1;
        }
        if (strcmp(key, "subPassIndex") == 0) {
            lua_pushinteger(L, static_cast<int>(self->GetSubPassIndex()));
            return 1;
        }
        if (strcmp(key, "ipd") == 0) {
            lua_pushnumber(L, self->GetIpd());
            return 1;
        }
        if (strcmp(key, "isCompanionActive") == 0) {
            lua_pushboolean(L, self->IsCompanionActive() ? 1 : 0);
            return 1;
        }
        if (strcmp(key, "isMenuVisible") == 0) {
            lua_pushboolean(L, self->IsMenuVisible() ? 1 : 0);
            return 1;
        }
        if (strcmp(key, "is2DViewActive") == 0) {
            lua_pushboolean(L, self->Is2DViewActive() ? 1 : 0);
            return 1;
        }
        if (strcmp(key, "hasPendingDiscontinuity") == 0) {
            lua_pushboolean(L, (self->HasPendingDiscontinuity(0) || self->HasPendingDiscontinuity(1)) ? 1 : 0);
            return 1;
        }
    }
    lua_pushnil(L);
    return 1;
}

void VRBridge::SignalDiscontinuity() {
    m_discontinuityPendingLeft = true;
    m_discontinuityPendingRight = true;
    LogInfo("[VRBridge] SignalDiscontinuity: Discontinuity flush flagged across dual contexts.");
}

bool VRBridge::HasPendingDiscontinuity(uint32_t contextIndex) const {
    if (contextIndex == 1) {
        return m_discontinuityPendingRight.load();
    }
    return m_discontinuityPendingLeft.load();
}

bool VRBridge::ConsumeDiscontinuity(uint32_t contextIndex) {
    if (contextIndex == 1) {
        return m_discontinuityPendingRight.exchange(false);
    }
    return m_discontinuityPendingLeft.exchange(false);
}

int VRBridge::Lua_ResetTemporalHistory(lua_State* L) {
    VRBridge* self = &FromUpvalue(L);

    self->SignalDiscontinuity();
    return 0;
}

int VRBridge::Lua_SignalDiscontinuity(lua_State* L) {
    VRBridge* self = &FromUpvalue(L);

    self->SignalDiscontinuity();
    return 0;
}

int VRBridge::Lua_SetDlssMvScale(lua_State* L) {
    double scaleX = luaL_checknumber(L, 1);
    double scaleY = lua_isnumber(L, 2) ? lua_tonumber(L, 2) : scaleX;
    VRBridge* self = &FromUpvalue(L);
    if (!self->m_ngxInterceptor) {
        lua_pushboolean(L, 0);
        return 1;
    }
    self->m_ngxInterceptor->SetMvScaleMultiplier(static_cast<float>(scaleX), static_cast<float>(scaleY));
    lua_pushboolean(L, 1);
    return 1;
}

int VRBridge::Lua_SetDlssSharpness(lua_State* L) {
    double sharp = luaL_checknumber(L, 1);
    VRBridge* self = &FromUpvalue(L);
    if (!self->m_ngxInterceptor) {
        lua_pushboolean(L, 0);
        return 1;
    }
    self->m_ngxInterceptor->SetSharpnessOverride(static_cast<float>(sharp), true);
    lua_pushboolean(L, 1);
    return 1;
}

int VRBridge::Lua_SetDlssPreset(lua_State* L) {
    int preset = static_cast<int>(luaL_checkinteger(L, 1));
    VRBridge* self = &FromUpvalue(L);
    if (!self->m_ngxInterceptor) {
        lua_pushboolean(L, 0);
        return 1;
    }
    self->m_ngxInterceptor->SetDlssPresetOverride(preset);
    lua_pushboolean(L, 1);
    return 1;
}

int VRBridge::Lua_SetDlssSdpMvScale(lua_State* L) {
    double scaleX = luaL_checknumber(L, 1);
    double scaleY = lua_isnumber(L, 2) ? lua_tonumber(L, 2) : scaleX;
    VRBridge* self = &FromUpvalue(L);
    if (!self->m_ngxInterceptor) {
        lua_pushboolean(L, 0);
        return 1;
    }
    self->m_ngxInterceptor->SetSdpMvScaleMultiplier(static_cast<float>(scaleX), static_cast<float>(scaleY));
    lua_pushboolean(L, 1);
    return 1;
}

static bool HasValidCameraRecordArgTypes(lua_State* L) {
    if (lua_gettop(L) < 11) return false;
    for (int i = 1; i <= 11; ++i) {
        if (lua_type(L, i) != LUA_TNUMBER) return false;
    }
    for (int i = 12; i <= 13; ++i) {
        const int type = lua_type(L, i);
        if (type != LUA_TNONE && type != LUA_TNIL && type != LUA_TNUMBER) return false;
    }
    return true;
}

int VRBridge::Lua_ReportCameraRecord(lua_State* L) {
    VRBridge* self = &FromUpvalue(L);
    CameraRecord record;
    const auto readArgs = [&] {
        record.eye = static_cast<uint32_t>((std::max)(0, static_cast<int>(luaL_checkinteger(L, 1))));
        for (int i = 0; i < 3; ++i) record.position[i] = luaL_checknumber(L, 2 + i);
        for (int i = 0; i < 4; ++i) record.orientation[i] = luaL_checknumber(L, 5 + i);
        record.fovY = static_cast<float>(luaL_checknumber(L, 9));
        record.nearClip = static_cast<float>(luaL_checknumber(L, 10));
        record.farClip = static_cast<float>(luaL_checknumber(L, 11));
        record.projOffsetX = static_cast<float>(luaL_optnumber(L, 12, 0.0));
        record.projOffsetY = static_cast<float>(luaL_optnumber(L, 13, 0.0));
    };
    if (HasValidCameraRecordArgTypes(L)) {
        readArgs();
    } else {
        CollectorHold collectorHold(L);
        readArgs();
    }
    lua_pushboolean(L, self->m_cameraRecords.Report(record) ? 1 : 0);
    return 1;
}

int VRBridge::Lua_SetDlssMvFix(lua_State* L) {
    bool enabled = lua_toboolean(L, 1) != 0;
    VRBridge* self = &FromUpvalue(L);
    lua_pushboolean(L, self->SetMvFixEnabled(enabled) ? 1 : 0);
    return 1;
}

int VRBridge::Lua_SetDlssObjMotion(lua_State* L) {
    bool enabled = lua_toboolean(L, 1) != 0;
    VRBridge* self = &FromUpvalue(L);
    self->SetObjectMotionEnabled(enabled);
    lua_pushboolean(L, self->IsObjectMotionActive() ? 1 : 0);
    return 1;
}

int VRBridge::Lua_SetDlssDepthModel(lua_State* L) {
    bool infinite = lua_toboolean(L, 1) != 0;
    VRBridge* self = &FromUpvalue(L);
    if (!self->m_ngxInterceptor) {
        lua_pushboolean(L, 0);
        return 1;
    }
    self->m_ngxInterceptor->SetDepthModelInfinite(infinite);
    lua_pushboolean(L, 1);
    return 1;
}

int VRBridge::Lua_SetDlssNearClip(lua_State* L) {
    float meters = static_cast<float>(luaL_checknumber(L, 1));
    VRBridge* self = &FromUpvalue(L);
    if (!self->m_ngxInterceptor) {
        lua_pushboolean(L, 0);
        return 1;
    }
    self->m_ngxInterceptor->SetNearClipOverride(meters);
    lua_pushboolean(L, 1);
    return 1;
}

int VRBridge::Lua_DlssDiag(lua_State* L) {
    int evaluations = lua_isnumber(L, 1) ? static_cast<int>(lua_tointeger(L, 1))
                                         : static_cast<int>(NgxInterceptor::kDefaultDiagEvaluations);
    VRBridge* self = &FromUpvalue(L);
    FidelityFxInterceptor* ffx = self->ResolveFidelityFxInterceptor();
    if ((!self->m_ngxInterceptor && !ffx) || evaluations <= 0) {
        lua_pushboolean(L, 0);
        return 1;
    }
    if (self->m_ngxInterceptor) {
        self->m_ngxInterceptor->ArmDiagnostics(static_cast<uint32_t>(evaluations));
    }
    if (ffx) {
        ffx->ArmDiagnostics(static_cast<uint32_t>(evaluations));
    }
    lua_pushboolean(L, 1);
    return 1;
}

int VRBridge::Lua_GetUpscalerStatus(lua_State* L) {
    VRBridge* self = &FromUpvalue(L);
    const UpscalerStatus status = self->DescribeUpscaler();
    lua_createtable(L, 0, 4);
    lua_pushstring(L, status.upscaler);
    lua_setfield(L, -2, "upscaler");
    if (status.hasCorrection) {
        lua_pushstring(L, status.correctionActive ? "active" : "disabled");
        lua_setfield(L, -2, "mvCorrection");
        if (!status.correctionReason.empty()) {
            lua_pushstring(L, status.correctionReason.c_str());
            lua_setfield(L, -2, "mvCorrectionReason");
        }
    }
    if (status.autoNear > 0.0f) {
        lua_pushnumber(L, static_cast<double>(status.autoNear));
        lua_setfield(L, -2, "autoNear");
    }
    return 1;
}

int VRBridge::Lua_StartPerfTrace(lua_State* L) {
    FromUpvalue(L);
    FS25VR_TRACE_THREAD("VRBridge.startPerfTrace");
    const lua_Integer seconds = lua_isnumber(L, 1) ? lua_tointeger(L, 1) : PerfTrace::kDefaultSeconds;
    PerfTrace::Instance().Start(static_cast<uint32_t>(std::clamp<lua_Integer>(seconds, 1, PerfTrace::kMaxSeconds)));
    lua_pushboolean(L, 1);
    return 1;
}

int VRBridge::Lua_StopPerfTrace(lua_State* L) {
    FromUpvalue(L);
    PerfTrace::Instance().Stop();
    return 0;
}

int VRBridge::Lua_IsPerfTracing(lua_State* L) {
    FromUpvalue(L);
    lua_pushboolean(L, PerfTrace::Instance().IsActive() ? 1 : 0);
    return 1;
}

int VRBridge::Lua_PerfTraceBegin(lua_State* L) {
    FromUpvalue(L);
    PerfSection section;
    if (PerfSectionFromLuaName(StringArgument(L, 1), section)) PerfTrace::Instance().Begin(section);
    return 0;
}

int VRBridge::Lua_PerfTraceEnd(lua_State* L) {
    FromUpvalue(L);
    PerfSection section;
    if (PerfSectionFromLuaName(StringArgument(L, 1), section)) PerfTrace::Instance().End(section);
    return 0;
}

std::array<std::string, OpenXrInput::kHandCount> VRBridge::GetInteractionProfiles() const {
    if (!m_openXrManager) return {};
    return m_openXrManager->GetInteractionProfiles();
}

int VRBridge::Lua_GetInteractionProfiles(lua_State* L) {
    VRBridge* self = &FromUpvalue(L);
    const auto profiles = self->GetInteractionProfiles();
    lua_createtable(L, 0, 2);
    lua_pushstring(L, profiles[OpenXrInput::kLeft].c_str());
    lua_setfield(L, -2, "left");
    lua_pushstring(L, profiles[OpenXrInput::kRight].c_str());
    lua_setfield(L, -2, "right");
    return 1;
}

}
