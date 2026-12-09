#include "cab_joystick_test_support.h"
#include <string>

namespace {

using namespace cab_joystick_test;

constexpr int kArm = 1;
constexpr int kBucket = 2;

void StartMod(lua_State* L, fs25vr::VRBridge& bridge, const std::string& scene = LoaderCab()) {
    ASSERT_NO_FATAL_FAILURE(StartCabControlsMod(L, bridge, scene));
}

}

TEST_F(CompanionModTest, SqueezingTheGripWithTheHandAtTheJoystickAndTiltingItForwardSendsAProportionalAnalogValueToTheLoadersArm) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    ASSERT_TRUE(Holds(L, kRight));
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 10.0));
    CAB_FRAMES(2);

    EXPECT_NEAR(LastValueTo(L, "loader", kArm), 0.4444, 0.02) << "10 degrees is 8 degrees past the 2 degree deadzone of the 18 that are left to full deflection";
    EXPECT_EQ(RunLuauChunk(L, R"luau(
        for index, call in ipairs(StubCyl.calls) do
            assert(call.vehicle == loader, "call " .. index .. " went to the cab, not the implement that owns the tool")
            assert(call.action == "AXIS_FRONTLOADER_ARM", "call " .. index .. " named another action: " .. tostring(call.action))
            assert(call.analog == true, "call " .. index .. " was not analog")
            assert(not call.mouse, "call " .. index .. " was a mouse input")
        end
    )luau", "=callShape"), 0);
    EXPECT_EQ(CallsTo(L, "loader", kBucket), 0) << "the bucket tool was left alone";
}

TEST_F(CompanionModTest, TiltingTheHandBackSendsANegativeValueAndASwingPastFullDeflectionIsHeldAtOne) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kLeft, SwungAboutX(L, "armStick", 0.0));
    CAB_MOVE_HAND_TO(kLeft, SwungAboutX(L, "armStick", -5.0));
    EXPECT_NEAR(LastValueTo(L, "loader", kArm), -0.1667, 0.02);
    CAB_MOVE_HAND_TO(kLeft, SwungAboutX(L, "armStick", 45.0));
    EXPECT_NEAR(LastValueTo(L, "loader", kArm), 1.0, 1e-6);
    CAB_MOVE_HAND_TO(kLeft, SwungAboutX(L, "armStick", -45.0));
    EXPECT_NEAR(LastValueTo(L, "loader", kArm), -1.0, 1e-6);
}

TEST_F(CompanionModTest, TheValueIsSentEveryUpdateWhileTheJoystickIsHeldEvenWithTheHandStill) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 8.0));
    const int before = CallsTo(L, "loader", kArm);
    CAB_FRAMES(10);
    EXPECT_EQ(CallsTo(L, "loader", kArm), before + 10);
}

TEST_F(CompanionModTest, TheTiltIsMeasuredFromWhereTheHandWasWhenTheGripWasSqueezedSoAGrabOffCentreStartsAtNeutral) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 12.0));
    CAB_FRAMES(2);
    EXPECT_NEAR(LastValueTo(L, "loader", kArm), 0.0, 0.01);
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 22.0));
    EXPECT_NEAR(LastValueTo(L, "loader", kArm), 0.4444, 0.02);
}

TEST_F(CompanionModTest, LettingGoOfTheGripSendsNeutralOnceAndNothingAfterThat) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    EXPECT_EQ(CallCount(L), 0) << "nothing is sent before a grab";
    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 15.0));
    ASSERT_GT(LastValueTo(L, "loader", kArm), 0.4);

    CAB_LET_GO(kRight);
    EXPECT_FALSE(Holds(L, kRight));
    EXPECT_EQ(LastValueTo(L, "loader", kArm), 0.0) << "the last value sent is neutral";
    const int afterRelease = CallCount(L);
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", -15.0));
    CAB_FRAMES(20);
    EXPECT_EQ(CallCount(L), afterRelease) << "nothing is sent once the joystick is let go";
    EXPECT_EQ(Number(L, "(function() local n = 0; for _, c in ipairs(StubCyl.calls) do if c.value == 0 then n = n + 1 end end; return n end)()"), 1.0)
        << "exactly one neutral";
}

TEST_F(CompanionModTest, ASwingAboutTheOtherAxisOfTheJoystickMovesNothingWhenOnlyForwardAndBackIsMapped) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAboutZ(L, "armStick", 20.0));
    CAB_FRAMES(2);
    EXPECT_NEAR(LastValueTo(L, "loader", kArm), 0.0, 0.01);
}

TEST_F(CompanionModTest, ADashboardWhoseRangeRunsTheOtherWayMapsAForwardTiltToTheSignThatMovesTheNodeTheSameWay) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, LoaderCab("minRotDeg = 20, maxRotDeg = -20")));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 10.0));
    EXPECT_NEAR(LastValueTo(L, "loader", kArm), -0.4444, 0.02);
}

TEST_F(CompanionModTest, TheNodeTheGameTiltsFollowsTheHandsSwingAsTheSameFractionOfItsRange) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 20.0));
    CAB_FRAMES(60);
    EXPECT_NEAR(Number(L, "select(1, getRotation(armStick))"), Rad(20.0), Rad(1.5)) << "the joystick node is tilted as far as the hand";
}

TEST_F(CompanionModTest, TheValueSentUndoesTheToolsInvertedAxisAndTheGamesArmSensitivityToMoveItAsFarAsTheHand) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, LoaderCab("invertAxis = true")));
    ASSERT_EQ(RunLuauChunk(L, "g_gameSettings.values.vehicleArmSensitivity = 2", "=sensitivity"), 0);
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 10.0));
    EXPECT_NEAR(LastValueTo(L, "loader", kArm), -0.2222, 0.02) << "the value the game turns into the deflection";
    EXPECT_NEAR(Number(L, "loader.spec_cylindered.movingTools[1].move"), 0.4444, 0.02) << "the tool's move is as far as the hand";
}

TEST_F(CompanionModTest, ATiltAboutZMovesAJoystickWhoseDashboardRotatesAboutZ) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, LoaderCab("rotAxis = 3")));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutZ(L, "armStick", 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAboutZ(L, "armStick", 10.0));
    EXPECT_NEAR(LastValueTo(L, "loader", kArm), 0.4444, 0.02);
}
