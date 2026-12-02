#include "cab_joystick_test_support.h"
#include <functional>
#include <string>
#include <vector>

namespace {

using namespace cab_joystick_test;

constexpr int kArm = 1;

std::string LoaderCabAndAnotherVehicle() {
    return LoaderCab() +
           "_G.otherVehicle = StubCyl.equip({ getActiveCamera = function() return cab.cam end }, { parent = cab.parent })\n";
}

void StartMod(lua_State* L, fs25vr::VRBridge& bridge, const std::string& scene = LoaderCabAndAnotherVehicle()) {
    ASSERT_NO_FATAL_FAILURE(StartCabControlsMod(L, bridge, scene));
}

struct Situation {
    const char* name;
    std::function<void(lua_State*, FakeTrackedHeadset&)> begin;
    std::function<void(lua_State*, FakeTrackedHeadset&)> end;
    bool handStaysTracked = true;
    bool sendsNeutral = true;
};

void Run(lua_State* L, const char* code) {
    ASSERT_EQ(RunLuauChunk(L, code, "=situation"), 0) << code;
}

std::vector<Situation> Situations() {
    std::vector<Situation> all;
    auto add = [&](const char* name, const char* beginCode, const char* endCode) {
        all.push_back({ name, [beginCode](lua_State* L, FakeTrackedHeadset&) { Run(L, beginCode); },
                        [endCode](lua_State* L, FakeTrackedHeadset&) { Run(L, endCode); } });
    };
    add("a menu opens", "g_gui.visible = true", "g_gui.visible = false");
    add("2D Floating Window Mode starts", "VRCompanion:set2DViewActive(true)", "VRCompanion:set2DViewActive(false)");
    add("the camera becomes an Outside Camera", "cab.vehicle.getActiveCamera = function() return { isInside = false } end",
        "cab.vehicle.getActiveCamera = function() return cab.cam end");
    add("the camera becomes a passenger camera",
        "cab.vehicle.getActiveCamera = function() return { isInside = true, isPassengerCamera = true } end",
        "cab.vehicle.getActiveCamera = function() return cab.cam end");
    add("a hired helper starts driving", "cab.vehicle.stubHelper = true", "cab.vehicle.stubHelper = false");
    add("controlling the vehicle is not allowed", "cab.vehicle.stubControlAllowed = false", "cab.vehicle.stubControlAllowed = true");
    add("the controlled vehicle changes", "g_currentMission.controlledVehicle = otherVehicle",
        "g_currentMission.controlledVehicle = cab.vehicle");
    all.back().sendsNeutral = false;
    add("the player gets out", "g_currentMission.controlledVehicle = nil", "g_currentMission.controlledVehicle = cab.vehicle");
    all.back().sendsNeutral = false;
    add("Cab Controls are switched off", "runCommand('vrCabControls', 'off')", "runCommand('vrCabControls', 'on')");
    add("Motion Controllers are switched off", "runCommand('vrMotionControllers', 'off')", "runCommand('vrMotionControllers', 'on')");
    add("the Injector stops offering hand states", "_G.savedGetHandState = VRBridge.getHandState; VRBridge.getHandState = nil",
        "VRBridge.getHandState = _G.savedGetHandState");
    add("the vehicle loses its dashboards", "_G.savedDashboards = cab.vehicle.spec_dashboard; cab.vehicle.spec_dashboard = nil",
        "cab.vehicle.spec_dashboard = _G.savedDashboards");
    all.push_back({ "the holding hand loses tracking",
        [](lua_State*, FakeTrackedHeadset& headset) { headset.SetHandTracked(kRight, false); },
        [](lua_State*, FakeTrackedHeadset& headset) { headset.SetHandTracked(kRight, true); }, false });
    return all;
}

void FreshState(lua_State*& L) {
    s_capturedLogs.clear();
    lua_close(L);
    L = luaL_newstate();
    luaL_openlibs(L);
    lua_pushcclosure(L, &MockPrint, "print", 0);
    lua_setglobal(L, "print");
}

}

TEST_F(CompanionModTest, EverySituationThatMakesCabControlsInertEndsTheHoldAtOnceWithOneNeutralWhereTheVehicleIsStillControlledAndSendsNothingMore) {
    for (const Situation& situation : Situations()) {
        FreshState(L);
        FakeTrackedHeadset headset;
        fs25vr::VRBridge bridge(headset.manager, nullptr);
        ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
        SetGameTime(10000);

        CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
        CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 10.0));
        CAB_FRAMES(3);
        ASSERT_TRUE(Holds(L, kRight)) << situation.name << ": the joystick was held to begin with";
        ASSERT_NEAR(LastValueTo(L, "loader", kArm), 0.4444, 0.02) << situation.name;

        const int callsBefore = CallCount(L);
        situation.begin(L, headset);
        CAB_FRAMES(1);
        EXPECT_FALSE(Holds(L, kRight)) << situation.name << ": the hand still held the joystick";
        EXPECT_EQ(EvalLua(L, "tostring(VRCompanion:isCabJoystickHeld())"), "false") << situation.name;
        EXPECT_EQ(CallCount(L), callsBefore + (situation.sendsNeutral ? 1 : 0)) << situation.name << ": one call, the neutral, only where the vehicle is still controlled";
        if (situation.sendsNeutral) EXPECT_EQ(LastValueTo(L, "loader", kArm), 0.0) << situation.name << ": and it was neutral";

        headset.SetHandPose(kRight, HandAtWorld(SwungAboutX(L, "armStick", 20.0)), situation.handStaysTracked);
        CAB_FRAMES(30);
        EXPECT_EQ(CallCount(L), callsBefore + (situation.sendsNeutral ? 1 : 0)) << situation.name << ": input went on";
    }
}

TEST_F(CompanionModTest, AGripStillSqueezedWhenTheSituationIsOverDoesNotTakeHoldAgainUntilItIsLetGoAndSqueezedAfresh) {
    for (const Situation& situation : Situations()) {
        FreshState(L);
        FakeTrackedHeadset headset;
        fs25vr::VRBridge bridge(headset.manager, nullptr);
        ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
        SetGameTime(10000);

        CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
        CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 5.0));
        ASSERT_TRUE(Holds(L, kRight)) << situation.name;
        situation.begin(L, headset);
        CAB_FRAMES(3);
        situation.end(L, headset);
        CAB_FRAMES(3);

        CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 15.0));
        CAB_FRAMES(5);
        const int callsAfterwards = CallCount(L);
        EXPECT_FALSE(Holds(L, kRight)) << situation.name << ": a grip squeezed all along took hold again";
        CAB_FRAMES(5);
        EXPECT_EQ(CallCount(L), callsAfterwards) << situation.name << ": input began again with no new squeeze";

        headset.SetHandInputs(kRight, Grip(0.0f));
        CAB_FRAMES(3);
        headset.SetHandInputs(kRight, Grip(1.0f));
        CAB_FRAMES(1);
        EXPECT_TRUE(Holds(L, kRight)) << situation.name << ": a grip squeezed afresh did not take hold";
    }
}

TEST_F(CompanionModTest, CabControlsAreOffUntilTheyAreSwitchedOnAndDoNothingWhileTheyAre) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    StartOptions options;
    options.enabled = false;
    ASSERT_NO_FATAL_FAILURE(StartCabControlsMod(L, bridge, LoaderCab(), options));
    SetGameTime(10000);

    EXPECT_EQ(EvalLua(L, "tostring(VRCompanion.cabControlsEnabled)"), "false");
    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 10.0));
    EXPECT_FALSE(Holds(L, kRight));
    EXPECT_EQ(CallCount(L), 0);
    EXPECT_EQ(EvalLua(L, "select(2, VRCompanion:isCabControlsAvailable())"), "Cab Controls are off");
    CAB_LET_GO(kRight);

    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrCabControls', 'on')", "=on"), 0);
    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    EXPECT_TRUE(Holds(L, kRight));
}

TEST_F(CompanionModTest, AVehicleWithNoMovingToolDashboardsLeavesCabControlsInertAndSaysWhy) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, LoaderCab("noDashboards = true")));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    EXPECT_FALSE(Holds(L, kRight));
    EXPECT_EQ(CallCount(L), 0);
    EXPECT_EQ(CountLogLines("Cab Controls: unavailable (the vehicle has no Cab Joysticks)"), 1);
}

TEST_F(CompanionModTest, CabControlsStayInertOnAVehicleWhoseSpecificationsAreMissingAltogether) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, "StubCyl.install()\nStubScene.cab({})\n"));
    SetGameTime(10000);

    CAB_BRING_HAND(kRight, (Point{ 0.3, 1.0, 0.45 }));
    headset.SetHandInputs(kRight, Grip(1.0f));
    CAB_FRAMES(3);
    EXPECT_FALSE(Holds(L, kRight));
    EXPECT_EQ(CallCount(L), 0);
}
