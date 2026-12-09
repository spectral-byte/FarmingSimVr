#include "cab_joystick_drive_support.h"
#include <string>

namespace {

using namespace cab_joystick_test;

bool Contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

size_t PulsesTo(const FakeTrackedHeadset& headset, int hand) {
    size_t count = 0;
    for (const auto& pulse : headset.HapticPulses()) {
        if (pulse.hand == hand) ++count;
    }
    return count;
}

}

TEST_F(CompanionModTest, ASqueezeWithTheHandAtTheDriveJoysticksGrabPointTakesHoldAndOneAtItsPivotDoesNot) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
    SetGameTime(10000);

    s_capturedLogs.clear();
    CAB_GRAB(kLeft, PivotOf(L, "driveStick"));
    CAB_FRAMES(3);
    EXPECT_FALSE(Holds(L, kLeft)) << "a squeeze at the pivot took hold";
    EXPECT_EQ(CountLogLines("Drive Joystick not taken: 0.43 m from the nearest Drive Joystick, reach is 0.18 m"), 1);
    CAB_LET_GO(kLeft);

    s_capturedLogs.clear();
    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_FRAMES(3);
    EXPECT_TRUE(Holds(L, kLeft)) << "a squeeze at the grab point did not take hold";
    EXPECT_EQ(CountLogLines("grip squeezed, Drive Joystick taken (0.00 m from the joystick)"), 1);
    EXPECT_EQ(EvalLua(L, "tostring(VRCompanion:isCabJoystickHeld())"), "true");
}

TEST_F(CompanionModTest, TiltingTheDriveJoystickToEitherSideSteersNothingInTheDeadzoneThenGrowsEvenlyToFullLockAtFullDeflection) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    ASSERT_TRUE(Holds(L, kLeft));

    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 1.0));
    CAB_FRAMES(3);
    EXPECT_EQ(SteeringCalls(L), 0) << "inside the deadzone no steering is sent at all";
    EXPECT_EQ(DriveStickAngle(L), 0.0) << "and the stick the game draws stays centred";
    ASSERT_EQ(RunLuauChunk(L, "StubSteer.gamepad(cab.vehicle, 0.66)", "=gamepadInTheDeadzone"), 0);
    EXPECT_EQ(SteeringCallsWithValue(L, 0.66), 0) << "gamepad steering still loses inside the deadzone";
    ClearSteeringCalls(L);

    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 11.0));
    CAB_FRAMES(40);
    EXPECT_NEAR(LastSteering(L), -0.5, 1e-4) << "half way from the deadzone to full deflection steers half";
    EXPECT_NEAR(DriveStickAngle(L), 0.5 * Rad(10.0), 0.005) << "the stick the game draws followed the hand's side";

    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, -11.0));
    CAB_FRAMES(60);
    EXPECT_NEAR(LastSteering(L), 0.5, 1e-4) << "the other side steers the other way";
    EXPECT_NEAR(DriveStickAngle(L), -0.5 * Rad(10.0), 0.005);

    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 20.0));
    CAB_FRAMES(60);
    EXPECT_NEAR(LastSteering(L), -1.0, 1e-4) << "full deflection is full lock";
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 35.0));
    CAB_FRAMES(5);
    EXPECT_NEAR(LastSteering(L), -1.0, 1e-4) << "tilting further steers no more";
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, -20.0));
    CAB_FRAMES(60);
    EXPECT_NEAR(LastSteering(L), 1.0, 1e-4);
    EXPECT_NEAR(DriveStickAngle(L), -Rad(10.0), 0.005) << "the stick the game draws is at its stop";
}

TEST_F(CompanionModTest, SteeringReachingFullLockOfTheDriveJoystickGivesOneFirmerPulseEachTimeItArrivesAndNoneWhileItStaysThere) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    ASSERT_EQ(PulsesTo(headset, kLeft), 1u) << "the grab's own pulse";
    const float grabAmplitude = headset.HapticPulses()[0].amplitude;
    const auto grabDuration = headset.HapticPulses()[0].duration;

    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 15.0));
    CAB_FRAMES(5);
    EXPECT_EQ(PulsesTo(headset, kLeft), 1u) << "no pulse on the way to full lock";

    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 25.0));
    CAB_FRAMES(5);
    ASSERT_EQ(PulsesTo(headset, kLeft), 2u) << "one pulse when steering reaches full lock";
    EXPECT_GT(headset.HapticPulses()[1].amplitude, grabAmplitude) << "firmer than the grab's";
    EXPECT_GT(headset.HapticPulses()[1].duration, grabDuration);

    CAB_FRAMES(30);
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 30.0));
    CAB_FRAMES(10);
    EXPECT_EQ(PulsesTo(headset, kLeft), 2u) << "staying at full lock is silent";

    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 5.0));
    CAB_FRAMES(5);
    EXPECT_EQ(PulsesTo(headset, kLeft), 2u) << "leaving full lock is silent";
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 25.0));
    CAB_FRAMES(5);
    EXPECT_EQ(PulsesTo(headset, kLeft), 3u) << "arriving again gives another";

    CAB_LET_GO(kLeft);
    CAB_FRAMES(3);
    EXPECT_EQ(PulsesTo(headset, kLeft), 3u) << "letting go is silent";
}

TEST_F(CompanionModTest, WhileTheDriveJoystickIsHeldGamepadAndKeyboardSteeringLoseAndAfterTheLetGoTheGamesOwnSteeringReturns) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
    SetGameTime(10000);

    ASSERT_EQ(RunLuauChunk(L, "StubSteer.gamepad(cab.vehicle, 0.66)", "=gamepadBefore"), 0);
    ASSERT_EQ(SteeringCallsWithValue(L, 0.66), 1) << "with nothing held the gamepad steers";

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 11.0));
    CAB_FRAMES(3);
    ASSERT_TRUE(Holds(L, kLeft));
    ClearSteeringCalls(L);
    ASSERT_EQ(RunLuauChunk(L, "StubSteer.gamepad(cab.vehicle, 0.66)\nStubSteer.keyboard(cab.vehicle, 0.77)", "=devicesWhileHeld"), 0);
    EXPECT_EQ(SteeringCallsWithValue(L, 0.66), 0) << "the gamepad won over the hand";
    EXPECT_EQ(SteeringCallsWithValue(L, 0.77), 0) << "the keyboard won over the hand";

    CAB_LET_GO(kLeft);
    CAB_FRAMES(3);
    ASSERT_FALSE(Holds(L, kLeft));
    ClearSteeringCalls(L);
    ASSERT_EQ(RunLuauChunk(L, "StubSteer.gamepad(cab.vehicle, 0.66)", "=gamepadAfter"), 0);
    EXPECT_EQ(SteeringCallsWithValue(L, 0.66), 1) << "the game's own steering returned";
}

TEST_F(CompanionModTest, LettingGoOfTheDriveJoystickSendsSteeringZeroOnceAndThenStopsSending) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 11.0));
    CAB_FRAMES(3);
    ASSERT_NEAR(LastSteering(L), -0.5, 1e-4);

    s_capturedLogs.clear();
    ClearSteeringCalls(L);
    CAB_LET_GO(kLeft);
    EXPECT_FALSE(Holds(L, kLeft));
    EXPECT_EQ(SteeringCalls(L), 1) << "one call at the let go";
    EXPECT_EQ(LastSteering(L), 0.0) << "and it was a neutral";
    EXPECT_EQ(CountLogLines("hand let go of the Drive Joystick: the grip was let go; neutral sent"), 1);

    CAB_FRAMES(20);
    EXPECT_EQ(SteeringCalls(L), 1) << "nothing more was sent";
    EXPECT_TRUE(Contains(CabControlsDiagnostics(L), "last hold ended: the grip was let go")) << CabControlsDiagnostics(L);
}
