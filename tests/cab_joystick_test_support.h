#pragma once

#include "wheel_grab_test_support.h"
#include <cmath>
#include <string>

namespace cab_joystick_test {

using fs25vr::FakeTrackedHeadset;
using wheel_grab_test::CountLogLines;
using wheel_grab_test::Grip;
using wheel_grab_test::HandAt;
using wheel_grab_test::HandAtWorld;
using wheel_grab_test::kLeft;
using wheel_grab_test::kPi;
using wheel_grab_test::kRight;
using wheel_grab_test::Number;
using wheel_grab_test::Point;

constexpr double kStickReach = 0.12;

constexpr int kArm = 1;
constexpr int kBucket = 2;
constexpr int kTool = 2;

inline bool Contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

inline double Distance(const Point& a, const Point& b) {
    return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z));
}

inline size_t PulsesTo(const FakeTrackedHeadset& headset, int hand) {
    size_t count = 0;
    for (const auto& pulse : headset.HapticPulses()) {
        if (pulse.hand == hand) ++count;
    }
    return count;
}

inline void FreshState(lua_State*& L) {
    s_capturedLogs.clear();
    lua_close(L);
    L = luaL_newstate();
    luaL_openlibs(L);
    lua_pushcclosure(L, &MockPrint, "print", 0);
    lua_setglobal(L, "print");
}

inline double Rad(double degrees) { return degrees * kPi / 180.0; }

struct StartOptions {
    bool consoleStubs = true;
    bool modelLoading = false;
    bool enabled = true;
    const char* extraStubs = "";
};

inline std::string LoaderCab(const std::string& options = "") {
    return "StubCyl.loaderCab({ " + options + " })\n";
}

inline void StartCabControlsMod(lua_State* L, fs25vr::VRBridge& bridge, const std::string& scene = LoaderCab(),
                                const StartOptions& options = StartOptions()) {
    ASSERT_TRUE(bridge.Inject(L));
    ASSERT_EQ(LoadCompanionModChecked(L), 0);
    ASSERT_EQ(RunLuauChunk(L, StubChunk("scene_graph"), "=sceneGraph"), 0);
    if (options.modelLoading) ASSERT_EQ(RunLuauChunk(L, StubChunk("model_loading"), "=modelLoading"), 0);
    ASSERT_EQ(RunLuauChunk(L, StubChunk("cylindered_vehicle"), "=cylinderedVehicle"), 0);
    if (options.consoleStubs) ASSERT_EQ(RunLuauChunk(L, StubChunk("console"), "=consoleStubs"), 0);
    ASSERT_EQ(RunLuauChunk(L, options.extraStubs, "=extraStubs"), 0);
    ASSERT_EQ(RunLuauChunk(L, scene.c_str(), "=scene"), 0);
    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:loadMap('x')", "=loadMap"), 0);
    if (options.enabled && options.consoleStubs) ASSERT_EQ(RunLuauChunk(L, "runCommand('vrCabControls', 'on')", "=cabControlsOn"), 0);
}

inline void PreFrame(lua_State* L, const char* extraLua = "") {
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        if StubScene.updateCamera then StubScene.updateCamera() end
        StubCyl.tick(16.667)
    )luau", "=preFrame"), 0);
    if (extraLua[0] != '\0') ASSERT_EQ(RunLuauChunk(L, extraLua, "=preFrameExtra"), 0);
}

inline Point PivotOf(lua_State* L, const std::string& node) {
    return { Number(L, "select(1, StubScene.worldPosition(" + node + "))"), Number(L, "select(2, StubScene.worldPosition(" + node + "))"),
             Number(L, "select(3, StubScene.worldPosition(" + node + "))") };
}

inline Point SwungAboutX(lua_State* L, const std::string& node, double degrees, double reach = kStickReach) {
    const Point pivot = PivotOf(L, node);
    const double a = Rad(degrees);
    return { pivot.x, pivot.y + reach * std::cos(a), pivot.z + reach * std::sin(a) };
}

inline Point SwungAboutZ(lua_State* L, const std::string& node, double degrees, double reach = kStickReach) {
    const Point pivot = PivotOf(L, node);
    const double a = Rad(degrees);
    return { pivot.x - reach * std::sin(a), pivot.y + reach * std::cos(a), pivot.z };
}

inline int CallCount(lua_State* L) { return static_cast<int>(Number(L, "#StubCyl.calls")); }

inline int CallsTo(lua_State* L, const std::string& vehicle, int tool) {
    return static_cast<int>(Number(L, "#StubCyl.callsTo(" + vehicle + ", " + std::to_string(tool) + ")"));
}

inline double LastValueTo(lua_State* L, const std::string& vehicle, int tool) {
    return Number(L, "(function() local calls = StubCyl.callsTo(" + vehicle + ", " + std::to_string(tool) +
                     "); return calls[#calls] and calls[#calls].value or 0/0 end)()");
}

inline bool Holds(lua_State* L, uint32_t hand) {
    return EvalLua(L, "tostring(VRCompanion:isHandHoldingCabJoystick(" + std::to_string(hand) + "))") == "true";
}

}

#ifndef CAB_JOYSTICK_PRE_FRAME_EXTRA_LUA
#define CAB_JOYSTICK_PRE_FRAME_EXTRA_LUA ""
#endif

#define CAB_FRAMES(count) \
    for (int frame_ = 0; frame_ < (count); ++frame_) { cab_joystick_test::PreFrame(L, CAB_JOYSTICK_PRE_FRAME_EXTRA_LUA); NextFrame(&headset); }

#define CAB_BRING_HAND(hand, point) \
    do { \
        headset.SetHandPose((hand), cab_joystick_test::HandAtWorld(cab_joystick_test::Point{ 0.0, 1.2, 0.2 })); \
        CAB_FRAMES(1); \
        headset.SetHandPose((hand), cab_joystick_test::HandAtWorld(point)); \
        CAB_FRAMES(1); \
    } while (0)

#define CAB_GRAB(hand, point) \
    do { \
        CAB_BRING_HAND((hand), (point)); \
        headset.SetHandInputs((hand), cab_joystick_test::Grip(1.0f)); \
        CAB_FRAMES(1); \
    } while (0)

#define CAB_MOVE_HAND_TO(hand, point) \
    do { \
        headset.SetHandPose((hand), cab_joystick_test::HandAtWorld(point)); \
        CAB_FRAMES(1); \
    } while (0)

#define CAB_LET_GO(hand) \
    do { \
        headset.SetHandInputs((hand), cab_joystick_test::Grip(0.0f)); \
        CAB_FRAMES(1); \
    } while (0)
