#include "cab_joystick_drive_support.h"
#include "cab_joystick_skid_steer_support.h"
#include <functional>
#include <string>
#include <vector>

namespace {

using namespace cab_joystick_test;

constexpr int kArm = 1;

bool Contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

double Distance(const Point& a, const Point& b) {
    return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z));
}

struct Situation {
    const char* name;
    const char* beginCode;
    const char* endCode;
    bool sendsNeutral = true;
    bool handStaysTracked = true;
};

std::vector<Situation> Situations() {
    return {
        { "a menu opens", "g_gui.visible = true", "g_gui.visible = false" },
        { "2D Floating Window Mode starts", "VRCompanion:set2DViewActive(true)", "VRCompanion:set2DViewActive(false)" },
        { "the camera becomes an Outside Camera", "StubSteer.changeCamera(cab.vehicle, { isInside = false })",
          "StubSteer.changeCamera(cab.vehicle, cab.cam)" },
        { "the camera becomes a passenger camera", "StubSteer.changeCamera(cab.vehicle, { isInside = true, isPassengerCamera = true })",
          "StubSteer.changeCamera(cab.vehicle, cab.cam)" },
        { "a hired helper starts driving", "StubSteer.setHelper(cab.vehicle, true)", "StubSteer.setHelper(cab.vehicle, false)" },
        { "the player gets out", "g_currentMission.controlledVehicle = nil", "g_currentMission.controlledVehicle = cab.vehicle" },
        { "Cab Controls are switched off", "runCommand('vrCabControls', 'off')", "runCommand('vrCabControls', 'on')" },
        { "Motion Controllers are switched off", "runCommand('vrMotionControllers', 'off')", "runCommand('vrMotionControllers', 'on')" },
    };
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

TEST_F(CompanionModTest, EveryWayAHoldOnTheDriveJoystickEndsSendsSteeringZeroOnceWhereTheVehicleIsStillControlledAndGivesSteeringBackToTheGame) {
    for (const Situation& situation : Situations()) {
        FreshState(L);
        FakeTrackedHeadset headset;
        fs25vr::VRBridge bridge(headset.manager, nullptr);
        ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
        SetGameTime(10000);

        CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
        CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 11.0));
        CAB_FRAMES(3);
        ASSERT_TRUE(Holds(L, kLeft)) << situation.name << ": held to begin with";
        ASSERT_NEAR(LastSteering(L), -0.5, 1e-4) << situation.name;

        s_capturedLogs.clear();
        ClearSteeringCalls(L);
        ASSERT_EQ(RunLuauChunk(L, situation.beginCode, "=begin"), 0) << situation.name;
        CAB_FRAMES(1);
        EXPECT_FALSE(Holds(L, kLeft)) << situation.name << ": the hand still held the Drive Joystick";
        EXPECT_EQ(SteeringCalls(L), situation.sendsNeutral ? 1 : 0) << situation.name << ": one call, the neutral, only where the vehicle is still controlled";
        if (situation.sendsNeutral) EXPECT_EQ(LastSteering(L), 0.0) << situation.name << ": and it was zero";
        EXPECT_EQ(CountLogLines("hand let go of the Drive Joystick"), 1) << situation.name;

        headset.SetHandPose(kLeft, HandAtWorld(DriveHandAt(L, 20.0)), situation.handStaysTracked);
        CAB_FRAMES(30);
        EXPECT_EQ(SteeringCalls(L), situation.sendsNeutral ? 1 : 0) << situation.name << ": steering went on";

        ASSERT_EQ(RunLuauChunk(L, situation.endCode, "=end"), 0) << situation.name;
        CAB_FRAMES(2);
        ClearSteeringCalls(L);
        ASSERT_EQ(RunLuauChunk(L, "StubSteer.gamepad(cab.vehicle, 0.66)", "=gamepadAfter"), 0);
        EXPECT_EQ(SteeringCallsWithValue(L, 0.66), 1) << situation.name << ": the game's own steering did not return";
    }
}

TEST_F(CompanionModTest, ALostHandTrackingAndAHandPulledFarFromTheDriveJoystickBothEndTheHoldWithOneSteeringZero) {
    for (const bool lostTracking : { true, false }) {
        FreshState(L);
        FakeTrackedHeadset headset;
        fs25vr::VRBridge bridge(headset.manager, nullptr);
        ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
        SetGameTime(10000);

        CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
        CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 11.0));
        CAB_FRAMES(3);
        ASSERT_TRUE(Holds(L, kLeft));
        ClearSteeringCalls(L);

        if (lostTracking) {
            headset.SetHandTracked(kLeft, false);
            CAB_FRAMES(2);
        } else {
            Point away = DriveHandAt(L, 11.0);
            away.x += 0.4;
            CAB_MOVE_HAND_TO(kLeft, away);
            CAB_FRAMES(2);
        }
        EXPECT_FALSE(Holds(L, kLeft)) << lostTracking;
        EXPECT_EQ(SteeringCalls(L), 1) << lostTracking;
        EXPECT_EQ(LastSteering(L), 0.0) << lostTracking;
        EXPECT_EQ(CountLogLines(lostTracking ? "the hand lost tracking" : "the hand was pulled more than 0.30 m away"), 1) << lostTracking;
    }
}

TEST_F(CompanionModTest, OnATurnedSeatTheDriveJoysticksSteeringValueIsTheSameAsOnAnUnturnedSeatAndTheStickFollowsTheHand) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "turnedSeat = true"));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 11.0));
    CAB_FRAMES(60);
    ASSERT_TRUE(Holds(L, kLeft));

    EXPECT_NEAR(LastSteering(L), -0.5, 1e-4) << "the value has the sign an unturned seat's has";
    EXPECT_NEAR(DriveStickAngle(L), 0.5 * Rad(10.0), 0.005) << "the stick the game draws followed the hand";
    EXPECT_NEAR(Number(L, "StubSteer.roadWheelAngle(cab.vehicle)"), -0.5, 0.005)
        << "and the wheels on the ground steered the way a turned seat's Steering Wheel would";

    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, -20.0));
    CAB_FRAMES(80);
    EXPECT_NEAR(LastSteering(L), 1.0, 1e-4);
    EXPECT_NEAR(DriveStickAngle(L), -Rad(10.0), 0.005);
}

TEST_F(CompanionModTest, ADriveJoystickThatOnlySteersIsHeldAndSteeredTheSameWay) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "noSpeedDir = true"));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, -11.0));
    CAB_FRAMES(3);

    EXPECT_TRUE(Holds(L, kLeft));
    EXPECT_NEAR(LastSteering(L), 0.5, 1e-4);
}

TEST_F(CompanionModTest, WhileTheDriveJoystickIsHeldTheVirtualHandStaysOnTheHandleTheGameDrawsAndNotOnTheRealHand) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 20.0));
    CAB_FRAMES(40);
    ASSERT_TRUE(Holds(L, kLeft));

    const Point drawn = { Number(L, "select(1, VRCompanion:getCabJoystickHandPose(0))"),
                          Number(L, "select(2, VRCompanion:getCabJoystickHandPose(0))"),
                          Number(L, "select(3, VRCompanion:getCabJoystickHandPose(0))") };
    EXPECT_LT(Distance(drawn, PivotOf(L, "driveHandTarget")), 1e-3) << "pinned to the grab point as the stick turned";
    EXPECT_GT(Distance(drawn, DriveHandAt(L, 20.0)), 0.02) << "not on the real hand, which tilted further than the stick";
}

TEST_F(CompanionModTest, TheLeftHandCanSteerWithTheDriveJoystickWhileTheRightHandWorksTheLoadersCabJoystickEachSendingItsOwnInput) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_GRAB(kRight, PivotOf(L, "handTarget"));
    ASSERT_TRUE(Holds(L, kLeft));
    ASSERT_TRUE(Holds(L, kRight));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 11.0));
    CAB_MOVE_HAND_TO(kRight, HandTargetSwungAboutX(L, 10.0));
    CAB_FRAMES(3);

    EXPECT_NEAR(LastSteering(L), -0.5, 1e-4) << "the left hand steers";
    EXPECT_NEAR(LastValueTo(L, "cab.vehicle", kArm), 0.6154, 0.02) << "the right hand lifts the arm";

    ClearSteeringCalls(L);
    CAB_LET_GO(kLeft);
    EXPECT_FALSE(Holds(L, kLeft));
    EXPECT_TRUE(Holds(L, kRight)) << "the other hand keeps its hold";
    EXPECT_EQ(LastSteering(L), 0.0) << "the left hand's let go sent steering zero";
    CAB_FRAMES(3);
    EXPECT_NEAR(LastValueTo(L, "cab.vehicle", kArm), 0.6154, 0.02) << "and the arm went on moving";

    const int steeringCalls = SteeringCalls(L);
    CAB_LET_GO(kRight);
    CAB_FRAMES(3);
    EXPECT_EQ(LastValueTo(L, "cab.vehicle", kArm), 0.0);
    EXPECT_EQ(SteeringCalls(L), steeringCalls) << "the right hand's let go sent no steering";
}

TEST_F(CompanionModTest, AHandHoldsOneControlSoTheOtherHandCannotTakeTheDriveJoystickAHandAlreadyHolds) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    ASSERT_TRUE(Holds(L, kLeft));
    s_capturedLogs.clear();
    CAB_GRAB(kRight, DriveHandAt(L, 0.0));
    CAB_FRAMES(2);

    EXPECT_FALSE(Holds(L, kRight));
    EXPECT_TRUE(Holds(L, kLeft));
}

TEST_F(CompanionModTest, WithCabControlsOffTheDriveJoystickCannotBeTakenAndSendsNoSteering) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrCabControls', 'off')", "=cabControlsOff"), 0);
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 11.0));
    CAB_FRAMES(5);

    EXPECT_FALSE(Holds(L, kLeft));
    EXPECT_EQ(SteeringCalls(L), 0);
}

TEST_F(CompanionModTest, ADriveJoysticksSteeringRaisingThreeUpdatesInARowEndsTheHoldAndGivesSteeringBackToTheGame) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 11.0));
    CAB_FRAMES(2);
    ASSERT_TRUE(Holds(L, kLeft));
    ASSERT_EQ(RunLuauChunk(L, "StubSteer.failNextWheelCalls(1000)", "=breakSteering"), 0);
    CAB_FRAMES(5);

    EXPECT_FALSE(Holds(L, kLeft));
    ClearSteeringCalls(L);
    ASSERT_EQ(RunLuauChunk(L, "StubSteer.gamepad(cab.vehicle, 0.66)", "=gamepadAfter"), 0);
    EXPECT_EQ(SteeringCallsWithValue(L, 0.66), 1);
}

TEST_F(CompanionModTest, ASqueezeThatCannotTakeOverSteeringIsNotTakenAndSaysWhy) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
    SetGameTime(10000);
    ASSERT_EQ(RunLuauChunk(L, "StubSteer.failNextWheelCalls(1000)", "=breakSteering"), 0);
    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 11.0));
    CAB_FRAMES(5);
    ASSERT_FALSE(Holds(L, kLeft));
    s_capturedLogs.clear();
    CAB_LET_GO(kLeft);
    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));

    EXPECT_FALSE(Holds(L, kLeft));
    EXPECT_EQ(CountLogLines("Drive Joystick not taken: steering cannot be taken over ("), 1);
}

TEST_F(CompanionModTest, VrCabControlsDiagnosticsNamesTheDriveJoystickAHandCouldTakeAndWhatItSendsWhileHeld) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
    SetGameTime(10000);

    CAB_BRING_HAND(kLeft, DriveHandAt(L, 0.0));
    CAB_FRAMES(2);
    std::string reply = CabControlsDiagnostics(L);
    EXPECT_TRUE(Contains(reply, "Left hand: 0.00 m from the nearest Drive Joystick (joystickLeft), in reach")) << reply;
    EXPECT_TRUE(Contains(reply, "Left hand would take: Drive Joystick joystickLeft (0.00 m")) << reply;

    headset.SetHandInputs(kLeft, Grip(1.0f));
    CAB_FRAMES(1);
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 11.0));
    CAB_FRAMES(3);
    reply = CabControlsDiagnostics(L);
    EXPECT_TRUE(Contains(reply, "holding joystickLeft (steering tilt 11.0 deg, sent -0.50; drive tilt ")) << reply;
    EXPECT_TRUE(Contains(reply, " deg, sent 0.00, direction unknown, accelerator 0.00, brake 0.00)")) << reply;
    EXPECT_TRUE(Contains(reply, "Left hand would take: nothing (it holds a Drive Joystick)")) << reply;
}

TEST_F(CompanionModTest, ADriveJoysticksSteeringGivingUpEndsOnlyItsOwnHoldAndTheLoadersCabJoystickStaysHeldAndKeepsMoving) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_GRAB(kRight, PivotOf(L, "handTarget"));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 11.0));
    CAB_MOVE_HAND_TO(kRight, HandTargetSwungAboutX(L, 10.0));
    CAB_FRAMES(3);
    ASSERT_TRUE(Holds(L, kLeft));
    ASSERT_TRUE(Holds(L, kRight));

    ASSERT_EQ(RunLuauChunk(L, "StubSteer.failNextWheelCalls(1000)", "=breakSteering"), 0);
    CAB_FRAMES(5);

    EXPECT_FALSE(Holds(L, kLeft)) << "the Drive Joystick's hold ended";
    EXPECT_TRUE(Holds(L, kRight)) << "the loader's Cab Joystick was not dropped with it";
    EXPECT_NEAR(LastValueTo(L, "cab.vehicle", kArm), 0.6154, 0.02) << "and its arm went on moving";
}

TEST_F(CompanionModTest, TheMovingToolInputGivingUpSendsASteeringZeroForTheDriveJoystickAHandStillHolds) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_GRAB(kRight, PivotOf(L, "handTarget"));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 11.0));
    CAB_MOVE_HAND_TO(kRight, HandTargetSwungAboutX(L, 10.0));
    CAB_FRAMES(3);
    ASSERT_TRUE(Holds(L, kLeft));
    ASSERT_TRUE(Holds(L, kRight));
    ASSERT_NEAR(LastSteering(L), -0.5, 1e-4);

    ASSERT_EQ(RunLuauChunk(L, "StubCyl.failNextCalls(1000)", "=breakTheArm"), 0);
    CAB_FRAMES(8);

    EXPECT_FALSE(Holds(L, kRight));
    EXPECT_FALSE(Holds(L, kLeft));
    EXPECT_EQ(LastSteering(L), 0.0) << "the left hand's steering was not left at its last value";
}
