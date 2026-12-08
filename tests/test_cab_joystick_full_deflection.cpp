#include "cab_joystick_drive_support.h"
#include "cab_joystick_skid_steer_support.h"
#include <string>

namespace {

using namespace cab_joystick_test;

constexpr int kArm = 1;
constexpr int kTool = 2;

bool Contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }


}

TEST_F(CompanionModTest, ALoaderStickReachesFullInputAtTheRangeTheGameDrawsItNotAtTheSharedFullDeflection) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartSkidSteerMod(L, bridge, "hands = 'none'"));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "stick", 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "stick", 8.5));
    EXPECT_NEAR(LastValueTo(L, "cab.vehicle", kArm), 0.5, 0.01) << "half way from the deadzone to the drawn 15 degrees";
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "stick", 15.0));
    EXPECT_NEAR(LastValueTo(L, "cab.vehicle", kArm), 1.0, 1e-4) << "full at the drawn range, not at 20 degrees";
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "stick", 25.0));
    EXPECT_NEAR(LastValueTo(L, "cab.vehicle", kArm), 1.0, 1e-4);
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "stick", -15.0));
    EXPECT_NEAR(LastValueTo(L, "cab.vehicle", kArm), -1.0, 1e-4);
}

TEST_F(CompanionModTest, ASmallerFullDeflectionSettingThanTheDrawnRangeCapsTheAngleOfFullInput) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartSkidSteerMod(L, bridge, "hands = 'none'"));
    SetGameTime(10000);
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrCabControlsFullDeflection', '10')", "=fullDeflection"), 0);

    CAB_GRAB(kRight, SwungAboutX(L, "stick", 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "stick", 6.0));
    EXPECT_NEAR(LastValueTo(L, "cab.vehicle", kArm), 0.5, 0.01) << "half way from the deadzone to the setting's 10 degrees";
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "stick", 10.0));
    EXPECT_NEAR(LastValueTo(L, "cab.vehicle", kArm), 1.0, 1e-4);
}

TEST_F(CompanionModTest, ADeadzoneAsWideAsTheDrawnRangeStillLeavesOneDegreeOfTravelBeforeFullInput) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartSkidSteerMod(L, bridge, "hands = 'none', rangeDegrees = 5"));
    SetGameTime(10000);
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrCabControlsDeadzone', '7')", "=deadzone"), 0);

    CAB_GRAB(kRight, SwungAboutX(L, "stick", 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "stick", 6.0));
    EXPECT_EQ(LastValueTo(L, "cab.vehicle", kArm), 0.0) << "inside the deadzone";
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "stick", 7.5));
    EXPECT_NEAR(LastValueTo(L, "cab.vehicle", kArm), 0.5, 0.01) << "the ramp is one degree long, from 7 to 8";
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "stick", 8.0));
    EXPECT_NEAR(LastValueTo(L, "cab.vehicle", kArm), 1.0, 1e-4);
}

TEST_F(CompanionModTest, EachAxisOfATwoAxisStickUsesItsOwnDrawnRangeAndAFullDeflectionSettingBeyondItIsNotUsed) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartSkidSteerMod(L, bridge, "hands = 'none'"));
    SetGameTime(10000);
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrCabControlsFullDeflection', '60')", "=fullDeflection"), 0);

    CAB_GRAB(kRight, SwungAboutX(L, "stick", 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "stick", 15.0));
    EXPECT_NEAR(LastValueTo(L, "cab.vehicle", kArm), 1.0, 1e-4) << "60 degrees is a cap, not a target";
    EXPECT_NEAR(LastValueTo(L, "cab.vehicle", kTool), 0.0, 1e-4);
}

TEST_F(CompanionModTest, AStickWhoseDashboardHasNoReadableRangeKeepsTheSharedFullDeflection) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartSkidSteerMod(L, bridge, "hands = 'none'"));
    SetGameTime(10000);
    ASSERT_EQ(RunLuauChunk(L, "armDashboard.minRot, armDashboard.maxRot = nil, nil", "=noRange"), 0);

    CAB_FRAMES(2);
    CAB_GRAB(kRight, SwungAboutX(L, "stick", 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "stick", 11.0));
    EXPECT_NEAR(LastValueTo(L, "cab.vehicle", kArm), 0.5, 0.01) << "an assumed range does not set the angle of full input";
}

TEST_F(CompanionModTest, TheDriveJoysticksDriveAxisReachesFullInputAtTheEightDegreesTheGameDrawsItWhileSteeringKeepsTheSharedSetting) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "driveRangeDegrees = 8"));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    ASSERT_TRUE(Holds(L, kLeft));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, 5.0));
    ClearPedalCalls(L);
    CAB_FRAMES(3);
    EXPECT_NEAR(LastPedalValue(L, "accelerate"), 0.5, 1e-4) << "half way from the deadzone to the drawn 8 degrees";
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, 8.0));
    CAB_FRAMES(2);
    EXPECT_NEAR(LastPedalValue(L, "accelerate"), 1.0, 1e-4);
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, -8.0));
    CAB_FRAMES(2);
    EXPECT_NEAR(LastPedalValue(L, "brake"), 1.0, 1e-4);

    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 11.0, 0.0));
    CAB_FRAMES(40);
    EXPECT_NEAR(LastSteering(L), -0.5, 1e-4) << "the steering axis still reaches full lock at the shared 20 degrees";
}

TEST_F(CompanionModTest, TheDiagnosticsShowEachAxisEffectiveFullDeflectionAndTheDriveJoysticksDrawnRange) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "driveRangeDegrees = 8"));
    SetGameTime(10000);
    CAB_FRAMES(2);

    const std::string text = CabControlsDiagnostics(L);
    EXPECT_TRUE(Contains(text, "axis AXIS_FRONTLOADER_ARM, tilts about X, range -0.26 to 0.26 rad, owner the vehicle, tool 1, full input at 15.0 degrees")) << text;
    EXPECT_TRUE(Contains(text, "steering full input at 20.0 degrees")) << text;
    EXPECT_TRUE(Contains(text, "drive full input at 8.0 degrees")) << text;
}
