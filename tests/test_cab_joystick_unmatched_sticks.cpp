#include "cab_joystick_unmatched_support.h"
#include <string>

namespace {

using namespace cab_joystick_test;

const char* const kFellerBuncher = "StubCyl.fellerBuncherCab({})\n";
const char* const kFellerBuncherWithLoaderStick = "StubCyl.fellerBuncherCab({ loaderStick = true })\n";
const char* const kFoldedHarvester = "StubCyl.foldedHarvesterCab({})\n";

}

TEST_F(CompanionModTest, AStickWhoseAxesNoMovingToolHasMovesTheVehiclesFirstTwoToolsForwardAndBackAndSideways) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartUnmatchedSticksMod(L, bridge, kFellerBuncher));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "stick", 0.0));
    ASSERT_TRUE(Holds(L, kRight));

    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "stick", 10.0));
    EXPECT_NEAR(LastValueTo(L, "cab.vehicle", kMainArm), -0.6154, 0.01) << "fore and aft moves the main arm";
    EXPECT_NEAR(LastValueTo(L, "cab.vehicle", kHead), 0.0, 1e-6) << "and leaves the head alone";

    CAB_MOVE_HAND_TO(kRight, SwungAboutZ(L, "stick", 10.0));
    EXPECT_NEAR(LastValueTo(L, "cab.vehicle", kMainArm), 0.0, 1e-6);
    EXPECT_NEAR(LastValueTo(L, "cab.vehicle", kHead), -0.6154, 0.01) << "and sideways moves the head";
}

TEST_F(CompanionModTest, LettingGoOfAPairedStickSendsNeutralToBothOfItsTools) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartUnmatchedSticksMod(L, bridge, kFellerBuncher));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "stick", 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "stick", 12.0));
    CAB_LET_GO(kRight);

    EXPECT_EQ(LastValueTo(L, "cab.vehicle", kMainArm), 0.0);
    EXPECT_EQ(LastValueTo(L, "cab.vehicle", kHead), 0.0);
    const int calls = CallCount(L);
    CAB_FRAMES(10);
    EXPECT_EQ(CallCount(L), calls);
}

TEST_F(CompanionModTest, AStickThatMatchesAMovingToolIsNeverRemappedAndKeepsThatToolOutOfThePairing) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartUnmatchedSticksMod(L, bridge, kFellerBuncherWithLoaderStick));
    SetGameTime(10000);

    CAB_GRAB(kLeft, SwungAboutX(L, "loaderStick", 0.0));
    ASSERT_TRUE(Holds(L, kLeft));
    CAB_MOVE_HAND_TO(kLeft, SwungAboutX(L, "loaderStick", 10.0));
    EXPECT_NEAR(LastValueTo(L, "cab.vehicle", kMainArm), -0.6154, 0.01) << "the matching stick moves its own arm";
    EXPECT_EQ(CallsTo(L, "cab.vehicle", kHead), 0) << "and never reaches for the head";
    CAB_LET_GO(kLeft);

    CAB_GRAB(kRight, SwungAboutX(L, "stick", 0.0));
    ASSERT_TRUE(Holds(L, kRight));
    const int armCalls = CallsTo(L, "cab.vehicle", kMainArm);
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "stick", 10.0));
    EXPECT_NEAR(LastValueTo(L, "cab.vehicle", kHead), -0.6154, 0.01) << "the unmatched stick gets the one tool left";
    EXPECT_EQ(CallsTo(L, "cab.vehicle", kMainArm), armCalls) << "the arm already has a stick";
}

TEST_F(CompanionModTest, AnAxisOfAnUnmatchedStickWithNoToolLeftIsNotUsableAndTheHandStillTakesTheStick) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartUnmatchedSticksMod(L, bridge, kFellerBuncherWithLoaderStick));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "stick", 0.0));
    ASSERT_TRUE(Holds(L, kRight));
    const int calls = CallCount(L);
    CAB_MOVE_HAND_TO(kRight, SwungAboutZ(L, "stick", 10.0));
    EXPECT_EQ(CallCount(L), calls + 1) << "only the fore and aft axis is sent";
}

TEST_F(CompanionModTest, ALoaderStickWithNoLoaderAttachedIsNotPairedWithTheVehiclesOwnUnrelatedTool) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartCabControlsMod(L, bridge, LoaderCab("noLoader = true") +
                                                               "StubCyl.addTool(cab.vehicle, { axis = 'AXIS_CRANE_ARM' })\n"));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    EXPECT_FALSE(Holds(L, kRight)) << "the loader stick waits for its loader";
    s_capturedLogs.clear();
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrCabControlsDiagnostics')", "=diagnostics"), 0);
    EXPECT_EQ(CountLogLines("not usable: no implement is attached to its attacher joint"), 2);
}

TEST_F(CompanionModTest, TheGameDrawsAnUnmatchedStickMovingWithThePairedToolsWhileCabControlsAreOn) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartUnmatchedSticksMod(L, bridge, kFellerBuncher));
    SetGameTime(10000);
    CAB_FRAMES(2);

    EXPECT_NEAR(DrawnWith(L, "foreAftDashboard", kMainArm, 0.5), 0.75, 1e-6) << "fore and aft follows the main arm";
    EXPECT_NEAR(DrawnWith(L, "sideDashboard", kHead, -1.0), 0.0, 1e-6) << "and the side axis follows the head";
    EXPECT_NEAR(DrawnWith(L, "sideDashboard", kHead, 1.0), 1.0, 1e-6);
}

TEST_F(CompanionModTest, WithCabControlsOffTheGameDrawsAnUnmatchedStickAtRest) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartUnmatchedSticksMod(L, bridge, kFellerBuncher));
    SetGameTime(10000);
    CAB_FRAMES(2);
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrCabControls', 'off')", "=off"), 0);

    EXPECT_NEAR(DrawnWith(L, "foreAftDashboard", kMainArm, 0.5), 0.5, 1e-6);
}

TEST_F(CompanionModTest, TheStickAMatchingToolDrivesIsStillDrawnByTheGameAlone) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartUnmatchedSticksMod(L, bridge, kFellerBuncherWithLoaderStick));
    SetGameTime(10000);
    CAB_FRAMES(2);

    EXPECT_NEAR(DrawnWith(L, "loaderDashboard", kMainArm, 0.5), 0.75, 1e-6) << "the game's own value for its own axis";
    EXPECT_NEAR(DrawnWith(L, "foreAftDashboard", kMainArm, 0.5), 0.5, 1e-6) << "and the unmatched stick does not take the arm";
}

TEST_F(CompanionModTest, TheDiagnosticsShowWhichToolEachAxisOfAnUnmatchedStickIsPairedWith) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartUnmatchedSticksMod(L, bridge, kFellerBuncher));
    SetGameTime(10000);
    CAB_FRAMES(2);
    s_capturedLogs.clear();
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrCabControlsDiagnostics')", "=diagnostics"), 0);

    EXPECT_EQ(CountLogLines("axis AXIS_CRANE_ARM2, tilts about X"), 1);
    EXPECT_EQ(CountLogLines("paired with the vehicle's moving tool 1 (AXIS_FRONTLOADER_ARM)"), 1);
    EXPECT_EQ(CountLogLines("paired with the vehicle's moving tool 2 (AXIS_FRONTLOADER_TOOL)"), 1);
}

TEST_F(CompanionModTest, ASqueezeOnAStickWhoseToolsAreAllInactiveSaysItCannotBeMovedAndWhy) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartUnmatchedSticksMod(L, bridge, kFoldedHarvester));
    SetGameTime(10000);

    s_capturedLogs.clear();
    CAB_GRAB(kRight, SwungAboutX(L, "stick", 0.0, 0.03));

    EXPECT_FALSE(Holds(L, kRight));
    EXPECT_EQ(CountLogLines("Cab Joystick not taken: the nearest Cab Joystick, 0.03 m away, cannot be moved (the moving tool is not active)"), 1);
    EXPECT_EQ(CountLogLines("reach is 0.18 m"), 0) << "a stick in reach is not reported as out of reach";
}

TEST_F(CompanionModTest, ASqueezeOnAStickTheOtherHandHoldsSaysSo) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartUnmatchedSticksMod(L, bridge, kFoldedHarvester));
    SetGameTime(10000);
    CAB_GRAB(kLeft, SwungAboutX(L, "leftStick", 0.0));
    ASSERT_TRUE(Holds(L, kLeft));

    s_capturedLogs.clear();
    CAB_GRAB(kRight, SwungAboutX(L, "leftStick", 0.0, 0.03));

    EXPECT_FALSE(Holds(L, kRight));
    EXPECT_EQ(CountLogLines("Cab Joystick not taken: the nearest Cab Joystick, 0.03 m away, is held by the other hand"), 1);
}

TEST_F(CompanionModTest, ASqueezeFarFromEveryStickStillSaysHowFarTheNearestIs) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartUnmatchedSticksMod(L, bridge, kFoldedHarvester));
    SetGameTime(10000);

    s_capturedLogs.clear();
    CAB_GRAB(kRight, SwungAboutX(L, "stick", 0.0, 0.40));

    EXPECT_EQ(CountLogLines("not taken: 0.40 m from the nearest Cab Joystick, reach is 0.18 m"), 1);
}

TEST_F(CompanionModTest, TheDiagnosticsSayWhyTheNearestStickInReachCannotBeTaken) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartUnmatchedSticksMod(L, bridge, kFoldedHarvester));
    SetGameTime(10000);
    CAB_BRING_HAND(kRight, SwungAboutX(L, "stick", 0.0, 0.03));

    const std::string text = EvalLua(L, "VRCompanion:getCabControlsDiagnostics()");
    EXPECT_NE(text.find("Right hand would take: nothing"), std::string::npos) << text;
    EXPECT_NE(text.find("the nearest Cab Joystick, 0.03 m away, cannot be moved (the moving tool is not active)"), std::string::npos) << text;
}
