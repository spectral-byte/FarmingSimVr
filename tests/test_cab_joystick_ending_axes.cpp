#include "cab_joystick_axes_support.h"
#include <string>

namespace {

using namespace cab_joystick_test;

constexpr const char* kTwoImplements =
    "StubCyl.gimbalCab({})\n"
    "_G.second = StubCyl.addImplement(cab.vehicle, { jointIndex = 2, tools = { { axis = 'AXIS_FRONTLOADER_TOOL' } } })\n"
    "rollDashboard.attacherJointIndices = { 2 }\n"
    "StubCyl.registerEvents(cab.vehicle)\n";

}

#define HOLD_BOTH_AXES(scene) \
    do { \
        ASSERT_NO_FATAL_FAILURE(StartAxesMod(L, bridge, (scene))); \
        SetGameTime(10000); \
        CAB_GRAB(kRight, SwungAbout(L, "stick", 0.0, 0.0)); \
        CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", 10.0, 10.0)); \
        CAB_FRAMES(3); \
        ASSERT_TRUE(Holds(L, kRight)); \
    } while (0)

TEST_F(CompanionModTest, ATwoAxisJoystickWhoseOneImplementIsDetachedEndsTheWholeHoldWithNeutralOnlyWhereItCanBeReached) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    HOLD_BOTH_AXES(kTwoImplements);
    ASSERT_GT(CallsTo(L, "second", 1), 0) << "the roll axis reached the second implement";
    ASSERT_GT(CallsTo(L, "loader", kArm), 0) << "the pitch axis reached the loader";

    const int secondCalls = CallsTo(L, "second", 1);
    const int armCalls = CallsTo(L, "loader", kArm);
    ASSERT_EQ(RunLuauChunk(L, "StubCyl.detach(cab.vehicle, second)", "=detachSecond"), 0);
    CAB_FRAMES(5);
    EXPECT_FALSE(Holds(L, kRight)) << "the hand lets go and has to squeeze again";
    EXPECT_EQ(CallsTo(L, "second", 1), secondCalls) << "nothing was sent to the detached implement";
    EXPECT_EQ(CallsTo(L, "loader", kArm), armCalls + 1) << "one neutral to the arm and nothing more";
    EXPECT_EQ(LastValueTo(L, "loader", kArm), 0.0);
    EXPECT_EQ(Number(L, "second.spec_cylindered.movingTools[1].move"), 0.0) << "the game stopped the detached implement's tool when it detached it";
    EXPECT_EQ(CountLogLines("let go of the Cab Joystick: the implement that owns the moving tool was detached; "
                            "neutral sent to 1 of 2 axes, nothing sent to the rest (the implement is detached)"), 1);
    EXPECT_EQ(CountLogLines("axis of the Cab Joystick"), 0);
}

TEST_F(CompanionModTest, ATwoAxisJoystickWhoseOneToolGoesInactiveEndsTheWholeHoldWithNeutralOnBothAxes) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    HOLD_BOTH_AXES("StubCyl.gimbalCab({})\n");

    const int armCalls = CallsTo(L, "loader", kArm);
    const int bucketCalls = CallsTo(L, "loader", kBucket);
    ASSERT_EQ(RunLuauChunk(L, "loader.spec_cylindered.movingTools[2].isActive = false", "=bucketInactive"), 0);
    CAB_FRAMES(5);
    EXPECT_FALSE(Holds(L, kRight));
    EXPECT_EQ(CallsTo(L, "loader", kBucket), bucketCalls + 1) << "one neutral to the bucket and nothing more";
    EXPECT_EQ(CallsTo(L, "loader", kArm), armCalls + 1) << "and one to the arm, which the hand let go of as well";
    EXPECT_EQ(LastValueTo(L, "loader", kBucket), 0.0);
    EXPECT_EQ(LastValueTo(L, "loader", kArm), 0.0);
    EXPECT_EQ(CountLogLines("let go of the Cab Joystick: the moving tool can no longer be moved (the moving tool is not active); neutral sent"), 1);
    EXPECT_EQ(CountLogLines("axis of the Cab Joystick"), 0);
}

TEST_F(CompanionModTest, ATwoAxisJoystickWhoseControlGroupChangesEndsTheWholeHoldAndAFreshSqueezeIsNeededToTakeItAgain) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    HOLD_BOTH_AXES("StubCyl.gimbalCab({})\n");

    ASSERT_EQ(RunLuauChunk(L, "loader.spec_cylindered.movingTools[2].controlGroupIndex = 2; loader.spec_cylindered.currentControlGroupIndex = 1",
                           "=otherGroup"), 0);
    CAB_FRAMES(2);
    EXPECT_FALSE(Holds(L, kRight));
    EXPECT_EQ(CountLogLines("let go of the Cab Joystick: the control group was switched or Easy Arm Control was toggled"), 1);

    ASSERT_EQ(RunLuauChunk(L, "loader.spec_cylindered.movingTools[2].controlGroupIndex = 0", "=groupBack"), 0);
    CAB_FRAMES(3);
    EXPECT_FALSE(Holds(L, kRight)) << "the grip is still squeezed, which is not a press";
    CAB_LET_GO(kRight);
    CAB_GRAB(kRight, SwungAbout(L, "stick", 0.0, 0.0));
    EXPECT_TRUE(Holds(L, kRight));
}
