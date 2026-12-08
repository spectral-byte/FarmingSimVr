#include "cab_joystick_test_support.h"
#include <string>

namespace {

using namespace cab_joystick_test;

void StartMod(lua_State* L, fs25vr::VRBridge& bridge, const std::string& scene = LoaderCab()) {
    ASSERT_NO_FATAL_FAILURE(StartCabControlsMod(L, bridge, scene));
}

}

TEST_F(CompanionModTest, VrCabControlsDiagnosticsLogsEachCabJoystickItsAxisAndOwnerAndEachHandsDistanceToTheNearestOne) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    CAB_BRING_HAND(kLeft, (Point{ 0.0, 1.2, 0.2 }));
    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    s_capturedLogs.clear();
    const std::string text = EvalLua(L, "runCommand('vrCabControlsDiagnostics')");

    EXPECT_EQ(CountLogLines("Cab Controls: on"), 1);
    EXPECT_EQ(CountLogLines("available: yes"), 1);
    EXPECT_EQ(CountLogLines("Cab Joysticks: 2 found"), 1);
    EXPECT_EQ(CountLogLines("Cab Joystick 1: joystickArm (node "), 1);
    EXPECT_EQ(CountLogLines("axis AXIS_FRONTLOADER_ARM, tilts about X"), 1);
    EXPECT_EQ(CountLogLines("Cab Joystick 2: joystickTool (node "), 1);
    EXPECT_EQ(CountLogLines("axis AXIS_FRONTLOADER_TOOL"), 1);
    EXPECT_EQ(CountLogLines("owner an attached implement, tool 1"), 1);
    EXPECT_EQ(CountLogLines("Right hand: 0.12 m from the nearest Cab Joystick (joystickArm), in reach"), 1) << "the grip is 0.12 m above the pivot";
    EXPECT_EQ(CountLogLines("Left hand: "), 1);
    EXPECT_EQ(CountLogLines("m from the nearest Cab Joystick"), 2);
    EXPECT_EQ(CountLogLines("grip 1.00, holding"), 1);
    EXPECT_NE(text.find("Cab Joysticks: 2 found"), std::string::npos) << "the command also returns the text";
}

TEST_F(CompanionModTest, VrCabControlsDiagnosticsListsTheJoysticksOfAVehicleEvenWhileCabControlsAreOffOrInAnOutsideCamera) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrCabControls', 'off'); cab.vehicle.getActiveCamera = function() return { isInside = false } end", "=off"), 0);
    SetGameTime(10000);
    CAB_FRAMES(2);
    s_capturedLogs.clear();
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrCabControlsDiagnostics')", "=diagnostics"), 0);

    EXPECT_EQ(CountLogLines("Cab Controls: off"), 1);
    EXPECT_EQ(CountLogLines("available: no (Cab Controls are off)"), 1);
    EXPECT_EQ(CountLogLines("Cab Joysticks: 2 found"), 1);
}

TEST_F(CompanionModTest, VrCabControlsDiagnosticsSaysWhyAJoystickCannotBeUsedAndThatNoneWasFound) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, LoaderCab("noLoader = true")));
    SetGameTime(10000);
    CAB_FRAMES(2);
    s_capturedLogs.clear();
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrCabControlsDiagnostics')", "=diagnostics"), 0);
    EXPECT_EQ(CountLogLines("not usable: no implement is attached to its attacher joint"), 2);

    ASSERT_EQ(RunLuauChunk(L, "cab.vehicle.spec_dashboard = nil", "=noDashboards"), 0);
    s_capturedLogs.clear();
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrCabControlsDiagnostics')", "=diagnosticsAgain"), 0);
    EXPECT_EQ(CountLogLines("Cab Joysticks: 0 found"), 1);
    EXPECT_EQ(CountLogLines("no Cab Joystick to measure from"), 2);
}

TEST_F(CompanionModTest, VrCabControlsDiagnosticsNamesTheRangeItAssumedWhenTheDashboardHasNone) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    ASSERT_EQ(RunLuauChunk(L, "armDashboard.minRot = nil; armDashboard.maxRot = nil", "=noRange"), 0);
    SetGameTime(10000);
    CAB_FRAMES(2);
    s_capturedLogs.clear();
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrCabControlsDiagnostics')", "=diagnostics"), 0);
    EXPECT_EQ(CountLogLines("range -0.35 to 0.35 rad (assumed)"), 1);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 10.0));
    EXPECT_NEAR(LastValueTo(L, "loader", 1), 0.4444, 0.02) << "the assumed 20 degree range is used";
}
