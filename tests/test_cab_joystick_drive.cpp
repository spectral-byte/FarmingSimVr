#define CAB_JOYSTICK_PRE_FRAME_EXTRA_LUA "if StubSteer then StubSteer.tick(16.667) end if StubDrive and StubDrive.tick then StubDrive.tick() end"

#include "cab_joystick_axes_support.h"
#include "cab_joystick_skid_steer_support.h"
#include "input/virtual_gamepad.h"
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace {

using namespace cab_joystick_test;

void StartDriveJoystickMod(lua_State* L, fs25vr::VRBridge& bridge, const std::string& options = "") {
    static const std::string stubs =
        StubChunk("steering_vehicle") + "\n" + StubChunk("cylindered_skid_steer") + "\n" + StubChunk("drive_joystick_vehicle");
    StartOptions start;
    start.extraStubs = stubs.c_str();
    ASSERT_NO_FATAL_FAILURE(StartCabControlsMod(L, bridge, "StubDrive.cab({ " + options + " })\n", start));
}

std::string CabControlsDiagnostics(lua_State* L) { return EvalLua(L, "runCommand('vrCabControlsDiagnostics')"); }

std::string WheelGrabDiagnostics(lua_State* L) { return EvalLua(L, "runCommand('vrWheelGrabDiagnostics')"); }

bool RimWasMeasured(lua_State* L) { return EvalLua(L, "tostring(next(StubSteer.sphereQueries) ~= nil)") == "true"; }

Point DriveHandAt(lua_State* L, double degrees, double forwardDegrees = 0.0) {
    const std::string call = "StubDrive.handAt(" + std::to_string(degrees) + ", " + std::to_string(forwardDegrees) + ")";
    return { Number(L, "select(1, " + call + ")"), Number(L, "select(2, " + call + ")"), Number(L, "select(3, " + call + ")") };
}

int SteeringCalls(lua_State* L) { return static_cast<int>(Number(L, "#StubSteer.calls")); }

double LastSteering(lua_State* L) {
    return Number(L, "StubSteer.calls[#StubSteer.calls] and StubSteer.calls[#StubSteer.calls].value or 0/0");
}

void ClearSteeringCalls(lua_State* L) { EXPECT_EQ(RunLuauChunk(L, "StubSteer.calls = {}", "=clearSteeringCalls"), 0); }

int SteeringCallsWithValue(lua_State* L, double value) {
    return static_cast<int>(Number(L, "(function() local n = 0 for _, call in ipairs(StubSteer.calls) do "
                                      "if math.abs(call.value - (" + std::to_string(value) + ")) < 1e-6 then n = n + 1 end end return n end)()"));
}

int PedalCalls(lua_State* L) { return static_cast<int>(Number(L, "#StubSteer.pedalCalls")); }

int PedalCallsNamed(lua_State* L, const std::string& pedal) {
    return static_cast<int>(Number(L, "(function() local n = 0 for _, call in ipairs(StubSteer.pedalCalls) do "
                                      "if call.pedal == '" + pedal + "' then n = n + 1 end end return n end)()"));
}

double LastPedalValue(lua_State* L, const std::string& pedal) {
    return Number(L, "(function() for i = #StubSteer.pedalCalls, 1, -1 do local call = StubSteer.pedalCalls[i] "
                     "if call.pedal == '" + pedal + "' then return call.value end end return 0/0 end)()");
}

int PedalCallsWithValue(lua_State* L, double value) {
    return static_cast<int>(Number(L, "(function() local n = 0 for _, call in ipairs(StubSteer.pedalCalls) do "
                                      "if math.abs(call.value - (" + std::to_string(value) + ")) < 1e-6 then n = n + 1 end end return n end)()"));
}

void ClearPedalCalls(lua_State* L) { EXPECT_EQ(RunLuauChunk(L, "StubSteer.pedalCalls = {}", "=clearPedalCalls"), 0); }

double CruiseState(lua_State* L) { return Number(L, "cab.vehicle.spec_drivable.cruiseControl.state"); }

int CruiseCallsByAnyoneButTheGame(lua_State* L) { return static_cast<int>(Number(L, "StubDrive.cruiseCallsByAnyoneButTheGame()")); }

int DirectionEvents(lua_State* L, const std::string& shiftType) {
    return static_cast<int>(Number(L, "StubDrive.eventsOfType('" + shiftType + "')"));
}

int AllDirectionEvents(lua_State* L) { return static_cast<int>(Number(L, "#StubDrive.directionEvents")); }

double SelectedDirection(lua_State* L) { return Number(L, "StubDrive.direction()"); }

void SetVehicleSpeed(lua_State* L, double kmh) {
    EXPECT_EQ(RunLuauChunk(L, "StubDrive.setSpeed(" + std::to_string(kmh) + ")", "=setSpeed"), 0);
}

double DriveStickAngle(lua_State* L) { return Number(L, "StubSteer.wheelAngle(cab.vehicle)"); }

constexpr const char* kStepAside = "the vehicle steers with a Drive Joystick";
constexpr const char* kStepAsideLog = "Wheel Grab: unavailable (the vehicle steers with a Drive Joystick)";

TEST_F(CompanionModTest, ASkidSteersLeftStickIsListedAsADriveJoystickWithSteeringAndDriveAxesAndItsGrabPointAtTheHand) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
    SetGameTime(10000);
    CAB_FRAMES(2);

    const std::string reply = CabControlsDiagnostics(L);
    EXPECT_TRUE(Contains(reply, "Drive Joystick: joystickLeft (node ")) << reply;
    EXPECT_TRUE(Contains(reply, "axes: steering, drive, grab point player_leftHand, 0.43 m from the pivot")) << reply;
}

TEST_F(CompanionModTest, AStickThatOnlySteersIsListedWithItsSteeringAxisAloneWhenNoSpeedDashboardTiltsIt) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "noSpeedDir = true"));
    SetGameTime(10000);
    CAB_FRAMES(2);

    const std::string reply = CabControlsDiagnostics(L);
    EXPECT_TRUE(Contains(reply, "Drive Joystick: joystickLeft (node ")) << reply;
    EXPECT_TRUE(Contains(reply, "axes: steering, grab point player_leftHand, 0.43 m from the pivot")) << reply;
}

TEST_F(CompanionModTest, ADriveJoysticksGrabPointIsItsSteeringNodeWhenTheGameNamesNoHandTargetForIt) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "noHandTarget = true"));
    SetGameTime(10000);
    CAB_FRAMES(2);

    EXPECT_TRUE(Contains(CabControlsDiagnostics(L), "axes: steering, drive, grab point joystickLeft, 0.00 m from the pivot"));
}

TEST_F(CompanionModTest, ADriveJoysticksSteeringRotationOfEitherSignCountsAsSmall) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "noSpeedDir = true, degrees = -14"));
    SetGameTime(10000);
    CAB_FRAMES(2);

    EXPECT_TRUE(Contains(CabControlsDiagnostics(L), "Drive Joystick: joystickLeft (node "));
}

#define CHECK_WHEEL_GRAB_STEPS_ASIDE(options) \
    do { \
        FakeTrackedHeadset headset; \
        fs25vr::VRBridge bridge(headset.manager, nullptr); \
        ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, (options))); \
        SetGameTime(10000); \
        s_capturedLogs.clear(); \
        CAB_FRAMES(5); \
        const std::string reply = WheelGrabDiagnostics(L); \
        EXPECT_TRUE(Contains(reply, std::string("available: no (") + kStepAside + ")")) << reply; \
        EXPECT_TRUE(Contains(reply, "Steering Wheel: none")) << reply; \
        EXPECT_EQ(CountLogLines(kStepAsideLog), 1) << "said once, not every frame"; \
        EXPECT_FALSE(RimWasMeasured(L)) << "a rim was measured on the Drive Joystick"; \
        EXPECT_EQ(EvalLua(L, "tostring(VRCompanion:isWheelGrabAvailable())"), "false"); \
    } while (0)

TEST_F(CompanionModTest, WheelGrabStepsAsideOnASkidSteersDriveJoystickAndSaysWhyOnceWithoutMeasuringARim) {
    CHECK_WHEEL_GRAB_STEPS_ASIDE("bounds = 'normal'");
}

TEST_F(CompanionModTest, WheelGrabStepsAsideOnASteerOnlyDriveJoystickAndSaysWhyOnceWithoutMeasuringARim) {
    CHECK_WHEEL_GRAB_STEPS_ASIDE("noSpeedDir = true, bounds = 'normal'");
}

TEST_F(CompanionModTest, WheelGrabStepsAsideOnADriveJoystickWhileCabControlsAreOff) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrCabControls', 'off')", "=cabControlsOff"), 0);
    SetGameTime(10000);
    CAB_FRAMES(3);

    EXPECT_TRUE(Contains(WheelGrabDiagnostics(L), std::string("available: no (") + kStepAside + ")"));
}

TEST_F(CompanionModTest, ASteeringNodeThatTurnsAboutAVerticalAxisIsNoDriveJoystickAndWheelGrabKeepsMeasuringItsRim) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "verticalAxis = true, degrees = 20, bounds = 'normal'"));
    SetGameTime(10000);
    s_capturedLogs.clear();
    CAB_FRAMES(5);

    EXPECT_FALSE(Contains(CabControlsDiagnostics(L), "Drive Joystick")) << CabControlsDiagnostics(L);
    const std::string reply = WheelGrabDiagnostics(L);
    EXPECT_TRUE(Contains(reply, "available: yes")) << reply;
    EXPECT_TRUE(Contains(reply, "Steering Wheel: found")) << reply;
    EXPECT_TRUE(RimWasMeasured(L)) << "Wheel Grab behaves as before on a handlebar";
    EXPECT_EQ(CountLogLines(kStepAside), 0);
}

TEST_F(CompanionModTest, AVehicleWithANormalSteeringWheelHasNoDriveJoystickAndStaysWithWheelGrab) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "normalWheel = true, bounds = 'normal'"));
    SetGameTime(10000);
    s_capturedLogs.clear();
    CAB_FRAMES(5);

    EXPECT_FALSE(Contains(CabControlsDiagnostics(L), "Drive Joystick")) << CabControlsDiagnostics(L);
    const std::string reply = WheelGrabDiagnostics(L);
    EXPECT_TRUE(Contains(reply, "available: yes")) << reply;
    EXPECT_TRUE(RimWasMeasured(L));
    EXPECT_EQ(CountLogLines(kStepAside), 0);
}

TEST_F(CompanionModTest, ADriveJoystickAloneMakesCabControlsAvailableWithNothingToGrabYet) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "noLoaderStick = true"));
    SetGameTime(10000);
    CAB_FRAMES(3);

    const std::string reply = CabControlsDiagnostics(L);
    EXPECT_TRUE(Contains(reply, "available: yes")) << reply;
    EXPECT_TRUE(Contains(reply, "Cab Joysticks: 0 found")) << reply;
    EXPECT_TRUE(Contains(reply, "Drive Joystick: joystickLeft")) << reply;
    EXPECT_EQ(CountLogLines("the vehicle has no Cab Joysticks"), 0);
}

TEST_F(CompanionModTest, ANormalWheelVehicleWithNoCabJoysticksStillReportsThatItHasNone) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "normalWheel = true, noLoaderStick = true"));
    SetGameTime(10000);
    CAB_FRAMES(3);

    EXPECT_TRUE(Contains(CabControlsDiagnostics(L), "available: no (the vehicle has no Cab Joysticks)"));
}

TEST_F(CompanionModTest, AVehicleWhoseGeometryCannotBeReadYetIsLookedAtAgainAndBecomesADriveJoystickOnceItCan) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "noRootNode = true"));
    SetGameTime(10000);
    CAB_FRAMES(5);
    EXPECT_FALSE(Contains(CabControlsDiagnostics(L), "Drive Joystick:")) << CabControlsDiagnostics(L);

    ASSERT_EQ(RunLuauChunk(L, "cab.vehicle.rootNode = cab.parent", "=rootNodeReady"), 0);
    CAB_FRAMES(3);
    const std::string reply = CabControlsDiagnostics(L);
    EXPECT_TRUE(Contains(reply, "Drive Joystick: joystickLeft (node ")) << reply;
    EXPECT_TRUE(Contains(WheelGrabDiagnostics(L), std::string("available: no (") + kStepAside + ")"));
}

TEST_F(CompanionModTest, TheDriveJoysticksNodeGeometryIsReadOnceForAControlledVehicleAndNeverPerUpdate) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        driveGeometryReads = 0
        local original = localToLocal
        localToLocal = function(node, ...)
            if node == driveStick then driveGeometryReads = driveGeometryReads + 1 end
            return original(node, ...)
        end
    )luau", "=countGeometry"), 0);
    SetGameTime(10000);
    CAB_FRAMES(3);
    const double afterFirstUpdates = Number(L, "driveGeometryReads");
    EXPECT_GT(afterFirstUpdates, 0.0) << "the geometry was read at all";

    CAB_FRAMES(50);
    EXPECT_EQ(Number(L, "driveGeometryReads"), afterFirstUpdates) << "the geometry was read again";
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

namespace drive_holding {

struct Situation {
    const char* name;
    const char* beginCode;
    const char* endCode;
    bool sendsNeutral = true;
    bool handStaysTracked = true;
};

std::vector<Situation> Situations() {
    return {
        { "a menu opens", "g_gui.visible = true", "g_gui.visible = false" },
        { "2D Floating Window Mode starts", "VRCompanion:set2DViewActive(true)", "VRCompanion:set2DViewActive(false)" },
        { "the camera becomes an Outside Camera", "StubSteer.changeCamera(cab.vehicle, { isInside = false })",
          "StubSteer.changeCamera(cab.vehicle, cab.cam)" },
        { "the camera becomes a passenger camera", "StubSteer.changeCamera(cab.vehicle, { isInside = true, isPassengerCamera = true })",
          "StubSteer.changeCamera(cab.vehicle, cab.cam)" },
        { "a hired helper starts driving", "StubSteer.setHelper(cab.vehicle, true)", "StubSteer.setHelper(cab.vehicle, false)" },
        { "the player gets out", "g_currentMission.controlledVehicle = nil", "g_currentMission.controlledVehicle = cab.vehicle" },
        { "Cab Controls are switched off", "runCommand('vrCabControls', 'off')", "runCommand('vrCabControls', 'on')" },
        { "Motion Controllers are switched off", "runCommand('vrMotionControllers', 'off')", "runCommand('vrMotionControllers', 'on')" },
    };
}

TEST_F(CompanionModTest, EveryWayAHoldOnTheDriveJoystickEndsSendsSteeringZeroOnceWhereTheVehicleIsStillControlledAndGivesSteeringBackToTheGame) {
    for (const Situation& situation : Situations()) {
        FreshState(L);
        FakeTrackedHeadset headset;
        fs25vr::VRBridge bridge(headset.manager, nullptr);
        ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
        SetGameTime(10000);

        CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
        CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 11.0));
        CAB_FRAMES(3);
        ASSERT_TRUE(Holds(L, kLeft)) << situation.name << ": held to begin with";
        ASSERT_NEAR(LastSteering(L), -0.5, 1e-4) << situation.name;

        s_capturedLogs.clear();
        ClearSteeringCalls(L);
        ASSERT_EQ(RunLuauChunk(L, situation.beginCode, "=begin"), 0) << situation.name;
        CAB_FRAMES(1);
        EXPECT_FALSE(Holds(L, kLeft)) << situation.name << ": the hand still held the Drive Joystick";
        EXPECT_EQ(SteeringCalls(L), situation.sendsNeutral ? 1 : 0) << situation.name << ": one call, the neutral, only where the vehicle is still controlled";
        if (situation.sendsNeutral) EXPECT_EQ(LastSteering(L), 0.0) << situation.name << ": and it was zero";
        EXPECT_EQ(CountLogLines("hand let go of the Drive Joystick"), 1) << situation.name;

        headset.SetHandPose(kLeft, HandAtWorld(DriveHandAt(L, 20.0)), situation.handStaysTracked);
        CAB_FRAMES(30);
        EXPECT_EQ(SteeringCalls(L), situation.sendsNeutral ? 1 : 0) << situation.name << ": steering went on";

        ASSERT_EQ(RunLuauChunk(L, situation.endCode, "=end"), 0) << situation.name;
        CAB_FRAMES(2);
        ClearSteeringCalls(L);
        ASSERT_EQ(RunLuauChunk(L, "StubSteer.gamepad(cab.vehicle, 0.66)", "=gamepadAfter"), 0);
        EXPECT_EQ(SteeringCallsWithValue(L, 0.66), 1) << situation.name << ": the game's own steering did not return";
    }
}

TEST_F(CompanionModTest, ALostHandTrackingAndAHandPulledFarFromTheDriveJoystickBothEndTheHoldWithOneSteeringZero) {
    for (const bool lostTracking : { true, false }) {
        FreshState(L);
        FakeTrackedHeadset headset;
        fs25vr::VRBridge bridge(headset.manager, nullptr);
        ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
        SetGameTime(10000);

        CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
        CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 11.0));
        CAB_FRAMES(3);
        ASSERT_TRUE(Holds(L, kLeft));
        ClearSteeringCalls(L);

        if (lostTracking) {
            headset.SetHandTracked(kLeft, false);
            CAB_FRAMES(2);
        } else {
            Point away = DriveHandAt(L, 11.0);
            away.x += 0.4;
            CAB_MOVE_HAND_TO(kLeft, away);
            CAB_FRAMES(2);
        }
        EXPECT_FALSE(Holds(L, kLeft)) << lostTracking;
        EXPECT_EQ(SteeringCalls(L), 1) << lostTracking;
        EXPECT_EQ(LastSteering(L), 0.0) << lostTracking;
        EXPECT_EQ(CountLogLines(lostTracking ? "the hand lost tracking" : "the hand was pulled more than 0.30 m away"), 1) << lostTracking;
    }
}

TEST_F(CompanionModTest, OnATurnedSeatTheDriveJoysticksSteeringValueIsTheSameAsOnAnUnturnedSeatAndTheStickFollowsTheHand) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "turnedSeat = true"));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 11.0));
    CAB_FRAMES(60);
    ASSERT_TRUE(Holds(L, kLeft));

    EXPECT_NEAR(LastSteering(L), -0.5, 1e-4) << "the value has the sign an unturned seat's has";
    EXPECT_NEAR(DriveStickAngle(L), 0.5 * Rad(10.0), 0.005) << "the stick the game draws followed the hand";
    EXPECT_NEAR(Number(L, "StubSteer.roadWheelAngle(cab.vehicle)"), -0.5, 0.005)
        << "and the wheels on the ground steered the way a turned seat's Steering Wheel would";

    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, -20.0));
    CAB_FRAMES(80);
    EXPECT_NEAR(LastSteering(L), 1.0, 1e-4);
    EXPECT_NEAR(DriveStickAngle(L), -Rad(10.0), 0.005);
}

TEST_F(CompanionModTest, ADriveJoystickThatOnlySteersIsHeldAndSteeredTheSameWay) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "noSpeedDir = true"));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, -11.0));
    CAB_FRAMES(3);

    EXPECT_TRUE(Holds(L, kLeft));
    EXPECT_NEAR(LastSteering(L), 0.5, 1e-4);
}

TEST_F(CompanionModTest, WhileTheDriveJoystickIsHeldTheVirtualHandStaysOnTheHandleTheGameDrawsAndNotOnTheRealHand) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 20.0));
    CAB_FRAMES(40);
    ASSERT_TRUE(Holds(L, kLeft));

    const Point drawn = { Number(L, "select(1, VRCompanion:getCabJoystickHandPose(0))"),
                          Number(L, "select(2, VRCompanion:getCabJoystickHandPose(0))"),
                          Number(L, "select(3, VRCompanion:getCabJoystickHandPose(0))") };
    EXPECT_LT(Distance(drawn, PivotOf(L, "driveHandTarget")), 1e-3) << "pinned to the grab point as the stick turned";
    EXPECT_GT(Distance(drawn, DriveHandAt(L, 20.0)), 0.02) << "not on the real hand, which tilted further than the stick";
}

TEST_F(CompanionModTest, TheLeftHandCanSteerWithTheDriveJoystickWhileTheRightHandWorksTheLoadersCabJoystickEachSendingItsOwnInput) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_GRAB(kRight, PivotOf(L, "handTarget"));
    ASSERT_TRUE(Holds(L, kLeft));
    ASSERT_TRUE(Holds(L, kRight));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 11.0));
    CAB_MOVE_HAND_TO(kRight, HandTargetSwungAboutX(L, 10.0));
    CAB_FRAMES(3);

    EXPECT_NEAR(LastSteering(L), -0.5, 1e-4) << "the left hand steers";
    EXPECT_NEAR(LastValueTo(L, "cab.vehicle", kArm), 0.6154, 0.02) << "the right hand lifts the arm";

    ClearSteeringCalls(L);
    CAB_LET_GO(kLeft);
    EXPECT_FALSE(Holds(L, kLeft));
    EXPECT_TRUE(Holds(L, kRight)) << "the other hand keeps its hold";
    EXPECT_EQ(LastSteering(L), 0.0) << "the left hand's let go sent steering zero";
    CAB_FRAMES(3);
    EXPECT_NEAR(LastValueTo(L, "cab.vehicle", kArm), 0.6154, 0.02) << "and the arm went on moving";

    const int steeringCalls = SteeringCalls(L);
    CAB_LET_GO(kRight);
    CAB_FRAMES(3);
    EXPECT_EQ(LastValueTo(L, "cab.vehicle", kArm), 0.0);
    EXPECT_EQ(SteeringCalls(L), steeringCalls) << "the right hand's let go sent no steering";
}

TEST_F(CompanionModTest, AHandHoldsOneControlSoTheOtherHandCannotTakeTheDriveJoystickAHandAlreadyHolds) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    ASSERT_TRUE(Holds(L, kLeft));
    s_capturedLogs.clear();
    CAB_GRAB(kRight, DriveHandAt(L, 0.0));
    CAB_FRAMES(2);

    EXPECT_FALSE(Holds(L, kRight));
    EXPECT_TRUE(Holds(L, kLeft));
}

TEST_F(CompanionModTest, WithCabControlsOffTheDriveJoystickCannotBeTakenAndSendsNoSteering) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrCabControls', 'off')", "=cabControlsOff"), 0);
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 11.0));
    CAB_FRAMES(5);

    EXPECT_FALSE(Holds(L, kLeft));
    EXPECT_EQ(SteeringCalls(L), 0);
}

TEST_F(CompanionModTest, ADriveJoysticksSteeringRaisingThreeUpdatesInARowEndsTheHoldAndGivesSteeringBackToTheGame) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 11.0));
    CAB_FRAMES(2);
    ASSERT_TRUE(Holds(L, kLeft));
    ASSERT_EQ(RunLuauChunk(L, "StubSteer.failNextWheelCalls(1000)", "=breakSteering"), 0);
    CAB_FRAMES(5);

    EXPECT_FALSE(Holds(L, kLeft));
    ClearSteeringCalls(L);
    ASSERT_EQ(RunLuauChunk(L, "StubSteer.gamepad(cab.vehicle, 0.66)", "=gamepadAfter"), 0);
    EXPECT_EQ(SteeringCallsWithValue(L, 0.66), 1);
}

TEST_F(CompanionModTest, ASqueezeThatCannotTakeOverSteeringIsNotTakenAndSaysWhy) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
    SetGameTime(10000);
    ASSERT_EQ(RunLuauChunk(L, "StubSteer.failNextWheelCalls(1000)", "=breakSteering"), 0);
    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 11.0));
    CAB_FRAMES(5);
    ASSERT_FALSE(Holds(L, kLeft));
    s_capturedLogs.clear();
    CAB_LET_GO(kLeft);
    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));

    EXPECT_FALSE(Holds(L, kLeft));
    EXPECT_EQ(CountLogLines("Drive Joystick not taken: steering cannot be taken over ("), 1);
}

TEST_F(CompanionModTest, VrCabControlsDiagnosticsNamesTheDriveJoystickAHandCouldTakeAndWhatItSendsWhileHeld) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
    SetGameTime(10000);

    CAB_BRING_HAND(kLeft, DriveHandAt(L, 0.0));
    CAB_FRAMES(2);
    std::string reply = CabControlsDiagnostics(L);
    EXPECT_TRUE(Contains(reply, "Left hand: 0.00 m from the nearest Drive Joystick (joystickLeft), in reach")) << reply;
    EXPECT_TRUE(Contains(reply, "Left hand would take: Drive Joystick joystickLeft (0.00 m")) << reply;

    headset.SetHandInputs(kLeft, Grip(1.0f));
    CAB_FRAMES(1);
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 11.0));
    CAB_FRAMES(3);
    reply = CabControlsDiagnostics(L);
    EXPECT_TRUE(Contains(reply, "holding joystickLeft (steering tilt 11.0 deg, sent -0.50; drive tilt ")) << reply;
    EXPECT_TRUE(Contains(reply, " deg, sent 0.00, direction unknown, accelerator 0.00, brake 0.00)")) << reply;
    EXPECT_TRUE(Contains(reply, "Left hand would take: nothing (it holds a Drive Joystick)")) << reply;
}

TEST_F(CompanionModTest, ADriveJoysticksSteeringGivingUpEndsOnlyItsOwnHoldAndTheLoadersCabJoystickStaysHeldAndKeepsMoving) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_GRAB(kRight, PivotOf(L, "handTarget"));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 11.0));
    CAB_MOVE_HAND_TO(kRight, HandTargetSwungAboutX(L, 10.0));
    CAB_FRAMES(3);
    ASSERT_TRUE(Holds(L, kLeft));
    ASSERT_TRUE(Holds(L, kRight));

    ASSERT_EQ(RunLuauChunk(L, "StubSteer.failNextWheelCalls(1000)", "=breakSteering"), 0);
    CAB_FRAMES(5);

    EXPECT_FALSE(Holds(L, kLeft)) << "the Drive Joystick's hold ended";
    EXPECT_TRUE(Holds(L, kRight)) << "the loader's Cab Joystick was not dropped with it";
    EXPECT_NEAR(LastValueTo(L, "cab.vehicle", kArm), 0.6154, 0.02) << "and its arm went on moving";
}

TEST_F(CompanionModTest, TheMovingToolInputGivingUpSendsASteeringZeroForTheDriveJoystickAHandStillHolds) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_GRAB(kRight, PivotOf(L, "handTarget"));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 11.0));
    CAB_MOVE_HAND_TO(kRight, HandTargetSwungAboutX(L, 10.0));
    CAB_FRAMES(3);
    ASSERT_TRUE(Holds(L, kLeft));
    ASSERT_TRUE(Holds(L, kRight));
    ASSERT_NEAR(LastSteering(L), -0.5, 1e-4);

    ASSERT_EQ(RunLuauChunk(L, "StubCyl.failNextCalls(1000)", "=breakTheArm"), 0);
    CAB_FRAMES(8);

    EXPECT_FALSE(Holds(L, kRight));
    EXPECT_FALSE(Holds(L, kLeft));
    EXPECT_EQ(LastSteering(L), 0.0) << "the left hand's steering was not left at its last value";
}

}

struct Ending {
    const char* name;
    const char* beginCode;
    const char* endCode;
    bool sendsNeutral = true;
};

std::vector<Ending> Endings() {
    return {
        { "the grip is let go", "", "" },
        { "a menu opens", "g_gui.visible = true", "g_gui.visible = false" },
        { "a hired helper starts driving", "StubSteer.setHelper(cab.vehicle, true)", "StubSteer.setHelper(cab.vehicle, false)" },
        { "Cab Controls are switched off", "runCommand('vrCabControls', 'off')", "runCommand('vrCabControls', 'on')" },
        { "the player gets out", "g_currentMission.controlledVehicle = nil", "g_currentMission.controlledVehicle = cab.vehicle" },
    };
}

TEST_F(CompanionModTest, TiltingTheDriveJoystickForwardSendsTheAcceleratorAndBackTheBrakeNothingInTheDeadzoneAndOneAtFullDeflection) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    ASSERT_TRUE(Holds(L, kLeft));

    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, 1.0));
    CAB_FRAMES(3);
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, -1.0));
    CAB_FRAMES(3);
    EXPECT_EQ(PedalCalls(L), 0) << "inside the deadzone nothing is sent, either way";

    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, 11.0));
    ClearPedalCalls(L);
    CAB_FRAMES(3);
    EXPECT_NEAR(LastPedalValue(L, "accelerate"), 0.5, 1e-4) << "half way from the deadzone to full deflection";
    EXPECT_EQ(PedalCallsNamed(L, "brake"), 0) << "forward sends no brake";

    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, 20.0));
    CAB_FRAMES(2);
    EXPECT_NEAR(LastPedalValue(L, "accelerate"), 1.0, 1e-4) << "full deflection is 1";
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, 40.0));
    CAB_FRAMES(2);
    EXPECT_NEAR(LastPedalValue(L, "accelerate"), 1.0, 1e-4) << "tilting further sends no more";

    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, -11.0));
    ClearPedalCalls(L);
    CAB_FRAMES(3);
    EXPECT_NEAR(LastPedalValue(L, "brake"), 0.5, 1e-4) << "back tilt sends the brake";
    EXPECT_EQ(PedalCallsNamed(L, "accelerate"), 0) << "back sends no accelerator";

    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, -20.0));
    CAB_FRAMES(2);
    EXPECT_NEAR(LastPedalValue(L, "brake"), 1.0, 1e-4);

    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, 0.0));
    ClearPedalCalls(L);
    CAB_FRAMES(3);
    EXPECT_EQ(PedalCalls(L), 0) << "back inside the deadzone nothing is sent";
}

TEST_F(CompanionModTest, TheHandMovingTowardTheFrontOfTheVehicleAcceleratesWhateverRestRotationLiesBetweenTheSpeedNodeAndTheSteeringNode) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "restTurnDegrees = 180"));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    ASSERT_TRUE(Holds(L, kLeft));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, -11.0));
    ClearPedalCalls(L);
    CAB_FRAMES(3);
    EXPECT_NEAR(LastPedalValue(L, "accelerate"), 0.5, 1e-4) << "the hand moved toward the front";
    EXPECT_EQ(PedalCallsNamed(L, "brake"), 0);

    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, 11.0));
    ClearPedalCalls(L);
    CAB_FRAMES(3);
    EXPECT_NEAR(LastPedalValue(L, "brake"), 0.5, 1e-4) << "the hand moved toward the back";
    EXPECT_EQ(PedalCallsNamed(L, "accelerate"), 0);
}

TEST_F(CompanionModTest, WhileTheDriveJoystickIsHeldThePedalIsSentEveryUpdateAlongsideSteeringFromSideTilt) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 11.0, 0.0));
    ClearPedalCalls(L);
    CAB_FRAMES(3);
    EXPECT_EQ(PedalCalls(L), 0) << "side tilt alone sends no pedal";
    EXPECT_NEAR(LastSteering(L), -0.5, 1e-4);

    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 11.0, 11.0));
    ClearPedalCalls(L);
    ClearSteeringCalls(L);
    CAB_FRAMES(6);
    EXPECT_EQ(PedalCallsNamed(L, "accelerate"), 6) << "the accelerator once each update";
    EXPECT_EQ(SteeringCallsWithValue(L, LastSteering(L)), 6) << "and the steering once each update";
    EXPECT_NEAR(LastSteering(L), -0.5, 1e-4);
    EXPECT_NEAR(LastPedalValue(L, "accelerate"), 0.5, 1e-4);

    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, -11.0, -11.0));
    CAB_FRAMES(40);
    EXPECT_NEAR(LastSteering(L), 0.5, 1e-4) << "the other side steers the other way while braking";
    EXPECT_NEAR(LastPedalValue(L, "brake"), 0.5, 1e-4);
}

TEST_F(CompanionModTest, EveryWayAHoldOnTheDriveJoystickEndsSendsBothPedalsZeroOnceWhereTheVehicleIsStillControlledAndThenStopsSending) {
    for (const Ending& ending : Endings()) {
        FreshState(L);
        FakeTrackedHeadset headset;
        fs25vr::VRBridge bridge(headset.manager, nullptr);
        ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
        SetGameTime(10000);

        CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
        CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, 11.0));
        CAB_FRAMES(3);
        ASSERT_TRUE(Holds(L, kLeft)) << ending.name;
        ASSERT_NEAR(LastPedalValue(L, "accelerate"), 0.5, 1e-4) << ending.name;

        s_capturedLogs.clear();
        ClearPedalCalls(L);
        if (std::string(ending.beginCode).empty()) {
            CAB_LET_GO(kLeft);
        } else {
            ASSERT_EQ(RunLuauChunk(L, ending.beginCode, "=begin"), 0) << ending.name;
            CAB_FRAMES(1);
        }
        EXPECT_FALSE(Holds(L, kLeft)) << ending.name;
        const int expected = ending.sendsNeutral ? 2 : 0;
        EXPECT_EQ(PedalCalls(L), expected) << ending.name << ": both pedals once, only where the vehicle is still controlled";
        EXPECT_EQ(PedalCallsNamed(L, "accelerate"), expected / 2) << ending.name;
        EXPECT_EQ(PedalCallsNamed(L, "brake"), expected / 2) << ending.name;
        EXPECT_EQ(PedalCallsWithValue(L, 0.0), expected) << ending.name << ": both were zero";
        EXPECT_EQ(CountLogLines("hand let go of the Drive Joystick"), 1) << ending.name;

        CAB_FRAMES(20);
        EXPECT_EQ(PedalCalls(L), expected) << ending.name << ": sending went on";
    }
}

TEST_F(CompanionModTest, ALostHandTrackingAndAHandPulledFarFromTheDriveJoystickBothEndTheHoldWithBothPedalsZero) {
    for (const bool lostTracking : { true, false }) {
        FreshState(L);
        FakeTrackedHeadset headset;
        fs25vr::VRBridge bridge(headset.manager, nullptr);
        ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
        SetGameTime(10000);

        CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
        CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, 11.0));
        CAB_FRAMES(3);
        ASSERT_TRUE(Holds(L, kLeft));
        ClearPedalCalls(L);

        if (lostTracking) {
            headset.SetHandTracked(kLeft, false);
            CAB_FRAMES(2);
        } else {
            Point away = DriveHandAt(L, 0.0, 11.0);
            away.x += 0.4;
            CAB_MOVE_HAND_TO(kLeft, away);
            CAB_FRAMES(2);
        }
        EXPECT_FALSE(Holds(L, kLeft)) << lostTracking;
        EXPECT_EQ(PedalCalls(L), 2) << lostTracking;
        EXPECT_EQ(PedalCallsWithValue(L, 0.0), 2) << lostTracking;
    }
}

TEST_F(CompanionModTest, WhileTheDriveJoystickIsHeldGamepadAndKeyboardPedalsLoseAndAfterTheLetGoTheyWorkAgain) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
    SetGameTime(10000);

    ASSERT_EQ(RunLuauChunk(L, "cab.vehicle:setAccelerationPedalInput(0.66)", "=pedalBefore"), 0);
    ASSERT_EQ(PedalCallsWithValue(L, 0.66), 1) << "with nothing held the pedal works";

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, 1.0));
    CAB_FRAMES(3);
    ASSERT_TRUE(Holds(L, kLeft));
    ClearPedalCalls(L);
    ASSERT_EQ(RunLuauChunk(L, "cab.vehicle:setAccelerationPedalInput(0.66)\ncab.vehicle:setBrakePedalInput(0.77)", "=pedalsWhileHeld"), 0);
    EXPECT_EQ(PedalCallsWithValue(L, 0.66), 0) << "the accelerator pedal won over the hand, even inside the deadzone";
    EXPECT_EQ(PedalCallsWithValue(L, 0.77), 0) << "the brake pedal won over the hand";

    CAB_LET_GO(kLeft);
    CAB_FRAMES(2);
    ASSERT_FALSE(Holds(L, kLeft));
    ClearPedalCalls(L);
    ASSERT_EQ(RunLuauChunk(L, "cab.vehicle:setAccelerationPedalInput(0.66)\ncab.vehicle:setBrakePedalInput(0.77)", "=pedalsAfter"), 0);
    EXPECT_EQ(PedalCallsWithValue(L, 0.66), 1) << "the game's own accelerator returned";
    EXPECT_EQ(PedalCallsWithValue(L, 0.77), 1) << "the game's own brake returned";
}

TEST_F(CompanionModTest, ADriveJoystickThatOnlySteersSendsNoPedalInputEverAndLeavesThePedalsToThePlayer) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "noSpeedDir = true"));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 11.0, 15.0));
    CAB_FRAMES(5);
    ASSERT_TRUE(Holds(L, kLeft));
    EXPECT_NEAR(LastSteering(L), -0.5, 1e-4) << "steering still works";
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 11.0, -15.0));
    CAB_FRAMES(5);
    EXPECT_EQ(PedalCalls(L), 0) << "forward and back tilt send nothing";

    ASSERT_EQ(RunLuauChunk(L, "cab.vehicle:setAccelerationPedalInput(0.66)", "=pedalWhileHeld"), 0);
    EXPECT_EQ(PedalCallsWithValue(L, 0.66), 1) << "the player's pedal works while the stick is held";

    CAB_LET_GO(kLeft);
    CAB_FRAMES(3);
    EXPECT_EQ(PedalCalls(L), 1) << "and the let go sent no pedal either";
}

TEST_F(CompanionModTest, ADriveJoystickHeldInsideTheDeadzoneLeavesCruiseControlExactlyAsItWasAndNeverCallsItsSetter) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "cruiseOn = true"));
    SetGameTime(10000);
    ASSERT_EQ(CruiseState(L), 1.0);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 11.0, 1.5));
    CAB_FRAMES(10);
    ASSERT_TRUE(Holds(L, kLeft));
    EXPECT_EQ(CruiseState(L), 1.0) << "cruise control is still on while the stick is held inside the deadzone";
    CAB_LET_GO(kLeft);
    CAB_FRAMES(10);
    EXPECT_EQ(CruiseState(L), 1.0) << "and after the let go";
    EXPECT_EQ(Number(L, "#StubDrive.cruiseCalls"), 0) << "nobody called the setter";
}

TEST_F(CompanionModTest, TiltingTheDriveJoystickBeyondTheDeadzoneCancelsCruiseControlOnlyThroughTheGamesOwnPedalRule) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "cruiseOn = true"));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, 11.0));
    CAB_FRAMES(5);
    EXPECT_EQ(CruiseState(L), 0.0) << "the game turned cruise control off for the accelerator input, as it does for its own pedals";
    EXPECT_EQ(CruiseCallsByAnyoneButTheGame(L), 0) << "the Drive Joystick never called the setter itself";
    CAB_LET_GO(kLeft);
    CAB_FRAMES(5);
    EXPECT_EQ(CruiseCallsByAnyoneButTheGame(L), 0);
}

TEST_F(CompanionModTest, TheGameDrawingTheStickTiltedFromTheVehiclesSpeedIsNotTakenForTheHandsTilt) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_FRAMES(2);
    ASSERT_TRUE(Holds(L, kLeft));
    ClearPedalCalls(L);
    ASSERT_EQ(RunLuauChunk(L, "setRotation(getParent(driveStick), 0, 0, math.rad(8))", "=speedDashboardTilts"), 0);
    CAB_FRAMES(5);
    EXPECT_EQ(PedalCalls(L), 0) << "the stick the game tilted with the speed moved no pedal";
    ASSERT_EQ(RunLuauChunk(L, "setRotation(getParent(driveStick), 0, 0, math.rad(-8))", "=speedDashboardTiltsBack"), 0);
    CAB_FRAMES(5);
    EXPECT_EQ(PedalCalls(L), 0);
}

TEST_F(CompanionModTest, VrCabControlsDiagnosticsReportsTheDriveAxisValueWhileHeldAsForwardPositiveTiltAndTheSignedPedal) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 11.0, 11.0));
    CAB_FRAMES(3);
    std::string reply = CabControlsDiagnostics(L);
    EXPECT_TRUE(Contains(reply, "steering tilt 11.0 deg, sent -0.50; drive tilt 11.0 deg, sent 0.50")) << reply;

    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 11.0, -11.0));
    CAB_FRAMES(3);
    reply = CabControlsDiagnostics(L);
    EXPECT_TRUE(Contains(reply, "drive tilt -11.0 deg, sent -0.50")) << reply;
}

TEST_F(CompanionModTest, AVehicleWhoseBrakePedalInputIsMissingStillSteersWithTheDriveJoystickAndSaysWhyItCannotDrive) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
    ASSERT_EQ(RunLuauChunk(L, "cab.vehicle.setBrakePedalInput = nil", "=removeTheBrake"), 0);
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 11.0, 11.0));
    CAB_FRAMES(5);
    EXPECT_TRUE(Holds(L, kLeft)) << "the stick is taken for steering";
    EXPECT_NEAR(LastSteering(L), -0.5, 1e-4);
    EXPECT_EQ(PedalCalls(L), 0) << "no pedal is sent";
    EXPECT_TRUE(Contains(CabControlsDiagnostics(L), "(drive not usable: driving is not supported (the vehicle's setBrakePedalInput:"))
        << CabControlsDiagnostics(L);

    ASSERT_EQ(RunLuauChunk(L, "cab.vehicle:setAccelerationPedalInput(0.66)", "=pedalWhileHeld"), 0);
    EXPECT_EQ(PedalCallsWithValue(L, 0.66), 1) << "and the player's pedals still work";
}

TEST_F(CompanionModTest, APedalInputRaisingThreeUpdatesInARowEndsTheHoldAndGivesThePedalsBackToTheGame) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, 11.0));
    CAB_FRAMES(2);
    ASSERT_TRUE(Holds(L, kLeft));
    ASSERT_EQ(RunLuauChunk(L, "StubSteer.pedalsRaise = true", "=breakThePedals"), 0);
    CAB_FRAMES(5);
    EXPECT_FALSE(Holds(L, kLeft));

    ASSERT_EQ(RunLuauChunk(L, "StubSteer.pedalsRaise = false", "=fixThePedals"), 0);
    ClearPedalCalls(L);
    ASSERT_EQ(RunLuauChunk(L, "cab.vehicle:setAccelerationPedalInput(0.66)", "=pedalAfter"), 0);
    EXPECT_EQ(PedalCallsWithValue(L, 0.66), 1) << "the game's own accelerator returned";
}

TEST_F(CompanionModTest, WithManualDirectionChangeTiltingTheDriveJoystickForwardAcceleratesWhileForwardIsSelectedAndSelectsNothing) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "directionMode = 2"));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    ASSERT_TRUE(Holds(L, kLeft));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, 11.0));
    ClearPedalCalls(L);
    CAB_FRAMES(3);
    EXPECT_NEAR(LastPedalValue(L, "accelerate"), 0.5, 1e-4);
    EXPECT_EQ(PedalCallsNamed(L, "brake"), 0);
    EXPECT_EQ(AllDirectionEvents(L), 0) << "forward is already selected";
}

TEST_F(CompanionModTest, WithManualDirectionChangeTiltingBackWhileMovingForwardBrakesAndDoesNotSelectReverseYet) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "directionMode = 2, speed = 5"));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, -11.0));
    ClearPedalCalls(L);
    CAB_FRAMES(5);
    EXPECT_NEAR(LastPedalValue(L, "brake"), 0.5, 1e-4) << "back tilt brakes the machine to a stop";
    EXPECT_EQ(PedalCallsNamed(L, "accelerate"), 0) << "it does not accelerate backwards before reverse is selected";
    EXPECT_EQ(AllDirectionEvents(L), 0) << "reverse is not selected while the machine is still rolling";
    EXPECT_EQ(SelectedDirection(L), 1.0);
}

TEST_F(CompanionModTest, OnceStoppedTheBackTiltSelectsReverseThroughTheGamesDirectionEventOnceAndThenAcceleratesBackwards) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "directionMode = 2, speed = 5"));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, -11.0));
    CAB_FRAMES(5);
    ASSERT_EQ(AllDirectionEvents(L), 0);

    SetVehicleSpeed(L, 0.0);
    CAB_FRAMES(6);
    EXPECT_EQ(DirectionEvents(L, "TYPE_DIRECTION_CHANGE_NEG"), 1) << "reverse selected once";
    EXPECT_EQ(AllDirectionEvents(L), 1);
    EXPECT_EQ(SelectedDirection(L), -1.0);

    ClearPedalCalls(L);
    CAB_FRAMES(3);
    EXPECT_NEAR(LastPedalValue(L, "accelerate"), 0.5, 1e-4) << "with reverse selected the accelerator drives backwards";
    EXPECT_EQ(PedalCallsNamed(L, "brake"), 0);
    EXPECT_EQ(AllDirectionEvents(L), 1) << "and nothing more is selected";
    EXPECT_EQ(CruiseCallsByAnyoneButTheGame(L), 0) << "cruise control is never touched";

    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, 0.0));
    ClearPedalCalls(L);
    CAB_FRAMES(3);
    EXPECT_EQ(PedalCalls(L), 0) << "back inside the deadzone nothing is sent";
    EXPECT_EQ(AllDirectionEvents(L), 1);
}

TEST_F(CompanionModTest, WithReverseSelectedAForwardTiltBrakesToAStopSelectsForwardAndAccelerates) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "directionMode = 2, direction = -1, speed = 3"));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, 11.0));
    ClearPedalCalls(L);
    CAB_FRAMES(4);
    EXPECT_NEAR(LastPedalValue(L, "brake"), 0.5, 1e-4);
    EXPECT_EQ(PedalCallsNamed(L, "accelerate"), 0);
    EXPECT_EQ(AllDirectionEvents(L), 0);

    SetVehicleSpeed(L, 0.0);
    CAB_FRAMES(6);
    EXPECT_EQ(DirectionEvents(L, "TYPE_DIRECTION_CHANGE_POS"), 1);
    EXPECT_EQ(AllDirectionEvents(L), 1);
    EXPECT_EQ(SelectedDirection(L), 1.0);
    ClearPedalCalls(L);
    CAB_FRAMES(3);
    EXPECT_NEAR(LastPedalValue(L, "accelerate"), 0.5, 1e-4);
    EXPECT_EQ(PedalCallsNamed(L, "brake"), 0);
}

TEST_F(CompanionModTest, WithAutomaticDirectionChangeTheBackTiltStillOnlyBrakesAndTheGameReversesItselfSoNothingIsSelected) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "directionMode = 1"));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, -11.0));
    ClearPedalCalls(L);
    CAB_FRAMES(6);
    EXPECT_NEAR(LastPedalValue(L, "brake"), 0.5, 1e-4);
    EXPECT_EQ(PedalCallsNamed(L, "accelerate"), 0);
    EXPECT_EQ(AllDirectionEvents(L), 0);
    EXPECT_EQ(SelectedDirection(L), 1.0);
}

TEST_F(CompanionModTest, ADirectionEventThatNeverArrivesIsAskedForAgainOnlyAfterAHalfSecondWhileTheBrakeHolds) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "directionMode = 2, directionEventsLost = true"));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, -11.0));
    ClearPedalCalls(L);
    CAB_FRAMES(10);
    EXPECT_EQ(AllDirectionEvents(L), 1) << "one request, not one per update";
    EXPECT_GT(PedalCallsNamed(L, "brake"), 5) << "the brake holds meanwhile";
    EXPECT_EQ(PedalCallsNamed(L, "accelerate"), 0);

    CAB_FRAMES(40);
    EXPECT_EQ(AllDirectionEvents(L), 2) << "asked once more after half a second";
}

TEST_F(CompanionModTest, WithoutTheGamesDirectionEventTheBackTiltOnlyBrakesAndTheDiagnosticsSayWhy) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "directionMode = 2, noEventClass = true"));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, -11.0));
    ClearPedalCalls(L);
    CAB_FRAMES(5);
    EXPECT_NEAR(LastPedalValue(L, "brake"), 0.5, 1e-4);
    EXPECT_EQ(PedalCallsNamed(L, "accelerate"), 0);
    EXPECT_TRUE(Contains(CabControlsDiagnostics(L), "direction cannot be selected")) << CabControlsDiagnostics(L);
}

TEST_F(CompanionModTest, ADirectionEventThatRaisesThreeUpdatesInARowEndsTheHoldAndSaysSo) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "directionMode = 2"));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    ASSERT_EQ(RunLuauChunk(L, "StubDrive.eventsRaise = true", "=eventsRaise"), 0);
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, -11.0));
    CAB_FRAMES(6);
    EXPECT_FALSE(Holds(L, kLeft));
    EXPECT_GE(CountLogLines("Driving with the Drive Joystick disabled"), 1);
}

TEST_F(CompanionModTest, TheDiagnosticsWhileHoldingNameTheSelectedDirectionAndThePedalValuesBeingSent) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "directionMode = 2, speed = 5"));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, -11.0));
    CAB_FRAMES(4);
    std::string text = CabControlsDiagnostics(L);
    EXPECT_TRUE(Contains(text, "direction forward selected (manual direction change), accelerator 0.00, brake 0.50")) << text;

    SetVehicleSpeed(L, 0.0);
    CAB_FRAMES(8);
    text = CabControlsDiagnostics(L);
    EXPECT_TRUE(Contains(text, "direction reverse selected (manual direction change), accelerator 0.50, brake 0.00")) << text;
}

TEST_F(CompanionModTest, TheDiagnosticsNameAutomaticDirectionChangeWhenThatIsTheGameSetting) {
    {
        FakeTrackedHeadset headset;
        fs25vr::VRBridge bridge(headset.manager, nullptr);
        ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "directionMode = 1"));
        SetGameTime(10000);
        CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
        CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, 11.0));
        CAB_FRAMES(3);
        const std::string text = CabControlsDiagnostics(L);
        EXPECT_TRUE(Contains(text, "direction forward selected (automatic direction change), accelerator 0.50, brake 0.00")) << text;
    }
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

constexpr int kUpdates = 300;
constexpr double kSlackBytes = 512.0;

double HeapBytes(lua_State* L) {
    return static_cast<double>(lua_gc(L, LUA_GCCOUNT, 0)) * 1024.0 + static_cast<double>(lua_gc(L, LUA_GCCOUNTB, 0));
}

double BytesAllocatedPerUpdates(lua_State* L, const std::string& step) {
    EXPECT_EQ(RunLuauChunk(L, "_G.allocationStep = function() " + step + " end", "=allocationStep"), 0);
    const auto call = [L] {
        lua_getglobal(L, "allocationStep");
        EXPECT_EQ(lua_pcall(L, 0, 0, 0), LUA_OK);
    };
    for (int i = 0; i < 20; ++i) call();
    lua_gc(L, LUA_GCCOLLECT, 0);
    lua_gc(L, LUA_GCSTOP, 0);
    call();
    const double before = HeapBytes(L);
    for (int i = 0; i < kUpdates; ++i) call();
    const double after = HeapBytes(L);
    lua_gc(L, LUA_GCRESTART, 0);
    return after - before;
}

TEST_F(CompanionModTest, TheUpdateOfAHeldTwoAxisJoystickAllocatesNothingPerUpdate) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartAxesMod(L, bridge, "StubCyl.gimbalCab({})\n"));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAbout(L, "stick", 0.0, 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", 10.0, 10.0));
    CAB_FRAMES(3);
    ASSERT_TRUE(Holds(L, kRight));
    ASSERT_EQ(RunLuauChunk(L, "StubCyl.recording = false", "=stopRecording"), 0);

    EXPECT_LE(BytesAllocatedPerUpdates(L, "VRCompanion:updateCabControls(16.6)"), kSlackBytes)
        << "Cab Controls allocated while a hand held a joystick, over " << kUpdates << " updates";
    ASSERT_TRUE(Holds(L, kRight));
}

TEST_F(CompanionModTest, TheHandPoseOfAHeldJoystickAllocatesNothingPerCall) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartAxesMod(L, bridge, "StubCyl.gimbalCab({})\n"));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAbout(L, "stick", 0.0, 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", 10.0, 10.0));
    CAB_FRAMES(3);
    ASSERT_TRUE(Holds(L, kRight));

    EXPECT_LE(BytesAllocatedPerUpdates(L, "VRCompanion:getCabJoystickHandPose(1)"), kSlackBytes)
        << "the pinned hand pose allocated over " << kUpdates << " calls";
}

TEST_F(CompanionModTest, TheUpdateOfAJoystickAHandHoversOverAllocatesNothingPerUpdate) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartAxesMod(L, bridge, "StubCyl.gimbalCab({})\n"));
    SetGameTime(10000);

    CAB_BRING_HAND(kRight, SwungAbout(L, "stick", 0.0, 0.0));
    ASSERT_FALSE(Holds(L, kRight));

    EXPECT_LE(BytesAllocatedPerUpdates(L, "VRCompanion:updateCabControls(16.6)"), kSlackBytes)
        << "Cab Controls allocated while a hand hovered over a joystick, over " << kUpdates << " updates";
}

TEST_F(CompanionModTest, TheUpdateOfAJoystickWithAHandleAllocatesNothingPerUpdateWhetherAHandHoldsItOrHoversOverIt) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartSkidSteerMod(L, bridge));
    SetGameTime(10000);

    CAB_BRING_HAND(kRight, PivotOf(L, "handTarget"));
    ASSERT_FALSE(Holds(L, kRight));
    EXPECT_LE(BytesAllocatedPerUpdates(L, "VRCompanion:updateCabControls(16.6)"), kSlackBytes)
        << "Cab Controls allocated while a hand hovered over a joystick with a handle, over " << kUpdates << " updates";

    CAB_GRAB(kRight, PivotOf(L, "handTarget"));
    CAB_MOVE_HAND_TO(kRight, HandTargetSwungAboutX(L, 10.0));
    CAB_FRAMES(3);
    ASSERT_TRUE(Holds(L, kRight));
    ASSERT_EQ(RunLuauChunk(L, "StubCyl.recording = false", "=stopRecording"), 0);
    EXPECT_LE(BytesAllocatedPerUpdates(L, "VRCompanion:updateCabControls(16.6)"), kSlackBytes)
        << "Cab Controls allocated while a hand held a joystick with a handle, over " << kUpdates << " updates";
    ASSERT_TRUE(Holds(L, kRight));
}

TEST_F(CompanionModTest, TheUpdatesOfAVehicleWithADriveJoystickAllocateNothingPerUpdateInCabControlsOrWheelGrab) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
    SetGameTime(10000);
    CAB_FRAMES(3);
    ASSERT_NE(CabControlsDiagnostics(L).find("Drive Joystick"), std::string::npos);
    ASSERT_EQ(RunLuauChunk(L, "StubCyl.recording = false", "=stopRecording"), 0);

    EXPECT_LE(BytesAllocatedPerUpdates(L, "VRCompanion:updateCabControls(16.6)"), kSlackBytes)
        << "Cab Controls allocated on a vehicle with a Drive Joystick, over " << kUpdates << " updates";
    EXPECT_LE(BytesAllocatedPerUpdates(L, "VRCompanion:updateWheelGrab(16.6)"), kSlackBytes)
        << "Wheel Grab allocated on a vehicle with a Drive Joystick, over " << kUpdates << " updates";
}

TEST_F(CompanionModTest, TheUpdatesWhileADriveJoystickIsHeldAndSteeringAllocateNothingPerUpdate) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 11.0));
    CAB_FRAMES(3);
    ASSERT_TRUE(Holds(L, kLeft));
    ASSERT_EQ(RunLuauChunk(L, "StubCyl.recording = false\nStubSteer.recording = false", "=stopRecording"), 0);

    EXPECT_LE(BytesAllocatedPerUpdates(L, "VRCompanion:updateCabControls(16.6)"), kSlackBytes)
        << "Cab Controls allocated while a hand steered with the Drive Joystick, over " << kUpdates << " updates";
    EXPECT_LE(BytesAllocatedPerUpdates(L, "VRCompanion:updateWheelGrab(16.6)"), kSlackBytes)
        << "Wheel Grab allocated while a hand steered with the Drive Joystick, over " << kUpdates << " updates";
    EXPECT_LE(BytesAllocatedPerUpdates(L, "VRCompanion:getCabJoystickHandPose(0)"), kSlackBytes);
    ASSERT_TRUE(Holds(L, kLeft));
}

TEST_F(CompanionModTest, TheUpdatesWhileADriveJoystickIsHeldAndDrivingAllocateNothingPerUpdate) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 11.0, 11.0));
    CAB_FRAMES(3);
    ASSERT_TRUE(Holds(L, kLeft));
    ASSERT_EQ(RunLuauChunk(L, "StubCyl.recording = false\nStubSteer.recording = false", "=stopRecording"), 0);

    EXPECT_LE(BytesAllocatedPerUpdates(L, "VRCompanion:updateCabControls(16.6)"), kSlackBytes)
        << "Cab Controls allocated while a hand drove with the Drive Joystick, over " << kUpdates << " updates";
    EXPECT_LE(BytesAllocatedPerUpdates(L, "cab.vehicle:setAccelerationPedalInput(0.5)"), kSlackBytes)
        << "the pedal wrap allocated while the Drive Joystick was held";
    ASSERT_TRUE(Holds(L, kLeft));
}

TEST_F(CompanionModTest, TheUpdatesWhileADriveJoystickBrakesToAStopBeforeSelectingAnotherDirectionAllocateNothingPerUpdate) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "directionMode = 2, speed = 5"));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, -11.0));
    CAB_FRAMES(3);
    ASSERT_TRUE(Holds(L, kLeft));
    ASSERT_EQ(RunLuauChunk(L, "StubCyl.recording = false\nStubSteer.recording = false", "=stopRecording"), 0);

    EXPECT_LE(BytesAllocatedPerUpdates(L, "VRCompanion:updateCabControls(16.6)"), kSlackBytes)
        << "Cab Controls allocated while braking before reverse, over " << kUpdates << " updates";
    ASSERT_TRUE(Holds(L, kLeft));
}

namespace two_hands {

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

}

}
