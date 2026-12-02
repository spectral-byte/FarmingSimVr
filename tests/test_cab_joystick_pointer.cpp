#include "cab_joystick_test_support.h"
#include <string>

namespace {

using namespace cab_joystick_test;

void StartMod(lua_State* L, fs25vr::VRBridge& bridge) {
    ASSERT_NO_FATAL_FAILURE(StartCabControlsMod(L, bridge));
}

std::string PointerHand(lua_State* L) { return EvalLua(L, "VRCompanion:getPointerHand()"); }
std::string PointerRay(lua_State* L) { return EvalLua(L, "VRCompanion:getPointerRay()"); }

}

TEST_F(CompanionModTest, AHandThatGrabsAJoystickStopsBeingThePointerHandAndItsPointerRayDisappears) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    CAB_BRING_HAND(kRight, SwungAboutX(L, "armStick", 0.0));
    ASSERT_EQ(PointerHand(L), "1") << "the only hand in use points";
    ASSERT_NE(PointerRay(L), "nil") << "and casts a Pointer Ray";

    headset.SetHandInputs(kRight, Grip(1.0f));
    CAB_FRAMES(1);
    ASSERT_TRUE(Holds(L, kRight)) << "the grab took";

    EXPECT_EQ(PointerHand(L), "nil") << "a hand holding a Cab Joystick does not point";
    EXPECT_EQ(PointerRay(L), "nil") << "and casts no Pointer Ray";
}

TEST_F(CompanionModTest, AHandHoldingAJoystickNeverBecomesThePointerHandHoweverItMovesAndStaysInUse) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    ASSERT_TRUE(Holds(L, kRight));
    for (int step = 1; step <= 6; ++step) {
        CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 3.0 * step));
        EXPECT_EQ(PointerHand(L), "nil") << "tilting the joystick, step " << step;
        EXPECT_EQ(PointerRay(L), "nil") << "tilting the joystick, step " << step;
    }

    AdvanceGameTime(5000);
    CAB_FRAMES(3);
    EXPECT_EQ(EvalLua(L, "VRCompanion:isHandInUse(1)"), "true") << "a hand holding a joystick is still in use";
    EXPECT_EQ(PointerHand(L), "nil");
}

TEST_F(CompanionModTest, TheOtherHandIsThePointerHandWhileOneHoldsAJoystickAndBothPointAgainOnceLetGo) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    CAB_BRING_HAND(kRight, SwungAboutX(L, "armStick", 0.0));
    CAB_BRING_HAND(kLeft, (Point{ 0.9, 1.3, 0.1 }));
    ASSERT_EQ(PointerHand(L), "1") << "the first hand in use keeps pointing while the other wakes up";

    headset.SetHandInputs(kRight, Grip(1.0f));
    CAB_FRAMES(1);
    ASSERT_TRUE(Holds(L, kRight));
    EXPECT_EQ(PointerHand(L), "0") << "the free hand points";
    EXPECT_NE(PointerRay(L), "nil");

    CAB_LET_GO(kRight);
    EXPECT_FALSE(Holds(L, kRight));
    CAB_MOVE_HAND_TO(kRight, (Point{ 0.0, 1.25, 0.2 }));
    EXPECT_NE(PointerHand(L), "nil") << "a hand that has let go can point again";
}
