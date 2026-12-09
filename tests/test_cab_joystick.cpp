#include "cab_joystick_axes_support.h"
#include <functional>
#include <string>
#include <vector>

namespace {

using namespace cab_joystick_test;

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

void StartMod(lua_State* L, fs25vr::VRBridge& bridge, const std::string& scene = LoaderCab(),
              const StartOptions& options = StartOptions()) {
    ASSERT_NO_FATAL_FAILURE(StartCabControlsMod(L, bridge, scene, options));
}

std::string LoaderCabAndAnotherVehicle() {
    return LoaderCab() +
           "_G.otherVehicle = StubCyl.equip({ getActiveCamera = function() return cab.cam end }, { parent = cab.parent })\n";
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

TEST_F(CompanionModTest, AGameUpdateThatRenamesOrReshapesTheMovingToolInputTurnsCabControlsOffWithOneWarningAndLeavesTheRestAlone) {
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
        SetGameTime(10000);

        CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
        CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 10.0));
        CAB_FRAMES(5);
        EXPECT_FALSE(Holds(L, kRight)) << variant;
        EXPECT_EQ(CallCount(L), 0) << variant;
        EXPECT_EQ(CountLogLines("[Warning] Cab Controls disabled: "), 1) << variant << ": exactly one warning";
        EXPECT_NE(EvalLua(L, "select(2, VRCompanion:isCabControlsAvailable())").find("moving tool input is not supported"),
                  std::string::npos) << variant;
    }
}

TEST_F(CompanionModTest, TheMovingToolInputRaisingThreeTimesInARowGivesUpWhileASingleOrDoubleFailureIsRetried) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 10.0));
    ASSERT_EQ(RunLuauChunk(L, "StubCyl.failNextCalls(2)", "=fail"), 0);
    CAB_FRAMES(5);
    EXPECT_TRUE(Holds(L, kRight)) << "two failures in a row are retried";
    EXPECT_EQ(CountLogLines("Cab Controls disabled"), 0);
    EXPECT_GT(CallsTo(L, "loader", kArm), 0);

    ASSERT_EQ(RunLuauChunk(L, "StubCyl.failNextCalls(3)", "=failThree"), 0);
    CAB_FRAMES(5);
    EXPECT_FALSE(Holds(L, kRight));
    EXPECT_EQ(CountLogLines("[Warning] Cab Controls disabled: Cylindered.actionEventInput raised"), 1);
    const int calls = CallCount(L);
    CAB_LET_GO(kRight);
    headset.SetHandInputs(kRight, Grip(1.0f));
    CAB_FRAMES(5);
    EXPECT_FALSE(Holds(L, kRight));
    EXPECT_EQ(CallCount(L), calls) << "nothing is sent after giving up";
}

TEST_F(CompanionModTest, UnloadingTheMapWhileAJoystickIsHeldSendsNeutralAndAFreshMapStartsFree) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 10.0));
    ASSERT_TRUE(Holds(L, kRight));
    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:deleteMap()", "=unload"), 0);
    EXPECT_FALSE(Holds(L, kRight));
    EXPECT_EQ(LastValueTo(L, "loader", kArm), 0.0);
}

constexpr const char* kKeyboardValue = "0.77";
constexpr const char* kGamepadValue = "0.66";
constexpr const char* kMouseValue = "0.55";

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

TEST_F(CompanionModTest, VrCabControlsDiagnosticsLogsEachCabJoystickItsAxisAndOwnerAndEachHandsDistanceToTheNearestOne) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    CAB_BRING_HAND(kLeft, (Point{ 0.0, 1.2, 0.2 }));
    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    s_capturedLogs.clear();
    const std::string text = EvalLua(L, "runCommand('vrCabControlsDiagnostics')");

    EXPECT_EQ(CountLogLines("Cab Controls: on"), 1);
    EXPECT_EQ(CountLogLines("available: yes"), 1);
    EXPECT_EQ(CountLogLines("Cab Joysticks: 2 found"), 1);
    EXPECT_EQ(CountLogLines("Cab Joystick 1: joystickArm (node "), 1);
    EXPECT_EQ(CountLogLines("axis AXIS_FRONTLOADER_ARM, tilts about X"), 1);
    EXPECT_EQ(CountLogLines("Cab Joystick 2: joystickTool (node "), 1);
    EXPECT_EQ(CountLogLines("axis AXIS_FRONTLOADER_TOOL"), 1);
    EXPECT_EQ(CountLogLines("owner an attached implement, tool 1"), 1);
    EXPECT_EQ(CountLogLines("Right hand: 0.12 m from the nearest Cab Joystick (joystickArm), in reach"), 1) << "the grip is 0.12 m above the pivot";
    EXPECT_EQ(CountLogLines("Left hand: "), 1);
    EXPECT_EQ(CountLogLines("m from the nearest Cab Joystick"), 2);
    EXPECT_EQ(CountLogLines("grip 1.00, holding"), 1);
    EXPECT_NE(text.find("Cab Joysticks: 2 found"), std::string::npos) << "the command also returns the text";
}

TEST_F(CompanionModTest, VrCabControlsDiagnosticsListsTheJoysticksOfAVehicleEvenWhileCabControlsAreOffOrInAnOutsideCamera) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrCabControls', 'off'); cab.vehicle.getActiveCamera = function() return { isInside = false } end", "=off"), 0);
    SetGameTime(10000);
    CAB_FRAMES(2);
    s_capturedLogs.clear();
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrCabControlsDiagnostics')", "=diagnostics"), 0);

    EXPECT_EQ(CountLogLines("Cab Controls: off"), 1);
    EXPECT_EQ(CountLogLines("available: no (Cab Controls are off)"), 1);
    EXPECT_EQ(CountLogLines("Cab Joysticks: 2 found"), 1);
}

TEST_F(CompanionModTest, VrCabControlsDiagnosticsSaysWhyAJoystickCannotBeUsedAndThatNoneWasFound) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, LoaderCab("noLoader = true")));
    SetGameTime(10000);
    CAB_FRAMES(2);
    s_capturedLogs.clear();
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrCabControlsDiagnostics')", "=diagnostics"), 0);
    EXPECT_EQ(CountLogLines("not usable: no implement is attached to its attacher joint"), 2);

    ASSERT_EQ(RunLuauChunk(L, "cab.vehicle.spec_dashboard = nil", "=noDashboards"), 0);
    s_capturedLogs.clear();
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrCabControlsDiagnostics')", "=diagnosticsAgain"), 0);
    EXPECT_EQ(CountLogLines("Cab Joysticks: 0 found"), 1);
    EXPECT_EQ(CountLogLines("no Cab Joystick to measure from"), 2);
}

TEST_F(CompanionModTest, VrCabControlsDiagnosticsNamesTheRangeItAssumedWhenTheDashboardHasNone) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    ASSERT_EQ(RunLuauChunk(L, "armDashboard.minRot = nil; armDashboard.maxRot = nil", "=noRange"), 0);
    SetGameTime(10000);
    CAB_FRAMES(2);
    s_capturedLogs.clear();
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrCabControlsDiagnostics')", "=diagnostics"), 0);
    EXPECT_EQ(CountLogLines("range -0.35 to 0.35 rad (assumed)"), 1);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 10.0));
    EXPECT_NEAR(LastValueTo(L, "loader", 1), 0.4444, 0.02) << "the assumed 20 degree range is used";
}

namespace settings {

void StartMod(lua_State* L, fs25vr::VRBridge& bridge) {
    StartOptions options;
    options.enabled = false;
    options.extraStubs = kXmlStubs;
    ASSERT_NO_FATAL_FAILURE(StartCabControlsMod(L, bridge, LoaderCab(), options));
}

TEST_F(CompanionModTest, VrCabControlsIsOffByDefaultAndReportsItsStateWithNoArgument) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));

    EXPECT_EQ(EvalLua(L, "tostring(VRCompanion.cabControlsEnabled)"), "false");
    EXPECT_NE(EvalLua(L, "runCommand('vrCabControls')").find("Cab Controls are off"), std::string::npos);
    EXPECT_NE(EvalLua(L, "runCommand('vrCabControls', 'sideways')").find("Usage: vrCabControls"), std::string::npos);
    EXPECT_EQ(EvalLua(L, "tostring(VRCompanion.cabControlsEnabled)"), "false");
}

TEST_F(CompanionModTest, VrCabControlsIsSavedAcrossSessions) {
    {
        FakeTrackedHeadset headset;
        fs25vr::VRBridge bridge(headset.manager, nullptr);
        ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
        ASSERT_EQ(RunLuauChunk(L, "runCommand('vrCabControls', 'on')", "=on"), 0);
        EXPECT_EQ(EvalLua(L, "tostring(VRCompanion.cabControlsEnabled)"), "true");
        EXPECT_EQ(EvalLua(L, "tostring(savedXml['vrSettings.cabControls'])"), "true");
    }

    const std::string saved = EvalLua(L, "tostring(savedXml['vrSettings.cabControls'])");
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
    ASSERT_EQ(RunLuauChunk(L, "savedXml['vrSettings.cabControls'] = " + saved + "; VRCompanion:loadMap('x')", "=loadMapAgain"), 0);
    EXPECT_EQ(EvalLua(L, "tostring(VRCompanion.cabControlsEnabled)"), "true");

    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrCabControls', 'off')", "=off"), 0);
    EXPECT_EQ(EvalLua(L, "tostring(savedXml['vrSettings.cabControls'])"), "false");
}

TEST_F(CompanionModTest, VrCabControlsAndVrWheelGrabAreSwitchedIndependently) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));

    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrCabControls', 'on')", "=cabOn"), 0);
    EXPECT_EQ(EvalLua(L, "tostring(VRCompanion.wheelGrabEnabled)"), "true");
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrWheelGrab', 'off')", "=wheelOff"), 0);
    EXPECT_EQ(EvalLua(L, "tostring(VRCompanion.cabControlsEnabled)"), "true");
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrCabControls', 'off')", "=cabOff"), 0);
    EXPECT_EQ(EvalLua(L, "tostring(VRCompanion.wheelGrabEnabled)"), "false");
}

TEST_F(CompanionModTest, SwitchingCabControlsOffLeavesTheSettingForTheNextMapAtTheSavedValueNotTheDefault) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrCabControls', 'on'); VRCompanion:deleteMap(); VRCompanion:loadMap('again')", "=reload"), 0);
    EXPECT_EQ(EvalLua(L, "tostring(VRCompanion.cabControlsEnabled)"), "true");
}

}

namespace availability {

struct Situation {
    const char* name;
    std::function<void(lua_State*, FakeTrackedHeadset&)> begin;
    std::function<void(lua_State*, FakeTrackedHeadset&)> end;
    bool handStaysTracked = true;
    bool sendsNeutral = true;
};

void Run(lua_State* L, const char* code) {
    ASSERT_EQ(RunLuauChunk(L, code, "=situation"), 0) << code;
}

std::vector<Situation> Situations() {
    std::vector<Situation> all;
    auto add = [&](const char* name, const char* beginCode, const char* endCode) {
        all.push_back({ name, [beginCode](lua_State* L, FakeTrackedHeadset&) { Run(L, beginCode); },
                        [endCode](lua_State* L, FakeTrackedHeadset&) { Run(L, endCode); } });
    };
    add("a menu opens", "g_gui.visible = true", "g_gui.visible = false");
    add("2D Floating Window Mode starts", "VRCompanion:set2DViewActive(true)", "VRCompanion:set2DViewActive(false)");
    add("the camera becomes an Outside Camera", "cab.vehicle.getActiveCamera = function() return { isInside = false } end",
        "cab.vehicle.getActiveCamera = function() return cab.cam end");
    add("the camera becomes a passenger camera",
        "cab.vehicle.getActiveCamera = function() return { isInside = true, isPassengerCamera = true } end",
        "cab.vehicle.getActiveCamera = function() return cab.cam end");
    add("a hired helper starts driving", "cab.vehicle.stubHelper = true", "cab.vehicle.stubHelper = false");
    add("controlling the vehicle is not allowed", "cab.vehicle.stubControlAllowed = false", "cab.vehicle.stubControlAllowed = true");
    add("the controlled vehicle changes", "g_currentMission.controlledVehicle = otherVehicle",
        "g_currentMission.controlledVehicle = cab.vehicle");
    all.back().sendsNeutral = false;
    add("the player gets out", "g_currentMission.controlledVehicle = nil", "g_currentMission.controlledVehicle = cab.vehicle");
    all.back().sendsNeutral = false;
    add("Cab Controls are switched off", "runCommand('vrCabControls', 'off')", "runCommand('vrCabControls', 'on')");
    add("Motion Controllers are switched off", "runCommand('vrMotionControllers', 'off')", "runCommand('vrMotionControllers', 'on')");
    add("the Injector stops offering hand states", "_G.savedGetHandState = VRBridge.getHandState; VRBridge.getHandState = nil",
        "VRBridge.getHandState = _G.savedGetHandState");
    add("the vehicle loses its dashboards", "_G.savedDashboards = cab.vehicle.spec_dashboard; cab.vehicle.spec_dashboard = nil",
        "cab.vehicle.spec_dashboard = _G.savedDashboards");
    all.push_back({ "the holding hand loses tracking",
        [](lua_State*, FakeTrackedHeadset& headset) { headset.SetHandTracked(kRight, false); },
        [](lua_State*, FakeTrackedHeadset& headset) { headset.SetHandTracked(kRight, true); }, false });
    return all;
}

TEST_F(CompanionModTest, EverySituationThatMakesCabControlsInertEndsTheHoldAtOnceWithOneNeutralWhereTheVehicleIsStillControlledAndSendsNothingMore) {
    for (const Situation& situation : Situations()) {
        FreshState(L);
        FakeTrackedHeadset headset;
        fs25vr::VRBridge bridge(headset.manager, nullptr);
        ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, LoaderCabAndAnotherVehicle()));
        SetGameTime(10000);

        CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
        CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 10.0));
        CAB_FRAMES(3);
        ASSERT_TRUE(Holds(L, kRight)) << situation.name << ": the joystick was held to begin with";
        ASSERT_NEAR(LastValueTo(L, "loader", kArm), 0.4444, 0.02) << situation.name;

        const int callsBefore = CallCount(L);
        situation.begin(L, headset);
        CAB_FRAMES(1);
        EXPECT_FALSE(Holds(L, kRight)) << situation.name << ": the hand still held the joystick";
        EXPECT_EQ(EvalLua(L, "tostring(VRCompanion:isCabJoystickHeld())"), "false") << situation.name;
        EXPECT_EQ(CallCount(L), callsBefore + (situation.sendsNeutral ? 1 : 0)) << situation.name << ": one call, the neutral, only where the vehicle is still controlled";
        if (situation.sendsNeutral) EXPECT_EQ(LastValueTo(L, "loader", kArm), 0.0) << situation.name << ": and it was neutral";

        headset.SetHandPose(kRight, HandAtWorld(SwungAboutX(L, "armStick", 20.0)), situation.handStaysTracked);
        CAB_FRAMES(30);
        EXPECT_EQ(CallCount(L), callsBefore + (situation.sendsNeutral ? 1 : 0)) << situation.name << ": input went on";
    }
}

TEST_F(CompanionModTest, AGripStillSqueezedWhenTheSituationIsOverDoesNotTakeHoldAgainUntilItIsLetGoAndSqueezedAfresh) {
    for (const Situation& situation : Situations()) {
        FreshState(L);
        FakeTrackedHeadset headset;
        fs25vr::VRBridge bridge(headset.manager, nullptr);
        ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, LoaderCabAndAnotherVehicle()));
        SetGameTime(10000);

        CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
        CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 5.0));
        ASSERT_TRUE(Holds(L, kRight)) << situation.name;
        situation.begin(L, headset);
        CAB_FRAMES(3);
        situation.end(L, headset);
        CAB_FRAMES(3);

        CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 15.0));
        CAB_FRAMES(5);
        const int callsAfterwards = CallCount(L);
        EXPECT_FALSE(Holds(L, kRight)) << situation.name << ": a grip squeezed all along took hold again";
        CAB_FRAMES(5);
        EXPECT_EQ(CallCount(L), callsAfterwards) << situation.name << ": input began again with no new squeeze";

        headset.SetHandInputs(kRight, Grip(0.0f));
        CAB_FRAMES(3);
        headset.SetHandInputs(kRight, Grip(1.0f));
        CAB_FRAMES(1);
        EXPECT_TRUE(Holds(L, kRight)) << situation.name << ": a grip squeezed afresh did not take hold";
    }
}

TEST_F(CompanionModTest, CabControlsAreOffUntilTheyAreSwitchedOnAndDoNothingWhileTheyAre) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    StartOptions options;
    options.enabled = false;
    ASSERT_NO_FATAL_FAILURE(StartCabControlsMod(L, bridge, LoaderCab(), options));
    SetGameTime(10000);

    EXPECT_EQ(EvalLua(L, "tostring(VRCompanion.cabControlsEnabled)"), "false");
    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 10.0));
    EXPECT_FALSE(Holds(L, kRight));
    EXPECT_EQ(CallCount(L), 0);
    EXPECT_EQ(EvalLua(L, "select(2, VRCompanion:isCabControlsAvailable())"), "Cab Controls are off");
    CAB_LET_GO(kRight);

    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrCabControls', 'on')", "=on"), 0);
    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    EXPECT_TRUE(Holds(L, kRight));
}

TEST_F(CompanionModTest, AVehicleWithNoMovingToolDashboardsLeavesCabControlsInertAndSaysWhy) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, LoaderCab("noDashboards = true")));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    EXPECT_FALSE(Holds(L, kRight));
    EXPECT_EQ(CallCount(L), 0);
    EXPECT_EQ(CountLogLines("Cab Controls: unavailable (the vehicle has no Cab Joysticks)"), 1);
}

TEST_F(CompanionModTest, CabControlsStayInertOnAVehicleWhoseSpecificationsAreMissingAltogether) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, "StubCyl.install()\nStubScene.cab({})\n"));
    SetGameTime(10000);

    CAB_BRING_HAND(kRight, (Point{ 0.3, 1.0, 0.45 }));
    headset.SetHandInputs(kRight, Grip(1.0f));
    CAB_FRAMES(3);
    EXPECT_FALSE(Holds(L, kRight));
    EXPECT_EQ(CallCount(L), 0);
}

}

#define EXPECT_THE_ARM_FOLLOWS_THE_HAND(label) \
    do { \
        CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0)); \
        CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 10.0)); \
        EXPECT_NEAR(LastValueTo(L, "loader", kArm), 0.4444, 0.02) << label; \
        CAB_LET_GO(kRight); \
    } while (0)

TEST_F(CompanionModTest, ACabJoystickIsFoundFromADashboardInAnyOfTheListsTheGameKeepsThemIn) {
    for (const char* list : { "critical", "tick", "byType", "group" }) {
        s_capturedLogs.clear();
        lua_close(L);
        L = luaL_newstate();
        luaL_openlibs(L);
        lua_pushcclosure(L, &MockPrint, "print", 0);
        lua_setglobal(L, "print");
        FakeTrackedHeadset headset;
        fs25vr::VRBridge bridge(headset.manager, nullptr);
        ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, LoaderCab(std::string("list = '") + list + "'")));
        SetGameTime(10000);
        EXPECT_THE_ARM_FOLLOWS_THE_HAND(list);
    }
}

TEST_F(CompanionModTest, ADashboardNamingItsAttacherJointByNodeFindsTheImplementThatOwnsTheTool) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, LoaderCab("byNode = true")));
    SetGameTime(10000);
    EXPECT_THE_ARM_FOLLOWS_THE_HAND("by node");
    EXPECT_GT(CallsTo(L, "loader", kArm), 0);
}

TEST_F(CompanionModTest, ADashboardWithNoAttacherJointBelongsToTheControlledVehicleItself) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, LoaderCab("noLoader = true, noDashboards = true")));
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        StubCyl.addTool(cab.vehicle, { axis = "AXIS_CRANE_ARM" })
        StubCyl.addDashboard(cab.vehicle, { node = armStick, axis = "AXIS_CRANE_ARM", rotAxis = 1, minRot = -0.35, maxRot = 0.35 })
    )luau", "=craneOnTheVehicle"), 0);
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 10.0));
    EXPECT_NEAR(LastValueTo(L, "cab.vehicle", 1), 0.4444, 0.02);
    EXPECT_EQ(EvalLua(L, "StubCyl.callsTo(cab.vehicle, 1)[1].action"), "AXIS_CRANE_ARM");
}

TEST_F(CompanionModTest, DashboardsOfAnyOtherValueTypeAreNotCabJoysticks) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        armDashboard.valueType.fullName = "motorized.rpm"
        toolDashboard.valueType.fullName = "cylindered.something"
    )luau", "=otherValueTypes"), 0);
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 10.0));
    EXPECT_FALSE(Holds(L, kRight));
    EXPECT_EQ(CallCount(L), 0);
    EXPECT_EQ(EvalLua(L, "select(2, VRCompanion:isCabControlsAvailable())"), "the vehicle has no Cab Joysticks");
}

TEST_F(CompanionModTest, OfSeveralDashboardsOnTheSameNodeAndAxisTheOneWhoseAttacherJointHoldsAnImplementIsTheOneThatCounts) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        local decoy = { valueType = { fullName = "cylindered.movingTool" }, axis = "AXIS_FRONTLOADER_ARM", node = armStick,
            rotAxis = 1, minRot = -0.35, maxRot = 0.35, attacherJointIndices = { 2 }, groups = {} }
        table.insert(cab.vehicle.spec_dashboard.criticalDashboards, 1, decoy)
    )luau", "=decoyBeforeTheRealOne"), 0);
    SetGameTime(10000);
    EXPECT_THE_ARM_FOLLOWS_THE_HAND("the dashboard with an implement");
}

TEST_F(CompanionModTest, ADashboardWhoseAttacherJointHoldsNoImplementIsNoJoystickToGrab) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, LoaderCab("noLoader = true")));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    EXPECT_FALSE(Holds(L, kRight));
    EXPECT_EQ(CallCount(L), 0);
}

TEST_F(CompanionModTest, DetachingTheImplementWhileTheJoystickIsHeldEndsTheHoldAndSendsNothingToTheToolThatLeft) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 10.0));
    ASSERT_GT(LastValueTo(L, "loader", kArm), 0.4);
    const int callsWhileHeld = CallCount(L);

    ASSERT_EQ(RunLuauChunk(L, "StubCyl.detach(cab.vehicle, loader)", "=detach"), 0);
    CAB_FRAMES(1);
    EXPECT_FALSE(Holds(L, kRight));
    EXPECT_EQ(CallCount(L), callsWhileHeld);
    const int calls = CallCount(L);
    CAB_FRAMES(10);
    EXPECT_EQ(CallCount(L), calls) << "nothing is sent to the implement that left";
}

TEST_F(CompanionModTest, AToolOutsideTheCurrentControlGroupCannotBeGrabbedAndSwitchingGroupWhileHeldLetsGo) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    ASSERT_EQ(RunLuauChunk(L, "loader.spec_cylindered.movingTools[1].controlGroupIndex = 2", "=otherGroup"), 0);
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    EXPECT_FALSE(Holds(L, kRight)) << "the arm is in control group 2, the current one is 1";
    CAB_LET_GO(kRight);

    ASSERT_EQ(RunLuauChunk(L, "cab.vehicle.spec_cylindered.currentControlGroupIndex = 2; loader.spec_cylindered.currentControlGroupIndex = 2", "=switch"), 0);
    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    ASSERT_TRUE(Holds(L, kRight));
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 10.0));

    ASSERT_EQ(RunLuauChunk(L, "loader.spec_cylindered.currentControlGroupIndex = 1", "=switchBack"), 0);
    CAB_FRAMES(1);
    EXPECT_FALSE(Holds(L, kRight));
    EXPECT_EQ(LastValueTo(L, "loader", kArm), 0.0);
}

TEST_F(CompanionModTest, AToolThatOnlyMovesThroughEasyArmControlRespondsOnlyWhileTheSettingIsOn) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    ASSERT_EQ(RunLuauChunk(L, "loader.spec_cylindered.movingTools[1].isEasyControlTarget = true", "=easyTarget"), 0);
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    EXPECT_FALSE(Holds(L, kRight)) << "without Easy Arm Control the tool does not move by itself";
    CAB_LET_GO(kRight);

    ASSERT_EQ(RunLuauChunk(L, "g_gameSettings.values.easyArmControl = true", "=easyArmOn"), 0);
    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    EXPECT_TRUE(Holds(L, kRight));
    CAB_LET_GO(kRight);

    ASSERT_EQ(RunLuauChunk(L, "loader.spec_cylindered.movingTools[1].easyArmControlActive = false", "=dependantOff"), 0);
    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    EXPECT_FALSE(Holds(L, kRight)) << "Easy Arm Control left this tool out";
}

TEST_F(CompanionModTest, APoweredToolOfAVehicleThatIsNotRunningIsNotGrabbedAndAnUnpoweredOneIs) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    ASSERT_EQ(RunLuauChunk(L, "loader.stubPowered = false", "=motorOff"), 0);
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    EXPECT_FALSE(Holds(L, kRight));
    CAB_LET_GO(kRight);

    ASSERT_EQ(RunLuauChunk(L, "loader.spec_cylindered.movingTools[1].requiresPower = false", "=noPowerNeeded"), 0);
    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    EXPECT_TRUE(Holds(L, kRight));
}

TEST_F(CompanionModTest, AToolTheGameHasSwitchedOffCannotBeGrabbed) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    ASSERT_EQ(RunLuauChunk(L, "loader.spec_cylindered.movingTools[1].isActive = false", "=toolInactive"), 0);
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    EXPECT_FALSE(Holds(L, kRight));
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

namespace ending {

struct Situation {
    const char* name;
    const char* beginCode;
    const char* endCode;
    const char* reason;
    bool neutralIsSent;
    bool handStaysTracked = true;
    bool trackingLoss = false;
};

std::vector<Situation> Situations() {
    return {
        { "the implement that owns the moving tool is detached",
          "StubCyl.detach(cab.vehicle, loader)",
          "table.insert(cab.vehicle.spec_attacherJoints.attachedImplements, { object = loader, jointDescIndex = 1 })",
          "the implement that owns the moving tool was detached", false },
        { "the control group is switched",
          "loader.spec_cylindered.movingTools[1].controlGroupIndex = 2",
          "loader.spec_cylindered.movingTools[1].controlGroupIndex = 0",
          "the control group was switched or Easy Arm Control was toggled", true },
        { "Easy Arm Control is toggled",
          "loader.spec_cylindered.movingTools[1].easyArmControlActive = false; g_gameSettings.values.easyArmControl = true",
          "loader.spec_cylindered.movingTools[1].easyArmControlActive = true; g_gameSettings.values.easyArmControl = false",
          "the control group was switched or Easy Arm Control was toggled", true },
        { "the moving tool goes inactive",
          "loader.spec_cylindered.movingTools[1].isActive = false",
          "loader.spec_cylindered.movingTools[1].isActive = true",
          "the moving tool can no longer be moved (the moving tool is not active)", true },
        { "the motor of a powered tool stops",
          "loader.stubPowered = false",
          "loader.stubPowered = true",
          "the moving tool can no longer be moved (the vehicle is not powered)", true },
        { "the controlled vehicle changes",
          "g_currentMission.controlledVehicle = otherVehicle",
          "g_currentMission.controlledVehicle = cab.vehicle",
          "the controlled vehicle changed", false },
        { "the player leaves the cab",
          "g_currentMission.controlledVehicle = nil",
          "g_currentMission.controlledVehicle = cab.vehicle",
          "the player left the vehicle", false },
        { "the hand loses tracking", "", "", "the hand lost tracking", true, false, true },
    };
}

void Begin(lua_State* L, FakeTrackedHeadset& headset, const Situation& situation) {
    if (situation.trackingLoss) {
        headset.SetHandTracked(kRight, false);
        return;
    }
    ASSERT_EQ(RunLuauChunk(L, situation.beginCode, "=begin"), 0) << situation.name;
}

void End(lua_State* L, FakeTrackedHeadset& headset, const Situation& situation) {
    if (situation.trackingLoss) {
        headset.SetHandTracked(kRight, true);
        return;
    }
    ASSERT_EQ(RunLuauChunk(L, situation.endCode, "=end"), 0) << situation.name;
}

std::string Reason(const Situation& situation) {
    return std::string("let go of the Cab Joystick: ") + situation.reason;
}

TEST_F(CompanionModTest, EveryConditionThatMakesAJoystickInoperableEndsTheHoldSendsNeutralOnlyWhereItCanReachAndLogsTheReason) {
    for (const Situation& situation : Situations()) {
        FreshState(L);
        FakeTrackedHeadset headset;
        fs25vr::VRBridge bridge(headset.manager, nullptr);
        ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, LoaderCabAndAnotherVehicle()));
        SetGameTime(10000);

        CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
        CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 10.0));
        CAB_FRAMES(3);
        ASSERT_TRUE(Holds(L, kRight)) << situation.name << ": the joystick was held to begin with";
        ASSERT_NEAR(LastValueTo(L, "loader", kArm), 0.4444, 0.02) << situation.name;
        ASSERT_EQ(CountLogLines("let go of the Cab Joystick"), 0) << situation.name;

        const int callsBefore = CallCount(L);
        ASSERT_NO_FATAL_FAILURE(Begin(L, headset, situation));
        CAB_FRAMES(1);
        EXPECT_FALSE(Holds(L, kRight)) << situation.name << ": the hand still held the joystick";
        EXPECT_EQ(EvalLua(L, "tostring(VRCompanion:isCabJoystickHeld())"), "false") << situation.name;
        EXPECT_EQ(CallCount(L), callsBefore + (situation.neutralIsSent ? 1 : 0)) << situation.name;
        if (situation.neutralIsSent) {
            EXPECT_EQ(LastValueTo(L, "loader", kArm), 0.0) << situation.name << ": the one call was a neutral";
        }
        EXPECT_EQ(CountLogLines(Reason(situation)), 1) << situation.name << ": the reason is logged once";
        EXPECT_EQ(CountLogLines(situation.neutralIsSent ? "neutral sent" : "nothing sent"), 1) << situation.name;

        const std::string diagnostics = EvalLua(L, "VRCompanion:getCabControlsDiagnostics()");
        EXPECT_NE(diagnostics.find(std::string("last hold ended: ") + situation.reason), std::string::npos)
            << situation.name << ": " << diagnostics;

        headset.SetHandPose(kRight, HandAtWorld(SwungAboutX(L, "armStick", 20.0)), situation.handStaysTracked);
        CAB_FRAMES(30);
        EXPECT_EQ(CallCount(L), callsBefore + (situation.neutralIsSent ? 1 : 0)) << situation.name << ": input went on";
        EXPECT_EQ(CountLogLines("let go of the Cab Joystick"), 1) << situation.name << ": nothing more was logged";
    }
}

TEST_F(CompanionModTest, AGripStillSqueezedWhenTheJoystickIsOperableAgainIsNotAPressAndTheHandMustLetGoAndSqueezeAfresh) {
    for (const Situation& situation : Situations()) {
        FreshState(L);
        FakeTrackedHeadset headset;
        fs25vr::VRBridge bridge(headset.manager, nullptr);
        ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, LoaderCabAndAnotherVehicle()));
        SetGameTime(10000);

        CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
        CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 5.0));
        ASSERT_TRUE(Holds(L, kRight)) << situation.name;
        ASSERT_NO_FATAL_FAILURE(Begin(L, headset, situation));
        CAB_FRAMES(3);
        ASSERT_FALSE(Holds(L, kRight)) << situation.name;
        ASSERT_NO_FATAL_FAILURE(End(L, headset, situation));
        CAB_FRAMES(3);

        CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 15.0));
        CAB_FRAMES(5);
        const int callsAfterwards = CallCount(L);
        EXPECT_FALSE(Holds(L, kRight)) << situation.name << ": a grip squeezed all along took hold again";
        CAB_FRAMES(5);
        EXPECT_EQ(CallCount(L), callsAfterwards) << situation.name << ": input began again with no new squeeze";

        headset.SetHandInputs(kRight, Grip(0.0f));
        CAB_FRAMES(3);
        headset.SetHandInputs(kRight, Grip(1.0f));
        CAB_FRAMES(1);
        EXPECT_TRUE(Holds(L, kRight)) << situation.name << ": a grip squeezed afresh did not take hold";
    }
}

TEST_F(CompanionModTest, AHandPulledFurtherThanThePullAwayDistanceFromWhereItTookHoldLetsGoWithOneNeutralAndSqueezesAfreshToGrab) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, LoaderCabAndAnotherVehicle()));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 10.0));
    CAB_FRAMES(3);
    ASSERT_TRUE(Holds(L, kRight));
    ASSERT_NEAR(LastValueTo(L, "loader", kArm), 0.4444, 0.02);

    const double pullAway = Number(L, "VRCompanion.CAB_CONTROLS_PULL_AWAY_DISTANCE");
    Point inside = PivotOf(L, "armStick");
    inside.y += kStickReach;
    inside.z += pullAway - 0.05;
    CAB_MOVE_HAND_TO(kRight, inside);
    CAB_FRAMES(3);
    EXPECT_TRUE(Holds(L, kRight)) << "a hand just inside the pull-away distance still holds";

    const int callsBefore = CallCount(L);
    Point away = PivotOf(L, "armStick");
    away.y += kStickReach + 0.5;
    CAB_MOVE_HAND_TO(kRight, away);
    EXPECT_FALSE(Holds(L, kRight)) << "the hand let go the moment it was pulled away";
    EXPECT_EQ(CallCount(L), callsBefore + 1) << "exactly one call, the neutral";
    EXPECT_EQ(LastValueTo(L, "loader", kArm), 0.0);
    EXPECT_EQ(CountLogLines("let go of the Cab Joystick: the hand was pulled more than"), 1);
    EXPECT_EQ(CountLogLines("neutral sent"), 1);

    CAB_FRAMES(30);
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 5.0));
    CAB_FRAMES(5);
    EXPECT_FALSE(Holds(L, kRight)) << "the squeezed grip back at the joystick is not a press";
    EXPECT_EQ(CallCount(L), callsBefore + 1);

    headset.SetHandInputs(kRight, Grip(0.0f));
    CAB_FRAMES(3);
    headset.SetHandInputs(kRight, Grip(1.0f));
    CAB_FRAMES(1);
    EXPECT_TRUE(Holds(L, kRight)) << "squeezed afresh it holds again";
}

TEST_F(CompanionModTest, SwingingTheHandPastTheEndOfTheJoysticksRangeIsNotPullingAway) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, LoaderCabAndAnotherVehicle()));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    for (int degrees = 10; degrees <= 80; degrees += 10) {
        CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", degrees));
        CAB_FRAMES(2);
    }
    EXPECT_TRUE(Holds(L, kRight));
    EXPECT_EQ(CountLogLines("let go of the Cab Joystick"), 0);
    EXPECT_NEAR(LastValueTo(L, "loader", kArm), 1.0, 0.01);
}

TEST_F(CompanionModTest, OnlyTheHandWhoseToolStoppedBeingOperableLetsGoAndItsNeutralGoesToItsOwnTool) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, LoaderCabAndAnotherVehicle()));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    CAB_GRAB(kLeft, SwungAboutX(L, "toolStick", 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 10.0));
    CAB_MOVE_HAND_TO(kLeft, SwungAboutX(L, "toolStick", -10.0));
    CAB_FRAMES(3);
    ASSERT_TRUE(Holds(L, kRight));
    ASSERT_TRUE(Holds(L, kLeft));

    ASSERT_EQ(RunLuauChunk(L, "loader.spec_cylindered.movingTools[2].isActive = false", "=toolInactive"), 0);
    const int armCallsBefore = CallsTo(L, "loader", kArm);
    const int toolCallsBefore = CallsTo(L, "loader", kTool);
    CAB_FRAMES(1);
    EXPECT_FALSE(Holds(L, kLeft)) << "the hand holding the inactive tool's joystick let go";
    EXPECT_TRUE(Holds(L, kRight)) << "the other hand still holds";
    EXPECT_EQ(CallsTo(L, "loader", kTool), toolCallsBefore + 1) << "one neutral to the tool that stopped";
    EXPECT_EQ(LastValueTo(L, "loader", kTool), 0.0);
    EXPECT_GT(CallsTo(L, "loader", kArm), armCallsBefore) << "the other hand went on sending";
    EXPECT_NEAR(LastValueTo(L, "loader", kArm), 0.4444, 0.02);

    CAB_FRAMES(10);
    EXPECT_EQ(CallsTo(L, "loader", kTool), toolCallsBefore + 1) << "and nothing more to the tool that stopped";
}

TEST_F(CompanionModTest, DetachingTheImplementWithTwoJoysticksHeldSendsNothingToItAndLetsGoOfBoth) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, LoaderCabAndAnotherVehicle()));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    CAB_GRAB(kLeft, SwungAboutX(L, "toolStick", 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 10.0));
    CAB_MOVE_HAND_TO(kLeft, SwungAboutX(L, "toolStick", 10.0));
    CAB_FRAMES(3);
    ASSERT_TRUE(Holds(L, kRight));
    ASSERT_TRUE(Holds(L, kLeft));

    const int callsBefore = CallCount(L);
    ASSERT_EQ(RunLuauChunk(L, "StubCyl.detach(cab.vehicle, loader)", "=detach"), 0);
    CAB_FRAMES(30);
    EXPECT_FALSE(Holds(L, kRight));
    EXPECT_FALSE(Holds(L, kLeft));
    EXPECT_EQ(CallCount(L), callsBefore) << "nothing at all reached the detached implement";
    EXPECT_EQ(CountLogLines("nothing sent (the implement is detached)"), 2);
}

TEST_F(CompanionModTest, ASqueezeNearAJoystickNeverStopsAHiredHelperOrStartsTheMotorAndSendsNothing) {
    for (const char* trouble : { "cab.vehicle.stubHelper = true", "loader.stubPowered = false" }) {
        FreshState(L);
        FakeTrackedHeadset headset;
        fs25vr::VRBridge bridge(headset.manager, nullptr);
        ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, LoaderCabAndAnotherVehicle()));
        ASSERT_EQ(RunLuauChunk(L, R"luau(
            _G.vehicleCalls = 0
            for _, vehicle in ipairs({ cab.vehicle, loader }) do
                for _, name in ipairs({ "stopCurrentAIJob", "stopAIJob", "startMotor", "stopMotor", "setIsAIActive", "onEnterVehicle" }) do
                    vehicle[name] = function() _G.vehicleCalls = _G.vehicleCalls + 1 end
                end
            end
        )luau", "=spies"), 0);
        ASSERT_EQ(RunLuauChunk(L, trouble, "=trouble"), 0) << trouble;
        SetGameTime(10000);

        CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
        CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 15.0));
        CAB_FRAMES(10);
        CAB_LET_GO(kRight);
        CAB_GRAB(kLeft, SwungAboutX(L, "toolStick", 0.0));
        CAB_FRAMES(5);
        EXPECT_FALSE(Holds(L, kRight)) << trouble;
        EXPECT_FALSE(Holds(L, kLeft)) << trouble;
        EXPECT_EQ(CallCount(L), 0) << trouble << ": nothing was sent";
        EXPECT_EQ(Number(L, "_G.vehicleCalls"), 0.0) << trouble << ": the helper and the motor were left alone";
    }
}

}

constexpr const char* kTwoImplements =
    "StubCyl.gimbalCab({})\n"
    "_G.second = StubCyl.addImplement(cab.vehicle, { jointIndex = 2, tools = { { axis = 'AXIS_FRONTLOADER_TOOL' } } })\n"
    "rollDashboard.attacherJointIndices = { 2 }\n"
    "StubCyl.registerEvents(cab.vehicle)\n";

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

constexpr const char* kGimbal = "StubCyl.gimbalCab({})\n";

void StartGimbal(lua_State* L, fs25vr::VRBridge& bridge, const std::string& options = "") {
    ASSERT_NO_FATAL_FAILURE(StartAxesMod(L, bridge, "StubCyl.gimbalCab({ " + options + " })\n"));
}

TEST_F(CompanionModTest, PitchAndRollOfAHeldJoystickDriveItsTwoAxesIndependently) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartGimbal(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAbout(L, "stick", 0.0, 0.0));
    ASSERT_TRUE(Holds(L, kRight));

    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", 10.0, 0.0));
    EXPECT_NEAR(LastValueTo(L, "loader", kArm), 0.4444, 0.01) << "forward moves the arm";
    EXPECT_NEAR(LastValueTo(L, "loader", kBucket), 0.0, 1e-6) << "and leaves the bucket alone";

    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", 0.0, 10.0));
    EXPECT_NEAR(LastValueTo(L, "loader", kArm), 0.0, 1e-6);
    EXPECT_NEAR(LastValueTo(L, "loader", kBucket), 0.4444, 0.01) << "rolling to the side moves the bucket";

    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", -20.0, -10.0));
    EXPECT_NEAR(LastValueTo(L, "loader", kArm), -1.0, 0.01);
    EXPECT_NEAR(LastValueTo(L, "loader", kBucket), -0.4444, 0.01);
}

TEST_F(CompanionModTest, BothAxesAreSentEveryUpdateWhileHeldAndBothGetNeutralWhenTheGripIsLetGo) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartGimbal(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAbout(L, "stick", 0.0, 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", 15.0, -15.0));
    const int arm = CallsTo(L, "loader", kArm);
    const int bucket = CallsTo(L, "loader", kBucket);
    CAB_FRAMES(5);
    EXPECT_EQ(CallsTo(L, "loader", kArm), arm + 5);
    EXPECT_EQ(CallsTo(L, "loader", kBucket), bucket + 5);

    CAB_LET_GO(kRight);
    EXPECT_EQ(LastValueTo(L, "loader", kArm), 0.0);
    EXPECT_EQ(LastValueTo(L, "loader", kBucket), 0.0);
    const int calls = CallCount(L);
    CAB_FRAMES(10);
    EXPECT_EQ(CallCount(L), calls);
}

TEST_F(CompanionModTest, TwoNestedDashboardNodesAreOneCabJoystickThatOneHandGrabsWhole) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartGimbal(L, bridge));
    SetGameTime(10000);
    CAB_FRAMES(2);
    s_capturedLogs.clear();
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrCabControlsDiagnostics')", "=diagnostics"), 0);

    EXPECT_EQ(CountLogLines("Cab Joysticks: 1 found"), 1) << "the nested pair is one";
    EXPECT_EQ(CountLogLines("Cab Joystick 1: joystickPitch (node "), 1);
    EXPECT_EQ(CountLogLines("2 axes"), 1);
    EXPECT_EQ(CountLogLines("axis AXIS_FRONTLOADER_ARM, tilts about X"), 1);
    EXPECT_EQ(CountLogLines("axis AXIS_FRONTLOADER_TOOL, tilts about Z"), 1);

    CAB_GRAB(kRight, SwungAbout(L, "stick", 0.0, 0.0));
    ASSERT_TRUE(Holds(L, kRight));
    CAB_BRING_HAND(kLeft, SwungAbout(L, "stick", 0.0, 0.0));
    headset.SetHandInputs(kLeft, Grip(1.0f));
    CAB_FRAMES(1);
    EXPECT_FALSE(Holds(L, kLeft)) << "the other hand cannot take the half the first hand holds";
}

TEST_F(CompanionModTest, ANestedDashboardNodeBelowAnotherLevelOfTheJoystickStillJoinsTheGroup) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartGimbal(L, bridge));
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        local spacer = StubScene.newNode("spacer", stick, 0, 0, 0)
        local grip = StubScene.newNode("joystickGrip", spacer, 0, 0, 0)
        StubCyl.addDashboard(cab.vehicle, { node = grip, axis = "AXIS_FRONTLOADER_ARM", rotAxis = 1, minRot = -0.35, maxRot = 0.35, jointIndex = 1 })
    )luau", "=deeperNode"), 0);
    SetGameTime(10000);
    CAB_FRAMES(2);
    s_capturedLogs.clear();
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrCabControlsDiagnostics')", "=diagnostics"), 0);
    EXPECT_EQ(CountLogLines("Cab Joysticks: 1 found"), 1);
}

TEST_F(CompanionModTest, ADashboardNodeWithTwoDashboardsOfDifferentRotationAxesDrivesBothAxes) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartAxesMod(L, bridge, LoaderCab()));
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        StubCyl.addDashboard(cab.vehicle, { node = armStick, axis = "AXIS_FRONTLOADER_TOOL", rotAxis = 3,
            minRot = -0.35, maxRot = 0.35, jointIndex = 1 })
    )luau", "=sideToSideDashboard"), 0);
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAbout(L, "armStick", 0.0, 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "armStick", 10.0, 10.0));
    EXPECT_NEAR(LastValueTo(L, "loader", kArm), 0.4444, 0.01);
    EXPECT_NEAR(LastValueTo(L, "loader", kBucket), 0.4444, 0.01);
}

TEST_F(CompanionModTest, ACraneJoysticksAxesAreDrivenWithNothingKnownAboutCraneAxes) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartAxesMod(L, bridge, "StubCyl.craneCab({})\n"));
    SetGameTime(10000);

    CAB_GRAB(kLeft, SwungAbout(L, "craneLeft", 0.0, 0.0));
    CAB_GRAB(kRight, SwungAbout(L, "craneRight", 0.0, 0.0));
    ASSERT_TRUE(Holds(L, kLeft));
    ASSERT_TRUE(Holds(L, kRight));
    CAB_MOVE_HAND_TO(kLeft, SwungAbout(L, "craneLeft", 20.0, -20.0));
    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "craneRight", -20.0, 20.0));
    CAB_FRAMES(2);

    EXPECT_NEAR(LastValueTo(L, "cab.vehicle", 1), 1.0, 1e-6) << "AXIS_CRANE_ARM";
    EXPECT_NEAR(LastValueTo(L, "cab.vehicle", 2), -1.0, 1e-6) << "AXIS_CRANE_ARM2";
    EXPECT_NEAR(LastValueTo(L, "cab.vehicle", 3), -1.0, 1e-6) << "AXIS_CRANE_ARM3";
    EXPECT_NEAR(LastValueTo(L, "cab.vehicle", 5), 1.0, 1e-6) << "AXIS_CRANE_TOOL";
    EXPECT_EQ(CallsTo(L, "cab.vehicle", 4), 0) << "AXIS_CRANE_ARM4 has no joystick in this cab";
    EXPECT_EQ(EvalLua(L, "StubCyl.callsTo(cab.vehicle, 2)[1].action"), "AXIS_CRANE_ARM2");
    EXPECT_EQ(EvalLua(L, "StubCyl.callsTo(cab.vehicle, 5)[1].action"), "AXIS_CRANE_TOOL");
}

TEST_F(CompanionModTest, InsideTheDeadzoneNothingIsSentAndTheValueRisesLinearlyFromThereToFullDeflection) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartGimbal(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAbout(L, "stick", 0.0, 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", 1.5, -1.5));
    EXPECT_EQ(LastValueTo(L, "loader", kArm), 0.0);
    EXPECT_EQ(LastValueTo(L, "loader", kBucket), 0.0);
    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", 2.5, 0.0));
    EXPECT_NEAR(LastValueTo(L, "loader", kArm), 0.5 / 18.0, 0.005);
    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", 11.0, 0.0));
    EXPECT_NEAR(LastValueTo(L, "loader", kArm), 0.5, 0.01);
    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", -11.0, 0.0));
    EXPECT_NEAR(LastValueTo(L, "loader", kArm), -0.5, 0.01);
    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", 20.0, 0.0));
    EXPECT_NEAR(LastValueTo(L, "loader", kArm), 1.0, 1e-6);
    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", 50.0, 0.0));
    EXPECT_NEAR(LastValueTo(L, "loader", kArm), 1.0, 1e-6);
    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", -50.0, 0.0));
    EXPECT_NEAR(LastValueTo(L, "loader", kArm), -1.0, 1e-6);
}

TEST_F(CompanionModTest, ARollAxisWhoseRangeRunsTheOtherWayMapsARightRollToTheSignThatMovesItsNodeTheSameWay) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartGimbal(L, bridge, "rollMinRotDeg = 20, rollMaxRotDeg = -20"));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAbout(L, "stick", 0.0, 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", 10.0, 10.0));
    EXPECT_NEAR(LastValueTo(L, "loader", kArm), 0.4444, 0.01);
    EXPECT_NEAR(LastValueTo(L, "loader", kBucket), -0.4444, 0.01);
}

TEST_F(CompanionModTest, ADashboardThatTwistsTheStickIsNotDrivenYet) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartGimbal(L, bridge));
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        StubCyl.addTool(loader, { axis = "AXIS_FRONTLOADER_ARM2" })
        StubCyl.addDashboard(cab.vehicle, { node = stick, axis = "AXIS_FRONTLOADER_ARM2", rotAxis = 2, minRot = -0.35, maxRot = 0.35, jointIndex = 1 })
    )luau", "=twist"), 0);
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAbout(L, "stick", 0.0, 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", 15.0, 15.0));
    EXPECT_GT(LastValueTo(L, "loader", kArm), 0.4);
    EXPECT_EQ(CallsTo(L, "loader", 3), 0);
}

TEST_F(CompanionModTest, AnAxisThatCannotBeMovedLeavesTheOtherAxisOfTheJoystickGrabbableAndDriven) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartGimbal(L, bridge));
    ASSERT_EQ(RunLuauChunk(L, "loader.spec_cylindered.movingTools[2].controlGroupIndex = 2", "=bucketInOtherGroup"), 0);
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAbout(L, "stick", 0.0, 0.0));
    ASSERT_TRUE(Holds(L, kRight));
    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", 10.0, 10.0));
    EXPECT_NEAR(LastValueTo(L, "loader", kArm), 0.4444, 0.01);
    EXPECT_EQ(CallsTo(L, "loader", kBucket), 0);
}

TEST_F(CompanionModTest, AnAxisThatStopsRespondingWhileHeldEndsTheWholeHoldWithNeutralOnBothAxes) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartGimbal(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAbout(L, "stick", 0.0, 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", 10.0, 10.0));
    ASSERT_GT(LastValueTo(L, "loader", kBucket), 0.4);
    ASSERT_GT(LastValueTo(L, "loader", kArm), 0.4);

    ASSERT_EQ(RunLuauChunk(L, "loader.spec_cylindered.movingTools[2].controlGroupIndex = 2", "=bucketLeaves"), 0);
    CAB_FRAMES(1);
    EXPECT_FALSE(Holds(L, kRight)) << "the hand lets go of the whole joystick";
    EXPECT_EQ(LastValueTo(L, "loader", kBucket), 0.0);
    EXPECT_EQ(LastValueTo(L, "loader", kArm), 0.0) << "the arm, which still responded, was sent neutral too";
    const int calls = CallCount(L);
    CAB_FRAMES(4);
    EXPECT_EQ(CallCount(L), calls) << "and nothing is sent afterwards";
    EXPECT_EQ(CountLogLines("let go of the Cab Joystick: the control group was switched or Easy Arm Control was toggled"), 1);
}
TEST_F(CompanionModTest, AGrabOffCentreInBothPlanesStartsBothAxesAtNeutral) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartGimbal(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAbout(L, "stick", 12.0, -9.0));
    CAB_FRAMES(2);
    EXPECT_EQ(LastValueTo(L, "loader", kArm), 0.0);
    EXPECT_EQ(LastValueTo(L, "loader", kBucket), 0.0);
    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", 22.0, 1.0));
    EXPECT_NEAR(LastValueTo(L, "loader", kArm), 0.4444, 0.01);
    EXPECT_NEAR(LastValueTo(L, "loader", kBucket), 0.4444, 0.01);
}

TEST_F(CompanionModTest, TheTiltOfAHeldJoystickIsFollowedByBothOfItsNodes) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartGimbal(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAbout(L, "stick", 0.0, 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", 20.0, -20.0));
    CAB_FRAMES(60);
    EXPECT_NEAR(Number(L, "select(1, getRotation(stick))"), Rad(20.0), Rad(1.5));
    EXPECT_NEAR(Number(L, "select(3, getRotation(rollStick))"), Rad(-20.0), Rad(1.5));
}

TEST_F(CompanionModTest, ATiltOfTheHandAboutTheNestedNodesAxisIsUnaffectedByTheOuterNodeTiltingWithIt) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartGimbal(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAbout(L, "stick", 0.0, 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", 20.0, 11.0));
    CAB_FRAMES(60);
    EXPECT_NEAR(LastValueTo(L, "loader", kArm), 1.0, 1e-6);
    EXPECT_NEAR(LastValueTo(L, "loader", kBucket), 0.5, 0.02) << "the outer node has tilted 20 degrees and the roll still reads 11";
}

TEST_F(CompanionModTest, AHandHoldingAGimbalStickIsPinnedToTheInnerNodeSoItFollowsTheRollAsWellAsThePitch) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartGimbal(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAbout(L, "stick", 0.0, 0.0));
    ASSERT_TRUE(Holds(L, kRight));
    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", 0.0, 15.0));
    CAB_FRAMES(40);

    const double rollDegrees = Number(L, "select(3, StubCyl.tilt(rollStick))") * 180.0 / kPi;
    ASSERT_GT(std::abs(rollDegrees), 1.0) << "the inner node has tilted";
    const Point expected = SwungAbout(L, "stick", 0.0, rollDegrees);
    const Point untilted = SwungAbout(L, "stick", 0.0, 0.0);
    const Point pinned = { Number(L, "select(1, VRCompanion:getCabJoystickHandPose(1))"),
                           Number(L, "select(2, VRCompanion:getCabJoystickHandPose(1))"),
                           Number(L, "select(3, VRCompanion:getCabJoystickHandPose(1))") };
    EXPECT_NEAR(pinned.x, expected.x, 1e-3) << "the pinned hand rolled with the inner node";
    EXPECT_NEAR(pinned.y, expected.y, 1e-3);
    EXPECT_NEAR(pinned.z, expected.z, 1e-3);
    EXPECT_GT(std::abs(pinned.x - untilted.x), 0.003) << "so it is not where it took hold";
}

TEST_F(CompanionModTest, OneAxisThatKeepsRaisingGivesUpTheSubsystemEvenWhileTheOtherAxisSucceedsEveryUpdate) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartGimbal(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAbout(L, "stick", 0.0, 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", 10.0, 10.0));
    ASSERT_TRUE(Holds(L, kRight));

    ASSERT_EQ(RunLuauChunk(L, "StubCyl.failTool(loader, 2)", "=bucketRaises"), 0);
    CAB_FRAMES(2);
    EXPECT_TRUE(Holds(L, kRight)) << "two raises of one axis are retried";
    EXPECT_EQ(CountLogLines("Cab Controls disabled"), 0);
    CAB_FRAMES(2);
    EXPECT_FALSE(Holds(L, kRight)) << "the third in a row gives up, although the arm succeeded between them";
    EXPECT_EQ(CountLogLines("[Warning] Cab Controls disabled: Cylindered.actionEventInput raised"), 1);
}

TEST_F(CompanionModTest, RaisesSpreadOverTwoAxesThatEachRaiseOnlyTwiceInARowAreRetried) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartGimbal(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAbout(L, "stick", 0.0, 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", 10.0, 10.0));
    ASSERT_TRUE(Holds(L, kRight));

    ASSERT_EQ(RunLuauChunk(L, "StubCyl.failNextCalls(4)", "=fourRaises"), 0);
    CAB_FRAMES(4);
    EXPECT_TRUE(Holds(L, kRight)) << "each axis raised twice in a row and then recovered";
    EXPECT_EQ(CountLogLines("Cab Controls disabled"), 0);
}

namespace tilt_settings {

void StartMod(lua_State* L, fs25vr::VRBridge& bridge) {
    ASSERT_NO_FATAL_FAILURE(StartAxesMod(L, bridge, "StubCyl.gimbalCab({})\n", true, kXmlStubs));
}

std::string Command(lua_State* L, const std::string& command) {
    return EvalLua(L, "runCommand(" + command + ")");
}

TEST_F(CompanionModTest, TheDeadzoneAndFullDeflectionHaveDefaultsAndTheConsoleReportsThem) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));

    EXPECT_NE(Command(L, "'vrCabControlsDeadzone'").find("deadzone is 2.0 degrees"), std::string::npos);
    EXPECT_NE(Command(L, "'vrCabControlsFullDeflection'").find("full deflection angle is 20.0 degrees"), std::string::npos);
}

TEST_F(CompanionModTest, AWiderDeadzoneAndASmallerFullDeflectionAngleChangeWhatTheSameTiltSends) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    EXPECT_NE(Command(L, "'vrCabControlsDeadzone', '5'").find("set to: 5.0 degrees (Saved)"), std::string::npos);
    EXPECT_NE(Command(L, "'vrCabControlsFullDeflection', '15'").find("set to: 15.0 degrees (Saved)"), std::string::npos);
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAbout(L, "stick", 0.0, 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", 4.0, -4.0));
    EXPECT_EQ(LastValueTo(L, "loader", kArm), 0.0);
    EXPECT_EQ(LastValueTo(L, "loader", kBucket), 0.0);
    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", 10.0, -16.0));
    EXPECT_NEAR(LastValueTo(L, "loader", kArm), 0.5, 0.01);
    EXPECT_NEAR(LastValueTo(L, "loader", kBucket), -1.0, 1e-6);
}

TEST_F(CompanionModTest, TheNewValuesApplyToAJoystickAlreadyHeld) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);
    CAB_GRAB(kRight, SwungAbout(L, "stick", 0.0, 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", 10.0, 0.0));
    ASSERT_NEAR(LastValueTo(L, "loader", kArm), 0.4444, 0.01);

    Command(L, "'vrCabControlsFullDeflection', '10'");
    CAB_FRAMES(1);
    EXPECT_NEAR(LastValueTo(L, "loader", kArm), 1.0, 1e-6);
}

TEST_F(CompanionModTest, ValuesOutOfRangeOrNotNumbersOrADeadzoneNotBelowFullDeflectionAreRefusedAndChangeNothing) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));

    EXPECT_NE(Command(L, "'vrCabControlsDeadzone', '40'").find("not changed"), std::string::npos);
    EXPECT_NE(Command(L, "'vrCabControlsDeadzone', '-1'").find("not changed"), std::string::npos);
    EXPECT_NE(Command(L, "'vrCabControlsDeadzone', 'wide'").find("Usage: vrCabControlsDeadzone"), std::string::npos);
    EXPECT_NE(Command(L, "'vrCabControlsFullDeflection', '2'").find("not changed"), std::string::npos);
    EXPECT_NE(Command(L, "'vrCabControlsFullDeflection', '120'").find("not changed"), std::string::npos);
    EXPECT_NE(Command(L, "'vrCabControlsFullDeflection', 'far'").find("Usage: vrCabControlsFullDeflection"), std::string::npos);
    EXPECT_NE(Command(L, "'vrCabControlsDeadzone', '10'").find("(Saved)"), std::string::npos);
    EXPECT_NE(Command(L, "'vrCabControlsFullDeflection', '10.5'").find("not changed"), std::string::npos) << "less than 1 degree of travel";
    EXPECT_NE(Command(L, "'vrCabControlsFullDeflection', '11'").find("(Saved)"), std::string::npos);
    EXPECT_NE(Command(L, "'vrCabControlsDeadzone', '10.5'").find("not changed"), std::string::npos);

    EXPECT_EQ(Number(L, "VRCompanion.cabControlsDeadzoneDegrees"), 10.0);
    EXPECT_EQ(Number(L, "VRCompanion.cabControlsFullDeflectionDegrees"), 11.0);
}

TEST_F(CompanionModTest, DefaultPutsEitherValueBackAndBothAreSavedAndLoadedAgain) {
    {
        FakeTrackedHeadset headset;
        fs25vr::VRBridge bridge(headset.manager, nullptr);
        ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
        Command(L, "'vrCabControlsDeadzone', '6'");
        Command(L, "'vrCabControlsFullDeflection', '30'");
        EXPECT_EQ(Number(L, "savedXml['vrSettings.cabControlsDeadzone']"), 6.0);
        EXPECT_EQ(Number(L, "savedXml['vrSettings.cabControlsFullDeflection']"), 30.0);
        Command(L, "'vrCabControlsFullDeflection', 'default'");
        EXPECT_EQ(Number(L, "savedXml['vrSettings.cabControlsFullDeflection']"), 20.0);
        Command(L, "'vrCabControlsFullDeflection', '30'");
    }

    const std::string dead = EvalLua(L, "tostring(savedXml['vrSettings.cabControlsDeadzone'])");
    const std::string full = EvalLua(L, "tostring(savedXml['vrSettings.cabControlsFullDeflection'])");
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
    ASSERT_EQ(RunLuauChunk(L, "savedXml['vrSettings.cabControlsDeadzone'] = " + dead +
                              "; savedXml['vrSettings.cabControlsFullDeflection'] = " + full + "; VRCompanion:loadMap('x')", "=loadMapAgain"), 0);
    EXPECT_EQ(Number(L, "VRCompanion.cabControlsDeadzoneDegrees"), 6.0);
    EXPECT_EQ(Number(L, "VRCompanion.cabControlsFullDeflectionDegrees"), 30.0);
}

TEST_F(CompanionModTest, SavedValuesThatDoNotFitTogetherAreNotLoaded) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    ASSERT_EQ(RunLuauChunk(L, "savedXml['vrSettings.cabControlsDeadzone'] = 12; savedXml['vrSettings.cabControlsFullDeflection'] = 8; VRCompanion:deleteMap(); VRCompanion:loadMap('again')", "=badSettings"), 0);
    EXPECT_EQ(Number(L, "VRCompanion.cabControlsDeadzoneDegrees"), 2.0);
    EXPECT_EQ(Number(L, "VRCompanion.cabControlsFullDeflectionDegrees"), 20.0);
}

TEST_F(CompanionModTest, DiagnosticsShowTheDeadzoneAndFullDeflectionAndEachHeldAxisItsTiltAndTheValueSent) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAbout(L, "stick", 0.0, 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", 11.0, -5.0));
    s_capturedLogs.clear();
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrCabControlsDiagnostics')", "=diagnostics"), 0);

    EXPECT_EQ(CountLogLines("Deadzone: 2.0 degrees, full deflection: 20.0 degrees"), 1);
    EXPECT_EQ(CountLogLines("Right hand: "), 1);
    EXPECT_EQ(CountLogLines("holding joystickPitch (AXIS_FRONTLOADER_ARM tilt 11.0 deg, sent 0.50; AXIS_FRONTLOADER_TOOL tilt -5.0 deg, sent -0.17)"), 1);
}

}

namespace pinned_hand {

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
    function _G.fingerCurl(which, finger)
        local hand = StubModel.hands()[which]
        local curls = {}
        for segment = 1, 3 do curls[segment] = StubModel.curl(hand, finger .. segment) end
        return curls
    end
)luau";

void StartMod(lua_State* L, fs25vr::VRBridge& bridge, const std::string& scene = LoaderCab()) {
    StartOptions options;
    options.modelLoading = true;
    options.extraStubs = kVirtualHandStubs;
    ASSERT_NO_FATAL_FAILURE(StartCabControlsMod(L, bridge, scene, options));
}

Point HandDrawnAt(lua_State* L, const char* which) {
    const std::string name = std::string("'") + which + "'";
    return { Number(L, "select(1, handPosition(" + name + "))"), Number(L, "select(2, handPosition(" + name + "))"),
             Number(L, "select(3, handPosition(" + name + "))") };
}

double StickTiltDegrees(lua_State* L, const std::string& node) {
    return Number(L, "select(1, StubCyl.tilt(" + node + "))") * 180.0 / kPi;
}

TEST_F(CompanionModTest, AHoldingVirtualHandIsDrawnOnTheJoystickAndTiltsWithTheNodeNotWithTheRealHand) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    ASSERT_TRUE(Holds(L, kRight));
    EXPECT_LT(Distance(HandDrawnAt(L, "right"), SwungAboutX(L, "armStick", 0.0)), 1e-3)
        << "the Virtual Hand is on the handle where it grabbed";

    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 18.0));
    CAB_FRAMES(1);
    const double lagging = StickTiltDegrees(L, "armStick");
    ASSERT_GT(std::abs(lagging), 0.5) << "the joystick has begun to tilt";
    ASSERT_LT(std::abs(lagging), 15.0) << "but has not caught up with the real hand yet";
    EXPECT_LT(Distance(HandDrawnAt(L, "right"), SwungAboutX(L, "armStick", lagging)), 1e-3)
        << "the Virtual Hand is drawn with the node's actual rotation";
    EXPECT_GT(Distance(HandDrawnAt(L, "right"), SwungAboutX(L, "armStick", 18.0)), 0.01)
        << "so the lag shows as the hand staying on the joystick";

    CAB_FRAMES(40);
    const double settled = StickTiltDegrees(L, "armStick");
    EXPECT_LT(Distance(HandDrawnAt(L, "right"), SwungAboutX(L, "armStick", settled)), 1e-3)
        << "and the hand turned with the joystick to where it came to rest";
}

TEST_F(CompanionModTest, AHoldingHandClosesItsFingersAroundTheHandleWhateverTheRealGripIsAndTheIndexFingerFollowsTheTrigger) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    CAB_BRING_HAND(kLeft, (Point{ 0.9, 1.3, 0.1 }));
    headset.SetHandInputs(kLeft, Grip(1.0f));
    CAB_FRAMES(1);
    ASSERT_FALSE(Holds(L, kLeft));
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        _G.fullGrip = { fingerCurl('left', 'middle'), fingerCurl('left', 'ring'), fingerCurl('left', 'little') }
    )luau", "=gripReference"), 0);
    ASSERT_GT(Number(L, "fullGrip[1][1]"), 0.3) << "a squeezed empty hand curls its fingers";

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    ASSERT_TRUE(Holds(L, kRight));
    headset.SetHandInputs(kRight, Grip(0.5f));
    CAB_FRAMES(2);
    ASSERT_TRUE(Holds(L, kRight)) << "half a grip keeps the hold";
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        local names = { 'middle', 'ring', 'little' }
        for index, finger in ipairs(names) do
            local curl = fingerCurl('right', finger)
            for segment = 1, 3 do
                assert(math.abs(curl[segment] - fullGrip[index][segment]) < 1e-3,
                    finger .. segment .. " is closed around the handle: " .. curl[segment] .. " against " .. fullGrip[index][segment])
            end
        end
        assert(fingerCurl('right', 'index')[1] < 0.05, "the index finger is open with the trigger released")
    )luau", "=heldCurl"), 0);

    fs25vr::FakeOpenXrControllers::Inputs inputs;
    inputs.grip = 0.5f;
    inputs.trigger = 1.0f;
    headset.SetHandInputs(kRight, inputs);
    CAB_FRAMES(2);
    EXPECT_GT(Number(L, "fingerCurl('right', 'index')[1]"), 0.3) << "the index finger follows the trigger";
}

TEST_F(CompanionModTest, AHandHeldStillOnTheJoystickStaysShownLongerThanTheInUseTimeoutAndIsDrawnAtTheGripPoseAgainOnceLetGo) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    ASSERT_EQ(EvalLua(L, "tostring(handIsShown('right'))"), "true");
    AdvanceGameTime(5000);
    CAB_FRAMES(3);
    EXPECT_EQ(EvalLua(L, "tostring(handIsShown('right'))"), "true") << "a hand that holds a joystick is not put away";
    EXPECT_TRUE(Holds(L, kRight));

    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 30.0));
    CAB_FRAMES(40);
    const double settled = StickTiltDegrees(L, "armStick");
    ASSERT_GT(std::abs(settled - 30.0), 1.0) << "the joystick is not where the real hand is";
    EXPECT_GT(Distance(HandDrawnAt(L, "right"), SwungAboutX(L, "armStick", 30.0)), 0.001);

    CAB_LET_GO(kRight);
    EXPECT_LT(Distance(HandDrawnAt(L, "right"), SwungAboutX(L, "armStick", 30.0)), 1e-3)
        << "the Virtual Hand is where the real hand is again";

    AdvanceGameTime(5000);
    CAB_FRAMES(3);
    EXPECT_EQ(EvalLua(L, "tostring(handIsShown('right'))"), "false") << "once it has let go it is a hand at rest like any other";
}

}

std::string PointerHand(lua_State* L) { return EvalLua(L, "VRCompanion:getPointerHand()"); }
std::string PointerRay(lua_State* L) { return EvalLua(L, "VRCompanion:getPointerRay()"); }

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

std::string LoaderWithRotationLimits(double startRad, const std::string& tool = "1") {
    return LoaderCab() + "StubCyl.setLimits(loader.spec_cylindered.movingTools[" + tool + "], { rotMin = 0.0, rotMax = 0.5, curRot = " +
           std::to_string(startRad) + ", rotSpeed = 0.002 })\n";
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

}
