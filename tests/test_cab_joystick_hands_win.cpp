#include "cab_joystick_test_support.h"
#include <string>

namespace {

using namespace cab_joystick_test;

constexpr int kArm = 1;
constexpr int kBucket = 2;

constexpr const char* kKeyboardValue = "0.77";
constexpr const char* kGamepadValue = "0.66";
constexpr const char* kMouseValue = "0.55";

void StartMod(lua_State* L, fs25vr::VRBridge& bridge, const std::string& scene = LoaderCab(),
              const StartOptions& options = StartOptions()) {
    ASSERT_NO_FATAL_FAILURE(StartCabControlsMod(L, bridge, scene, options));
}

void StartModWithTheGameLoadedFirst(lua_State* L, fs25vr::VRBridge& bridge) {
    ASSERT_TRUE(bridge.Inject(L));
    ASSERT_EQ(RunLuauChunk(L, StubChunk("scene_graph"), "=sceneGraph"), 0);
    ASSERT_EQ(RunLuauChunk(L, StubChunk("cylindered_vehicle"), "=cylinderedVehicle"), 0);
    ASSERT_EQ(RunLuauChunk(L, StubChunk("console"), "=consoleStubs"), 0);
    ASSERT_EQ(RunLuauChunk(L, "StubCyl.install()", "=installGame"), 0);
    ASSERT_EQ(LoadCompanionModChecked(L), 0);
    ASSERT_EQ(RunLuauChunk(L, LoaderCab("keepInstalled = true").c_str(), "=scene"), 0);
    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:loadMap('x')", "=loadMap"), 0);
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrCabControls', 'on')", "=cabControlsOn"), 0);
}

int CallsWithValue(lua_State* L, const std::string& vehicle, int tool, const std::string& value) {
    return static_cast<int>(Number(L, "(function() local n = 0 for _, call in ipairs(StubCyl.callsTo(" + vehicle + ", " +
                                      std::to_string(tool) + ")) do if math.abs(call.value - " + value +
                                      ") < 1e-9 then n = n + 1 end end return n end)()"));
}

void ClearCalls(lua_State* L) {
    EXPECT_EQ(RunLuauChunk(L, "StubCyl.calls = {}", "=clearCalls"), 0);
}

void EveryDeviceDrivesTheTool(lua_State* L, int tool) {
    const std::string t = std::to_string(tool);
    EXPECT_EQ(RunLuauChunk(L, ("StubCyl.holdKey(loader, " + t + ", " + kKeyboardValue + ", 'keyboard')\n" +
                               "StubCyl.holdKey(loader, " + t + ", " + kGamepadValue + ", 'gamepad')\n" +
                               "StubCyl.holdKey(loader, " + t + ", " + kMouseValue + ", 'mouse')\n").c_str(), "=devices"), 0);
}

double ToolMove(lua_State* L, const std::string& vehicle, int tool) {
    return Number(L, vehicle + ".spec_cylindered.movingTools[" + std::to_string(tool) + "].move");
}

}

#define HOLD_THE_ARM_STICK() \
    do { \
        CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0)); \
        CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 10.0)); \
        ASSERT_TRUE(Holds(L, kRight)) << "the arm joystick is held"; \
    } while (0)

TEST_F(CompanionModTest, WhileAJoystickIsHeldKeyboardGamepadAndMouseCallsForItsToolAreDroppedAndTheHandsCallsReachTheTool) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    HOLD_THE_ARM_STICK();
    ClearCalls(L);
    EveryDeviceDrivesTheTool(L, kArm);
    CAB_FRAMES(3);

    EXPECT_EQ(CallsWithValue(L, "loader", kArm, kKeyboardValue), 0) << "keyboard calls were dropped";
    EXPECT_EQ(CallsWithValue(L, "loader", kArm, kGamepadValue), 0) << "gamepad calls were dropped";
    EXPECT_EQ(CallsWithValue(L, "loader", kArm, kMouseValue), 0) << "mouse calls were dropped";
    EXPECT_EQ(CallsTo(L, "loader", kArm), 3) << "and only the hand's call reached the tool, once a frame";
    EXPECT_NEAR(ToolMove(L, "loader", kArm), 0.4444, 0.05) << "so the tool holds what the hand asked for";
    EXPECT_EQ(RunLuauChunk(L, R"luau(
        for _, call in ipairs(StubCyl.callsTo(loader, 1)) do
            assert(call.analog == true and call.mouse == false, "the hand's call is analog and not a mouse call")
        end
    )luau", "=handArguments"), 0);
}

TEST_F(CompanionModTest, CallsForOtherToolsAndOtherVehiclesPassWhileAJoystickIsHeld) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    HOLD_THE_ARM_STICK();
    ClearCalls(L);
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        other = StubCyl.equip({}, { parent = cab.parent })
        StubCyl.addTool(other, { axis = "AXIS_FRONTLOADER_ARM" })
        StubCyl.registerEvents(other)
        StubCyl.holdKey(loader, 2, 0.77, 'keyboard')
        StubCyl.holdKey(other, 1, 0.66, 'gamepad')
    )luau", "=otherTools"), 0);
    CAB_FRAMES(3);

    EXPECT_GE(CallsWithValue(L, "loader", kBucket, kKeyboardValue), 3) << "the bucket tool of the same loader is untouched";
    EXPECT_GE(CallsWithValue(L, "other", kArm, kGamepadValue), 3) << "a tool of another vehicle with the same index is untouched";
    EXPECT_NEAR(ToolMove(L, "loader", kBucket), 0.77, 1e-9);
    EXPECT_NEAR(ToolMove(L, "other", kArm), 0.66, 1e-9);
    EXPECT_NEAR(ToolMove(L, "loader", kArm), 0.4444, 0.05) << "while the held tool still follows the hand";
}

TEST_F(CompanionModTest, EveryCallPassesUnchangedWithNothingHeldAndAgainAsSoonAsTheHandLetsGo) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    CAB_BRING_HAND(kRight, SwungAboutX(L, "armStick", 0.0));
    ASSERT_FALSE(Holds(L, kRight));
    ClearCalls(L);
    EveryDeviceDrivesTheTool(L, kArm);
    EXPECT_EQ(CallsWithValue(L, "loader", kArm, kKeyboardValue), 1);
    EXPECT_EQ(CallsWithValue(L, "loader", kArm, kGamepadValue), 1);
    EXPECT_EQ(CallsWithValue(L, "loader", kArm, kMouseValue), 1);
    EXPECT_EQ(RunLuauChunk(L, R"luau(
        local calls = StubCyl.callsTo(loader, 1)
        assert(calls[1].analog == false and calls[1].mouse == false and calls[1].action == "AXIS_FRONTLOADER_ARM", "the keyboard's call arrived as it was made")
        assert(calls[2].analog == true and calls[2].mouse == false, "the gamepad's call arrived as it was made")
        assert(calls[3].analog == true and calls[3].mouse == true, "the mouse's call arrived as it was made")
    )luau", "=arguments"), 0);

    ASSERT_EQ(RunLuauChunk(L, "StubCyl.keys = {}", "=forgetKeys"), 0);
    HOLD_THE_ARM_STICK();
    EveryDeviceDrivesTheTool(L, kArm);
    CAB_FRAMES(2);
    ClearCalls(L);
    CAB_LET_GO(kRight);
    ASSERT_FALSE(Holds(L, kRight));
    CAB_FRAMES(2);
    EXPECT_GE(CallsWithValue(L, "loader", kArm, kKeyboardValue), 2) << "the keyboard reaches the tool again once the hand has let go";
    EXPECT_GE(CallsWithValue(L, "loader", kArm, kGamepadValue), 2);
    EXPECT_GE(CallsWithValue(L, "loader", kArm, kMouseValue), 2);
    EXPECT_EQ(CallsWithValue(L, "loader", kArm, "0"), 1) << "and the hand's own neutral was sent once";
}

TEST_F(CompanionModTest, TwoHandsHoldingTwoToolsDropTheirOwnToolsInputAndLetGoOneAtATime) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    CAB_GRAB(kLeft, SwungAboutX(L, "toolStick", 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 10.0));
    CAB_MOVE_HAND_TO(kLeft, SwungAboutX(L, "toolStick", -10.0));
    ASSERT_TRUE(Holds(L, kRight));
    ASSERT_TRUE(Holds(L, kLeft));
    ClearCalls(L);
    EveryDeviceDrivesTheTool(L, kArm);
    EveryDeviceDrivesTheTool(L, kBucket);
    CAB_FRAMES(2);
    EXPECT_EQ(CallsWithValue(L, "loader", kArm, kKeyboardValue), 0);
    EXPECT_EQ(CallsWithValue(L, "loader", kBucket, kKeyboardValue), 0);

    CAB_LET_GO(kRight);
    ClearCalls(L);
    CAB_FRAMES(2);
    EXPECT_GE(CallsWithValue(L, "loader", kArm, kKeyboardValue), 2) << "the arm is free again";
    EXPECT_EQ(CallsWithValue(L, "loader", kBucket, kKeyboardValue), 0) << "the bucket is still in the other hand";
}

TEST_F(CompanionModTest, TurningCabControlsOffWhileAJoystickIsHeldLetsEveryCallThroughAgain) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    HOLD_THE_ARM_STICK();
    EveryDeviceDrivesTheTool(L, kArm);
    CAB_FRAMES(2);
    ASSERT_EQ(CallsWithValue(L, "loader", kArm, kKeyboardValue), 0);

    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrCabControls', 'off')", "=off"), 0);
    ClearCalls(L);
    CAB_FRAMES(2);
    EXPECT_FALSE(Holds(L, kRight));
    EXPECT_GE(CallsWithValue(L, "loader", kArm, kKeyboardValue), 2);
    EXPECT_GE(CallsWithValue(L, "loader", kArm, kMouseValue), 2);
}

TEST_F(CompanionModTest, EventsRegisteredBeforeTheWrapAreRegisteredAgainSoTheyReachIt) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    EXPECT_EQ(EvalLua(L, "tostring(loader.stubEvents[1].callback == StubCyl.original)"), "true")
        << "before the first update the events hold the game's own function";

    CAB_FRAMES(3);

    EXPECT_EQ(EvalLua(L, "tostring(Cylindered.actionEventInput ~= StubCyl.original)"), "true") << "the class function is wrapped";
    EXPECT_EQ(EvalLua(L, "tostring(cab.vehicle.stubEventUpdateRequests)"), "1") << "the vehicle was asked to register its events again, once";
    EXPECT_EQ(EvalLua(L, "tostring(loader.stubEvents[1].callback == Cylindered.actionEventInput)"), "true")
        << "and they now hold the wrapper";
    EXPECT_EQ(EvalLua(L, "tostring(loader.stubEvents[2].callback == Cylindered.actionEventInput)"), "true");
    EXPECT_EQ(EvalLua(L, "tostring(StubCyl.eventsRegistered(loader))"), "2");
}

TEST_F(CompanionModTest, WhenTheGameIsLoadedBeforeTheModTheEventsAreBornWrappedAndNobodyIsAskedToRegisterAgain) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartModWithTheGameLoadedFirst(L, bridge));
    SetGameTime(10000);

    EXPECT_EQ(EvalLua(L, "tostring(Cylindered.actionEventInput ~= StubCyl.original)"), "true");
    EXPECT_EQ(EvalLua(L, "tostring(loader.stubEvents[1].callback == Cylindered.actionEventInput)"), "true");
    HOLD_THE_ARM_STICK();
    ClearCalls(L);
    EveryDeviceDrivesTheTool(L, kArm);
    CAB_FRAMES(3);

    EXPECT_EQ(CallsWithValue(L, "loader", kArm, kKeyboardValue), 0);
    EXPECT_EQ(CallsWithValue(L, "loader", kArm, kMouseValue), 0);
    EXPECT_EQ(CallsTo(L, "loader", kArm), 3);
    EXPECT_EQ(EvalLua(L, "tostring(cab.vehicle.stubEventUpdateRequests)"), "nil");
}

TEST_F(CompanionModTest, AMissingOrReshapedInputFunctionGivesOneWarningLeavesTheGameAloneAndWheelGrabStillSteers) {
    for (const char* variant : { "missing", "reshaped" }) {
        s_capturedLogs.clear();
        lua_close(L);
        L = luaL_newstate();
        luaL_openlibs(L);
        lua_pushcclosure(L, &MockPrint, "print", 0);
        lua_setglobal(L, "print");
        FakeTrackedHeadset headset;
        fs25vr::VRBridge bridge(headset.manager, nullptr);
        ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, LoaderCab(std::string("variant = '") + variant + "'")));
        ASSERT_EQ(RunLuauChunk(L, StubChunk("steering_vehicle"), "=steeringVehicle"), 0);
        ASSERT_EQ(RunLuauChunk(L, R"luau(
            StubSteer.install()
            StubSteer.equip(cab.vehicle, { parent = cab.parent })
            gameFunction = Cylindered.actionEventInput
            gameFunctionBefore = StubCyl.original
        )luau", "=wheelToo"), 0);
        SetGameTime(10000);

        CAB_FRAMES(5);
        CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
        CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 10.0));
        CAB_LET_GO(kRight);

        EXPECT_FALSE(Holds(L, kRight)) << variant;
        EXPECT_EQ(CountLogLines("[Warning] Cab Controls disabled: "), 1) << variant << ": exactly one warning";
        EXPECT_EQ(EvalLua(L, "tostring(rawequal(Cylindered.actionEventInput, gameFunction))"), "true") << variant;
        EXPECT_EQ(EvalLua(L, "tostring(rawequal(Cylindered.actionEventInput, gameFunctionBefore))"), "true")
            << variant << ": the game's function is exactly as it was";
        EXPECT_EQ(EvalLua(L, "tostring(cab.vehicle.stubEventUpdateRequests)"), "nil") << variant << ": no event was touched";
        EXPECT_EQ(EvalLua(L, "tostring(VRCompanion:isCabControlsAvailable())"), "false") << variant;
        EXPECT_NE(EvalLua(L, "VRCompanion:getCabControlsDiagnostics()").find("moving tool input wrap: gave up"), std::string::npos) << variant;

        CAB_GRAB(kRight, wheel_grab_test::RimPoint(L, wheel_grab_test::kRimRadius, 0.0));
        CAB_MOVE_HAND_TO(kRight, wheel_grab_test::RimPoint(L, wheel_grab_test::kRimRadius, 0.2));
        CAB_MOVE_HAND_TO(kRight, wheel_grab_test::RimPoint(L, wheel_grab_test::kRimRadius, 0.4));
        EXPECT_EQ(EvalLua(L, "tostring(VRCompanion:isHandHoldingSteeringWheel(1))"), "true") << variant << ": Wheel Grab still works";
        EXPECT_GT(Number(L, "#StubSteer.calls"), 0) << variant << ": and it steers";
    }
}

TEST_F(CompanionModTest, TheInputFunctionRaisingThreeTimesInARowGivesUpAndLiftsTheWrapWhileOneOrTwoRaisesAreRetried) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    HOLD_THE_ARM_STICK();
    ASSERT_EQ(RunLuauChunk(L, "StubCyl.failNextCalls(2)", "=failTwice"), 0);
    CAB_FRAMES(4);
    EXPECT_TRUE(Holds(L, kRight)) << "two raises in a row are retried";
    EXPECT_EQ(CountLogLines("Cab Controls disabled"), 0);
    EXPECT_NE(EvalLua(L, "VRCompanion:getCabControlsDiagnostics()").find("moving tool input wrap: installed"), std::string::npos);

    ASSERT_EQ(RunLuauChunk(L, "StubCyl.failNextCalls(1)", "=failOnce"), 0);
    CAB_FRAMES(1);
    ASSERT_EQ(RunLuauChunk(L, "StubCyl.failNextCalls(0)", "=recover"), 0);
    CAB_FRAMES(1);
    ASSERT_EQ(RunLuauChunk(L, "StubCyl.failNextCalls(2)", "=failTwiceMore"), 0);
    CAB_FRAMES(4);
    EXPECT_TRUE(Holds(L, kRight)) << "a success in between starts the count again";

    ASSERT_EQ(RunLuauChunk(L, "StubCyl.failNextCalls(3)", "=failThrice"), 0);
    CAB_FRAMES(4);
    EXPECT_FALSE(Holds(L, kRight));
    EXPECT_EQ(CountLogLines("[Warning] Cab Controls disabled: Cylindered.actionEventInput raised"), 1);
    EXPECT_EQ(EvalLua(L, "tostring(rawequal(Cylindered.actionEventInput, StubCyl.original))"), "true") << "the wrap is lifted";
    EXPECT_NE(EvalLua(L, "VRCompanion:getCabControlsDiagnostics()").find("moving tool input wrap: gave up"), std::string::npos);

    ClearCalls(L);
    ASSERT_EQ(RunLuauChunk(L, "StubCyl.keys = {}; StubCyl.holdKey(loader, 1, 0.77, 'keyboard')", "=keyboard"), 0);
    EXPECT_EQ(CallsWithValue(L, "loader", kArm, kKeyboardValue), 1) << "the keyboard reaches the tool";
}

TEST_F(CompanionModTest, TheDiagnosticsReportTheWrapAndMapUnloadRestoresItWithoutUndoingAnotherModsWrapAndForgetsGivingUp) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    CAB_FRAMES(2);
    const std::string report = EvalLua(L, "runCommand('vrCabControlsDiagnostics')");
    EXPECT_NE(report.find("moving tool input wrap: installed"), std::string::npos) << report;
    EXPECT_EQ(CountLogLines("[FS25_VR] moving tool input wrap: installed"), 1) << "and the log lists it too";

    ASSERT_EQ(RunLuauChunk(L, R"luau(
        local ours = Cylindered.actionEventInput
        anotherMods = function(...) return ours(...) end
        Cylindered.actionEventInput = anotherMods
        VRCompanion:deleteMap()
    )luau", "=unload"), 0);
    EXPECT_EQ(EvalLua(L, "tostring(rawequal(Cylindered.actionEventInput, anotherMods))"), "true")
        << "a later wrap of another mod is not undone";

    ASSERT_EQ(RunLuauChunk(L, R"luau(
        Cylindered.actionEventInput = StubCyl.original
        VRCompanion:loadMap('x')
    )luau", "=reload"), 0);
    EXPECT_EQ(EvalLua(L, "tostring(Cylindered.actionEventInput ~= StubCyl.original)"), "true") << "a fresh map wraps again";
}

TEST_F(CompanionModTest, MapUnloadRestoresTheGamesFunctionAndAFreshMapForgetsThatTheModGaveUp) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, LoaderCab("variant = 'missing'")));
    SetGameTime(10000);

    CAB_FRAMES(3);
    ASSERT_EQ(CountLogLines("[Warning] Cab Controls disabled: "), 1);
    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:deleteMap()", "=unload"), 0);

    ASSERT_EQ(RunLuauChunk(L, R"luau(
        Cylindered.actionEventInput = Cylindered.actionEventInputs
        StubCyl.original = Cylindered.actionEventInput
        VRCompanion:loadMap('x')
        runCommand('vrCabControls', 'on')
    )luau", "=updatedGame"), 0);
    CAB_FRAMES(3);
    EXPECT_EQ(EvalLua(L, "tostring(select(1, VRCompanion:isCabControlsAvailable()))"), "true");
    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 10.0));
    EXPECT_TRUE(Holds(L, kRight)) << "the new map takes hold again";
    EXPECT_EQ(CountLogLines("[Warning] Cab Controls disabled: "), 1) << "and warned only the once";
}
