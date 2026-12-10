#include "cab_joystick_skid_steer_support.h"
#include <string>

namespace {

using namespace cab_joystick_test;

constexpr int kMainArm = 1;
constexpr int kHead = 2;

void StartUnmatchedSticksMod(lua_State* L, fs25vr::VRBridge& bridge, const std::string& scene) {
    static const std::string stubs = StubChunk("cylindered_unmatched_sticks");
    StartOptions start;
    start.extraStubs = stubs.c_str();
    ASSERT_NO_FATAL_FAILURE(StartCabControlsMod(L, bridge, scene, start));
}

double DrawnWith(lua_State* L, const std::string& dashboard, int tool, double smoothedMove) {
    return wheel_grab_test::Number(L, "(function() cab.vehicle.spec_cylindered.movingTools[" + std::to_string(tool) + "].smoothedMove = " +
                                          std::to_string(smoothedMove) + "; return (" + dashboard + ".valueType:getValue(" + dashboard +
                                          ")) end)()");
}

const char* const kLoaderAtJoint1 = R"luau(
    loader = StubCyl.addImplement(cab.vehicle, { jointIndex = 1, tools = {
        { axis = "AXIS_FRONTLOADER_ARM" }, { axis = "AXIS_FRONTLOADER_TOOL" } } })
)luau";

const char* const kBucketAtJoint1 = R"luau(
    bucket = StubCyl.addImplement(cab.vehicle, { jointIndex = 1, tools = {} })
)luau";

Point Offset(Point point, double dx, double dy, double dz) { return { point.x + dx, point.y + dy, point.z + dz }; }

TEST_F(CompanionModTest, AVehicleWhoseDashboardNamesAnEmptyAttacherJointMovesItsOwnArmFromItsJoystick) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartSkidSteerMod(L, bridge, "hands = 'none'"));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "stick", 0.0));
    ASSERT_TRUE(Holds(L, kRight));
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "stick", 10.0));
    EXPECT_NEAR(LastValueTo(L, "cab.vehicle", kArm), 0.6154, 0.02);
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
    EXPECT_NEAR(LastValueTo(L, "loader", kArm), 0.6154, 0.02);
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
    EXPECT_NEAR(LastValueTo(L, "cab.vehicle", kArm), 0.6154, 0.02);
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
    EXPECT_NEAR(LastValueTo(L, "cab.vehicle", kArm), 0.6154, 0.02);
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
    EXPECT_NEAR(LastValueTo(L, "cab.vehicle", kArm), 0.6154, 0.02);

    CAB_MOVE_HAND_TO(kRight, HandTargetSwungAboutX(L, -10.0));
    EXPECT_NEAR(LastValueTo(L, "cab.vehicle", kArm), -0.6154, 0.02);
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

double DrawnValue(lua_State* L, const std::string& owner, int tool, double smoothedMove, const std::string& dashboard = "armDashboard") {
    return Number(L, "(function() " + owner + ".spec_cylindered.movingTools[" + std::to_string(tool) + "].smoothedMove = " +
                         std::to_string(smoothedMove) + "; return (" + dashboard + ".valueType:getValue(" + dashboard + ")) end)()");
}

TEST_F(CompanionModTest, TheLoaderStickOfAVehicleWhoseJointHoldsNothingIsDrawnFromItsOwnMovingToolsInsteadOfStayingAtRest) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartSkidSteerMod(L, bridge, "hands = 'none'"));
    SetGameTime(10000);
    CAB_FRAMES(2);

    EXPECT_NEAR(DrawnValue(L, "cab.vehicle", 1, 0.5), 0.75, 1e-6) << "the arm stick follows the vehicle's own arm";
    EXPECT_NEAR(DrawnValue(L, "cab.vehicle", 1, -1.0), 0.0, 1e-6);
    EXPECT_NEAR(DrawnValue(L, "cab.vehicle", 2, 1.0, "toolDashboard"), 1.0, 1e-6) << "and the bucket axis follows the bucket tool";
}

TEST_F(CompanionModTest, WithCabControlsOffTheGameDrawsTheLoaderStickAtRestAsBeforeAndSwitchingThemOnDrawsItFromTheOwnTools) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartSkidSteerMod(L, bridge, "hands = 'none'"));
    SetGameTime(10000);
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrCabControls', 'off')", "=off"), 0);
    CAB_FRAMES(2);
    EXPECT_NEAR(DrawnValue(L, "cab.vehicle", 1, 0.5), 0.5, 1e-6);

    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrCabControls', 'on')", "=on"), 0);
    CAB_FRAMES(2);
    EXPECT_NEAR(DrawnValue(L, "cab.vehicle", 1, 0.5), 0.75, 1e-6);
}

TEST_F(CompanionModTest, AnImplementAtTheNamedJointThatHasTheAxisIsStillWhatTheStickShows) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartSkidSteerMod(L, bridge, "hands = 'none'"));
    ASSERT_EQ(RunLuauChunk(L, kLoaderAtJoint1, "=loader"), 0);
    SetGameTime(10000);
    CAB_FRAMES(2);

    ASSERT_EQ(RunLuauChunk(L, "cab.vehicle.spec_cylindered.movingTools[1].smoothedMove = -1", "=own"), 0);
    EXPECT_NEAR(DrawnValue(L, "loader", 1, 1.0), 1.0, 1e-6) << "the attached loader's arm, not the vehicle's";
}

TEST_F(CompanionModTest, AnImplementWithNoMovingToolAtTheNamedJointLeavesTheStickToTheVehiclesOwnTools) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartSkidSteerMod(L, bridge, "hands = 'none'"));
    ASSERT_EQ(RunLuauChunk(L, kBucketAtJoint1, "=bucket"), 0);
    SetGameTime(10000);
    CAB_FRAMES(2);

    EXPECT_NEAR(DrawnValue(L, "cab.vehicle", 1, 0.5), 0.75, 1e-6);
}

TEST_F(CompanionModTest, AToolOutsideTheSelectedControlGroupIsNotDrawnAndTheGameKeepsItsRestValue) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartSkidSteerMod(L, bridge, "hands = 'none'"));
    SetGameTime(10000);
    CAB_FRAMES(2);
    ASSERT_EQ(RunLuauChunk(L, "cab.vehicle.spec_cylindered.movingTools[1].controlGroupIndex = 2", "=group"), 0);

    EXPECT_NEAR(DrawnValue(L, "cab.vehicle", 1, 0.5), 0.5, 1e-6);
}

TEST_F(CompanionModTest, AVehicleLoadedAfterCabControlsGetsTheSameStickDrawingWithoutAnythingEnteringIt) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartSkidSteerMod(L, bridge, "hands = 'none'"));
    SetGameTime(10000);
    CAB_FRAMES(2);
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        other = StubCyl.equip({}, { parent = cab.parent })
        StubCyl.addTool(other, { axis = "AXIS_FRONTLOADER_ARM" })
        otherDashboard = StubCyl.addDashboard(other, { node = stick, axis = "AXIS_FRONTLOADER_ARM", rotAxis = 1,
            minRot = math.rad(-15), maxRot = math.rad(15), jointIndex = 1 })
    )luau", "=loadedLater"), 0);

    EXPECT_NEAR(DrawnValue(L, "other", 1, 0.5, "otherDashboard"), 0.75, 1e-6);
}

TEST_F(CompanionModTest, TheLoaderStickTheGameDrawsMovesWithTheHandOnTheVehiclesOwnArm) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartSkidSteerMod(L, bridge, "hands = 'none'"));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "stick", 0.0));
    ASSERT_TRUE(Holds(L, kRight));
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "stick", 12.0));
    CAB_FRAMES(40);
    EXPECT_GT(Number(L, "(armDashboard.valueType:getValue(armDashboard))"), 0.7) << "the stick the game draws leans toward the hand";
}

const char* const kFellerBuncher = "StubCyl.fellerBuncherCab({})\n";
const char* const kFellerBuncherWithLoaderStick = "StubCyl.fellerBuncherCab({ loaderStick = true })\n";
const char* const kFoldedHarvester = "StubCyl.foldedHarvesterCab({})\n";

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

}
