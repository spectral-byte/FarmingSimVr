#include "cab_joystick_axes_support.h"
#include <string>

namespace {

using namespace cab_joystick_test;

constexpr const char* kGimbal = "StubCyl.gimbalCab({})\n";

void StartGimbal(lua_State* L, fs25vr::VRBridge& bridge, const std::string& options = "") {
    ASSERT_NO_FATAL_FAILURE(StartAxesMod(L, bridge, "StubCyl.gimbalCab({ " + options + " })\n"));
}

}

TEST_F(CompanionModTest, PitchAndRollOfAHeldJoystickDriveItsTwoAxesIndependently) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartGimbal(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAbout(L, "stick", 0.0, 0.0));
    ASSERT_TRUE(Holds(L, kRight));

    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", 10.0, 0.0));
    EXPECT_NEAR(LastValueTo(L, "loader", kArm), 0.4444, 0.01) << "forward moves the arm";
    EXPECT_NEAR(LastValueTo(L, "loader", kBucket), 0.0, 1e-6) << "and leaves the bucket alone";

    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", 0.0, 10.0));
    EXPECT_NEAR(LastValueTo(L, "loader", kArm), 0.0, 1e-6);
    EXPECT_NEAR(LastValueTo(L, "loader", kBucket), 0.4444, 0.01) << "rolling to the side moves the bucket";

    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", -20.0, -10.0));
    EXPECT_NEAR(LastValueTo(L, "loader", kArm), -1.0, 0.01);
    EXPECT_NEAR(LastValueTo(L, "loader", kBucket), -0.4444, 0.01);
}

TEST_F(CompanionModTest, BothAxesAreSentEveryUpdateWhileHeldAndBothGetNeutralWhenTheGripIsLetGo) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartGimbal(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAbout(L, "stick", 0.0, 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", 15.0, -15.0));
    const int arm = CallsTo(L, "loader", kArm);
    const int bucket = CallsTo(L, "loader", kBucket);
    CAB_FRAMES(5);
    EXPECT_EQ(CallsTo(L, "loader", kArm), arm + 5);
    EXPECT_EQ(CallsTo(L, "loader", kBucket), bucket + 5);

    CAB_LET_GO(kRight);
    EXPECT_EQ(LastValueTo(L, "loader", kArm), 0.0);
    EXPECT_EQ(LastValueTo(L, "loader", kBucket), 0.0);
    const int calls = CallCount(L);
    CAB_FRAMES(10);
    EXPECT_EQ(CallCount(L), calls);
}

TEST_F(CompanionModTest, TwoNestedDashboardNodesAreOneCabJoystickThatOneHandGrabsWhole) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartGimbal(L, bridge));
    SetGameTime(10000);
    CAB_FRAMES(2);
    s_capturedLogs.clear();
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrCabControlsDiagnostics')", "=diagnostics"), 0);

    EXPECT_EQ(CountLogLines("Cab Joysticks: 1 found"), 1) << "the nested pair is one";
    EXPECT_EQ(CountLogLines("Cab Joystick 1: joystickPitch (node "), 1);
    EXPECT_EQ(CountLogLines("2 axes"), 1);
    EXPECT_EQ(CountLogLines("axis AXIS_FRONTLOADER_ARM, tilts about X"), 1);
    EXPECT_EQ(CountLogLines("axis AXIS_FRONTLOADER_TOOL, tilts about Z"), 1);

    CAB_GRAB(kRight, SwungAbout(L, "stick", 0.0, 0.0));
    ASSERT_TRUE(Holds(L, kRight));
    CAB_BRING_HAND(kLeft, SwungAbout(L, "stick", 0.0, 0.0));
    headset.SetHandInputs(kLeft, Grip(1.0f));
    CAB_FRAMES(1);
    EXPECT_FALSE(Holds(L, kLeft)) << "the other hand cannot take the half the first hand holds";
}

TEST_F(CompanionModTest, ANestedDashboardNodeBelowAnotherLevelOfTheJoystickStillJoinsTheGroup) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartGimbal(L, bridge));
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        local spacer = StubScene.newNode("spacer", stick, 0, 0, 0)
        local grip = StubScene.newNode("joystickGrip", spacer, 0, 0, 0)
        StubCyl.addDashboard(cab.vehicle, { node = grip, axis = "AXIS_FRONTLOADER_ARM", rotAxis = 1, minRot = -0.35, maxRot = 0.35, jointIndex = 1 })
    )luau", "=deeperNode"), 0);
    SetGameTime(10000);
    CAB_FRAMES(2);
    s_capturedLogs.clear();
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrCabControlsDiagnostics')", "=diagnostics"), 0);
    EXPECT_EQ(CountLogLines("Cab Joysticks: 1 found"), 1);
}

TEST_F(CompanionModTest, ADashboardNodeWithTwoDashboardsOfDifferentRotationAxesDrivesBothAxes) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartAxesMod(L, bridge, LoaderCab()));
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        StubCyl.addDashboard(cab.vehicle, { node = armStick, axis = "AXIS_FRONTLOADER_TOOL", rotAxis = 3,
            minRot = -0.35, maxRot = 0.35, jointIndex = 1 })
    )luau", "=sideToSideDashboard"), 0);
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAbout(L, "armStick", 0.0, 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "armStick", 10.0, 10.0));
    EXPECT_NEAR(LastValueTo(L, "loader", kArm), 0.4444, 0.01);
    EXPECT_NEAR(LastValueTo(L, "loader", kBucket), 0.4444, 0.01);
}

TEST_F(CompanionModTest, ACraneJoysticksAxesAreDrivenWithNothingKnownAboutCraneAxes) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartAxesMod(L, bridge, "StubCyl.craneCab({})\n"));
    SetGameTime(10000);

    CAB_GRAB(kLeft, SwungAbout(L, "craneLeft", 0.0, 0.0));
    CAB_GRAB(kRight, SwungAbout(L, "craneRight", 0.0, 0.0));
    ASSERT_TRUE(Holds(L, kLeft));
    ASSERT_TRUE(Holds(L, kRight));
    CAB_MOVE_HAND_TO(kLeft, SwungAbout(L, "craneLeft", 20.0, -20.0));
    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "craneRight", -20.0, 20.0));
    CAB_FRAMES(2);

    EXPECT_NEAR(LastValueTo(L, "cab.vehicle", 1), 1.0, 1e-6) << "AXIS_CRANE_ARM";
    EXPECT_NEAR(LastValueTo(L, "cab.vehicle", 2), -1.0, 1e-6) << "AXIS_CRANE_ARM2";
    EXPECT_NEAR(LastValueTo(L, "cab.vehicle", 3), -1.0, 1e-6) << "AXIS_CRANE_ARM3";
    EXPECT_NEAR(LastValueTo(L, "cab.vehicle", 5), 1.0, 1e-6) << "AXIS_CRANE_TOOL";
    EXPECT_EQ(CallsTo(L, "cab.vehicle", 4), 0) << "AXIS_CRANE_ARM4 has no joystick in this cab";
    EXPECT_EQ(EvalLua(L, "StubCyl.callsTo(cab.vehicle, 2)[1].action"), "AXIS_CRANE_ARM2");
    EXPECT_EQ(EvalLua(L, "StubCyl.callsTo(cab.vehicle, 5)[1].action"), "AXIS_CRANE_TOOL");
}

TEST_F(CompanionModTest, InsideTheDeadzoneNothingIsSentAndTheValueRisesLinearlyFromThereToFullDeflection) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartGimbal(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAbout(L, "stick", 0.0, 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", 1.5, -1.5));
    EXPECT_EQ(LastValueTo(L, "loader", kArm), 0.0);
    EXPECT_EQ(LastValueTo(L, "loader", kBucket), 0.0);
    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", 2.5, 0.0));
    EXPECT_NEAR(LastValueTo(L, "loader", kArm), 0.5 / 18.0, 0.005);
    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", 11.0, 0.0));
    EXPECT_NEAR(LastValueTo(L, "loader", kArm), 0.5, 0.01);
    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", -11.0, 0.0));
    EXPECT_NEAR(LastValueTo(L, "loader", kArm), -0.5, 0.01);
    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", 20.0, 0.0));
    EXPECT_NEAR(LastValueTo(L, "loader", kArm), 1.0, 1e-6);
    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", 50.0, 0.0));
    EXPECT_NEAR(LastValueTo(L, "loader", kArm), 1.0, 1e-6);
    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", -50.0, 0.0));
    EXPECT_NEAR(LastValueTo(L, "loader", kArm), -1.0, 1e-6);
}

TEST_F(CompanionModTest, ARollAxisWhoseRangeRunsTheOtherWayMapsARightRollToTheSignThatMovesItsNodeTheSameWay) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartGimbal(L, bridge, "rollMinRotDeg = 20, rollMaxRotDeg = -20"));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAbout(L, "stick", 0.0, 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", 10.0, 10.0));
    EXPECT_NEAR(LastValueTo(L, "loader", kArm), 0.4444, 0.01);
    EXPECT_NEAR(LastValueTo(L, "loader", kBucket), -0.4444, 0.01);
}

TEST_F(CompanionModTest, ADashboardThatTwistsTheStickIsNotDrivenYet) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartGimbal(L, bridge));
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        StubCyl.addTool(loader, { axis = "AXIS_FRONTLOADER_ARM2" })
        StubCyl.addDashboard(cab.vehicle, { node = stick, axis = "AXIS_FRONTLOADER_ARM2", rotAxis = 2, minRot = -0.35, maxRot = 0.35, jointIndex = 1 })
    )luau", "=twist"), 0);
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAbout(L, "stick", 0.0, 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", 15.0, 15.0));
    EXPECT_GT(LastValueTo(L, "loader", kArm), 0.4);
    EXPECT_EQ(CallsTo(L, "loader", 3), 0);
}

TEST_F(CompanionModTest, AnAxisThatCannotBeMovedLeavesTheOtherAxisOfTheJoystickGrabbableAndDriven) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartGimbal(L, bridge));
    ASSERT_EQ(RunLuauChunk(L, "loader.spec_cylindered.movingTools[2].controlGroupIndex = 2", "=bucketInOtherGroup"), 0);
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAbout(L, "stick", 0.0, 0.0));
    ASSERT_TRUE(Holds(L, kRight));
    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", 10.0, 10.0));
    EXPECT_NEAR(LastValueTo(L, "loader", kArm), 0.4444, 0.01);
    EXPECT_EQ(CallsTo(L, "loader", kBucket), 0);
}

TEST_F(CompanionModTest, AnAxisThatStopsRespondingWhileHeldEndsTheWholeHoldWithNeutralOnBothAxes) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartGimbal(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAbout(L, "stick", 0.0, 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", 10.0, 10.0));
    ASSERT_GT(LastValueTo(L, "loader", kBucket), 0.4);
    ASSERT_GT(LastValueTo(L, "loader", kArm), 0.4);

    ASSERT_EQ(RunLuauChunk(L, "loader.spec_cylindered.movingTools[2].controlGroupIndex = 2", "=bucketLeaves"), 0);
    CAB_FRAMES(1);
    EXPECT_FALSE(Holds(L, kRight)) << "the hand lets go of the whole joystick";
    EXPECT_EQ(LastValueTo(L, "loader", kBucket), 0.0);
    EXPECT_EQ(LastValueTo(L, "loader", kArm), 0.0) << "the arm, which still responded, was sent neutral too";
    const int calls = CallCount(L);
    CAB_FRAMES(4);
    EXPECT_EQ(CallCount(L), calls) << "and nothing is sent afterwards";
    EXPECT_EQ(CountLogLines("let go of the Cab Joystick: the control group was switched or Easy Arm Control was toggled"), 1);
}
TEST_F(CompanionModTest, AGrabOffCentreInBothPlanesStartsBothAxesAtNeutral) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartGimbal(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAbout(L, "stick", 12.0, -9.0));
    CAB_FRAMES(2);
    EXPECT_EQ(LastValueTo(L, "loader", kArm), 0.0);
    EXPECT_EQ(LastValueTo(L, "loader", kBucket), 0.0);
    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", 22.0, 1.0));
    EXPECT_NEAR(LastValueTo(L, "loader", kArm), 0.4444, 0.01);
    EXPECT_NEAR(LastValueTo(L, "loader", kBucket), 0.4444, 0.01);
}

TEST_F(CompanionModTest, TheTiltOfAHeldJoystickIsFollowedByBothOfItsNodes) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartGimbal(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAbout(L, "stick", 0.0, 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", 20.0, -20.0));
    CAB_FRAMES(60);
    EXPECT_NEAR(Number(L, "select(1, getRotation(stick))"), Rad(20.0), Rad(1.5));
    EXPECT_NEAR(Number(L, "select(3, getRotation(rollStick))"), Rad(-20.0), Rad(1.5));
}

TEST_F(CompanionModTest, ATiltOfTheHandAboutTheNestedNodesAxisIsUnaffectedByTheOuterNodeTiltingWithIt) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartGimbal(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAbout(L, "stick", 0.0, 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", 20.0, 11.0));
    CAB_FRAMES(60);
    EXPECT_NEAR(LastValueTo(L, "loader", kArm), 1.0, 1e-6);
    EXPECT_NEAR(LastValueTo(L, "loader", kBucket), 0.5, 0.02) << "the outer node has tilted 20 degrees and the roll still reads 11";
}

TEST_F(CompanionModTest, AHandHoldingAGimbalStickIsPinnedToTheInnerNodeSoItFollowsTheRollAsWellAsThePitch) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartGimbal(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAbout(L, "stick", 0.0, 0.0));
    ASSERT_TRUE(Holds(L, kRight));
    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", 0.0, 15.0));
    CAB_FRAMES(40);

    const double rollDegrees = Number(L, "select(3, StubCyl.tilt(rollStick))") * 180.0 / kPi;
    ASSERT_GT(std::abs(rollDegrees), 1.0) << "the inner node has tilted";
    const Point expected = SwungAbout(L, "stick", 0.0, rollDegrees);
    const Point untilted = SwungAbout(L, "stick", 0.0, 0.0);
    const Point pinned = { Number(L, "select(1, VRCompanion:getCabJoystickHandPose(1))"),
                           Number(L, "select(2, VRCompanion:getCabJoystickHandPose(1))"),
                           Number(L, "select(3, VRCompanion:getCabJoystickHandPose(1))") };
    EXPECT_NEAR(pinned.x, expected.x, 1e-3) << "the pinned hand rolled with the inner node";
    EXPECT_NEAR(pinned.y, expected.y, 1e-3);
    EXPECT_NEAR(pinned.z, expected.z, 1e-3);
    EXPECT_GT(std::abs(pinned.x - untilted.x), 0.003) << "so it is not where it took hold";
}

TEST_F(CompanionModTest, OneAxisThatKeepsRaisingGivesUpTheSubsystemEvenWhileTheOtherAxisSucceedsEveryUpdate) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartGimbal(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAbout(L, "stick", 0.0, 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", 10.0, 10.0));
    ASSERT_TRUE(Holds(L, kRight));

    ASSERT_EQ(RunLuauChunk(L, "StubCyl.failTool(loader, 2)", "=bucketRaises"), 0);
    CAB_FRAMES(2);
    EXPECT_TRUE(Holds(L, kRight)) << "two raises of one axis are retried";
    EXPECT_EQ(CountLogLines("Cab Controls disabled"), 0);
    CAB_FRAMES(2);
    EXPECT_FALSE(Holds(L, kRight)) << "the third in a row gives up, although the arm succeeded between them";
    EXPECT_EQ(CountLogLines("[Warning] Cab Controls disabled: Cylindered.actionEventInput raised"), 1);
}

TEST_F(CompanionModTest, RaisesSpreadOverTwoAxesThatEachRaiseOnlyTwiceInARowAreRetried) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartGimbal(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAbout(L, "stick", 0.0, 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", 10.0, 10.0));
    ASSERT_TRUE(Holds(L, kRight));

    ASSERT_EQ(RunLuauChunk(L, "StubCyl.failNextCalls(4)", "=fourRaises"), 0);
    CAB_FRAMES(4);
    EXPECT_TRUE(Holds(L, kRight)) << "each axis raised twice in a row and then recovered";
    EXPECT_EQ(CountLogLines("Cab Controls disabled"), 0);
}
