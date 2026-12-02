#include "cab_joystick_test_support.h"
#include <string>

namespace {

using namespace cab_joystick_test;

constexpr int kArm = 1;
constexpr int kBucket = 2;

void StartMod(lua_State* L, fs25vr::VRBridge& bridge, const std::string& scene = LoaderCab(),
              const StartOptions& options = StartOptions()) {
    ASSERT_NO_FATAL_FAILURE(StartCabControlsMod(L, bridge, scene, options));
}

}

TEST_F(CompanionModTest, EitherHandTakesHoldOfAJoystickWhenItsGripIsSqueezedInsideTheGrabZone) {
    for (uint32_t hand : { kLeft, kRight }) {
        FakeTrackedHeadset headset;
        fs25vr::VRBridge bridge(headset.manager, nullptr);
        ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
        SetGameTime(10000);

        EXPECT_FALSE(Holds(L, hand));
        CAB_BRING_HAND(hand, SwungAboutX(L, "armStick", 0.0));
        EXPECT_FALSE(Holds(L, hand)) << "a hand at the joystick does not hold it before the grip is squeezed";
        headset.SetHandInputs(hand, Grip(1.0f));
        CAB_FRAMES(1);
        EXPECT_TRUE(Holds(L, hand)) << "hand " << hand;
        EXPECT_FALSE(Holds(L, 1 - hand));
        EXPECT_EQ(EvalLua(L, "tostring(VRCompanion:isCabJoystickHeld())"), "true");
        lua_close(L);
        L = luaL_newstate();
        luaL_openlibs(L);
        lua_pushcclosure(L, &MockPrint, "print", 0);
        lua_setglobal(L, "print");
    }
}

TEST_F(CompanionModTest, ASqueezeWithTheHandOutsideTheGrabZoneTakesNothingAndSaysHowFarAwayTheHandWas) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    const Point pivot = PivotOf(L, "armStick");
    CAB_GRAB(kRight, (Point{ pivot.x, pivot.y + 0.40, pivot.z }));
    CAB_MOVE_HAND_TO(kRight, (Point{ pivot.x, pivot.y + 0.40, pivot.z + 0.10 }));
    CAB_FRAMES(3);

    EXPECT_FALSE(Holds(L, kRight));
    EXPECT_EQ(CallCount(L), 0);
    EXPECT_EQ(CountLogLines("Cab Controls: right grip squeezed, Cab Joystick not taken: "), 1);
    EXPECT_EQ(CountLogLines("m from the nearest Cab Joystick"), 1);
}

TEST_F(CompanionModTest, EveryGripSqueezeAtAJoystickIsLoggedAsTaken) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kLeft, SwungAboutX(L, "armStick", 0.0));
    EXPECT_EQ(CountLogLines("Cab Controls: left grip squeezed, Cab Joystick taken"), 1);
}

TEST_F(CompanionModTest, AGripAlreadySqueezedWhenTheHandArrivesAtTheJoystickDoesNotTakeHoldOfIt) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    headset.SetHandInputs(kRight, Grip(1.0f));
    CAB_MOVE_HAND_TO(kRight, (Point{ 0.0, 1.2, 0.2 }));
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 0.0));
    CAB_FRAMES(5);
    EXPECT_FALSE(Holds(L, kRight));
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 15.0));
    EXPECT_EQ(CallCount(L), 0);

    CAB_LET_GO(kRight);
    headset.SetHandInputs(kRight, Grip(1.0f));
    CAB_FRAMES(1);
    EXPECT_TRUE(Holds(L, kRight)) << "a grip squeezed afresh takes hold";
}

TEST_F(CompanionModTest, AHandThatHasNotMovedForAWhileIsNotInUseAndDoesNotTakeAJoystick) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    CAB_BRING_HAND(kRight, SwungAboutX(L, "armStick", 0.0));
    AdvanceGameTime(5000);
    headset.SetHandInputs(kRight, Grip(1.0f));
    CAB_FRAMES(1);
    EXPECT_FALSE(Holds(L, kRight));
    EXPECT_EQ(CountLogLines("not in use"), 1);
}

TEST_F(CompanionModTest, WhenTwoJoysticksAreInReachTheNearestOneIsTaken) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, LoaderCab() + "setTranslation(toolStick, 0.42, 1.0, 0.45)\n"));
    SetGameTime(10000);

    CAB_GRAB(kRight, (Point{ 0.39, 1.12, 0.45 }));
    CAB_MOVE_HAND_TO(kRight, (Point{ 0.39, 1.12, 0.45 + 0.05 }));
    CAB_FRAMES(2);
    EXPECT_GT(CallsTo(L, "loader", kBucket), 0) << "the bucket joystick is nearer";
    EXPECT_EQ(CallsTo(L, "loader", kArm), 0);
}

TEST_F(CompanionModTest, EachHandHoldsAJoystickOfItsOwnAtTheSameTimeAndMovesItsOwnTool) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    CAB_GRAB(kLeft, SwungAboutX(L, "toolStick", 0.0));
    ASSERT_TRUE(Holds(L, kRight));
    ASSERT_TRUE(Holds(L, kLeft));

    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 10.0));
    CAB_MOVE_HAND_TO(kLeft, SwungAboutX(L, "toolStick", -10.0));
    CAB_FRAMES(2);
    EXPECT_NEAR(LastValueTo(L, "loader", kArm), 0.4444, 0.02);
    EXPECT_NEAR(LastValueTo(L, "loader", kBucket), -0.4444, 0.02);

    CAB_LET_GO(kRight);
    EXPECT_FALSE(Holds(L, kRight));
    EXPECT_TRUE(Holds(L, kLeft)) << "letting go of one does not let go of the other";
    EXPECT_EQ(LastValueTo(L, "loader", kArm), 0.0);
    const int bucketCalls = CallsTo(L, "loader", kBucket);
    CAB_FRAMES(3);
    EXPECT_EQ(CallsTo(L, "loader", kBucket), bucketCalls + 3);
}

TEST_F(CompanionModTest, AJoystickOneHandHoldsCannotBeTakenByTheOtherHand) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    CAB_GRAB(kLeft, SwungAboutX(L, "armStick", 5.0));
    EXPECT_TRUE(Holds(L, kRight));
    EXPECT_FALSE(Holds(L, kLeft));
}

TEST_F(CompanionModTest, AHandThatIsHoldingTheSteeringWheelDoesNotTakeAJoystickAtTheSamePlace) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    StartOptions options;
    options.extraStubs = "";
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, LoaderCab(), options));
    ASSERT_EQ(RunLuauChunk(L, StubChunk("steering_vehicle"), "=steeringVehicle"), 0);
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        StubSteer.install()
        StubSteer.equip(cab.vehicle, { parent = cab.parent })
        local x, y, z = StubSteer.rimPoint(cab.vehicle, 0.18, 0.0, 0.10)
        setTranslation(armStick, x, y, z)
    )luau", "=wheelAtTheJoystick"), 0);
    SetGameTime(10000);

    CAB_GRAB(kRight, wheel_grab_test::RimPoint(L, 0.18, 0.0));
    EXPECT_EQ(EvalLua(L, "tostring(VRCompanion:isHandHoldingSteeringWheel(1))"), "true");
    EXPECT_FALSE(Holds(L, kRight));
}
