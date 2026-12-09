#include "wheel_grab_test_support.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <string>
#include <vector>

namespace {

using namespace wheel_grab_test;

void StartModWithoutConsole(lua_State* L, fs25vr::VRBridge& bridge, const std::string& scene = SteerableCab()) {
    StartOptions options;
    options.consoleStubs = false;
    options.noPullAway = true;
    ASSERT_NO_FATAL_FAILURE(StartWheelGrabMod(L, bridge, scene, options));
}

namespace core {

constexpr const char* kXmlStubs = R"luau(
    _G.savedXml = _G.savedXml or {}
    _G.getUserProfileAppPath = function() return "C:/mockAppPath/" end
    _G.createFolder = function() return true end
    _G.createXMLFile = function() return 1 end
    _G.setXMLFloat = function(file, key, value) _G.savedXml[key] = value end
    _G.setXMLBool = function(file, key, value) _G.savedXml[key] = value end
    _G.setXMLString = function(file, key, value) _G.savedXml[key] = value end
    _G.saveXMLFile = function() return true end
    _G.delete = function() end
    _G.loadXMLFile = function() return 2 end
    _G.getXMLFloat = function(file, key) local v = _G.savedXml[key]; return type(v) == "number" and v or nil end
    _G.getXMLBool = function(file, key) local v = _G.savedXml[key]; if type(v) == "boolean" then return v end return nil end
    _G.getXMLString = function(file, key) local v = _G.savedXml[key]; return type(v) == "string" and v or nil end
)luau";

void StartMod(lua_State* L, fs25vr::VRBridge& bridge, const std::string& scene = SteerableCab(),
              const char* extraStubs = "") {
    StartOptions options;
    options.noPullAway = true;
    options.extraStubs = extraStubs;
    ASSERT_NO_FATAL_FAILURE(StartWheelGrabMod(L, bridge, scene, options));
}

TEST_F(CompanionModTest, TurningAHandHeldAtTheRimTurnsTheSteeringWheelByTheSameAngle) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    GRAB(kRight, RimPoint(L, kRimRadius, 0.5));
    for (int step = 1; step <= 6; ++step) {
        TURN_HAND_TO(kRight, 0.5 + 0.1 * step);
    }
    FRAMES(30);

    EXPECT_NEAR(WheelAngle(L), 0.6, 0.02) << "the Steering Wheel turned as far as the hand did";
    TURN_HAND_TO(kRight, 0.5 - 0.2);
    FRAMES(30);
    EXPECT_NEAR(WheelAngle(L), -0.2, 0.02) << "and back past where it started, in the other direction";
}

TEST_F(CompanionModTest, WheelGrabSteersTheVehicleAsAnAnalogWheelPeripheral) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    GRAB(kRight, RimPoint(L, kRimRadius, 0.5));
    TURN_HAND_TO(kRight, 0.5 + 0.5);
    FRAMES(5);

    EXPECT_GT(Number(L, "#StubSteer.calls"), 0.0) << "the vehicle was told to steer";
    EXPECT_EQ(RunLuauChunk(L, R"luau(
        for index, call in ipairs(StubSteer.calls) do
            assert(call.analog == true, "call " .. index .. " was not analog")
            assert(call.category == InputDevice.CATEGORY.WHEEL, "call " .. index .. " was not a Wheel Peripheral's")
            assert(math.abs(call.value) <= 1, "call " .. index .. " was beyond full lock")
        end
    )luau", "=callShape"), 0);
}

TEST_F(CompanionModTest, SqueezingTheGripOutsideTheRimRingDoesNothingToSteering) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    struct Spot { double radius, lift; const char* where; };
    for (const Spot& spot : { Spot{ 0.40, 0.0, "beyond the rim" }, Spot{ 0.04, 0.0, "on the hub" },
                              Spot{ 0.18, 0.25, "well in front of the Steering Wheel's plane" } }) {
        GRAB(kRight, RimPoint(L, spot.radius, 0.5, spot.lift));
        for (int step = 1; step <= 4; ++step) {
            headset.SetHandPose(kRight, HandAtWorld(RimPoint(L, spot.radius, 0.5 + 0.2 * step, spot.lift)));
            FRAMES(2);
        }
        headset.SetHandInputs(kRight, Grip(0.0f));
        FRAMES(2);
        EXPECT_EQ(EvalLua(L, "#StubSteer.calls"), "0") << "a grip squeezed " << spot.where << " steered";
        EXPECT_NEAR(WheelAngle(L), 0.0, 1e-6) << "a grip squeezed " << spot.where << " turned the Steering Wheel";
    }
}

TEST_F(CompanionModTest, AHandGrippingTheRimTenCentimetresFromTheNodesPlaneStillTakesTheSteeringWheel) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    for (double lift : { 0.11, -0.11 }) {
        GRAB(kRight, RimPoint(L, 0.18, 0.5, lift));
        EXPECT_EQ(EvalLua(L, "tostring(VRCompanion:isHandHoldingSteeringWheel(1))"), "true") << "a grip " << lift << " m from the plane";
        headset.SetHandInputs(kRight, Grip(0.0f));
        FRAMES(2);
    }
}

TEST_F(CompanionModTest, EveryGripSqueezeIsLoggedWithWhereTheHandWasAndWhetherItTookTheSteeringWheel) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    GRAB(kRight, RimPoint(L, 0.40, 0.5));
    headset.SetHandInputs(kRight, Grip(0.0f));
    FRAMES(2);
    EXPECT_EQ(CountLogLines("Wheel Grab: right grip squeezed, Steering Wheel not taken: "), 1) << "the miss is logged once";
    EXPECT_EQ(CountLogLines("m from the axis"), 1) << "with how far from the axis and the plane the hand was";

    GRAB(kRight, RimPoint(L, 0.18, 0.5));
    EXPECT_EQ(CountLogLines("Wheel Grab: right grip squeezed, Steering Wheel taken"), 1) << "the grab is logged once";
    FRAMES(10);
    EXPECT_EQ(CountLogLines("grip squeezed"), 2) << "holding on adds no more lines";
}

TEST_F(CompanionModTest, TurningStartsFromTheSteeringWheelsActualAngleSoGrabbingNeverJumpsIt) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, SteerableCab("rotatedTime = 0.5, steeringDuration = 100")));
    SetGameTime(10000);
    const double start = 0.5 * 3.0 * 3.14159265358979;

    GRAB(kRight, RimPoint(L, kRimRadius, 1.0));
    FRAMES(20);
    EXPECT_NEAR(WheelAngle(L), start, 0.02) << "the Steering Wheel stayed where it was when the hand took hold";

    TURN_HAND_TO(kRight, 1.0 + 0.3);
    FRAMES(150);
    EXPECT_NEAR(WheelAngle(L), start + 0.3, 0.02) << "turning the hand turned the Steering Wheel on from its own angle";
}

TEST_F(CompanionModTest, TheSteeringWheelStopsDeadAtFullLockAndTurnsBackAtOnce) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, SteerableCab("rotationDeg = 120")));
    SetGameTime(10000);
    const double fullLock = 120.0 * 3.14159265358979 / 180.0;

    GRAB(kRight, RimPoint(L, kRimRadius, 0.0));
    for (int step = 1; step <= 15; ++step) {
        TURN_HAND_TO(kRight, 0.2 * step);
    }
    FRAMES(30);
    EXPECT_NEAR(WheelAngle(L), fullLock, 0.01) << "the Steering Wheel stopped at full lock";
    EXPECT_NEAR(Number(L, "StubSteer.calls[#StubSteer.calls].value"), -1.0, 1e-6)
        << "at full lock the vehicle was told to steer all the way";

    for (int step = 1; step <= 3; ++step) {
        TURN_HAND_TO(kRight, 3.0 - 0.1 * step);
    }
    FRAMES(30);
    EXPECT_NEAR(WheelAngle(L), fullLock - 0.3, 0.02) << "turning back from the stop moved the Steering Wheel straight away";

    for (int step = 1; step <= 40; ++step) {
        TURN_HAND_TO(kRight, 2.7 - 0.2 * step);
    }
    FRAMES(30);
    EXPECT_NEAR(WheelAngle(L), -fullLock, 0.01) << "and the Steering Wheel stops at full lock the other way too";
    EXPECT_NEAR(Number(L, "StubSteer.calls[#StubSteer.calls].value"), 1.0, 1e-6);
}

TEST_F(CompanionModTest, LettingGoOfTheGripStopsSteeringAndTheGameCentresTheSteeringWheel) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    GRAB(kRight, RimPoint(L, kRimRadius, 0.0));
    for (int step = 1; step <= 5; ++step) {
        TURN_HAND_TO(kRight, 0.2 * step);
    }
    FRAMES(20);
    ASSERT_NEAR(WheelAngle(L), 1.0, 0.02);

    headset.SetHandInputs(kRight, Grip(0.0f));
    FRAMES(1);
    const std::string callsAtRelease = EvalLua(L, "#StubSteer.calls");
    TURN_HAND_TO(kRight, 2.0);
    FRAMES(60);
    EXPECT_EQ(EvalLua(L, "#StubSteer.calls"), callsAtRelease) << "nothing was sent after the grip was let go";
    EXPECT_NEAR(WheelAngle(L), 0.0, 0.01) << "the game's own steering back centred the Steering Wheel";
}

TEST_F(CompanionModTest, TheGripGrabsAtTheMenuBackThresholdAndKeepsHoldingUntilItIsAlmostOpen) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    BRING_HAND(kRight, RimPoint(L, kRimRadius, 0.0));
    headset.SetHandInputs(kRight, Grip(0.5f));
    FRAMES(2);
    TURN_HAND_TO(kRight, 0.4);
    FRAMES(10);
    EXPECT_EQ(EvalLua(L, "#StubSteer.calls"), "0") << "a grip at 0.5 did not take the Steering Wheel";

    TURN_HAND_TO(kRight, 0.0);
    headset.SetHandInputs(kRight, Grip(0.7f));
    FRAMES(2);
    headset.SetHandInputs(kRight, Grip(0.4f));
    FRAMES(2);
    TURN_HAND_TO(kRight, 0.4);
    FRAMES(30);
    EXPECT_NEAR(WheelAngle(L), 0.4, 0.02) << "a grip eased to 0.4 still held the Steering Wheel";

    headset.SetHandInputs(kRight, Grip(0.35f));
    FRAMES(1);
    const std::string callsAtRelease = EvalLua(L, "#StubSteer.calls");
    TURN_HAND_TO(kRight, 1.0);
    FRAMES(5);
    EXPECT_EQ(EvalLua(L, "#StubSteer.calls"), callsAtRelease) << "below 0.4 the Steering Wheel was let go";
}

TEST_F(CompanionModTest, AGripAlreadySqueezedWhenTheHandReachesTheRingDoesNotGrab) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    BRING_HAND(kRight, RimPoint(L, 0.5, 0.0));
    headset.SetHandInputs(kRight, Grip(1.0f));
    FRAMES(2);
    for (int step = 1; step <= 5; ++step) {
        headset.SetHandPose(kRight, HandAtWorld(RimPoint(L, 0.5 - 0.06 * step, 0.0)));
        FRAMES(2);
    }
    TURN_HAND_TO(kRight, 0.5);
    FRAMES(10);
    EXPECT_EQ(EvalLua(L, "#StubSteer.calls"), "0") << "a fist swept through the ring did not take the Steering Wheel";
}

TEST_F(CompanionModTest, ThereIsNoWheelGrabInAVehicleWithoutASteeringWheelAndTheLogSaysWhyOnce) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, SteerableCab("noWheel = true")));
    SetGameTime(10000);

    TRY_TO_STEER(kRight);
    TRY_TO_STEER(kLeft);
    EXPECT_EQ(EvalLua(L, "#StubSteer.calls"), "0") << "a vehicle with no Steering Wheel was steered";
    EXPECT_EQ(CountLogLines("Wheel Grab: unavailable (the vehicle has no Steering Wheel)"), 1) << "said once, not every frame";
}

TEST_F(CompanionModTest, ThereIsNoWheelGrabInAnOutsideCameraOrFromAPassengerSeatButItComesBackInTheCab) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    ASSERT_EQ(RunLuauChunk(L, "StubSteer.changeCamera(cab.vehicle, { isInside = false })", "=outsideCamera"), 0);
    TRY_TO_STEER(kRight);
    EXPECT_EQ(EvalLua(L, "#StubSteer.calls"), "0") << "steered from an Outside Camera";

    ASSERT_EQ(RunLuauChunk(L, "StubSteer.changeCamera(cab.vehicle, { isInside = true, isPassengerCamera = true })", "=passengerCamera"), 0);
    TRY_TO_STEER(kRight);
    EXPECT_EQ(EvalLua(L, "#StubSteer.calls"), "0") << "steered from a passenger camera";

    ASSERT_EQ(RunLuauChunk(L, "StubSteer.changeCamera(cab.vehicle, cab.cam)", "=cabCamera"), 0);
    TRY_TO_STEER(kRight);
    EXPECT_GT(Number(L, "#StubSteer.calls"), 0.0) << "back in the cab camera the Steering Wheel can be held again";
}

TEST_F(CompanionModTest, ThereIsNoWheelGrabOnFoot) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, SteerableCab() + "StubScene.onFoot({})\n"));
    SetGameTime(10000);

    TRY_TO_STEER(kRight);
    EXPECT_EQ(EvalLua(L, "#StubSteer.calls"), "0");
}

TEST_F(CompanionModTest, ThereIsNoWheelGrabWhileTheVehicleCouldNotBeSteeredFromTheKeyboard) {
    for (const char* option : { "powered = false", "controlAllowed = false" }) {
        s_capturedLogs.clear();
        lua_close(L);
        L = luaL_newstate();
        luaL_openlibs(L);
        lua_pushcclosure(L, &MockPrint, "print", 0);
        lua_setglobal(L, "print");
        FakeTrackedHeadset headset;
        fs25vr::VRBridge bridge(headset.manager, nullptr);
        ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, SteerableCab(option)));
        SetGameTime(10000);

        TRY_TO_STEER(kRight);
        EXPECT_EQ(EvalLua(L, "#StubSteer.calls"), "0") << "steered with " << option;
    }
}

TEST_F(CompanionModTest, VrWheelGrabSwitchesWheelGrabOffOnItsOwnAndBackOn) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);
    EXPECT_NE(EvalLua(L, "runCommand('vrWheelGrab')").find("Wheel Grab is on"), std::string::npos) << "Wheel Grab starts on";

    EXPECT_NE(EvalLua(L, "runCommand('vrWheelGrab', 'off')").find("set to: off"), std::string::npos);
    TRY_TO_STEER(kRight);
    EXPECT_EQ(EvalLua(L, "#StubSteer.calls"), "0") << "steered with vrWheelGrab off";
    EXPECT_EQ(EvalLua(L, "VRCompanion.motionControllersEnabled"), "true") << "the Motion Controllers stay on";

    EXPECT_NE(EvalLua(L, "runCommand('vrWheelGrab', 'on')").find("set to: on"), std::string::npos);
    TRY_TO_STEER(kRight);
    EXPECT_GT(Number(L, "#StubSteer.calls"), 0.0) << "and back on";

    EXPECT_NE(EvalLua(L, "runCommand('vrWheelGrab', 'maybe')").find("Usage"), std::string::npos);
}

TEST_F(CompanionModTest, ThereIsNoWheelGrabWithMotionControllersOff) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrMotionControllers', 'off')", "=off"), 0);

    TRY_TO_STEER(kRight);
    EXPECT_EQ(EvalLua(L, "#StubSteer.calls"), "0");
}

TEST_F(CompanionModTest, SwitchingWheelGrabOrMotionControllersOffLetsGoOfTheSteeringWheelAndItIsNotHeldAgainBySwitchingOnAgain) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    for (const char* setting : { "vrWheelGrab", "vrMotionControllers" }) {
        GRAB(kRight, RimPoint(L, kRimRadius, 0.0));
        TURN_HAND_TO(kRight, 0.2);
        FRAMES(3);
        ASSERT_EQ(RunLuauChunk(L, (std::string("runCommand('") + setting + "', 'off')").c_str(), "=off"), 0);
        FRAMES(2);
        const std::string callsWhenOff = EvalLua(L, "#StubSteer.calls");
        TURN_HAND_TO(kRight, 0.6);
        FRAMES(5);
        EXPECT_EQ(EvalLua(L, "#StubSteer.calls"), callsWhenOff) << "steering went on after " << setting << " off";

        ASSERT_EQ(RunLuauChunk(L, (std::string("runCommand('") + setting + "', 'on')").c_str(), "=on"), 0);
        FRAMES(3);
        TURN_HAND_TO(kRight, 1.0);
        FRAMES(5);
        EXPECT_EQ(EvalLua(L, "#StubSteer.calls"), callsWhenOff) << setting << " on took hold of the Steering Wheel again";
        headset.SetHandInputs(kRight, Grip(0.0f));
        FRAMES(30);
    }
}

TEST_F(CompanionModTest, VrWheelGrabIsSavedAcrossSessions) {
    std::string saved;
    {
        FakeTrackedHeadset headset;
        fs25vr::VRBridge bridge(headset.manager, nullptr);
        ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, SteerableCab(), kXmlStubs));
        EXPECT_EQ(EvalLua(L, "VRCompanion.wheelGrabEnabled"), "true");
        ASSERT_EQ(RunLuauChunk(L, "runCommand('vrWheelGrab', 'off')", "=off"), 0);
        saved = EvalLua(L, "savedXml['vrSettings.wheelGrab']");
    }
    ASSERT_EQ(saved, "false") << "the setting is written to the settings file";

    lua_close(L);
    L = luaL_newstate();
    luaL_openlibs(L);
    lua_pushcclosure(L, &MockPrint, "print", 0);
    lua_setglobal(L, "print");
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_TRUE(bridge.Inject(L));
    ASSERT_EQ(LoadCompanionModChecked(L), 0);
    ASSERT_EQ(RunLuauChunk(L, StubChunk("console"), "=consoleStubs"), 0);
    ASSERT_EQ(RunLuauChunk(L, kXmlStubs, "=xmlStubs"), 0);
    ASSERT_EQ(RunLuauChunk(L, "savedXml['vrSettings.wheelGrab'] = false; VRCompanion:loadMap('x')", "=loadMapAgain"), 0);
    EXPECT_EQ(EvalLua(L, "VRCompanion.wheelGrabEnabled"), "false");

    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrWheelGrab', 'on')", "=on"), 0);
    EXPECT_EQ(EvalLua(L, "savedXml['vrSettings.wheelGrab']"), "true");
}

TEST_F(CompanionModTest, VrWheelGrabDiagnosticsLogsTheSteeringWheelEachHandsDistanceToTheRingTheGrabAndTheSteeringSent) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, SteerableCab("rotationDeg = 120")));
    SetGameTime(10000);

    BRING_HAND(kLeft, RimPoint(L, 0.5, 2.0));
    GRAB(kRight, RimPoint(L, kRimRadius, 0.0));
    for (int step = 1; step <= 15; ++step) {
        TURN_HAND_TO(kRight, 0.2 * step);
    }
    FRAMES(5);
    s_capturedLogs.clear();
    const std::string reply = EvalLua(L, "runCommand('vrWheelGrabDiagnostics')");

    for (const char* expected : { "Steering Wheel: found", "Left hand: 0.25 m from the ring", "Right hand: inside the ring",
                                  "inside the ring, grip 1.00, holding", "steering sent: -1.00", "at full lock: yes" }) {
        EXPECT_NE(reply.find(expected), std::string::npos) << "missing from the reply: " << expected << "\n" << reply;
    }
    EXPECT_GT(CountLogLines("[FS25_VR] Wheel Grab"), 0) << "the game log got tagged lines";
    EXPECT_NE(EvalLua(L, "VRCompanion:getPointerDiagnostics()").find("Wheel Grab"), std::string::npos)
        << "the Pointer diagnostics carry it too";
}

TEST_F(CompanionModTest, DeletedSteeringWheelNodeDoesNotAbortMotionControllerUpdate) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);
    GRAB(kRight, RimPoint(L, kRimRadius, 0.0));
    ASSERT_EQ(EvalLua(L, "tostring(VRCompanion:isHandHoldingSteeringWheel(1))"), "true");

    ASSERT_EQ(RunLuauChunk(L, R"luau(
        local wheelNode = cab.vehicle.spec_drivable.steeringWheel.node
        local realGetParent = _G.getParent
        _G.getParent = function(node)
            if node == wheelNode then error("deleted wheel node") end
            return realGetParent(node)
        end
    )luau", "=deleteWheelNode"), 0);
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "tostring(VRCompanion:isHandHoldingSteeringWheel(1))"), "false");
}

}

namespace vehicles {

constexpr double kFullLockAngle = 3.0 * kPi;

double RoadWheelAngle(lua_State* L) { return Number(L, "StubSteer.roadWheelAngle(cab.vehicle)"); }
int SteeringCalls(lua_State* L) { return static_cast<int>(Number(L, "#StubSteer.calls")); }

#define TURN_CLOCKWISE_BY_SIX_TENTHS(hand) \
    do { \
        GRAB((hand), RimPoint(L, kRimRadius, 0.5)); \
        for (int step_ = 1; step_ <= 6; ++step_) { \
            TURN_HAND_TO((hand), 0.5 + 0.1 * step_); \
        } \
        FRAMES(30); \
    } while (0)

TEST_F(CompanionModTest, OnAnUnturnedSeatTurningTheSteeringWheelOneWayPointsTheWheelsOnTheGroundTheOtherWay) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartModWithoutConsole(L, bridge));
    SetGameTime(10000);

    TURN_CLOCKWISE_BY_SIX_TENTHS(kRight);

    EXPECT_NEAR(WheelAngle(L), 0.6, 0.02) << "the Steering Wheel followed the hand";
    EXPECT_NEAR(RoadWheelAngle(L), 0.6 / kFullLockAngle, 0.002) << "the wheels on the ground steered by the same fraction of full lock";
    EXPECT_LT(Number(L, "StubSteer.calls[#StubSteer.calls].value"), 0.0) << "by a steering value of this sign";
}

TEST_F(CompanionModTest, OnATurnedSeatTheSteeringWheelISeeFollowsMyHandAndTheWheelsOnTheGroundSteerTheWayThatSteeringWheelWould) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartModWithoutConsole(L, bridge, SteerableCab("turnedSeat = true")));
    SetGameTime(10000);

    TURN_CLOCKWISE_BY_SIX_TENTHS(kRight);

    EXPECT_NEAR(WheelAngle(L), 0.6, 0.02) << "the Steering Wheel turned as far as the hand did, the same way";
    EXPECT_NEAR(RoadWheelAngle(L), -0.6 / kFullLockAngle, 0.002)
        << "the wheels on the ground steered by the same fraction of full lock, the other way from an unturned seat";
    EXPECT_LT(Number(L, "StubSteer.calls[#StubSteer.calls].value"), 0.0) << "the steering value has the sign an unturned seat's has";

    TURN_HAND_TO(kRight, 0.5 - 0.2);
    FRAMES(30);
    EXPECT_NEAR(WheelAngle(L), -0.2, 0.02) << "and back past where it started, in the other direction";
    EXPECT_NEAR(RoadWheelAngle(L), 0.2 / kFullLockAngle, 0.002) << "with the wheels on the ground following";
}

TEST_F(CompanionModTest, OnATurnedSeatTheFullTurnOfTheSteeringWheelIsFullLock) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartModWithoutConsole(L, bridge, SteerableCab("turnedSeat = true, rotationDeg = 120")));
    SetGameTime(10000);
    const double fullLock = 120.0 * 3.14159265358979 / 180.0;

    GRAB(kRight, RimPoint(L, kRimRadius, 0.0));
    for (int step = 1; step <= 12; ++step) {
        TURN_HAND_TO(kRight, 0.4 * step);
    }
    FRAMES(30);

    EXPECT_NEAR(WheelAngle(L), fullLock, 0.02) << "the Steering Wheel stopped at full lock in the direction of the hand";
    EXPECT_NEAR(RoadWheelAngle(L), -1.0, 0.002) << "with the wheels on the ground at full lock";
}

TEST_F(CompanionModTest, OnATurnedSeatWithASteeringWheelOfItsOwnTheHandTurnsThatSteeringWheel) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartModWithoutConsole(L, bridge, SteerableCab("turnedSeat = true, turnedSeatWheel = true")));
    SetGameTime(10000);

    TURN_CLOCKWISE_BY_SIX_TENTHS(kRight);

    EXPECT_NEAR(WheelAngle(L), 0.6, 0.02) << "the turned seat's own Steering Wheel followed the hand";
    EXPECT_NEAR(RoadWheelAngle(L), -0.6 / kFullLockAngle, 0.002) << "and steered the vehicle";
}

TEST_F(CompanionModTest, WhileAHiredHelperDrivesSqueezingTheGripAtTheRimSteersNothingAndLeavesTheHelperDriving) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartModWithoutConsole(L, bridge, SteerableCab("helper = true")));
    SetGameTime(10000);

    TRY_TO_STEER(kRight);

    EXPECT_EQ(SteeringCalls(L), 0) << "no steering was sent";
    EXPECT_NEAR(WheelAngle(L), 0.0, 1e-6) << "the Steering Wheel stayed as the helper had it";
    EXPECT_EQ(EvalLua(L, "VRCompanion:isSteeringWheelHeld()"), "false") << "nothing was grabbed";
    EXPECT_EQ(EvalLua(L, "cab.vehicle:getIsAIActive()"), "true") << "the helper is still driving";
    EXPECT_EQ(EvalLua(L, "select(1, VRCompanion:isWheelGrabAvailable())"), "false") << "Wheel Grab says it is unavailable";
}

TEST_F(CompanionModTest, WhenAHelperTakesOverWhileIHoldTheSteeringWheelIMustLetGoAndSteeringStops) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartModWithoutConsole(L, bridge));
    SetGameTime(10000);

    GRAB(kRight, RimPoint(L, kRimRadius, 0.5));
    TURN_HAND_TO(kRight, 0.7);
    ASSERT_EQ(EvalLua(L, "VRCompanion:isSteeringWheelHeld()"), "true") << "the Steering Wheel is held before the helper starts";
    const int callsBefore = SteeringCalls(L);
    ASSERT_GT(callsBefore, 0);

    ASSERT_EQ(RunLuauChunk(L, "StubSteer.setHelper(cab.vehicle, true)", "=helperTakesOver"), 0);
    FRAMES(1);
    for (int step = 1; step <= 4; ++step) {
        TURN_HAND_TO(kRight, 0.7 + 0.1 * step);
    }

    EXPECT_EQ(EvalLua(L, "VRCompanion:isHandHoldingSteeringWheel(1)"), "false") << "the hand no longer holds the Steering Wheel";
    EXPECT_EQ(EvalLua(L, "VRCompanion:isSteeringWheelHeld()"), "false");
    EXPECT_EQ(SteeringCalls(L), callsBefore) << "nothing more was sent";
    EXPECT_EQ(EvalLua(L, "cab.vehicle:getIsAIActive()"), "true") << "the helper is still driving";
}

TEST_F(CompanionModTest, AGripStillSqueezedWhenTheHelperStopsDoesNotGrabAgainButANewSqueezeDoes) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartModWithoutConsole(L, bridge, SteerableCab("helper = true")));
    SetGameTime(10000);

    GRAB(kRight, RimPoint(L, kRimRadius, 0.5));
    ASSERT_EQ(RunLuauChunk(L, "StubSteer.setHelper(cab.vehicle, false)", "=helperStops"), 0);
    FRAMES(3);
    EXPECT_EQ(EvalLua(L, "VRCompanion:isSteeringWheelHeld()"), "false") << "a grip squeezed before the helper stopped took nothing";
    EXPECT_EQ(SteeringCalls(L), 0);

    headset.SetHandInputs(kRight, Grip(0.0f));
    FRAMES(2);
    headset.SetHandInputs(kRight, Grip(1.0f));
    FRAMES(1);
    EXPECT_EQ(EvalLua(L, "VRCompanion:isSteeringWheelHeld()"), "true") << "squeezing again takes hold";
}

TEST_F(CompanionModTest, ASteeringAssistSeesWheelGrabAsAnAnalogWheelPeripheralLikeAnyOtherSteeringInput) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartModWithoutConsole(L, bridge));
    SetGameTime(10000);
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        _G.assistSaw = {}
        local vehicle = cab.vehicle
        local passThrough = vehicle.setSteeringInput
        vehicle.setSteeringInput = function(self, value, isAnalog, category)
            table.insert(assistSaw, { value = value, analog = isAnalog, category = category })
            return passThrough(self, value, isAnalog, category)
        end
    )luau", "=assist"), 0);

    TURN_CLOCKWISE_BY_SIX_TENTHS(kRight);

    EXPECT_GT(Number(L, "#assistSaw"), 0.0) << "the assist was told about the steering";
    EXPECT_EQ(RunLuauChunk(L, R"luau(
        for index, call in ipairs(assistSaw) do
            assert(call.analog == true, "call " .. index .. " was not analog")
            assert(call.category == InputDevice.CATEGORY.WHEEL, "call " .. index .. " was not a Wheel Peripheral's")
        end
    )luau", "=assistSaw"), 0);
    EXPECT_NEAR(WheelAngle(L), 0.6, 0.02) << "and the Steering Wheel followed the hand";
}

TEST_F(CompanionModTest, MidGrabSteeringWheelNodeChangeReleasesHeldHandsUntilSqueezedAfresh) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartModWithoutConsole(L, bridge, SteerableCab("turnedSeatWheel = true")));
    SetGameTime(10000);

    GRAB(kRight, RimPoint(L, kRimRadius, 0.0));
    TURN_HAND_TO(kRight, 0.3);
    ASSERT_EQ(EvalLua(L, "VRCompanion:isHandHoldingSteeringWheel(1)"), "true");

    ASSERT_EQ(RunLuauChunk(L, R"luau(
        local altBase = StubScene.newNode("altSteeringWheelBase", cab.parent, 0, 1.2, 0.5, -0.6, 0, 0)
        local altNode = StubScene.newNode("altSteeringWheel", altBase, 0, 0, 0)
        cab.vehicle.spec_crabSteering = {
            hasSteeringModes = true,
            state = 1,
            steeringModes = {
                [1] = { steeringWheel = { node = altNode, indoorRotation = math.rad(540) } },
            },
        }
    )luau", "=crabWheelChange"), 0);
    FRAMES(1);
    const int callsAtChange = SteeringCalls(L);
    EXPECT_EQ(EvalLua(L, "VRCompanion:isHandHoldingSteeringWheel(1)"), "false");
    EXPECT_EQ(EvalLua(L, "VRCompanion:isSteeringWheelHeld()"), "false");

    TURN_HAND_TO(kRight, 0.7);
    FRAMES(3);
    EXPECT_EQ(EvalLua(L, "VRCompanion:isHandHoldingSteeringWheel(1)"), "false");
    EXPECT_EQ(SteeringCalls(L), callsAtChange);

    headset.SetHandInputs(kRight, Grip(0.0f));
    FRAMES(2);
    headset.SetHandInputs(kRight, Grip(1.0f));
    FRAMES(1);
    EXPECT_EQ(EvalLua(L, "VRCompanion:isHandHoldingSteeringWheel(1)"), "true");
}

TEST_F(CompanionModTest, MidGrabSteeringDirectionChangeReleasesHeldHandsUntilSqueezedAfresh) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartModWithoutConsole(L, bridge));
    SetGameTime(10000);

    GRAB(kRight, RimPoint(L, kRimRadius, 0.0));
    TURN_HAND_TO(kRight, 0.3);
    ASSERT_EQ(EvalLua(L, "VRCompanion:isHandHoldingSteeringWheel(1)"), "true");

    ASSERT_EQ(RunLuauChunk(L, "cab.vehicle.spec_reverseDriving = { isReverseDriving = true }", "=flipDirection"), 0);
    FRAMES(1);
    const int callsAtFlip = SteeringCalls(L);
    EXPECT_EQ(EvalLua(L, "VRCompanion:isHandHoldingSteeringWheel(1)"), "false");
    EXPECT_EQ(EvalLua(L, "VRCompanion:isSteeringWheelHeld()"), "false");

    TURN_HAND_TO(kRight, 0.7);
    FRAMES(3);
    EXPECT_EQ(EvalLua(L, "VRCompanion:isHandHoldingSteeringWheel(1)"), "false");
    EXPECT_EQ(SteeringCalls(L), callsAtFlip);

    headset.SetHandInputs(kRight, Grip(0.0f));
    FRAMES(2);
    headset.SetHandInputs(kRight, Grip(1.0f));
    FRAMES(1);
    EXPECT_EQ(EvalLua(L, "VRCompanion:isHandHoldingSteeringWheel(1)"), "true");
}

}
#undef TURN_CLOCKWISE_BY_SIX_TENTHS

namespace rim {

std::string CabWith(const std::string& options) { return SteerableCab(options); }

std::string Diagnostics(lua_State* L) { return EvalLua(L, "VRCompanion:getWheelGrabDiagnostics()"); }

#define HOLDS_AT(radius, lift) \
    [&]() { \
        GRAB(kRight, RimPoint(L, (radius), 0.5, (lift))); \
        const bool held_ = EvalLua(L, "tostring(VRCompanion:isHandHoldingSteeringWheel(1))") == "true"; \
        headset.SetHandInputs(kRight, Grip(0.0f)); \
        FRAMES(2); \
        return held_; \
    }()

#define START_CAB(options) \
    FakeTrackedHeadset headset; \
    fs25vr::VRBridge bridge(headset.manager, nullptr); \
    ASSERT_NO_FATAL_FAILURE(StartModWithoutConsole(L, bridge, CabWith(options))); \
    SetGameTime(10000)

#define EXPECT_THE_DEFAULT_RING(reasonText) \
    do { \
        EXPECT_TRUE(HOLDS_AT(0.24, 0.0)) << "a hand at the default ring's outer edge takes hold"; \
        EXPECT_TRUE(HOLDS_AT(0.18, 0.14)) << "and one at its edge in the plane"; \
        EXPECT_FALSE(HOLDS_AT(0.40, 0.0)) << "a hand beyond the default ring does not"; \
        EXPECT_FALSE(HOLDS_AT(0.04, 0.0)) << "a hand on the hub does not"; \
        const std::string report_ = Diagnostics(L); \
        EXPECT_NE(report_.find("default ring"), std::string::npos) << report_; \
        EXPECT_NE(report_.find(reasonText), std::string::npos) << report_; \
    } while (0)

TEST_F(CompanionModTest, OnASmallSteeringWheelAHandOnItsVisibleRimTakesHoldButOneWhereTheFixedRingEndedDoesNot) {
    START_CAB("bounds = 'small'");

    EXPECT_TRUE(HOLDS_AT(0.09, 0.0)) << "a hand on the small rim";
    EXPECT_FALSE(HOLDS_AT(0.24, 0.0)) << "a hand where the fixed ring's outer edge was, well outside the small rim";
    EXPECT_FALSE(HOLDS_AT(kRimRadius, 0.0)) << "a hand where a normal rim would be";
}

TEST_F(CompanionModTest, OnALargeSteeringWheelAHandOnItsRimBeyondTwentyFiveCentimetresTakesHold) {
    START_CAB("bounds = 'large'");

    EXPECT_TRUE(HOLDS_AT(0.30, 0.0)) << "a hand on the large rim";
    EXPECT_TRUE(HOLDS_AT(0.36, 0.0)) << "and one a little outside it, as an imprecise hand is";
    EXPECT_FALSE(HOLDS_AT(0.55, 0.0)) << "but not one well beyond it";
}

#define HUB_TEST(Name, size) \
    TEST_F(CompanionModTest, Name) { \
        START_CAB("bounds = '" size "'"); \
        EXPECT_FALSE(HOLDS_AT(0.04, 0.0)) << "a hand on the hub"; \
        EXPECT_FALSE(HOLDS_AT(0.0, 0.0)) << "a hand on the axis"; \
    }

HUB_TEST(ARestingHandOnTheHubOfASmallSteeringWheelNeverTakesHold, "small")
HUB_TEST(ARestingHandOnTheHubOfANormalSteeringWheelNeverTakesHold, "normal")
HUB_TEST(ARestingHandOnTheHubOfALargeSteeringWheelNeverTakesHold, "large")

TEST_F(CompanionModTest, TheAxialBandIsCentredOnTheMeasuredRimPlaneNotOnTheNodesOwnPlane) {
    START_CAB("bounds = { size = 'normal', plane = 0.12 }");

    EXPECT_TRUE(HOLDS_AT(0.18, 0.12)) << "a hand on the rim plane, 12 cm from the node's origin plane";
    EXPECT_FALSE(HOLDS_AT(0.18, -0.12)) << "a hand the same distance from the node's plane on the other side";
    EXPECT_TRUE(HOLDS_AT(0.18, 0.24)) << "within the band's thickness of the rim plane";
}

TEST_F(CompanionModTest, TheRimIsMeasuredFromAChildShapeWhenTheNodeItselfIsNoShape) {
    START_CAB("bounds = { size = 'large', plane = 0.12, onChild = true }");

    EXPECT_TRUE(HOLDS_AT(0.30, 0.12)) << "a hand on the large rim plane";
    EXPECT_FALSE(HOLDS_AT(0.30, -0.12)) << "and not the other side of the node's origin";
}

TEST_F(CompanionModTest, AMissingBoundingSphereMeasuringFunctionLeavesTheDefaultRing) {
    START_CAB("");
    EXPECT_THE_DEFAULT_RING("the engine offers no measuring function");
}

TEST_F(CompanionModTest, ASteeringWheelWithoutAnyShapeFallsBackToTheDefaultRing) {
    START_CAB("bounds = 'missing'");
    EXPECT_THE_DEFAULT_RING("no shape");
}

TEST_F(CompanionModTest, DegenerateBoundsFallBackToTheDefaultRing) {
    START_CAB("bounds = 'degenerate'");
    EXPECT_THE_DEFAULT_RING("degenerate");
}

TEST_F(CompanionModTest, AMeasuringFunctionThatRaisesFallsBackToTheDefaultRing) {
    START_CAB("bounds = { size = 'normal', raises = true }");
    EXPECT_THE_DEFAULT_RING("raised");
}

TEST_F(CompanionModTest, ARimRadiusBeyondTheSaneLimitsFallsBackToTheDefaultRing) {
    START_CAB("bounds = { radius = 0.60 }");
    EXPECT_THE_DEFAULT_RING("outside the limits");
}

TEST_F(CompanionModTest, ARimRadiusBelowTheSaneLimitsFallsBackToTheDefaultRing) {
    START_CAB("bounds = { radius = 0.04 }");
    EXPECT_THE_DEFAULT_RING("outside the limits");
}

TEST_F(CompanionModTest, ARimPlaneFarFromTheNodeFallsBackToTheDefaultRing) {
    START_CAB("bounds = { size = 'normal', plane = 0.50 }");
    EXPECT_THE_DEFAULT_RING("outside the limits");
}

TEST_F(CompanionModTest, ASphereCentreFarOffTheAxisFallsBackToTheDefaultRing) {
    START_CAB("bounds = { size = 'normal', centreX = 0.15 }");
    EXPECT_THE_DEFAULT_RING("off the axis");
}

TEST_F(CompanionModTest, ASphereCentreFarOffTheAxisOfAChildShapeFallsBackToTheDefaultRing) {
    START_CAB("bounds = { size = 'normal', centreX = 0.15, onChild = true }");
    EXPECT_THE_DEFAULT_RING("off the axis");
}

TEST_F(CompanionModTest, ASphereCentreSlightlyOffTheAxisIsStillMeasured) {
    START_CAB("bounds = { size = 'normal', centreX = 0.05 }");

    const std::string report = Diagnostics(L);

    EXPECT_NE(report.find("rim measured"), std::string::npos) << report;
    EXPECT_NE(report.find("radius 0.20 m"), std::string::npos) << report;
}

TEST_F(CompanionModTest, ASteeringWheelNodeTheEngineNoLongerKnowsIsReportedAsTheSteeringWheel) {
    START_CAB("bounds = 'normal'");
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        local wheelNode = StubSteer.wheelNode(cab.vehicle)
        _G.entityExists = function(node) return node ~= wheelNode end
    )luau", "=forgetWheelNode"), 0);
    FRAMES(2);

    const std::string report = Diagnostics(L);

    EXPECT_NE(report.find("default ring (the Steering Wheel node does not exist)"), std::string::npos) << report;
    EXPECT_EQ(report.find("the wheel node"), std::string::npos) << report;
}

TEST_F(CompanionModTest, ASteeringWheelNodeIsMeasuredOnceHoweverOftenItIsGrabbed) {
    START_CAB("bounds = 'normal'");

    for (int grab = 0; grab < 3; ++grab) {
        EXPECT_TRUE(HOLDS_AT(kRimRadius, 0.0));
        FRAMES(10);
    }
    Diagnostics(L);
    Diagnostics(L);

    EXPECT_EQ(Number(L, "StubSteer.sphereQueries[StubSteer.wheelNode(cab.vehicle)]"), 1.0) << "the node's sphere was asked for once";
}

TEST_F(CompanionModTest, ATurnedSeatsOwnSteeringWheelIsMeasuredOnItsOwn) {
    START_CAB("turnedSeat = true, turnedSeatWheel = true, bounds = 'small', turnedSeatBounds = 'large'");

    EXPECT_TRUE(HOLDS_AT(0.30, 0.0)) << "the turned seat's large Steering Wheel is the one measured";
    EXPECT_FALSE(HOLDS_AT(0.09, 0.0)) << "not the small one of the seat facing forward";
    ASSERT_EQ(RunLuauChunk(L, "cab.vehicle.spec_reverseDriving.isReverseDriving = false", "=turnTheSeat"), 0);
    FRAMES(3);
    EXPECT_TRUE(HOLDS_AT(0.09, 0.0)) << "facing forward, the small Steering Wheel is measured when it becomes the active one";
    EXPECT_FALSE(HOLDS_AT(0.30, 0.0));
    EXPECT_EQ(Number(L, "(function() local n = 0; for _, count in pairs(StubSteer.sphereQueries) do n = n + count end; return n end)()"),
              2.0) << "one query for each Steering Wheel";
}

TEST_F(CompanionModTest, TheMeasurementIsForgottenWhenTheMapUnloadsSoTheNextMapMeasuresAgain) {
    START_CAB("bounds = 'normal'");
    EXPECT_TRUE(HOLDS_AT(kRimRadius, 0.0));
    EXPECT_EQ(Number(L, "StubSteer.sphereQueries[StubSteer.wheelNode(cab.vehicle)]"), 1.0);

    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:deleteMap(); VRCompanion:loadMap('y')", "=reloadMap"), 0);
    FRAMES(3);
    EXPECT_TRUE(HOLDS_AT(kRimRadius, 0.0));

    EXPECT_EQ(Number(L, "StubSteer.sphereQueries[StubSteer.wheelNode(cab.vehicle)]"), 2.0) << "the node was measured again";
}

TEST_F(CompanionModTest, VrWheelGrabDiagnosticsReportsTheMeasuredRimRadiusAndAxialOffset) {
    START_CAB("bounds = { size = 'normal', plane = 0.12 }");
    FRAMES(2);

    const std::string report = Diagnostics(L);

    EXPECT_NE(report.find("rim measured"), std::string::npos) << report;
    EXPECT_NE(report.find("radius 0.20 m"), std::string::npos) << report;
    EXPECT_NE(report.find("axial offset 0.12 m"), std::string::npos) << report;
}

TEST_F(CompanionModTest, EverySqueezeIsLoggedAgainstTheActiveRingNotTheDefaultOne) {
    START_CAB("bounds = 'small'");

    GRAB(kRight, RimPoint(L, 0.24, 0.5));
    headset.SetHandInputs(kRight, Grip(0.0f));
    FRAMES(2);
    EXPECT_EQ(CountLogLines("Steering Wheel not taken: 0.09 m from the ring"), 1) << "the miss is measured from the small ring's outer edge";

    GRAB(kRight, RimPoint(L, 0.09, 0.5));
    EXPECT_EQ(CountLogLines("Wheel Grab: right grip squeezed, Steering Wheel taken"), 1);
}

TEST_F(CompanionModTest, TheGrabDistanceCabControlsComparesAgainstIsMeasuredFromTheActiveRing) {
    START_CAB("bounds = 'large'");

    BRING_HAND(kRight, RimPoint(L, 0.30, 0.5));

    EXPECT_NE(EvalLua(L, "tostring((VRCompanion:getSteeringWheelGrabDistance(1)))"), "nil") << "a hand on the large rim is in range";
}

}
#undef HOLDS_AT
#undef START_CAB
#undef EXPECT_THE_DEFAULT_RING
#undef HUB_TEST

namespace ending {

std::string SteerableCabAndAnotherVehicle() {
    return "StubSteer.install()\n"
           "local cab = StubScene.cab({})\n"
           "StubSteer.equip(cab.vehicle, { parent = cab.parent })\n"
           "_G.cab = cab\n"
           "_G.otherVehicle = StubSteer.equip({ getActiveCamera = function() return cab.cam end }, { parent = cab.parent })\n";
}

void StartMod(lua_State* L, fs25vr::VRBridge& bridge) {
    ASSERT_NO_FATAL_FAILURE(StartWheelGrabMod(L, bridge, SteerableCabAndAnotherVehicle()));
}

int Calls(lua_State* L) { return static_cast<int>(Number(L, "#StubSteer.calls")); }

bool Holds(lua_State* L, uint32_t hand) {
    return EvalLua(L, "VRCompanion:isHandHoldingSteeringWheel(" + std::to_string(hand) + ")") == "true";
}

struct Situation {
    const char* name;
    std::function<void(lua_State*, FakeTrackedHeadset&)> begin;
    std::function<void(lua_State*, FakeTrackedHeadset&)> end;
    bool handStaysTracked = true;
};

void Run(lua_State* L, const char* code) {
    ASSERT_EQ(RunLuauChunk(L, code, "=situation"), 0) << code;
}

std::vector<Situation> Situations() {
    auto lua = [](const char* beginCode, const char* endCode) {
        return std::pair<std::function<void(lua_State*, FakeTrackedHeadset&)>, std::function<void(lua_State*, FakeTrackedHeadset&)>>{
            [beginCode](lua_State* L, FakeTrackedHeadset&) { Run(L, beginCode); },
            [endCode](lua_State* L, FakeTrackedHeadset&) { Run(L, endCode); } };
    };
    std::vector<Situation> all;
    auto add = [&](const char* name, const char* beginCode, const char* endCode) {
        auto pair = lua(beginCode, endCode);
        all.push_back({ name, pair.first, pair.second });
    };
    add("a menu opens", "g_gui.visible = true", "g_gui.visible = false");
    add("2D Floating Window Mode starts", "VRCompanion:set2DViewActive(true)", "VRCompanion:set2DViewActive(false)");
    add("the camera becomes an Outside Camera", "StubSteer.changeCamera(cab.vehicle, { isInside = false })",
        "StubSteer.changeCamera(cab.vehicle, cab.cam)");
    add("the camera becomes a passenger camera", "StubSteer.changeCamera(cab.vehicle, { isInside = true, isPassengerCamera = true })",
        "StubSteer.changeCamera(cab.vehicle, cab.cam)");
    add("the controlled vehicle changes", "g_currentMission.controlledVehicle = otherVehicle",
        "g_currentMission.controlledVehicle = cab.vehicle");
    add("the player gets out", "g_currentMission.controlledVehicle = nil", "g_currentMission.controlledVehicle = cab.vehicle");
    add("Wheel Grab is switched off", "runCommand('vrWheelGrab', 'off')", "runCommand('vrWheelGrab', 'on')");
    add("Motion Controllers are switched off", "runCommand('vrMotionControllers', 'off')", "runCommand('vrMotionControllers', 'on')");
    add("the Injector stops offering hand states", "_G.savedGetHandState = VRBridge.getHandState; VRBridge.getHandState = nil",
        "VRBridge.getHandState = _G.savedGetHandState");
    all.push_back({ "the holding hand loses tracking",
        [](lua_State*, FakeTrackedHeadset& headset) { headset.SetHandTracked(kRight, false); },
        [](lua_State*, FakeTrackedHeadset& headset) { headset.SetHandTracked(kRight, true); }, false });
    return all;
}

TEST_F(CompanionModTest, EverySituationThatEndsAGrabLetsGoOfTheSteeringWheelAtOnceAndTheGameCentresIt) {
    for (const Situation& situation : Situations()) {
        s_capturedLogs.clear();
        lua_close(L);
        L = luaL_newstate();
        luaL_openlibs(L);
        lua_pushcclosure(L, &MockPrint, "print", 0);
        lua_setglobal(L, "print");
        FakeTrackedHeadset headset;
        fs25vr::VRBridge bridge(headset.manager, nullptr);
        ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
        SetGameTime(10000);

        GRAB(kRight, RimPoint(L, kRimRadius, 0.0));
        for (int step = 1; step <= 3; ++step) {
            TURN_HAND_TO(kRight, 0.2 * step);
        }
        FRAMES(30);
        ASSERT_TRUE(Holds(L, kRight)) << situation.name << ": the Steering Wheel was held to begin with";
        ASSERT_NEAR(WheelAngle(L), 0.6, 0.02) << situation.name << ": and it was steered";

        const int callsBefore = Calls(L);
        situation.begin(L, headset);
        FRAMES(1);
        EXPECT_FALSE(Holds(L, kRight)) << situation.name << ": the hand still held the Steering Wheel";
        EXPECT_EQ(EvalLua(L, "VRCompanion:isSteeringWheelHeld()"), "false") << situation.name;
        EXPECT_EQ(Calls(L), callsBefore) << situation.name << ": steering was sent on the next frame";

        headset.SetHandPose(kRight, HandAtWorld(RimPoint(L, kRimRadius, 1.2)), situation.handStaysTracked);
        FRAMES(60);
        EXPECT_EQ(Calls(L), callsBefore) << situation.name << ": steering went on";
        EXPECT_NEAR(WheelAngle(L), 0.0, 0.01) << situation.name << ": the game's own steering back did not centre the Steering Wheel";
    }
}

TEST_F(CompanionModTest, AGripStillSqueezedWhenTheSituationIsOverDoesNotGrabAgainUntilItIsLetGoAndSqueezedAfresh) {
    for (const Situation& situation : Situations()) {
        s_capturedLogs.clear();
        lua_close(L);
        L = luaL_newstate();
        luaL_openlibs(L);
        lua_pushcclosure(L, &MockPrint, "print", 0);
        lua_setglobal(L, "print");
        FakeTrackedHeadset headset;
        fs25vr::VRBridge bridge(headset.manager, nullptr);
        ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
        SetGameTime(10000);

        GRAB(kRight, RimPoint(L, kRimRadius, 0.0));
        TURN_HAND_TO(kRight, 0.3);
        FRAMES(10);
        ASSERT_TRUE(Holds(L, kRight)) << situation.name << ": the Steering Wheel was held to begin with";
        situation.begin(L, headset);
        FRAMES(3);
        situation.end(L, headset);
        FRAMES(3);

        for (int step = 1; step <= 4; ++step) {
            TURN_HAND_TO(kRight, 0.3 + 0.1 * step);
        }
        FRAMES(10);
        const int callsAfterwards = Calls(L);
        EXPECT_FALSE(Holds(L, kRight)) << situation.name << ": the Steering Wheel was taken hold of again by a grip squeezed all along";
        TURN_HAND_TO(kRight, 1.2);
        FRAMES(10);
        EXPECT_EQ(Calls(L), callsAfterwards) << situation.name << ": steering began again with no new squeeze";

        headset.SetHandInputs(kRight, Grip(0.0f));
        FRAMES(3);
        headset.SetHandInputs(kRight, Grip(1.0f));
        FRAMES(1);
        EXPECT_TRUE(Holds(L, kRight)) << situation.name << ": a grip squeezed afresh did not take hold";
        TURN_HAND_TO(kRight, 1.5);
        FRAMES(5);
        EXPECT_GT(Calls(L), callsAfterwards) << situation.name << ": and steering did not begin again";
    }
}

TEST_F(CompanionModTest, WhenTheInjectorStopsOfferingHandStatesOtherDevicesSteerAgainAtOnce) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    GRAB(kRight, RimPoint(L, kRimRadius, 0.0));
    TURN_HAND_TO(kRight, 0.3);
    ASSERT_TRUE(Holds(L, kRight));
    const int callsWhileHeld = Calls(L);
    ASSERT_EQ(RunLuauChunk(L, "StubSteer.keyboard(cab.vehicle, 0.77)", "=keyboardWhileHeld"), 0);
    ASSERT_EQ(Calls(L), callsWhileHeld) << "the keyboard is dropped while the Steering Wheel is held";

    ASSERT_EQ(RunLuauChunk(L, "VRBridge.getHandState = nil", "=noHandStates"), 0);
    FRAMES(2);
    EXPECT_FALSE(Holds(L, kRight)) << "the hold ended: the hands cannot be located";
    const int callsBefore = Calls(L);
    ASSERT_EQ(RunLuauChunk(L, "StubSteer.keyboard(cab.vehicle, 0.77)", "=keyboardAfterwards"), 0);
    EXPECT_EQ(Calls(L), callsBefore + 1) << "the keyboard reaches the vehicle again";
}

TEST_F(CompanionModTest, LosingTrackingOnOneOfTwoHoldingHandsLetsGoOfOnlyThatHand) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    GRAB(kRight, RimPoint(L, kRimRadius, 0.0));
    GRAB(kLeft, RimPoint(L, kRimRadius, kPi));
    ASSERT_TRUE(Holds(L, kRight));
    ASSERT_TRUE(Holds(L, kLeft)) << "both hands hold";

    headset.SetHandTracked(kLeft, false);
    FRAMES(1);
    EXPECT_FALSE(Holds(L, kLeft)) << "the hand that lost tracking let go";
    EXPECT_TRUE(Holds(L, kRight)) << "the other hand still holds";
    EXPECT_EQ(EvalLua(L, "VRCompanion:isSteeringWheelHeld()"), "true");

    for (int step = 1; step <= 3; ++step) {
        TURN_HAND_TO(kRight, 0.1 * step);
    }
    FRAMES(30);
    EXPECT_NEAR(WheelAngle(L), 0.3, 0.02) << "the hand still holding steered the Steering Wheel on its own";

    headset.SetHandTracked(kLeft, true);
    FRAMES(1);
    headset.SetHandPose(kLeft, HandAtWorld(RimPoint(L, kRimRadius, kPi + 0.3)));
    FRAMES(3);
    EXPECT_FALSE(Holds(L, kLeft)) << "a tracked-again hand with its grip squeezed all along took hold";

    headset.SetHandInputs(kLeft, Grip(0.0f));
    FRAMES(3);
    headset.SetHandInputs(kLeft, Grip(1.0f));
    FRAMES(1);
    EXPECT_TRUE(Holds(L, kLeft)) << "squeezed afresh it holds again";
}

}

namespace pinned_hand {

constexpr double kFullLock = 2.0943951;

constexpr const char* kVirtualHandStubs = R"luau(
    function _G.handPosition(which)
        local node = StubModel.hands()[which]
        if node == nil then return nil end
        return StubScene.worldPosition(node)
    end
    function _G.handIsShown(which)
        local node = StubModel.hands()[which]
        return node ~= nil and StubModel.isShown(node)
    end
)luau";

std::string SteerableCabOf120(const std::string& options = "") {
    return SteerableCab("rotationDeg = 120, " + options);
}

void StartMod(lua_State* L, fs25vr::VRBridge& bridge, const std::string& scene = SteerableCabOf120()) {
    StartOptions options;
    options.modelLoading = true;
    options.extraStubs = kVirtualHandStubs;
    ASSERT_NO_FATAL_FAILURE(StartWheelGrabMod(L, bridge, scene, options));
}

Point HandDrawnAt(lua_State* L, const char* which) {
    const std::string name = std::string("'") + which + "'";
    return { Number(L, "select(1, handPosition(" + name + "))"), Number(L, "select(2, handPosition(" + name + "))"),
             Number(L, "select(3, handPosition(" + name + "))") };
}

double Distance(const Point& a, const Point& b) {
    return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z));
}

size_t PulsesTo(const FakeTrackedHeadset& headset, int hand) {
    size_t count = 0;
    for (const auto& pulse : headset.HapticPulses()) {
        if (pulse.hand == hand) ++count;
    }
    return count;
}

TEST_F(CompanionModTest, AHoldingVirtualHandStaysOnTheRimWhereItGrabbedAndFollowsTheSteeringWheelNotTheHand) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    const double grabAngle = 0.5;
    GRAB(kRight, RimPoint(L, kRimRadius, grabAngle));
    EXPECT_LT(Distance(HandDrawnAt(L, "right"), RimPoint(L, kRimRadius, grabAngle)), 1e-3)
        << "the Virtual Hand is on the rim where it grabbed";

    TURN_HAND_TO(kRight, grabAngle + 0.8);
    const double lagging = WheelAngle(L);
    ASSERT_LT(lagging, 0.4) << "the Steering Wheel has not caught up with the yank yet";
    EXPECT_LT(Distance(HandDrawnAt(L, "right"), RimPoint(L, kRimRadius, grabAngle + lagging)), 1e-3)
        << "the Virtual Hand is drawn with the Steering Wheel's actual rotation, not where the hand is";
    EXPECT_GT(Distance(HandDrawnAt(L, "right"), RimPoint(L, kRimRadius, grabAngle + 0.8)), 0.05)
        << "so the lag shows as the hand staying on the Steering Wheel";

    FRAMES(30);
    EXPECT_NEAR(WheelAngle(L), 0.8, 0.02);
    EXPECT_LT(Distance(HandDrawnAt(L, "right"), RimPoint(L, kRimRadius, grabAngle + WheelAngle(L))), 1e-3)
        << "and the hand turned with the Steering Wheel to where the real hand is";
}

#define TURN_HAND_FROM_TO(hand, from, to, step) \
    do { \
        const double sign_ = ((to) >= (from)) ? 1.0 : -1.0; \
        for (double angle_ = (from); sign_ * ((to) - angle_) > 1e-9; ) { \
            angle_ = (sign_ > 0) ? std::min(angle_ + (step), (double)(to)) : std::max(angle_ - (step), (double)(to)); \
            TURN_HAND_TO((hand), angle_); \
            FRAMES(1); \
        } \
    } while (0)

TEST_F(CompanionModTest, AfterLettingGoTheVirtualHandIsDrawnAtTheGripPoseAgain) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    GRAB(kRight, RimPoint(L, kRimRadius, 0.5));
    TURN_HAND_TO(kRight, 1.3);
    ASSERT_GT(Distance(HandDrawnAt(L, "right"), RimPoint(L, kRimRadius, 1.3)), 0.05);

    headset.SetHandInputs(kRight, Grip(0.0f));
    FRAMES(1);
    EXPECT_LT(Distance(HandDrawnAt(L, "right"), RimPoint(L, kRimRadius, 1.3)), 1e-3)
        << "the Virtual Hand is where the real hand is again";
    EXPECT_EQ(EvalLua(L, "handIsShown('right')"), "true");
}

TEST_F(CompanionModTest, AHandHeldStillOnTheSteeringWheelStaysShownLongerThanTheInUseTimeout) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    GRAB(kRight, RimPoint(L, kRimRadius, 0.5));
    ASSERT_EQ(EvalLua(L, "handIsShown('right')"), "true");
    AdvanceGameTime(5000);
    FRAMES(3);
    EXPECT_EQ(EvalLua(L, "handIsShown('right')"), "true") << "a hand that holds the Steering Wheel is not put away";
    EXPECT_LT(Distance(HandDrawnAt(L, "right"), RimPoint(L, kRimRadius, 0.5)), 1e-3) << "and stays on the rim";

    headset.SetHandInputs(kRight, Grip(0.0f));
    FRAMES(3);
    AdvanceGameTime(5000);
    FRAMES(3);
    EXPECT_EQ(EvalLua(L, "handIsShown('right')"), "false") << "once it has let go it is a hand at rest like any other";
}

TEST_F(CompanionModTest, PullingTheRealHandAwayFromThePinnedPointEndsTheGrabWithTheGripStillSqueezed) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);
    const double pullAway = Number(L, "VRCompanion.WHEEL_GRAB_PULL_AWAY_DISTANCE");
    EXPECT_NEAR(pullAway, 0.30, 0.05) << "about 30 cm";

    GRAB(kRight, RimPoint(L, kRimRadius, 0.5));
    const Point pinned = RimPoint(L, kRimRadius, 0.5);

    headset.SetHandPose(kRight, HandAtWorld(RimPoint(L, kRimRadius + 0.9 * pullAway, 0.5)));
    const size_t callsBefore = static_cast<size_t>(Number(L, "#StubSteer.calls"));
    FRAMES(3);
    EXPECT_GT(Number(L, "#StubSteer.calls"), callsBefore) << "the Steering Wheel is still steered";
    EXPECT_LT(Distance(HandDrawnAt(L, "right"), pinned), 1e-3) << "and the Virtual Hand is on the Steering Wheel, not on the hand";

    const Point away = RimPoint(L, kRimRadius + 1.1 * pullAway, 0.5);
    headset.SetHandPose(kRight, HandAtWorld(away));
    FRAMES(1);
    const double callsAfterPull = Number(L, "#StubSteer.calls");
    FRAMES(5);
    EXPECT_EQ(Number(L, "#StubSteer.calls"), callsAfterPull) << "nothing steers the vehicle any more";
    EXPECT_LT(Distance(HandDrawnAt(L, "right"), away), 1e-3) << "the Virtual Hand is at the grip pose again";

    headset.SetHandPose(kRight, HandAtWorld(pinned));
    FRAMES(3);
    EXPECT_LT(Distance(HandDrawnAt(L, "right"), pinned), 1e-3);
    const double callsBack = Number(L, "#StubSteer.calls");
    headset.SetHandInputs(kRight, Grip(0.0f));
    FRAMES(2);
    headset.SetHandInputs(kRight, Grip(1.0f));
    FRAMES(2);
    EXPECT_GT(Number(L, "#StubSteer.calls"), callsBack) << "squeezing the grip again at the rim takes hold again";
}

TEST_F(CompanionModTest, AHoldingVirtualHandKeepsCurlingItsFingersWithTheGrip) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    GRAB(kRight, RimPoint(L, kRimRadius, 0.5));
    EXPECT_EQ(RunLuauChunk(L, R"luau(
        local hand = StubModel.hands().right
        for _, name in ipairs({ 'middle1', 'ring1', 'little1' }) do
            assert(StubModel.curl(hand, name) > math.rad(30), name .. " is curled round the rim")
        end
    )luau", "=fingersCurled"), 0);

    headset.SetHandInputs(kRight, Grip(0.5f));
    FRAMES(1);
    EXPECT_EQ(RunLuauChunk(L, R"luau(
        local hand = StubModel.hands().right
        local half = StubModel.curl(hand, 'middle1')
        assert(half > math.rad(5) and half < math.rad(40), "the fingers follow the grip: " .. math.deg(half))
    )luau", "=fingersFollowGrip"), 0);
}

TEST_F(CompanionModTest, AHoldingVirtualHandTurnsWithTheSteeringWheelAsIfGluedToIt) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    GRAB(kRight, RimPoint(L, kRimRadius, 0.5));
    TURN_HAND_FROM_TO(kRight, 0.5, 1.3, 0.1);
    FRAMES(20);
    ASSERT_NEAR(WheelAngle(L), 0.8, 0.02);

    EXPECT_EQ(RunLuauChunk(L, R"luau(
        local base = StubSteer.wheelBase(cab.vehicle)
        local hand = StubModel.hands().right
        local px, py, pz = StubScene.worldPosition(hand)
        local fx, fy, fz = StubScene.worldDirection(hand, 0, 0, -1)
        local ax, ay, az = worldToLocal(base, px, py, pz)
        local bx, by, bz = worldToLocal(base, px + fx, py + fy, pz + fz)
        local dx, dy, dz = bx - ax, by - ay, bz - az
        -- the same direction when the Steering Wheel was at 0 (the hand just grabbed): turn it back by the Steering Wheel's angle
        local a = StubSteer.wheelAngle(cab.vehicle)
        local ox = dx * math.cos(a) - dz * math.sin(a)
        local oy = dy
        local oz = dx * math.sin(a) + dz * math.cos(a)
        -- at the grab the hand was at tracking identity rotation: forward is world +Z from the cab at the origin
        local ex, ey, ez = worldToLocal(base, 0, 0, 0)
        local tx, ty, tz = worldToLocal(base, 0, 0, 1)
        local ux, uy, uz = tx - ex, ty - ey, tz - ez
        assert(math.abs(ox - ux) < 1e-3 and math.abs(oy - uy) < 1e-3 and math.abs(oz - uz) < 1e-3,
            string.format("forward turned back (%.3f %.3f %.3f) should be the grab-time forward (%.3f %.3f %.3f)", ox, oy, oz, ux, uy, uz))
    )luau", "=pinnedRotation"), 0);
}

TEST_F(CompanionModTest, GrabbingPulsesTheGrabbingHandOnceAndLettingGoIsSilent) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    BRING_HAND(kRight, RimPoint(L, kRimRadius, 0.5));
    EXPECT_EQ(headset.HapticPulses().size(), 0u) << "reaching the rim is silent";
    headset.SetHandInputs(kRight, Grip(1.0f));
    FRAMES(1);
    ASSERT_EQ(headset.HapticPulses().size(), 1u) << "one pulse when the hand takes hold";
    EXPECT_EQ(headset.HapticPulses()[0].hand, 1) << "in the hand that grabbed";
    EXPECT_GT(headset.HapticPulses()[0].amplitude, 0.0f);
    EXPECT_LE(headset.HapticPulses()[0].duration, 60 * 1000 * 1000) << "a short one";

    FRAMES(10);
    EXPECT_EQ(headset.HapticPulses().size(), 1u) << "no continuous rumble";
    headset.SetHandInputs(kRight, Grip(0.0f));
    FRAMES(5);
    EXPECT_EQ(headset.HapticPulses().size(), 1u) << "nothing on release";
}

TEST_F(CompanionModTest, GrabbingAwayFromTheRimIsSilent) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    GRAB(kRight, RimPoint(L, 0.6, 0.5));
    EXPECT_EQ(headset.HapticPulses().size(), 0u) << "a grip squeezed far from the Steering Wheel takes nothing";
}

TEST_F(CompanionModTest, ReachingFullLockPulsesFirmlyOnceAndAgainOnlyAfterLeavingTheStop) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    GRAB(kRight, RimPoint(L, kRimRadius, 0.5));
    ASSERT_EQ(headset.HapticPulses().size(), 1u);
    const auto grabPulse = headset.HapticPulses()[0];

    TURN_HAND_FROM_TO(kRight, 0.5, 0.5 + kFullLock - 0.2, 0.1);
    EXPECT_EQ(headset.HapticPulses().size(), 1u) << "nothing before the stop";
    TURN_HAND_FROM_TO(kRight, 0.5 + kFullLock - 0.2, 0.5 + kFullLock + 0.3, 0.1);
    FRAMES(30);
    ASSERT_EQ(headset.HapticPulses().size(), 2u) << "one pulse when the target reaches full lock";
    const auto lockPulse = headset.HapticPulses()[1];
    EXPECT_EQ(lockPulse.hand, 1);
    EXPECT_GT(lockPulse.amplitude, grabPulse.amplitude) << "firmer than the grab";
    EXPECT_GT(lockPulse.duration, grabPulse.duration);
    EXPECT_NEAR(WheelAngle(L), kFullLock, 0.02) << "the Steering Wheel is at the stop";

    TURN_HAND_FROM_TO(kRight, 0.5 + kFullLock + 0.3, 0.5 + kFullLock + 0.45, 0.05);
    FRAMES(10);
    EXPECT_EQ(headset.HapticPulses().size(), 2u) << "no repeat while at the stop";

    TURN_HAND_FROM_TO(kRight, 0.5 + kFullLock + 0.45, 0.5 + kFullLock - 0.4, 0.05);
    FRAMES(10);
    EXPECT_EQ(headset.HapticPulses().size(), 2u) << "leaving the stop is silent";
    TURN_HAND_FROM_TO(kRight, 0.5 + kFullLock - 0.4, 0.5 + kFullLock + 0.6, 0.05);
    FRAMES(10);
    EXPECT_EQ(headset.HapticPulses().size(), 3u) << "reaching it again";

    headset.SetHandInputs(kRight, Grip(0.0f));
    FRAMES(5);
    EXPECT_EQ(headset.HapticPulses().size(), 3u) << "nothing on release";
    EXPECT_EQ(PulsesTo(headset, 0), 0u) << "the other hand felt nothing";
}

TEST_F(CompanionModTest, EveryHoldingHandFeelsTheStopWhenTwoHandsTurnTheSteeringWheelToFullLock) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    const double pi = 3.14159265358979;
    GRAB(kRight, RimPoint(L, kRimRadius, 0.5));
    GRAB(kLeft, RimPoint(L, kRimRadius, 0.5 + pi));
    ASSERT_EQ(PulsesTo(headset, 1), 1u);
    ASSERT_EQ(PulsesTo(headset, 0), 1u) << "each hand felt its own grab";

    for (int step = 1; step <= 25; ++step) {
        const double turn = 0.1 * step;
        headset.SetHandPose(kRight, HandAtWorld(RimPoint(L, kRimRadius, 0.5 + turn)));
        headset.SetHandPose(kLeft, HandAtWorld(RimPoint(L, kRimRadius, 0.5 + pi + turn)));
        FRAMES(2);
    }
    FRAMES(20);
    EXPECT_NEAR(WheelAngle(L), kFullLock, 0.02);
    EXPECT_EQ(PulsesTo(headset, 1), 2u) << "the right hand felt the stop";
    EXPECT_EQ(PulsesTo(headset, 0), 2u) << "and so did the left hand, once";
}

TEST_F(CompanionModTest, ASecondHandTakingHoldAtTheStopFeelsOnlyItsOwnGrab) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    GRAB(kRight, RimPoint(L, kRimRadius, 0.5));
    TURN_HAND_FROM_TO(kRight, 0.5, 0.5 + kFullLock + 0.1, 0.1);
    FRAMES(30);
    ASSERT_NEAR(WheelAngle(L), kFullLock, 0.02);
    ASSERT_EQ(PulsesTo(headset, 1), 2u) << "the grab and the stop";

    GRAB(kLeft, RimPoint(L, kRimRadius, 0.5 + kFullLock + 0.1 + 3.14159265358979));
    FRAMES(10);
    EXPECT_EQ(PulsesTo(headset, 0), 1u) << "the left hand felt its grab and nothing more: the Steering Wheel was at the stop already";
    EXPECT_EQ(PulsesTo(headset, 1), 2u) << "and the right hand felt nothing new";
}

TEST_F(CompanionModTest, AFirstHandTakingHoldAtTheStopFeelsOnlyItsGrabAndTheStopOnlyAfterLeavingItAndReturning) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, SteerableCabOf120("rotatedTime = 1")));
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        local tick = StubSteer.tick
        StubSteer.tick = function(dt)
            StubSteer.gamepad(cab.vehicle, -1)
            tick(dt)
        end
    )luau", "=gamepadAtFullLock"), 0);
    SetGameTime(10000);
    FRAMES(3);
    ASSERT_NEAR(WheelAngle(L), kFullLock, 1e-6) << "the Steering Wheel is at the stop";
    GRAB(kRight, RimPoint(L, kRimRadius, 0.5));
    FRAMES(5);
    EXPECT_EQ(PulsesTo(headset, 1), 1u) << "the hand felt its grab and not the stop it was already at";

    TURN_HAND_FROM_TO(kRight, 0.5, 0.1, 0.1);
    FRAMES(10);
    EXPECT_EQ(PulsesTo(headset, 1), 1u) << "leaving the stop is silent";
    TURN_HAND_FROM_TO(kRight, 0.1, 0.9, 0.1);
    FRAMES(10);
    EXPECT_EQ(PulsesTo(headset, 1), 2u) << "and reaching it again is felt once";
}

TEST_F(CompanionModTest, TheDiagnosticsReportHowFarTheRealHandIsFromItsPinnedPoint) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    GRAB(kRight, RimPoint(L, kRimRadius, 0.5));
    headset.SetHandPose(kRight, HandAtWorld(RimPoint(L, kRimRadius + 0.12, 0.5)));
    FRAMES(2);

    const std::string report = EvalLua(L, "runCommand('vrWheelGrabDiagnostics')");
    EXPECT_NE(report.find("0.12 m from its pinned point"), std::string::npos) << report;
    EXPECT_GE(CountLogLines("0.12 m from its pinned point"), 1) << "also in the game log";
}

}
#undef TURN_HAND_FROM_TO

#undef WHEEL_GRAB_PRE_FRAME_EXTRA_LUA
#define WHEEL_GRAB_PRE_FRAME_EXTRA_LUA "if StubIC.tick then StubIC.tick() end"

namespace pointer {

FakeOpenXrControllers::Inputs Trigger(float value) {
    FakeOpenXrControllers::Inputs inputs;
    inputs.trigger = value;
    return inputs;
}

void StartMod(lua_State* L, fs25vr::VRBridge& bridge, bool interactiveControlOn = false) {
    ASSERT_TRUE(bridge.Inject(L));
    ASSERT_EQ(LoadCompanionModChecked(L), 0);
    ASSERT_EQ(RunLuauChunk(L, StubChunk("scene_graph"), "=sceneGraph"), 0);
    ASSERT_EQ(RunLuauChunk(L, StubChunk("steering_vehicle"), "=steeringVehicle"), 0);
    ASSERT_EQ(RunLuauChunk(L, StubChunk("interactive_control"), "=interactiveControl"), 0);
    ASSERT_EQ(RunLuauChunk(L, StubChunk("console"), "=consoleStubs"), 0);
    ASSERT_EQ(RunLuauChunk(L, "StubIC.install('ok'); StubSteer.install()", "=install"), 0);
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        local cab = StubScene.cab({})
        StubSteer.equip(cab.vehicle, { parent = cab.parent })
        _G.cab = cab
    )luau", "=scene"), 0);
    ASSERT_EQ(RunLuauChunk(L, std::string("StubIC.equip(cab.vehicle, ") + (interactiveControlOn ? "true" : "false") + ")",
                           "=equipIc"), 0);
    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:loadMap('x')", "=loadMap"), 0);
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        StubIC.addPoint('rightPoint', -0.3, 1.5, 2.3)
        StubIC.addPoint('leftPoint', 0.3, 1.5, 2.3)
    )luau", "=addPoints"), 0);
}

std::string PointerHand(lua_State* L) { return EvalLua(L, "VRCompanion:getPointerHand()"); }
std::string PointerRay(lua_State* L) { return EvalLua(L, "VRCompanion:getPointerRay()"); }
std::string Executed(lua_State* L) { return EvalLua(L, "table.concat(StubIC.executed, ',')"); }
std::string InteractiveControlState(lua_State* L) {
    return EvalLua(L, "cab.vehicle:isInteractiveControlActivated()");
}
std::string InteractiveControlWrites(lua_State* L) { return EvalLua(L, "#StubIC.stateWrites"); }

#define POINT_AT_OWN_CLICK_POINT(hand) \
    do { \
        const float side_ = (hand) == kRight ? 0.3f : -0.3f; \
        headset.SetHandPointing((hand), HandAt(side_ - 0.1f, 0.0f, -0.3f)); \
        FRAMES(1); \
        headset.SetHandPointing((hand), HandAt(side_, 0.0f, -0.3f)); \
        FRAMES(3); \
    } while (0)

TEST_F(CompanionModTest, AHandThatGrabsTheSteeringWheelStopsBeingThePointerHandAndItsPointerRayDisappears) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    BRING_HAND(kRight, RimPoint(L, kRimRadius, 0.0));
    ASSERT_EQ(PointerHand(L), "1") << "the only hand in use points";
    ASSERT_NE(PointerRay(L), "nil") << "and casts a Pointer Ray";

    headset.SetHandInputs(kRight, Grip(1.0f));
    FRAMES(1);
    ASSERT_EQ(EvalLua(L, "VRCompanion:isHandHoldingSteeringWheel(1)"), "true") << "the grab took";

    EXPECT_EQ(PointerHand(L), "nil") << "a hand holding the Steering Wheel does not point";
    EXPECT_EQ(PointerRay(L), "nil") << "and casts no Pointer Ray";
}

TEST_F(CompanionModTest, AHoldingHandNeverBecomesThePointerHandHoweverItMovesAndStaysInUse) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    GRAB(kRight, RimPoint(L, kRimRadius, 0.0));
    ASSERT_EQ(EvalLua(L, "VRCompanion:isHandHoldingSteeringWheel(1)"), "true");
    for (int step = 1; step <= 6; ++step) {
        TURN_HAND_TO(kRight, 0.15 * step);
        EXPECT_EQ(PointerHand(L), "nil") << "turning the Steering Wheel, step " << step;
        EXPECT_EQ(PointerRay(L), "nil") << "turning the Steering Wheel, step " << step;
    }
    EXPECT_EQ(EvalLua(L, "VRCompanion:isHandHoldingSteeringWheel(1)"), "true") << "still holding";

    AdvanceGameTime(5000);
    FRAMES(3);
    EXPECT_EQ(EvalLua(L, "VRCompanion:isHandInUse(1)"), "true") << "a hand holding the Steering Wheel is still in use";
    EXPECT_EQ(PointerHand(L), "nil");
}

TEST_F(CompanionModTest, AfterReleaseTheHandPointsAgainAsUsual) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    GRAB(kRight, RimPoint(L, kRimRadius, 0.0));
    AdvanceGameTime(5000);
    FRAMES(3);
    ASSERT_EQ(PointerHand(L), "nil");

    headset.SetHandInputs(kRight, Grip(0.0f));
    FRAMES(1);
    EXPECT_EQ(EvalLua(L, "VRCompanion:isSteeringWheelHeld()"), "false") << "the grip was let go";
    EXPECT_EQ(PointerHand(L), "1") << "the hand that held the Steering Wheel is the Pointer Hand again";
    EXPECT_NE(PointerRay(L), "nil") << "and casts its Pointer Ray again";
}

TEST_F(CompanionModTest, TheFreeHandBecomesThePointerHandAndClicksAClickPointWhileTheOtherHandSteers) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    GRAB(kRight, RimPoint(L, kRimRadius, 0.0));
    ASSERT_EQ(PointerHand(L), "nil");
    POINT_AT_OWN_CLICK_POINT(kLeft);

    EXPECT_EQ(PointerHand(L), "0") << "the free hand is the Pointer Hand";
    EXPECT_EQ(EvalLua(L, "StubIC.selected()"), "leftPoint") << "its Pointer Ray selects its Click Point";

    headset.SetHandInputs(kLeft, Trigger(1.0f));
    FRAMES(1);
    EXPECT_EQ(Executed(L), "leftPoint") << "its trigger clicks it";

    headset.SetHandInputs(kRight, [] { auto inputs = Grip(1.0f); inputs.trigger = 1.0f; return inputs; }());
    for (int step = 1; step <= 4; ++step) {
        TURN_HAND_TO(kRight, 0.2 * step);
    }
    FRAMES(30);
    EXPECT_NEAR(Number(L, "StubSteer.wheelAngle(cab.vehicle)"), 0.8, 0.02) << "the Steering Wheel turned with the holding hand";
    EXPECT_EQ(PointerHand(L), "0");
    EXPECT_EQ(Executed(L), "leftPoint") << "the holding hand's trigger clicked nothing";
}

TEST_F(CompanionModTest, ThePointerHandThatGrabsTheSteeringWheelPassesThePointerHandToTheOtherHandInUse) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    BRING_HAND(kRight, RimPoint(L, kRimRadius, 0.0));
    POINT_AT_OWN_CLICK_POINT(kLeft);
    ASSERT_EQ(PointerHand(L), "1") << "the right hand has been the Pointer Hand since it was picked up";
    ASSERT_NE(PointerRay(L), "nil") << "it casts a Pointer Ray";
    ASSERT_NEAR(Number(L, "VRCompanion:getPointerRay().ox"), 0.175, 0.01) << "from the rim of the Steering Wheel";

    headset.SetHandInputs(kRight, Grip(1.0f));
    FRAMES(3);
    ASSERT_EQ(EvalLua(L, "VRCompanion:isHandHoldingSteeringWheel(1)"), "true");
    EXPECT_EQ(PointerHand(L), "0") << "the left hand takes over without a trigger pull";
    EXPECT_EQ(EvalLua(L, "StubIC.selected()"), "leftPoint");
    EXPECT_EQ(EvalLua(L, "string.format('%.2f', VRCompanion:getPointerRay().ox)"), "0.30") << "the ray is the left hand's";

    headset.SetHandInputs(kRight, Grip(0.0f));
    FRAMES(3);
    EXPECT_EQ(PointerHand(L), "0") << "letting go does not take the Pointer Hand back";
    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(1);
    EXPECT_EQ(PointerHand(L), "1") << "a trigger pull on the released hand does";
}

TEST_F(CompanionModTest, GrabbingAndReleasingTheSteeringWheelWritesNoInteractiveControlState) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, false));
    SetGameTime(10000);

    BRING_HAND(kRight, RimPoint(L, kRimRadius, 0.0));
    ASSERT_EQ(InteractiveControlWrites(L), "1") << "picking up the Pointer Hand switched Interactive Control on";
    ASSERT_EQ(InteractiveControlState(L), "true");

    headset.SetHandInputs(kRight, Grip(1.0f));
    FRAMES(3);
    ASSERT_EQ(EvalLua(L, "VRCompanion:isSteeringWheelHeld()"), "true");
    EXPECT_EQ(InteractiveControlWrites(L), "1") << "grabbing wrote nothing";
    EXPECT_EQ(InteractiveControlState(L), "true") << "Interactive Control stays as it was while the only hand holds on";

    AdvanceGameTime(5000);
    FRAMES(5);
    EXPECT_EQ(InteractiveControlWrites(L), "1") << "holding on for a long time wrote nothing";

    headset.SetHandInputs(kRight, Grip(0.0f));
    FRAMES(3);
    ASSERT_EQ(EvalLua(L, "VRCompanion:isSteeringWheelHeld()"), "false");
    EXPECT_EQ(InteractiveControlWrites(L), "1") << "releasing wrote nothing";
    EXPECT_EQ(InteractiveControlState(L), "true");
}

TEST_F(CompanionModTest, AnInteractiveControlThatWasOnAlreadyIsNeverWrittenByGrabbingAndReleasing) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, true));
    SetGameTime(10000);

    GRAB(kRight, RimPoint(L, kRimRadius, 0.0));
    FRAMES(3);
    headset.SetHandInputs(kRight, Grip(0.0f));
    FRAMES(3);
    EXPECT_EQ(InteractiveControlWrites(L), "0") << "an Interactive Control that was on is left alone";
    EXPECT_EQ(InteractiveControlState(L), "true");
}

TEST_F(CompanionModTest, ReleasingATwoHandedWheelGrabFallsBackToTheConfiguredToolHandAsPointerHand) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    GRAB(kRight, RimPoint(L, kRimRadius, 0.0));
    GRAB(kLeft, RimPoint(L, kRimRadius, kPi));
    ASSERT_EQ(EvalLua(L, "VRCompanion:isHandHoldingSteeringWheel(0)"), "true");
    ASSERT_EQ(EvalLua(L, "VRCompanion:isHandHoldingSteeringWheel(1)"), "true");
    ASSERT_EQ(PointerHand(L), "nil");

    headset.SetHandInputs(kLeft, Grip(0.0f));
    headset.SetHandInputs(kRight, Grip(0.0f));
    FRAMES(1);
    EXPECT_EQ(EvalLua(L, "VRCompanion:isSteeringWheelHeld()"), "false");
    EXPECT_EQ(PointerHand(L), "1");

    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:setToolHand(VRCompanion.MOTION_HAND_LEFT, false)", "=toolHandLeft"), 0);
    GRAB(kRight, RimPoint(L, kRimRadius, 0.0));
    GRAB(kLeft, RimPoint(L, kRimRadius, kPi));
    ASSERT_EQ(PointerHand(L), "nil");

    headset.SetHandInputs(kLeft, Grip(0.0f));
    headset.SetHandInputs(kRight, Grip(0.0f));
    FRAMES(1);
    EXPECT_EQ(PointerHand(L), "0");
}

TEST_F(CompanionModTest, NoHoverLabelIsDrawnForAHandHoldingTheSteeringWheel) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, true));
    ASSERT_EQ(RunLuauChunk(L, StubInstalled("text_draw", "StubText.install()").c_str(), "=textDraw"), 0);
    ASSERT_EQ(RunLuauChunk(L, "VRCompanion.pointerLabelsEnabled = true", "=labelsOn"), 0);
    ASSERT_EQ(RunLuauChunk(L, "for _, point in ipairs(StubIC.points) do point.interactiveController.negText = 'Start ' .. point.name end", "=texts"), 0);
    SetGameTime(10000);

    POINT_AT_OWN_CLICK_POINT(kLeft);
    ASSERT_EQ(EvalLua(L, "StubIC.selected()"), "leftPoint");
    ASSERT_EQ(EvalLua(L, "(function() StubText.drawPass(); return StubText.texts() end)()"), "Start leftPoint|Start leftPoint")
        << "the Pointer Hand's ray carries the label";

    BRING_HAND(kLeft, RimPoint(L, kRimRadius, 0.0));
    headset.SetHandInputs(kLeft, Grip(1.0f));
    FRAMES(3);
    ASSERT_EQ(EvalLua(L, "VRCompanion:isHandHoldingSteeringWheel(0)"), "true");
    ASSERT_EQ(PointerRay(L), "nil");
    EXPECT_EQ(EvalLua(L, "#StubText.drawPass()"), "0") << "a hand holding the Steering Wheel draws no label";
}

}
#undef POINT_AT_OWN_CLICK_POINT
#undef WHEEL_GRAB_PRE_FRAME_EXTRA_LUA
#define WHEEL_GRAB_PRE_FRAME_EXTRA_LUA ""

}
