#define CAB_JOYSTICK_PRE_FRAME_EXTRA_LUA "StubSteer.tick(16.667)"

#include "cab_joystick_test_support.h"
#include "input/virtual_gamepad.h"
#include <cstdio>
#include <string>

namespace {

using namespace cab_joystick_test;

constexpr int kArm = 1;
constexpr int kBucket = 2;
constexpr double kRimLift = 0.05;

std::string WheelAndLoaderScene(const std::string& loaderOptions = "") {
    return LoaderCab(loaderOptions) +
           "StubSteer.install()\n"
           "StubSteer.equip(cab.vehicle, { parent = cab.parent })\n"
           "VRCompanion.WHEEL_GRAB_PULL_AWAY_DISTANCE = 1000\n";
}

void StartMod(lua_State* L, fs25vr::VRBridge& bridge, const std::string& scene = WheelAndLoaderScene()) {
    static const std::string steeringStub = StubChunk("steering_vehicle");
    StartOptions options;
    options.extraStubs = steeringStub.c_str();
    ASSERT_NO_FATAL_FAILURE(StartCabControlsMod(L, bridge, scene, options));
}

Point OnTheRim(lua_State* L, double angle = 0.0, double lift = 0.0) {
    return wheel_grab_test::RimPoint(L, wheel_grab_test::kRimRadius, angle, lift);
}

void PutStickAt(lua_State* L, const char* stick, const Point& at) {
    char chunk[160];
    snprintf(chunk, sizeof(chunk), "setTranslation(%s, %f, %f, %f)", stick, at.x, at.y, at.z);
    ASSERT_EQ(RunLuauChunk(L, chunk, "=putStickAt"), 0);
}

bool WheelHeldBy(lua_State* L, uint32_t hand) {
    return EvalLua(L, "tostring(VRCompanion:isHandHoldingSteeringWheel(" + std::to_string(hand) + "))") == "true";
}

int SteeringCalls(lua_State* L) { return static_cast<int>(Number(L, "#StubSteer.calls")); }

class CabJoystickPadTest : public CompanionModTest {
protected:
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge{ headset.manager, nullptr };

    void StartWithPadOn() {
        ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
        ASSERT_EQ(RunLuauChunk(L, "runCommand('vrVirtualGamepad', 'on')", "=padOn"), 0);
        SetGameTime(10000);
    }

    WORD Buttons() {
        XINPUT_STATE state{};
        EXPECT_EQ(bridge.GetVirtualGamepad().GetState(3, &state), static_cast<DWORD>(ERROR_SUCCESS));
        return state.Gamepad.wButtons;
    }

    bool LeftGripOnPad() { return (Buttons() & XINPUT_GAMEPAD_LEFT_SHOULDER) != 0; }
    bool RightGripOnPad() { return (Buttons() & XINPUT_GAMEPAD_RIGHT_SHOULDER) != 0; }

    void SqueezeWithoutTheModSeeingItYet(uint32_t hand) {
        headset.SetHandInputs(hand, Grip(1.0f));
        cab_joystick_test::PreFrame(L, CAB_JOYSTICK_PRE_FRAME_EXTRA_LUA);
        AdvanceGameTime(16.667);
        headset.NextFrame();
    }

    void LetTheModSeeTheFrame() {
        ASSERT_EQ(RunLuauChunk(L, "VRCompanion:update(16.667)", "=update"), 0);
    }
};

}

TEST_F(CompanionModTest, AHandInsideTheRimRingAndAJoystickZoneGrabsTheJoystickWhenTheJoystickIsNearer) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    const Point stick = OnTheRim(L, 0.0, kRimLift);
    PutStickAt(L, "armStick", stick);
    CAB_GRAB(kRight, stick);

    EXPECT_TRUE(Holds(L, kRight));
    EXPECT_FALSE(WheelHeldBy(L, kRight)) << "a single squeeze takes one control";
    EXPECT_EQ(EvalLua(L, "tostring(VRCompanion:isSteeringWheelHeld())"), "false");
}

TEST_F(CompanionModTest, AHandInsideTheRimRingAndAJoystickZoneGrabsTheWheelWhenTheRimIsNearer) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    const Point rim = OnTheRim(L, 0.0);
    PutStickAt(L, "armStick", OnTheRim(L, 0.0, 0.10));
    CAB_GRAB(kRight, rim);

    EXPECT_TRUE(WheelHeldBy(L, kRight));
    EXPECT_FALSE(Holds(L, kRight)) << "a single squeeze takes one control";
}

TEST_F(CompanionModTest, TheLeftHandOnTheWheelAndTheRightHandOnAJoystickBothWorkAtTheSameTimeInEitherOrderOfGrabbing) {
    for (const bool wheelFirst : { true, false }) {
        FakeTrackedHeadset headset;
        fs25vr::VRBridge bridge(headset.manager, nullptr);
        ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
        SetGameTime(10000);

        if (wheelFirst) {
            CAB_GRAB(kLeft, OnTheRim(L, 0.0));
            CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
        } else {
            CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
            CAB_GRAB(kLeft, OnTheRim(L, 0.0));
        }
        ASSERT_TRUE(WheelHeldBy(L, kLeft)) << "wheel first: " << wheelFirst;
        ASSERT_TRUE(Holds(L, kRight)) << "wheel first: " << wheelFirst;
        EXPECT_FALSE(Holds(L, kLeft));
        EXPECT_FALSE(WheelHeldBy(L, kRight));

        const int steeringBefore = SteeringCalls(L);
        const int armBefore = CallsTo(L, "loader", kArm);
        for (int step = 1; step <= 4; ++step) {
            headset.SetHandPose(kLeft, wheel_grab_test::HandAtWorld(OnTheRim(L, 0.2 * step)));
            headset.SetHandPose(kRight, wheel_grab_test::HandAtWorld(SwungAboutX(L, "armStick", 5.0 * step)));
            CAB_FRAMES(1);
        }
        CAB_FRAMES(2);
        EXPECT_GT(SteeringCalls(L), steeringBefore) << "the wheel hand steers";
        EXPECT_GT(CallsTo(L, "loader", kArm), armBefore) << "the joystick hand moves the arm";
        EXPECT_NEAR(LastValueTo(L, "loader", kArm), 1.0, 0.02);

        CAB_LET_GO(kLeft);
        EXPECT_FALSE(WheelHeldBy(L, kLeft));
        EXPECT_TRUE(Holds(L, kRight)) << "letting go of the wheel does not let go of the joystick";
        CAB_LET_GO(kRight);
        EXPECT_FALSE(Holds(L, kRight));

        lua_close(L);
        L = luaL_newstate();
        luaL_openlibs(L);
        lua_pushcclosure(L, &MockPrint, "print", 0);
        lua_setglobal(L, "print");
    }
}

TEST_F(CompanionModTest, TwoHandsSqueezingInTheSameFrameOneAtTheRimAndOneAtAJoystickTakeOneControlEach) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    CAB_BRING_HAND(kRight, SwungAboutX(L, "armStick", 0.0));
    CAB_BRING_HAND(kLeft, OnTheRim(L, 0.0));
    headset.SetHandInputs(kRight, Grip(1.0f));
    headset.SetHandInputs(kLeft, Grip(1.0f));
    CAB_FRAMES(1);

    EXPECT_TRUE(WheelHeldBy(L, kLeft));
    EXPECT_FALSE(Holds(L, kLeft));
    EXPECT_TRUE(Holds(L, kRight));
    EXPECT_FALSE(WheelHeldBy(L, kRight));
}

TEST_F(CompanionModTest, AHandHoldingAJoystickDoesNotTakeTheWheelWhenItIsMovedToTheRimWithTheGripStillSqueezed) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    ASSERT_TRUE(Holds(L, kRight));
    CAB_MOVE_HAND_TO(kRight, OnTheRim(L, 0.0));
    CAB_FRAMES(3);
    EXPECT_FALSE(WheelHeldBy(L, kRight));
    EXPECT_EQ(EvalLua(L, "tostring(VRCompanion:isSteeringWheelHeld())"), "false");
}

TEST_F(CompanionModTest, AHandHoldingTheWheelDoesNotTakeAJoystickWhenItIsMovedToItWithTheGripStillSqueezed) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kLeft, OnTheRim(L, 0.0));
    ASSERT_TRUE(WheelHeldBy(L, kLeft));
    CAB_MOVE_HAND_TO(kLeft, SwungAboutX(L, "toolStick", 0.0));
    CAB_FRAMES(3);
    EXPECT_FALSE(Holds(L, kLeft));
    EXPECT_EQ(CallCount(L), 0);
}

TEST_F(CompanionModTest, WheelGrabTakesNoHandThatIsHoldingACabJoystickAndSaysSo) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    CAB_BRING_HAND(kRight, OnTheRim(L, 0.0));
    ASSERT_EQ(RunLuauChunk(L, "VRCompanion.isHandHoldingCabJoystick = function() return true end", "=holdsAJoystick"), 0);
    headset.SetHandInputs(kRight, Grip(1.0f));
    CAB_FRAMES(1);
    EXPECT_FALSE(WheelHeldBy(L, kRight));
    EXPECT_EQ(CountLogLines("Wheel Grab: right grip squeezed, Steering Wheel not taken: the hand holds a Cab Joystick"), 1);
}

TEST_F(CompanionModTest, TwoHandsHoldTheTwoJoysticksOfAForwarderStyleCabAndTheWheelIsLeftAlone) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kLeft, SwungAboutX(L, "toolStick", 0.0));
    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    ASSERT_TRUE(Holds(L, kLeft));
    ASSERT_TRUE(Holds(L, kRight));
    EXPECT_EQ(EvalLua(L, "tostring(VRCompanion:isSteeringWheelHeld())"), "false");

    CAB_MOVE_HAND_TO(kLeft, SwungAboutX(L, "toolStick", 10.0));
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", -10.0));
    CAB_FRAMES(2);
    EXPECT_GT(LastValueTo(L, "loader", kBucket), 0.3);
    EXPECT_LT(LastValueTo(L, "loader", kArm), -0.3);
    EXPECT_EQ(SteeringCalls(L), 0);

    CAB_LET_GO(kLeft);
    EXPECT_TRUE(Holds(L, kRight));
    EXPECT_EQ(LastValueTo(L, "loader", kBucket), 0.0);
    EXPECT_LT(LastValueTo(L, "loader", kArm), -0.3) << "the other hand keeps its input";
    CAB_LET_GO(kRight);
    EXPECT_FALSE(Holds(L, kRight));
}

TEST_F(CompanionModTest, AHandThatLetGoOfAJoystickAndSqueezesAtTheRimTakesTheWheelAndNotTheJoystick) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    ASSERT_TRUE(Holds(L, kRight));
    CAB_LET_GO(kRight);
    ASSERT_FALSE(Holds(L, kRight));
    CAB_GRAB(kRight, OnTheRim(L, 0.0));
    EXPECT_TRUE(WheelHeldBy(L, kRight));
    EXPECT_FALSE(Holds(L, kRight));
}

TEST_F(CompanionModTest, TheDiagnosticsSayWhichControlEachHandWouldTakeAndWhyWhenTheJoystickIsNearer) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    const Point stick = OnTheRim(L, 0.0, kRimLift);
    PutStickAt(L, "armStick", stick);
    CAB_BRING_HAND(kRight, stick);
    CAB_BRING_HAND(kLeft, SwungAboutX(L, "toolStick", 40.0, 0.60));

    const std::string text = EvalLua(L, "VRCompanion:getCabControlsDiagnostics()");
    EXPECT_NE(text.find("Right hand would take: Cab Joystick joystickArm ("), std::string::npos) << text;
    EXPECT_NE(text.find("nearer than the Steering Wheel"), std::string::npos) << text;
    EXPECT_NE(text.find("Left hand would take: nothing"), std::string::npos) << text;
    EXPECT_NE(text.find("Cab Joystick: the nearest is 0.60 m away, reach is 0.18 m"), std::string::npos) << text;
}

TEST_F(CompanionModTest, TheDiagnosticsSayTheWheelWouldBeTakenWhenTheRimIsNearer) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    PutStickAt(L, "armStick", OnTheRim(L, 0.0, 0.10));
    CAB_BRING_HAND(kLeft, OnTheRim(L, 0.0));

    const std::string text = EvalLua(L, "VRCompanion:getCabControlsDiagnostics()");
    EXPECT_NE(text.find("Left hand would take: the Steering Wheel ("), std::string::npos) << text;
    EXPECT_NE(text.find("nearer than the Cab Joystick"), std::string::npos) << text;
}

TEST_F(CompanionModTest, TheDiagnosticsSayWhatAHandThatHoldsAControlHolds) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kLeft, OnTheRim(L, 0.0));
    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));

    const std::string text = EvalLua(L, "VRCompanion:getCabControlsDiagnostics()");
    EXPECT_NE(text.find("Left hand would take: nothing (it holds the Steering Wheel)"), std::string::npos) << text;
    EXPECT_NE(text.find("Right hand would take: nothing (it holds a Cab Joystick)"), std::string::npos) << text;
}

TEST_F(CompanionModTest, TheDiagnosticsExplainWhyNoControlWouldBeTakenWhenTheVehicleHasNoWheelAndNoJoystickIsInReach) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, LoaderCab()));
    SetGameTime(10000);

    CAB_BRING_HAND(kRight, SwungAboutX(L, "armStick", 0.0, 0.50));
    const std::string text = EvalLua(L, "VRCompanion:getCabControlsDiagnostics()");
    EXPECT_NE(text.find("Right hand would take: nothing (the Steering Wheel: the vehicle has no Steering Wheel; Cab Joystick: the nearest is 0.50 m away, reach is 0.18 m)"),
              std::string::npos) << text;
}

TEST_F(CompanionModTest, ASqueezeAtTheRimWhereAJoystickIsNearerSaysSoInTheLog) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    const Point stick = OnTheRim(L, 0.0, kRimLift);
    PutStickAt(L, "armStick", stick);
    CAB_GRAB(kRight, stick);
    EXPECT_EQ(CountLogLines("Wheel Grab: right grip squeezed, Steering Wheel not taken: a Cab Joystick is nearer"), 1);
    EXPECT_EQ(CountLogLines("Cab Controls: right grip squeezed, Cab Joystick taken"), 1);
}

TEST_F(CabJoystickPadTest, NoGripPressReachesThePadWhenAJoystickIsGrabbedAndTheGripStaysReleasedWhileItIsHeld) {
    StartWithPadOn();
    ASSERT_FALSE(HasFatalFailure());

    CAB_BRING_HAND(kRight, SwungAboutX(L, "armStick", 0.0));
    SqueezeWithoutTheModSeeingItYet(kRight);
    EXPECT_FALSE(RightGripOnPad()) << "the squeeze that is about to grab is not a binding for even one frame";

    LetTheModSeeTheFrame();
    ASSERT_TRUE(Holds(L, kRight));
    EXPECT_FALSE(RightGripOnPad());
    CAB_FRAMES(5);
    EXPECT_FALSE(RightGripOnPad()) << "for as long as the joystick is held";

    CAB_LET_GO(kRight);
    EXPECT_FALSE(Holds(L, kRight));
    EXPECT_FALSE(RightGripOnPad());
}

TEST_F(CabJoystickPadTest, HoveringAJoystickWithTheGripReleasedReservesTheGripBeforeItIsSqueezed) {
    StartWithPadOn();
    ASSERT_FALSE(HasFatalFailure());

    CAB_BRING_HAND(kLeft, SwungAboutX(L, "toolStick", 0.0));
    EXPECT_NE(EvalLua(L, "runCommand('vrMotionControllerStatus')").find("left grip"), std::string::npos);
    SqueezeWithoutTheModSeeingItYet(kLeft);
    EXPECT_FALSE(LeftGripOnPad());
}

TEST_F(CabJoystickPadTest, AGripSqueezedBeforeTheHandReachesTheJoystickKeepsItsBindingUntilItIsLetGo) {
    StartWithPadOn();
    ASSERT_FALSE(HasFatalFailure());

    headset.SetHandInputs(kRight, Grip(1.0f));
    CAB_MOVE_HAND_TO(kRight, (Point{ 0.0, 1.2, 0.2 }));
    ASSERT_TRUE(RightGripOnPad());

    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 0.0));
    CAB_FRAMES(3);
    EXPECT_FALSE(Holds(L, kRight));
    EXPECT_TRUE(RightGripOnPad()) << "an already squeezed grip keeps its binding";

    headset.SetHandInputs(kRight, Grip(0.0f));
    CAB_FRAMES(1);
    EXPECT_FALSE(RightGripOnPad());
    SqueezeWithoutTheModSeeingItYet(kRight);
    EXPECT_FALSE(RightGripOnPad());
    LetTheModSeeTheFrame();
    EXPECT_TRUE(Holds(L, kRight)) << "squeezed afresh at the joystick it grabs";
    EXPECT_FALSE(RightGripOnPad());
}

TEST_F(CabJoystickPadTest, TheGripOfTheHandThatHoldsAJoystickIsReservedWhileTheOtherHandsGripStillReachesThePad) {
    StartWithPadOn();
    ASSERT_FALSE(HasFatalFailure());

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    ASSERT_TRUE(Holds(L, kRight));
    EXPECT_FALSE(RightGripOnPad());

    headset.SetHandInputs(kLeft, Grip(1.0f));
    CAB_FRAMES(1);
    EXPECT_TRUE(LeftGripOnPad()) << "the other hand, away from every control, keeps its grip";
    EXPECT_FALSE(RightGripOnPad());
}

TEST_F(CabJoystickPadTest, TheGripsOfAHandOnTheWheelAndAHandOnAJoystickAreBothReserved) {
    StartWithPadOn();
    ASSERT_FALSE(HasFatalFailure());

    CAB_GRAB(kLeft, OnTheRim(L, 0.0));
    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    ASSERT_TRUE(WheelHeldBy(L, kLeft));
    ASSERT_TRUE(Holds(L, kRight));
    CAB_FRAMES(3);
    EXPECT_FALSE(LeftGripOnPad());
    EXPECT_FALSE(RightGripOnPad());
}

TEST_F(CompanionModTest, AJoystickNearerThanTheRimIsTakenOnTheVeryUpdateCabControlsBecomesAvailable) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    const Point stick = OnTheRim(L, 0.0, kRimLift);
    PutStickAt(L, "armStick", stick);
    ASSERT_EQ(RunLuauChunk(L, "_G.entered = false; cab.vehicle.getIsEntered = function() return _G.entered end", "=notEntered"), 0);
    CAB_BRING_HAND(kRight, stick);
    CAB_FRAMES(2);
    ASSERT_FALSE(Holds(L, kRight));

    ASSERT_EQ(RunLuauChunk(L, "_G.entered = true", "=entered"), 0);
    headset.SetHandInputs(kRight, Grip(1.0f));
    CAB_FRAMES(1);

    EXPECT_TRUE(Holds(L, kRight)) << "the joystick was nearer than the rim";
    EXPECT_FALSE(WheelHeldBy(L, kRight));
}
