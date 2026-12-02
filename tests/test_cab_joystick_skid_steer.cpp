#include "cab_joystick_skid_steer_support.h"
#include <string>

namespace {

using namespace cab_joystick_test;

constexpr int kArm = 1;
constexpr int kTool = 2;

const char* const kLoaderAtJoint1 = R"luau(
    loader = StubCyl.addImplement(cab.vehicle, { jointIndex = 1, tools = {
        { axis = "AXIS_FRONTLOADER_ARM" }, { axis = "AXIS_FRONTLOADER_TOOL" } } })
)luau";

const char* const kBucketAtJoint1 = R"luau(
    bucket = StubCyl.addImplement(cab.vehicle, { jointIndex = 1, tools = {} })
)luau";

Point Offset(Point point, double dx, double dy, double dz) { return { point.x + dx, point.y + dy, point.z + dz }; }

}

TEST_F(CompanionModTest, AVehicleWhoseDashboardNamesAnEmptyAttacherJointMovesItsOwnArmFromItsJoystick) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartSkidSteerMod(L, bridge, "hands = 'none'"));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "stick", 0.0));
    ASSERT_TRUE(Holds(L, kRight));
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "stick", 10.0));
    EXPECT_NEAR(LastValueTo(L, "cab.vehicle", kArm), 0.4444, 0.02);
    EXPECT_EQ(EvalLua(L, "StubCyl.callsTo(cab.vehicle, 1)[1].action"), "AXIS_FRONTLOADER_ARM");
    EXPECT_NEAR(LastValueTo(L, "cab.vehicle", kTool), 0.0, 0.001) << "the hand has not tilted about Z";
}

TEST_F(CompanionModTest, AnImplementAtTheNamedJointThatHasTheAxisStillOwnsTheToolBeforeTheVehicle) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartSkidSteerMod(L, bridge, "hands = 'none'"));
    ASSERT_EQ(RunLuauChunk(L, kLoaderAtJoint1, "=loader"), 0);
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "stick", 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "stick", 10.0));
    EXPECT_NEAR(LastValueTo(L, "loader", kArm), 0.4444, 0.02);
    EXPECT_EQ(CallCount(L), CallsTo(L, "loader", kArm) + CallsTo(L, "loader", kTool)) << "nothing reached the vehicle's own tools";
}

TEST_F(CompanionModTest, AnImplementWithNoMovingToolAtTheNamedJointLeavesTheOwnToolsToTheVehicle) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartSkidSteerMod(L, bridge, "hands = 'none'"));
    ASSERT_EQ(RunLuauChunk(L, kBucketAtJoint1, "=bucket"), 0);
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "stick", 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "stick", 10.0));
    EXPECT_NEAR(LastValueTo(L, "cab.vehicle", kArm), 0.4444, 0.02);
}

TEST_F(CompanionModTest, AttachingAndDetachingABucketWhileTheVehiclesOwnArmIsHeldDoesNotLetGo) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartSkidSteerMod(L, bridge, "hands = 'none'"));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "stick", 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "stick", 10.0));
    ASSERT_EQ(RunLuauChunk(L, kBucketAtJoint1, "=bucket"), 0);
    CAB_FRAMES(2);
    EXPECT_TRUE(Holds(L, kRight));
    ASSERT_EQ(RunLuauChunk(L, "StubCyl.detach(cab.vehicle, bucket)", "=detach"), 0);
    CAB_FRAMES(2);
    EXPECT_TRUE(Holds(L, kRight));
    EXPECT_NEAR(LastValueTo(L, "cab.vehicle", kArm), 0.4444, 0.02);
}

TEST_F(CompanionModTest, AnImplementThatTakesTheAxisOverWhileTheVehiclesOwnArmIsHeldEndsTheHoldAndStopsTheArm) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartSkidSteerMod(L, bridge, "hands = 'none'"));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "stick", 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "stick", 10.0));
    ASSERT_GT(LastValueTo(L, "cab.vehicle", kArm), 0.4);
    s_capturedLogs.clear();
    ASSERT_EQ(RunLuauChunk(L, kLoaderAtJoint1, "=loader"), 0);
    CAB_FRAMES(2);

    EXPECT_FALSE(Holds(L, kRight));
    EXPECT_EQ(CountLogLines("a different implement is attached at its joint"), 1);
    EXPECT_EQ(LastValueTo(L, "cab.vehicle", kArm), 0.0) << "the vehicle's own arm was sent a neutral";
}

TEST_F(CompanionModTest, VrCabControlsDiagnosticsNamesTheVehicleAsTheOwnerOfAToolItHasOfItsOwn) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartSkidSteerMod(L, bridge, "hands = 'none'"));
    SetGameTime(10000);
    CAB_FRAMES(2);
    s_capturedLogs.clear();
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrCabControlsDiagnostics')", "=diagnostics"), 0);

    EXPECT_EQ(CountLogLines("Cab Joysticks: 1 found"), 1);
    EXPECT_EQ(CountLogLines("axis AXIS_FRONTLOADER_ARM, tilts about X, range -0.26 to 0.26 rad, owner the vehicle, tool 1"), 1);
    EXPECT_EQ(CountLogLines("axis AXIS_FRONTLOADER_TOOL, tilts about Z, range -0.26 to 0.26 rad, owner the vehicle, tool 2"), 1);
    EXPECT_EQ(CountLogLines("not usable"), 0);
}

TEST_F(CompanionModTest, AVehicleWithNeitherAnImplementNorAToolOfItsOwnSaysSoInTheDiagnostics) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartSkidSteerMod(L, bridge, "hands = 'none', noOwnTools = true"));
    SetGameTime(10000);
    CAB_FRAMES(2);
    s_capturedLogs.clear();
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrCabControlsDiagnostics')", "=diagnostics"), 0);
    EXPECT_EQ(CountLogLines("not usable: no implement is attached to its attacher joint, and the vehicle has no moving tool of its own for its axis"), 2);

    CAB_GRAB(kRight, SwungAboutX(L, "stick", 0.0));
    EXPECT_FALSE(Holds(L, kRight));
}

TEST_F(CompanionModTest, ACabJoystickIsGrabbedByItsHandleAndNotByItsPivotWhenTheHandleSitsFarFromThePivot) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartSkidSteerMod(L, bridge));
    SetGameTime(10000);
    ASSERT_GT(HandTargetDistanceFromPivot(L), 0.4) << "the stub's hand target is as far from the pivot as the L318's";

    s_capturedLogs.clear();
    CAB_GRAB(kRight, PivotOf(L, "handTarget"));
    EXPECT_TRUE(Holds(L, kRight));
    EXPECT_EQ(CountLogLines("right grip squeezed, Cab Joystick taken (0.00 m from the joystick)"), 1);
}

TEST_F(CompanionModTest, AHandAtThePivotOfAJoystickWhoseHandleSitsFarAwayIsOutOfReachAndSaysHowFar) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartSkidSteerMod(L, bridge));
    SetGameTime(10000);

    s_capturedLogs.clear();
    CAB_GRAB(kRight, PivotOf(L, "stick"));
    EXPECT_FALSE(Holds(L, kRight));
    EXPECT_EQ(CountLogLines("not taken: 0.43 m from the nearest Cab Joystick, reach is 0.18 m"), 1);
}

TEST_F(CompanionModTest, TheTiltOfAHandOnTheHandleIsMeasuredAboutThePivotNotAboutTheHandle) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartSkidSteerMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kRight, HandTargetSwungAboutX(L, 0.0));
    ASSERT_TRUE(Holds(L, kRight));
    CAB_MOVE_HAND_TO(kRight, HandTargetSwungAboutX(L, 10.0));
    EXPECT_TRUE(Holds(L, kRight));
    EXPECT_NEAR(LastValueTo(L, "cab.vehicle", kArm), 0.4444, 0.02);

    CAB_MOVE_HAND_TO(kRight, HandTargetSwungAboutX(L, -10.0));
    EXPECT_NEAR(LastValueTo(L, "cab.vehicle", kArm), -0.4444, 0.02);
}

TEST_F(CompanionModTest, AHandThatTookHoldOfTheHandleLetsGoOnlyOnceItIsPulledMoreThanThirtyCentimetresFromWhereItTookHold) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartSkidSteerMod(L, bridge));
    SetGameTime(10000);

    const Point handle = PivotOf(L, "handTarget");
    CAB_GRAB(kRight, handle);
    ASSERT_TRUE(Holds(L, kRight));
    CAB_MOVE_HAND_TO(kRight, Offset(handle, 0.0, 0.25, 0.0));
    EXPECT_TRUE(Holds(L, kRight));

    s_capturedLogs.clear();
    CAB_MOVE_HAND_TO(kRight, Offset(handle, 0.0, 0.31, 0.0));
    EXPECT_FALSE(Holds(L, kRight));
    EXPECT_EQ(CountLogLines("the hand was pulled more than 0.30 m away from where it took hold"), 1);
}

TEST_F(CompanionModTest, VrCabControlsDiagnosticsMeasuresEachHandFromTheHandleAndNamesTheGrabPointOfEachJoystick) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartSkidSteerMod(L, bridge));
    SetGameTime(10000);

    CAB_BRING_HAND(kRight, PivotOf(L, "handTarget"));
    CAB_BRING_HAND(kLeft, PivotOf(L, "stick"));
    s_capturedLogs.clear();
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrCabControlsDiagnostics')", "=diagnostics"), 0);

    EXPECT_EQ(CountLogLines("Cab Joystick 1: joystickRight (node "), 1);
    EXPECT_EQ(CountLogLines("grab point player_rightHand, 0.43 m from the pivot"), 1);
    EXPECT_EQ(CountLogLines("Right hand: 0.00 m from the nearest Cab Joystick (joystickRight), in reach"), 1);
    EXPECT_EQ(CountLogLines("Left hand: 0.43 m from the nearest Cab Joystick (joystickRight)"), 1);
    EXPECT_EQ(CountLogLines("Right hand would take: Cab Joystick joystickRight (0.00 m"), 1);
    EXPECT_NEAR(Number(L, "VRCompanion:getCabJoystickGrabDistance(1)"), 0.0, 0.005);
}

TEST_F(CompanionModTest, TheHandTargetTheGameNamesForAJoystickBeatsTheOneOfTheCharacterAndIsTheGrabPoint) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartSkidSteerMod(L, bridge, "hands = 'stateAndIk'"));
    SetGameTime(10000);

    CAB_GRAB(kRight, PivotOf(L, "handTarget"));
    EXPECT_TRUE(Holds(L, kRight));
}

TEST_F(CompanionModTest, AHandTargetThatIsOnlyReachedByTheGameThroughAStateIsTheGrabPointWhileTheCharacterTargetSitsElsewhere) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartSkidSteerMod(L, bridge, "hands = 'state'"));
    SetGameTime(10000);

    CAB_GRAB(kRight, PivotOf(L, "handTarget"));
    EXPECT_TRUE(Holds(L, kRight));
}

TEST_F(CompanionModTest, ALeftHandTargetBelowTheJoystickIsAGrabPointToo) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartSkidSteerMod(L, bridge, "hands = 'left'"));
    SetGameTime(10000);

    CAB_GRAB(kLeft, PivotOf(L, "handTarget"));
    EXPECT_TRUE(Holds(L, kLeft));
}

TEST_F(CompanionModTest, AHandTargetThatIsNotBelowTheJoystickIsNotItsHandleSoThePivotIsTheGrabPoint) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartSkidSteerMod(L, bridge, "hands = 'outside'"));
    SetGameTime(10000);

    CAB_GRAB(kRight, PivotOf(L, "handTarget"));
    EXPECT_FALSE(Holds(L, kRight)) << "the target of the character is not on the joystick";
    CAB_LET_GO(kRight);

    CAB_GRAB(kRight, PivotOf(L, "stick"));
    EXPECT_TRUE(Holds(L, kRight));
}

TEST_F(CompanionModTest, AHandTargetMoreThanSixtyCentimetresFromThePivotIsNotAHandleSoThePivotIsTheGrabPoint) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartSkidSteerMod(L, bridge, "hands = 'far'"));
    SetGameTime(10000);

    CAB_GRAB(kRight, PivotOf(L, "handTarget"));
    EXPECT_FALSE(Holds(L, kRight));
    CAB_LET_GO(kRight);

    CAB_GRAB(kRight, PivotOf(L, "stick"));
    EXPECT_TRUE(Holds(L, kRight));
}

TEST_F(CompanionModTest, AJoystickWithNoHandTargetIsGrabbedAtItsPivotAsBefore) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartSkidSteerMod(L, bridge, "hands = 'none'"));
    SetGameTime(10000);

    s_capturedLogs.clear();
    CAB_GRAB(kRight, SwungAboutX(L, "stick", 0.0, 0.1));
    EXPECT_TRUE(Holds(L, kRight));
    EXPECT_EQ(CountLogLines("Cab Joystick taken (0.10 m from the joystick)"), 1);
    CAB_LET_GO(kRight);

    s_capturedLogs.clear();
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrCabControlsDiagnostics')", "=diagnostics"), 0);
    EXPECT_EQ(CountLogLines("grab point"), 0) << "the pivot is the grab point and the diagnostics do not repeat it";
}

TEST_F(CompanionModTest, TheGrabPointOfAJoystickIsWorkedOutOnceAndKeptWhileTheSameVehicleIsControlled) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartSkidSteerMod(L, bridge));
    SetGameTime(10000);
    CAB_FRAMES(2);

    ASSERT_EQ(RunLuauChunk(L, "cab.vehicle.spec_enterable = nil", "=characterGone"), 0);
    CAB_GRAB(kRight, PivotOf(L, "handTarget"));
    EXPECT_TRUE(Holds(L, kRight));
}
