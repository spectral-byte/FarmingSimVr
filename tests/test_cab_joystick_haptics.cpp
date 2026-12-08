#include "cab_joystick_test_support.h"
#include <string>

namespace {

using namespace cab_joystick_test;

constexpr int kArm = 1;

std::string LoaderWithRotationLimits(double startRad, const std::string& tool = "1") {
    return LoaderCab() + "StubCyl.setLimits(loader.spec_cylindered.movingTools[" + tool + "], { rotMin = 0.0, rotMax = 0.5, curRot = " +
           std::to_string(startRad) + ", rotSpeed = 0.002 })\n";
}

void StartMod(lua_State* L, fs25vr::VRBridge& bridge, const std::string& scene) {
    ASSERT_NO_FATAL_FAILURE(StartCabControlsMod(L, bridge, scene));
}

size_t PulsesTo(const FakeTrackedHeadset& headset, int hand) {
    size_t count = 0;
    for (const auto& pulse : headset.HapticPulses()) {
        if (pulse.hand == hand) ++count;
    }
    return count;
}

}

TEST_F(CompanionModTest, GrabbingAJoystickGivesOneShortPulseInTheGrabbingHandAndLettingGoGivesNone) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, LoaderWithRotationLimits(0.25)));
    SetGameTime(10000);

    CAB_BRING_HAND(kRight, SwungAboutX(L, "armStick", 0.0));
    EXPECT_EQ(headset.HapticPulses().size(), 0u) << "reaching the joystick is silent";
    headset.SetHandInputs(kRight, Grip(1.0f));
    CAB_FRAMES(1);
    ASSERT_TRUE(Holds(L, kRight));
    ASSERT_EQ(headset.HapticPulses().size(), 1u) << "one pulse when the hand takes hold";
    EXPECT_EQ(headset.HapticPulses()[0].hand, static_cast<int>(kRight)) << "in the hand that grabbed";
    EXPECT_GT(headset.HapticPulses()[0].amplitude, 0.0f);

    CAB_FRAMES(5);
    EXPECT_EQ(headset.HapticPulses().size(), 1u) << "holding is silent";
    CAB_LET_GO(kRight);
    CAB_FRAMES(3);
    EXPECT_FALSE(Holds(L, kRight));
    EXPECT_EQ(headset.HapticPulses().size(), 1u) << "letting go gives no pulse";
}

TEST_F(CompanionModTest, ASqueezeThatTakesNoJoystickGivesNoPulse) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, LoaderWithRotationLimits(0.25)));
    SetGameTime(10000);

    CAB_GRAB(kRight, (Point{ 0.9, 1.3, 0.1 }));
    CAB_FRAMES(3);
    EXPECT_FALSE(Holds(L, kRight));
    EXPECT_EQ(headset.HapticPulses().size(), 0u);
}

TEST_F(CompanionModTest, TheMovingToolReachingItsEndStopGivesOneFirmerPulseAndStayingThereGivesNoMore) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, LoaderWithRotationLimits(0.25)));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    ASSERT_EQ(headset.HapticPulses().size(), 1u);
    const float grabAmplitude = headset.HapticPulses()[0].amplitude;
    const auto grabDuration = headset.HapticPulses()[0].duration;

    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 20.0));
    CAB_FRAMES(4);
    EXPECT_EQ(headset.HapticPulses().size(), 1u) << "no pulse on the way to the stop";
    EXPECT_LT(Number(L, "loader.spec_cylindered.movingTools[1].curRot[1]"), 0.5);

    CAB_FRAMES(20);
    ASSERT_EQ(Number(L, "loader.spec_cylindered.movingTools[1].curRot[1]"), 0.5) << "the arm is at its stop";
    ASSERT_EQ(headset.HapticPulses().size(), 2u) << "one pulse when it gets there";
    EXPECT_EQ(headset.HapticPulses()[1].hand, static_cast<int>(kRight));
    EXPECT_GT(headset.HapticPulses()[1].amplitude, grabAmplitude) << "firmer than the pulse of the grab";
    EXPECT_GT(headset.HapticPulses()[1].duration, grabDuration);

    CAB_FRAMES(30);
    EXPECT_EQ(headset.HapticPulses().size(), 2u) << "pushing on against the stop is silent";
    CAB_LET_GO(kRight);
    CAB_FRAMES(3);
    EXPECT_EQ(headset.HapticPulses().size(), 2u) << "letting go at the stop is silent";
}

TEST_F(CompanionModTest, TheEndStopPulsesAgainOnlyAfterTheToolHasLeftTheStopAndReachedAStopAgain) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, LoaderWithRotationLimits(0.25)));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 20.0));
    CAB_FRAMES(30);
    ASSERT_EQ(headset.HapticPulses().size(), 2u);

    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 0.0));
    CAB_FRAMES(5);
    EXPECT_EQ(headset.HapticPulses().size(), 2u) << "easing off while at the stop is silent";
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 20.0));
    CAB_FRAMES(10);
    EXPECT_EQ(headset.HapticPulses().size(), 2u) << "the tool never left the stop, so pushing again is silent";

    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", -20.0));
    CAB_FRAMES(4);
    ASSERT_LT(Number(L, "loader.spec_cylindered.movingTools[1].curRot[1]"), 0.5) << "the tool has left the stop";
    EXPECT_EQ(headset.HapticPulses().size(), 2u) << "leaving the stop is silent";
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 20.0));
    CAB_FRAMES(30);
    EXPECT_EQ(headset.HapticPulses().size(), 3u) << "back at the stop it pulses once more";
}

TEST_F(CompanionModTest, AToolAlreadyAtItsStopWhenGrabbedGivesOnlyTheGrabPulseUntilItHasLeftAndReturned) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, LoaderWithRotationLimits(0.5)));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 20.0));
    CAB_FRAMES(10);
    EXPECT_EQ(headset.HapticPulses().size(), 1u) << "only the grab: the tool was at its stop from the start";

    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", -20.0));
    CAB_FRAMES(5);
    ASSERT_LT(Number(L, "loader.spec_cylindered.movingTools[1].curRot[1]"), 0.5);
    EXPECT_EQ(headset.HapticPulses().size(), 1u);
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 20.0));
    CAB_FRAMES(30);
    EXPECT_EQ(headset.HapticPulses().size(), 2u);
}

TEST_F(CompanionModTest, ATranslatingToolReachingItsEndStopPulsesToo) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, LoaderCab() +
        "StubCyl.setLimits(loader.spec_cylindered.movingTools[1], { transMin = 0.0, transMax = 1.5, curTrans = 0.5, transSpeed = 0.002 })\n"));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    ASSERT_EQ(headset.HapticPulses().size(), 1u);
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 20.0));
    CAB_FRAMES(40);
    ASSERT_EQ(Number(L, "loader.spec_cylindered.movingTools[1].curTrans[3]"), 1.5);
    EXPECT_EQ(headset.HapticPulses().size(), 2u);
}

TEST_F(CompanionModTest, OnlyTheHandDrivingAToolFeelsItsEndStop) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, LoaderWithRotationLimits(0.25) +
        "StubCyl.setLimits(loader.spec_cylindered.movingTools[2], { rotMin = 0.0, rotMax = 0.5, curRot = 0.25, rotSpeed = 0.002 })\n"));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    CAB_GRAB(kLeft, SwungAboutX(L, "toolStick", 0.0));
    ASSERT_TRUE(Holds(L, kRight));
    ASSERT_TRUE(Holds(L, kLeft));
    ASSERT_EQ(PulsesTo(headset, kRight), 1u);
    ASSERT_EQ(PulsesTo(headset, kLeft), 1u);

    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 20.0));
    CAB_FRAMES(30);
    EXPECT_EQ(PulsesTo(headset, kRight), 2u) << "the hand on the arm joystick feels the arm reach its stop";
    EXPECT_EQ(PulsesTo(headset, kLeft), 1u) << "the hand on the bucket joystick does not";
}

TEST_F(CompanionModTest, AToolWithoutKnownLimitsGivesNoEndStopPulse) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, LoaderCab()));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 20.0));
    CAB_FRAMES(30);
    EXPECT_EQ(headset.HapticPulses().size(), 1u);
    EXPECT_GT(CallsTo(L, "loader", kArm), 0);
}
