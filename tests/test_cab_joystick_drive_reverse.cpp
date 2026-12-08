#include "cab_joystick_drive_support.h"
#include <string>

namespace {

using namespace cab_joystick_test;

bool Contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

}

TEST_F(CompanionModTest, WithManualDirectionChangeTiltingTheDriveJoystickForwardAcceleratesWhileForwardIsSelectedAndSelectsNothing) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "directionMode = 2"));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    ASSERT_TRUE(Holds(L, kLeft));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, 11.0));
    ClearPedalCalls(L);
    CAB_FRAMES(3);
    EXPECT_NEAR(LastPedalValue(L, "accelerate"), 0.5, 1e-4);
    EXPECT_EQ(PedalCallsNamed(L, "brake"), 0);
    EXPECT_EQ(AllDirectionEvents(L), 0) << "forward is already selected";
}

TEST_F(CompanionModTest, WithManualDirectionChangeTiltingBackWhileMovingForwardBrakesAndDoesNotSelectReverseYet) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "directionMode = 2, speed = 5"));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, -11.0));
    ClearPedalCalls(L);
    CAB_FRAMES(5);
    EXPECT_NEAR(LastPedalValue(L, "brake"), 0.5, 1e-4) << "back tilt brakes the machine to a stop";
    EXPECT_EQ(PedalCallsNamed(L, "accelerate"), 0) << "it does not accelerate backwards before reverse is selected";
    EXPECT_EQ(AllDirectionEvents(L), 0) << "reverse is not selected while the machine is still rolling";
    EXPECT_EQ(SelectedDirection(L), 1.0);
}

TEST_F(CompanionModTest, OnceStoppedTheBackTiltSelectsReverseThroughTheGamesDirectionEventOnceAndThenAcceleratesBackwards) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "directionMode = 2, speed = 5"));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, -11.0));
    CAB_FRAMES(5);
    ASSERT_EQ(AllDirectionEvents(L), 0);

    SetVehicleSpeed(L, 0.0);
    CAB_FRAMES(6);
    EXPECT_EQ(DirectionEvents(L, "TYPE_DIRECTION_CHANGE_NEG"), 1) << "reverse selected once";
    EXPECT_EQ(AllDirectionEvents(L), 1);
    EXPECT_EQ(SelectedDirection(L), -1.0);

    ClearPedalCalls(L);
    CAB_FRAMES(3);
    EXPECT_NEAR(LastPedalValue(L, "accelerate"), 0.5, 1e-4) << "with reverse selected the accelerator drives backwards";
    EXPECT_EQ(PedalCallsNamed(L, "brake"), 0);
    EXPECT_EQ(AllDirectionEvents(L), 1) << "and nothing more is selected";
    EXPECT_EQ(CruiseCallsByAnyoneButTheGame(L), 0) << "cruise control is never touched";

    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, 0.0));
    ClearPedalCalls(L);
    CAB_FRAMES(3);
    EXPECT_EQ(PedalCalls(L), 0) << "back inside the deadzone nothing is sent";
    EXPECT_EQ(AllDirectionEvents(L), 1);
}

TEST_F(CompanionModTest, WithReverseSelectedAForwardTiltBrakesToAStopSelectsForwardAndAccelerates) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "directionMode = 2, direction = -1, speed = 3"));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, 11.0));
    ClearPedalCalls(L);
    CAB_FRAMES(4);
    EXPECT_NEAR(LastPedalValue(L, "brake"), 0.5, 1e-4);
    EXPECT_EQ(PedalCallsNamed(L, "accelerate"), 0);
    EXPECT_EQ(AllDirectionEvents(L), 0);

    SetVehicleSpeed(L, 0.0);
    CAB_FRAMES(6);
    EXPECT_EQ(DirectionEvents(L, "TYPE_DIRECTION_CHANGE_POS"), 1);
    EXPECT_EQ(AllDirectionEvents(L), 1);
    EXPECT_EQ(SelectedDirection(L), 1.0);
    ClearPedalCalls(L);
    CAB_FRAMES(3);
    EXPECT_NEAR(LastPedalValue(L, "accelerate"), 0.5, 1e-4);
    EXPECT_EQ(PedalCallsNamed(L, "brake"), 0);
}

TEST_F(CompanionModTest, WithAutomaticDirectionChangeTheBackTiltStillOnlyBrakesAndTheGameReversesItselfSoNothingIsSelected) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "directionMode = 1"));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, -11.0));
    ClearPedalCalls(L);
    CAB_FRAMES(6);
    EXPECT_NEAR(LastPedalValue(L, "brake"), 0.5, 1e-4);
    EXPECT_EQ(PedalCallsNamed(L, "accelerate"), 0);
    EXPECT_EQ(AllDirectionEvents(L), 0);
    EXPECT_EQ(SelectedDirection(L), 1.0);
}

TEST_F(CompanionModTest, ADirectionEventThatNeverArrivesIsAskedForAgainOnlyAfterAHalfSecondWhileTheBrakeHolds) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "directionMode = 2, directionEventsLost = true"));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, -11.0));
    ClearPedalCalls(L);
    CAB_FRAMES(10);
    EXPECT_EQ(AllDirectionEvents(L), 1) << "one request, not one per update";
    EXPECT_GT(PedalCallsNamed(L, "brake"), 5) << "the brake holds meanwhile";
    EXPECT_EQ(PedalCallsNamed(L, "accelerate"), 0);

    CAB_FRAMES(40);
    EXPECT_EQ(AllDirectionEvents(L), 2) << "asked once more after half a second";
}

TEST_F(CompanionModTest, WithoutTheGamesDirectionEventTheBackTiltOnlyBrakesAndTheDiagnosticsSayWhy) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "directionMode = 2, noEventClass = true"));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, -11.0));
    ClearPedalCalls(L);
    CAB_FRAMES(5);
    EXPECT_NEAR(LastPedalValue(L, "brake"), 0.5, 1e-4);
    EXPECT_EQ(PedalCallsNamed(L, "accelerate"), 0);
    EXPECT_TRUE(Contains(CabControlsDiagnostics(L), "direction cannot be selected")) << CabControlsDiagnostics(L);
}

TEST_F(CompanionModTest, ADirectionEventThatRaisesThreeUpdatesInARowEndsTheHoldAndSaysSo) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "directionMode = 2"));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    ASSERT_EQ(RunLuauChunk(L, "StubDrive.eventsRaise = true", "=eventsRaise"), 0);
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, -11.0));
    CAB_FRAMES(6);
    EXPECT_FALSE(Holds(L, kLeft));
    EXPECT_GE(CountLogLines("Driving with the Drive Joystick disabled"), 1);
}

TEST_F(CompanionModTest, TheDiagnosticsWhileHoldingNameTheSelectedDirectionAndThePedalValuesBeingSent) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "directionMode = 2, speed = 5"));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, -11.0));
    CAB_FRAMES(4);
    std::string text = CabControlsDiagnostics(L);
    EXPECT_TRUE(Contains(text, "direction forward selected (manual direction change), accelerator 0.00, brake 0.50")) << text;

    SetVehicleSpeed(L, 0.0);
    CAB_FRAMES(8);
    text = CabControlsDiagnostics(L);
    EXPECT_TRUE(Contains(text, "direction reverse selected (manual direction change), accelerator 0.50, brake 0.00")) << text;
}

TEST_F(CompanionModTest, TheDiagnosticsNameAutomaticDirectionChangeWhenThatIsTheGameSetting) {
    {
        FakeTrackedHeadset headset;
        fs25vr::VRBridge bridge(headset.manager, nullptr);
        ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "directionMode = 1"));
        SetGameTime(10000);
        CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
        CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, 11.0));
        CAB_FRAMES(3);
        const std::string text = CabControlsDiagnostics(L);
        EXPECT_TRUE(Contains(text, "direction forward selected (automatic direction change), accelerator 0.50, brake 0.00")) << text;
    }
}
