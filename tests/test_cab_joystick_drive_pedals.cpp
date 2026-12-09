#include "cab_joystick_drive_support.h"
#include <string>
#include <vector>

namespace {

using namespace cab_joystick_test;

bool Contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

struct Ending {
    const char* name;
    const char* beginCode;
    const char* endCode;
    bool sendsNeutral = true;
};

std::vector<Ending> Endings() {
    return {
        { "the grip is let go", "", "" },
        { "a menu opens", "g_gui.visible = true", "g_gui.visible = false" },
        { "a hired helper starts driving", "StubSteer.setHelper(cab.vehicle, true)", "StubSteer.setHelper(cab.vehicle, false)" },
        { "Cab Controls are switched off", "runCommand('vrCabControls', 'off')", "runCommand('vrCabControls', 'on')" },
        { "the player gets out", "g_currentMission.controlledVehicle = nil", "g_currentMission.controlledVehicle = cab.vehicle" },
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

TEST_F(CompanionModTest, TiltingTheDriveJoystickForwardSendsTheAcceleratorAndBackTheBrakeNothingInTheDeadzoneAndOneAtFullDeflection) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    ASSERT_TRUE(Holds(L, kLeft));

    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, 1.0));
    CAB_FRAMES(3);
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, -1.0));
    CAB_FRAMES(3);
    EXPECT_EQ(PedalCalls(L), 0) << "inside the deadzone nothing is sent, either way";

    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, 11.0));
    ClearPedalCalls(L);
    CAB_FRAMES(3);
    EXPECT_NEAR(LastPedalValue(L, "accelerate"), 0.5, 1e-4) << "half way from the deadzone to full deflection";
    EXPECT_EQ(PedalCallsNamed(L, "brake"), 0) << "forward sends no brake";

    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, 20.0));
    CAB_FRAMES(2);
    EXPECT_NEAR(LastPedalValue(L, "accelerate"), 1.0, 1e-4) << "full deflection is 1";
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, 40.0));
    CAB_FRAMES(2);
    EXPECT_NEAR(LastPedalValue(L, "accelerate"), 1.0, 1e-4) << "tilting further sends no more";

    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, -11.0));
    ClearPedalCalls(L);
    CAB_FRAMES(3);
    EXPECT_NEAR(LastPedalValue(L, "brake"), 0.5, 1e-4) << "back tilt sends the brake";
    EXPECT_EQ(PedalCallsNamed(L, "accelerate"), 0) << "back sends no accelerator";

    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, -20.0));
    CAB_FRAMES(2);
    EXPECT_NEAR(LastPedalValue(L, "brake"), 1.0, 1e-4);

    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, 0.0));
    ClearPedalCalls(L);
    CAB_FRAMES(3);
    EXPECT_EQ(PedalCalls(L), 0) << "back inside the deadzone nothing is sent";
}

TEST_F(CompanionModTest, TheHandMovingTowardTheFrontOfTheVehicleAcceleratesWhateverRestRotationLiesBetweenTheSpeedNodeAndTheSteeringNode) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "restTurnDegrees = 180"));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    ASSERT_TRUE(Holds(L, kLeft));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, -11.0));
    ClearPedalCalls(L);
    CAB_FRAMES(3);
    EXPECT_NEAR(LastPedalValue(L, "accelerate"), 0.5, 1e-4) << "the hand moved toward the front";
    EXPECT_EQ(PedalCallsNamed(L, "brake"), 0);

    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, 11.0));
    ClearPedalCalls(L);
    CAB_FRAMES(3);
    EXPECT_NEAR(LastPedalValue(L, "brake"), 0.5, 1e-4) << "the hand moved toward the back";
    EXPECT_EQ(PedalCallsNamed(L, "accelerate"), 0);
}

TEST_F(CompanionModTest, WhileTheDriveJoystickIsHeldThePedalIsSentEveryUpdateAlongsideSteeringFromSideTilt) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 11.0, 0.0));
    ClearPedalCalls(L);
    CAB_FRAMES(3);
    EXPECT_EQ(PedalCalls(L), 0) << "side tilt alone sends no pedal";
    EXPECT_NEAR(LastSteering(L), -0.5, 1e-4);

    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 11.0, 11.0));
    ClearPedalCalls(L);
    ClearSteeringCalls(L);
    CAB_FRAMES(6);
    EXPECT_EQ(PedalCallsNamed(L, "accelerate"), 6) << "the accelerator once each update";
    EXPECT_EQ(SteeringCallsWithValue(L, LastSteering(L)), 6) << "and the steering once each update";
    EXPECT_NEAR(LastSteering(L), -0.5, 1e-4);
    EXPECT_NEAR(LastPedalValue(L, "accelerate"), 0.5, 1e-4);

    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, -11.0, -11.0));
    CAB_FRAMES(40);
    EXPECT_NEAR(LastSteering(L), 0.5, 1e-4) << "the other side steers the other way while braking";
    EXPECT_NEAR(LastPedalValue(L, "brake"), 0.5, 1e-4);
}

TEST_F(CompanionModTest, EveryWayAHoldOnTheDriveJoystickEndsSendsBothPedalsZeroOnceWhereTheVehicleIsStillControlledAndThenStopsSending) {
    for (const Ending& ending : Endings()) {
        FreshState(L);
        FakeTrackedHeadset headset;
        fs25vr::VRBridge bridge(headset.manager, nullptr);
        ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
        SetGameTime(10000);

        CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
        CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, 11.0));
        CAB_FRAMES(3);
        ASSERT_TRUE(Holds(L, kLeft)) << ending.name;
        ASSERT_NEAR(LastPedalValue(L, "accelerate"), 0.5, 1e-4) << ending.name;

        s_capturedLogs.clear();
        ClearPedalCalls(L);
        if (std::string(ending.beginCode).empty()) {
            CAB_LET_GO(kLeft);
        } else {
            ASSERT_EQ(RunLuauChunk(L, ending.beginCode, "=begin"), 0) << ending.name;
            CAB_FRAMES(1);
        }
        EXPECT_FALSE(Holds(L, kLeft)) << ending.name;
        const int expected = ending.sendsNeutral ? 2 : 0;
        EXPECT_EQ(PedalCalls(L), expected) << ending.name << ": both pedals once, only where the vehicle is still controlled";
        EXPECT_EQ(PedalCallsNamed(L, "accelerate"), expected / 2) << ending.name;
        EXPECT_EQ(PedalCallsNamed(L, "brake"), expected / 2) << ending.name;
        EXPECT_EQ(PedalCallsWithValue(L, 0.0), expected) << ending.name << ": both were zero";
        EXPECT_EQ(CountLogLines("hand let go of the Drive Joystick"), 1) << ending.name;

        CAB_FRAMES(20);
        EXPECT_EQ(PedalCalls(L), expected) << ending.name << ": sending went on";
    }
}

TEST_F(CompanionModTest, ALostHandTrackingAndAHandPulledFarFromTheDriveJoystickBothEndTheHoldWithBothPedalsZero) {
    for (const bool lostTracking : { true, false }) {
        FreshState(L);
        FakeTrackedHeadset headset;
        fs25vr::VRBridge bridge(headset.manager, nullptr);
        ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
        SetGameTime(10000);

        CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
        CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, 11.0));
        CAB_FRAMES(3);
        ASSERT_TRUE(Holds(L, kLeft));
        ClearPedalCalls(L);

        if (lostTracking) {
            headset.SetHandTracked(kLeft, false);
            CAB_FRAMES(2);
        } else {
            Point away = DriveHandAt(L, 0.0, 11.0);
            away.x += 0.4;
            CAB_MOVE_HAND_TO(kLeft, away);
            CAB_FRAMES(2);
        }
        EXPECT_FALSE(Holds(L, kLeft)) << lostTracking;
        EXPECT_EQ(PedalCalls(L), 2) << lostTracking;
        EXPECT_EQ(PedalCallsWithValue(L, 0.0), 2) << lostTracking;
    }
}

TEST_F(CompanionModTest, WhileTheDriveJoystickIsHeldGamepadAndKeyboardPedalsLoseAndAfterTheLetGoTheyWorkAgain) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
    SetGameTime(10000);

    ASSERT_EQ(RunLuauChunk(L, "cab.vehicle:setAccelerationPedalInput(0.66)", "=pedalBefore"), 0);
    ASSERT_EQ(PedalCallsWithValue(L, 0.66), 1) << "with nothing held the pedal works";

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, 1.0));
    CAB_FRAMES(3);
    ASSERT_TRUE(Holds(L, kLeft));
    ClearPedalCalls(L);
    ASSERT_EQ(RunLuauChunk(L, "cab.vehicle:setAccelerationPedalInput(0.66)\ncab.vehicle:setBrakePedalInput(0.77)", "=pedalsWhileHeld"), 0);
    EXPECT_EQ(PedalCallsWithValue(L, 0.66), 0) << "the accelerator pedal won over the hand, even inside the deadzone";
    EXPECT_EQ(PedalCallsWithValue(L, 0.77), 0) << "the brake pedal won over the hand";

    CAB_LET_GO(kLeft);
    CAB_FRAMES(2);
    ASSERT_FALSE(Holds(L, kLeft));
    ClearPedalCalls(L);
    ASSERT_EQ(RunLuauChunk(L, "cab.vehicle:setAccelerationPedalInput(0.66)\ncab.vehicle:setBrakePedalInput(0.77)", "=pedalsAfter"), 0);
    EXPECT_EQ(PedalCallsWithValue(L, 0.66), 1) << "the game's own accelerator returned";
    EXPECT_EQ(PedalCallsWithValue(L, 0.77), 1) << "the game's own brake returned";
}

TEST_F(CompanionModTest, ADriveJoystickThatOnlySteersSendsNoPedalInputEverAndLeavesThePedalsToThePlayer) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "noSpeedDir = true"));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 11.0, 15.0));
    CAB_FRAMES(5);
    ASSERT_TRUE(Holds(L, kLeft));
    EXPECT_NEAR(LastSteering(L), -0.5, 1e-4) << "steering still works";
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 11.0, -15.0));
    CAB_FRAMES(5);
    EXPECT_EQ(PedalCalls(L), 0) << "forward and back tilt send nothing";

    ASSERT_EQ(RunLuauChunk(L, "cab.vehicle:setAccelerationPedalInput(0.66)", "=pedalWhileHeld"), 0);
    EXPECT_EQ(PedalCallsWithValue(L, 0.66), 1) << "the player's pedal works while the stick is held";

    CAB_LET_GO(kLeft);
    CAB_FRAMES(3);
    EXPECT_EQ(PedalCalls(L), 1) << "and the let go sent no pedal either";
}

TEST_F(CompanionModTest, ADriveJoystickHeldInsideTheDeadzoneLeavesCruiseControlExactlyAsItWasAndNeverCallsItsSetter) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "cruiseOn = true"));
    SetGameTime(10000);
    ASSERT_EQ(CruiseState(L), 1.0);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 11.0, 1.5));
    CAB_FRAMES(10);
    ASSERT_TRUE(Holds(L, kLeft));
    EXPECT_EQ(CruiseState(L), 1.0) << "cruise control is still on while the stick is held inside the deadzone";
    CAB_LET_GO(kLeft);
    CAB_FRAMES(10);
    EXPECT_EQ(CruiseState(L), 1.0) << "and after the let go";
    EXPECT_EQ(Number(L, "#StubDrive.cruiseCalls"), 0) << "nobody called the setter";
}

TEST_F(CompanionModTest, TiltingTheDriveJoystickBeyondTheDeadzoneCancelsCruiseControlOnlyThroughTheGamesOwnPedalRule) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "cruiseOn = true"));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, 11.0));
    CAB_FRAMES(5);
    EXPECT_EQ(CruiseState(L), 0.0) << "the game turned cruise control off for the accelerator input, as it does for its own pedals";
    EXPECT_EQ(CruiseCallsByAnyoneButTheGame(L), 0) << "the Drive Joystick never called the setter itself";
    CAB_LET_GO(kLeft);
    CAB_FRAMES(5);
    EXPECT_EQ(CruiseCallsByAnyoneButTheGame(L), 0);
}

TEST_F(CompanionModTest, TheGameDrawingTheStickTiltedFromTheVehiclesSpeedIsNotTakenForTheHandsTilt) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_FRAMES(2);
    ASSERT_TRUE(Holds(L, kLeft));
    ClearPedalCalls(L);
    ASSERT_EQ(RunLuauChunk(L, "setRotation(getParent(driveStick), 0, 0, math.rad(8))", "=speedDashboardTilts"), 0);
    CAB_FRAMES(5);
    EXPECT_EQ(PedalCalls(L), 0) << "the stick the game tilted with the speed moved no pedal";
    ASSERT_EQ(RunLuauChunk(L, "setRotation(getParent(driveStick), 0, 0, math.rad(-8))", "=speedDashboardTiltsBack"), 0);
    CAB_FRAMES(5);
    EXPECT_EQ(PedalCalls(L), 0);
}

TEST_F(CompanionModTest, VrCabControlsDiagnosticsReportsTheDriveAxisValueWhileHeldAsForwardPositiveTiltAndTheSignedPedal) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 11.0, 11.0));
    CAB_FRAMES(3);
    std::string reply = CabControlsDiagnostics(L);
    EXPECT_TRUE(Contains(reply, "steering tilt 11.0 deg, sent -0.50; drive tilt 11.0 deg, sent 0.50")) << reply;

    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 11.0, -11.0));
    CAB_FRAMES(3);
    reply = CabControlsDiagnostics(L);
    EXPECT_TRUE(Contains(reply, "drive tilt -11.0 deg, sent -0.50")) << reply;
}

TEST_F(CompanionModTest, AVehicleWhoseBrakePedalInputIsMissingStillSteersWithTheDriveJoystickAndSaysWhyItCannotDrive) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
    ASSERT_EQ(RunLuauChunk(L, "cab.vehicle.setBrakePedalInput = nil", "=removeTheBrake"), 0);
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 11.0, 11.0));
    CAB_FRAMES(5);
    EXPECT_TRUE(Holds(L, kLeft)) << "the stick is taken for steering";
    EXPECT_NEAR(LastSteering(L), -0.5, 1e-4);
    EXPECT_EQ(PedalCalls(L), 0) << "no pedal is sent";
    EXPECT_TRUE(Contains(CabControlsDiagnostics(L), "(drive not usable: driving is not supported (the vehicle's setBrakePedalInput:"))
        << CabControlsDiagnostics(L);

    ASSERT_EQ(RunLuauChunk(L, "cab.vehicle:setAccelerationPedalInput(0.66)", "=pedalWhileHeld"), 0);
    EXPECT_EQ(PedalCallsWithValue(L, 0.66), 1) << "and the player's pedals still work";
}

TEST_F(CompanionModTest, APedalInputRaisingThreeUpdatesInARowEndsTheHoldAndGivesThePedalsBackToTheGame) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, 11.0));
    CAB_FRAMES(2);
    ASSERT_TRUE(Holds(L, kLeft));
    ASSERT_EQ(RunLuauChunk(L, "StubSteer.pedalsRaise = true", "=breakThePedals"), 0);
    CAB_FRAMES(5);
    EXPECT_FALSE(Holds(L, kLeft));

    ASSERT_EQ(RunLuauChunk(L, "StubSteer.pedalsRaise = false", "=fixThePedals"), 0);
    ClearPedalCalls(L);
    ASSERT_EQ(RunLuauChunk(L, "cab.vehicle:setAccelerationPedalInput(0.66)", "=pedalAfter"), 0);
    EXPECT_EQ(PedalCallsWithValue(L, 0.66), 1) << "the game's own accelerator returned";
}
