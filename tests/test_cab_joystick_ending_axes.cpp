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

TEST_F(CompanionModTest, ATwoAxisJoystickKeepsHoldingWhileOneAxisImplementIsDetachedAndEndsWhenNoAxisIsLeft) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartAxesMod(L, bridge, kTwoImplements));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAbout(L, "stick", 0.0, 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", 10.0, 10.0));
    CAB_FRAMES(3);
    ASSERT_TRUE(Holds(L, kRight));
    ASSERT_GT(CallsTo(L, "second", 1), 0) << "the roll axis reached the second implement";
    ASSERT_GT(CallsTo(L, "loader", kArm), 0) << "the pitch axis reached the loader";

    const int secondCalls = CallsTo(L, "second", 1);
    const int armCalls = CallsTo(L, "loader", kArm);
    ASSERT_EQ(RunLuauChunk(L, "StubCyl.detach(cab.vehicle, second)", "=detachSecond"), 0);
    CAB_FRAMES(5);
    EXPECT_TRUE(Holds(L, kRight)) << "the hold goes on with the axis that is left";
    EXPECT_EQ(CallsTo(L, "second", 1), secondCalls) << "nothing was sent to the detached implement";
    EXPECT_EQ(CallsTo(L, "loader", kArm), armCalls + 5) << "the pitch axis went on";
    EXPECT_EQ(CountLogLines("let go of the AXIS_FRONTLOADER_TOOL axis of the Cab Joystick: the implement that owns the moving tool was detached; nothing sent"), 1);
    EXPECT_EQ(CountLogLines("let go of the Cab Joystick"), 0) << "the hold itself did not end";

    const int callsBefore = CallCount(L);
    ASSERT_EQ(RunLuauChunk(L, "loader.spec_cylindered.movingTools[1].isActive = false", "=armInactive"), 0);
    CAB_FRAMES(1);
    EXPECT_FALSE(Holds(L, kRight)) << "no axis is left";
    EXPECT_EQ(CallCount(L), callsBefore + 1) << "one neutral, to the arm";
    EXPECT_EQ(LastValueTo(L, "loader", kArm), 0.0);
    EXPECT_EQ(CountLogLines("let go of the Cab Joystick: the moving tool can no longer be moved (the moving tool is not active); neutral sent"), 1);
}

TEST_F(CompanionModTest, ATwoAxisJoystickWhoseOneToolGoesInactiveReleasesThatAxisWithNeutralAndHoldsTheOther) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartAxesMod(L, bridge, "StubCyl.gimbalCab({})\n"));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAbout(L, "stick", 0.0, 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", 10.0, 10.0));
    CAB_FRAMES(3);
    ASSERT_TRUE(Holds(L, kRight));

    const int armCalls = CallsTo(L, "loader", kArm);
    const int bucketCalls = CallsTo(L, "loader", kBucket);
    ASSERT_EQ(RunLuauChunk(L, "loader.spec_cylindered.movingTools[2].isActive = false", "=bucketInactive"), 0);
    CAB_FRAMES(5);
    EXPECT_TRUE(Holds(L, kRight));
    EXPECT_EQ(CallsTo(L, "loader", kBucket), bucketCalls + 1) << "one neutral to the bucket and nothing more";
    EXPECT_EQ(LastValueTo(L, "loader", kBucket), 0.0);
    EXPECT_EQ(CallsTo(L, "loader", kArm), armCalls + 5);
    EXPECT_EQ(CountLogLines("let go of the AXIS_FRONTLOADER_TOOL axis of the Cab Joystick: the moving tool can no longer be moved (the moving tool is not active); neutral sent"), 1);
}
