#include "wheel_grab_test_support.h"
#include <cmath>
#include <string>

namespace {

using namespace wheel_grab_test;

constexpr const char* kKeyboardValue = "0.77";
constexpr const char* kGamepadValue = "0.66";

constexpr double kFullLock540 = 3.0 * kPi;

void StartMod(lua_State* L, fs25vr::VRBridge& bridge, const std::string& scene = SteerableCab(), const char* extraStubs = "") {
    StartOptions options;
    options.noPullAway = true;
    options.extraStubs = extraStubs;
    ASSERT_NO_FATAL_FAILURE(StartWheelGrabMod(L, bridge, scene, options));
}

Point RimAt(lua_State* L, double angle) { return RimPoint(L, kRimRadius, angle); }

double LastValue(lua_State* L) { return Number(L, "StubSteer.calls[#StubSteer.calls].value"); }

int CallsWithValue(lua_State* L, const std::string& value) {
    return static_cast<int>(Number(L, "(function() local n = 0 for _, call in ipairs(StubSteer.calls) do "
                                      "if math.abs(call.value - " + value + ") < 1e-9 then n = n + 1 end end return n end)()"));
}

int CallsThatReachedTheVehicle(lua_State* L) {
    return static_cast<int>(Number(L, "#StubSteer.calls"));
}

void ClearCalls(lua_State* L) {
    EXPECT_EQ(RunLuauChunk(L, "StubSteer.calls = {}", "=clearCalls"), 0);
}

namespace steering_wrap {

constexpr const char* kPhoneTiltValue = "0.55";

void StartMod(lua_State* L, fs25vr::VRBridge& bridge, const std::string& variant = "ok", const std::string& equipOptions = "") {
    ASSERT_TRUE(bridge.Inject(L));
    ASSERT_EQ(RunLuauChunk(L, StubChunk("scene_graph"), "=sceneGraph"), 0);
    ASSERT_EQ(RunLuauChunk(L, StubChunk("steering_vehicle"), "=steeringVehicle"), 0);
    ASSERT_EQ(RunLuauChunk(L, StubChunk("console"), "=consoleStubs"), 0);
    ASSERT_EQ(RunLuauChunk(L, ("StubSteer.install('" + variant + "')").c_str(), "=installGame"), 0);
    ASSERT_EQ(LoadCompanionModChecked(L), 0);
    const std::string scene =
        "local cab = StubScene.cab({})\n"
        "StubSteer.equip(cab.vehicle, { parent = cab.parent, " + equipOptions + " })\n"
        "_G.cab = cab\n";
    ASSERT_EQ(RunLuauChunk(L, scene.c_str(), "=scene"), 0);
    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:loadMap('x')", "=loadMap"), 0);
}

void OtherDevicesSteer(lua_State* L) {
    EXPECT_EQ(RunLuauChunk(L, (std::string("StubSteer.keyboard(cab.vehicle, ") + kKeyboardValue + ")\n" +
                               "StubSteer.gamepad(cab.vehicle, " + kGamepadValue + ")\n" +
                               "StubSteer.wheelPeripheral(cab.vehicle, " + kPhoneTiltValue + ")\n").c_str(), "=otherDevices"), 0);
}

#define HOLD_THE_WHEEL() \
    do { \
        GRAB(kRight, RimPoint(L, kRimRadius, 0.0)); \
        TURN_HAND_TO(kRight, 0.2); \
        TURN_HAND_TO(kRight, 0.4); \
        ASSERT_EQ(EvalLua(L, "VRCompanion:isSteeringWheelHeld()"), "true") << "the Steering Wheel is held"; \
    } while (0)

#define LET_GO_OF_THE_WHEEL() \
    do { \
        headset.SetHandInputs(kRight, Grip(0.0f)); \
        FRAMES(1); \
        ASSERT_EQ(EvalLua(L, "VRCompanion:isSteeringWheelHeld()"), "false") << "the Steering Wheel is let go of"; \
    } while (0)

#define HANDS_WIN_WHILE_HELD(equipOptions) \
    do { \
        FakeTrackedHeadset headset; \
        fs25vr::VRBridge bridge(headset.manager, nullptr); \
        ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, "ok", (equipOptions))); \
        SetGameTime(10000); \
        BRING_HAND(kRight, RimPoint(L, kRimRadius, 0.0)); \
        OtherDevicesSteer(L); \
        EXPECT_EQ(CallsThatReachedTheVehicle(L), 3) << "with nothing held all three devices steer"; \
        \
        HOLD_THE_WHEEL(); \
        ClearCalls(L); \
        for (int frame = 0; frame < 3; ++frame) { \
            OtherDevicesSteer(L); \
            FRAMES(1); \
        } \
        EXPECT_EQ(CallsWithValue(L, kKeyboardValue), 0) << "a keyboard call was dropped"; \
        EXPECT_EQ(CallsWithValue(L, kGamepadValue), 0) << "a gamepad call was dropped"; \
        EXPECT_EQ(CallsWithValue(L, kPhoneTiltValue), 0) \
            << "a call in the Wheel Peripheral's category was dropped too: only Wheel Grab's own call passes"; \
        EXPECT_EQ(CallsThatReachedTheVehicle(L), 3) << "and Wheel Grab's own call reached the vehicle every frame"; \
        \
        LET_GO_OF_THE_WHEEL(); \
        ClearCalls(L); \
        OtherDevicesSteer(L); \
        EXPECT_EQ(CallsWithValue(L, kKeyboardValue), 1) << "the keyboard steers again after the release"; \
        EXPECT_EQ(CallsWithValue(L, kGamepadValue), 1) << "and the gamepad"; \
        EXPECT_EQ(CallsWithValue(L, kPhoneTiltValue), 1) << "and the game's own tilt steering"; \
    } while (0)

TEST_F(CompanionModTest, WhileTheSteeringWheelIsHeldOtherDevicesCallsAreDroppedAndWheelGrabsPassUntilItIsLetGo) {
    HANDS_WIN_WHILE_HELD("");
}

TEST_F(CompanionModTest, TheVehicleHoldingTheOriginalFunctionItCopiedIsWrappedTooWhileTheSteeringWheelIsHeld) {
    HANDS_WIN_WHILE_HELD("copyOfOriginal = true");
}

TEST_F(CompanionModTest, CallsPassThroughUnchangedWithNothingHeld) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);
    BRING_HAND(kRight, RimPoint(L, kRimRadius, 0.0));
    ASSERT_EQ(EvalLua(L, "VRCompanion:isSteeringWheelHeld()"), "false");

    OtherDevicesSteer(L);

    EXPECT_EQ(CallsWithValue(L, kKeyboardValue), 1);
    EXPECT_EQ(CallsWithValue(L, kGamepadValue), 1);
    EXPECT_EQ(CallsWithValue(L, kPhoneTiltValue), 1);
    EXPECT_EQ(RunLuauChunk(L, R"luau(
        local keyboard = StubSteer.calls[1]
        assert(keyboard.analog == false and keyboard.category == InputDevice.CATEGORY.KEYBOARD_MOUSE,
            "the keyboard's call arrived with its own arguments")
        local gamepad = StubSteer.calls[2]
        assert(gamepad.analog == true and gamepad.category == InputDevice.CATEGORY.GAMEPAD,
            "the gamepad's call arrived with its own arguments")
    )luau", "=arguments"), 0);
}

TEST_F(CompanionModTest, WithVrWheelGrabOffEveryCallPassesThroughEvenFromAHandSqueezingTheRim) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, "ok", "copyOfOriginal = true"));
    SetGameTime(10000);
    EvalLua(L, "runCommand('vrWheelGrab', 'off')");

    GRAB(kRight, RimPoint(L, kRimRadius, 0.0));
    FRAMES(2);
    ASSERT_EQ(EvalLua(L, "VRCompanion:isSteeringWheelHeld()"), "false");
    OtherDevicesSteer(L);

    EXPECT_EQ(CallsThatReachedTheVehicle(L), 3) << "all three calls reached the vehicle";
}

TEST_F(CompanionModTest, SwitchingWheelGrabOffWhileHoldingLetsOtherDevicesSteerAtOnce) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, "ok", "copyOfOriginal = true"));
    SetGameTime(10000);
    HOLD_THE_WHEEL();

    EvalLua(L, "runCommand('vrWheelGrab', 'off')");
    ClearCalls(L);
    OtherDevicesSteer(L);

    EXPECT_EQ(CallsThatReachedTheVehicle(L), 3);
}

TEST_F(CompanionModTest, LettingGoGivesTheVehicleBackItsOwnFunctionAndNeverUndoesALaterWrapOfAnotherMod) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, "ok", "copyOfOriginal = true"));
    SetGameTime(10000);
    const char* isOriginal = "cab.vehicle.setSteeringInput == StubSteer.original";
    ASSERT_EQ(EvalLua(L, isOriginal), "true") << "the vehicle starts with its own copy";
    HOLD_THE_WHEEL();
    EXPECT_EQ(EvalLua(L, isOriginal), "false") << "the Companion Mod stands in front of it while the Steering Wheel is held";
    LET_GO_OF_THE_WHEEL();
    EXPECT_EQ(EvalLua(L, isOriginal), "true") << "the vehicle's own copy is back after letting go";

    HOLD_THE_WHEEL();
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        local inner = cab.vehicle.setSteeringInput
        _G.theirCalls = 0
        _G.theirWrap = function(...) _G.theirCalls = _G.theirCalls + 1 return inner(...) end
        cab.vehicle.setSteeringInput = _G.theirWrap
    )luau", "=anotherModWraps"), 0);
    LET_GO_OF_THE_WHEEL();
    EXPECT_EQ(EvalLua(L, "cab.vehicle.setSteeringInput == theirWrap"), "true") << "the other mod's wrap is still the vehicle's function";
    ClearCalls(L);
    OtherDevicesSteer(L);
    EXPECT_EQ(EvalLua(L, "theirCalls"), "3") << "and it still sees every call";
    EXPECT_EQ(CallsThatReachedTheVehicle(L), 3) << "which now reach the vehicle through it";
}

TEST_F(CompanionModTest, LeavingTheVehicleWhileHoldingGivesItsFunctionBackAndTheNextCallReachesIt) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, "ok", "copyOfOriginal = true"));
    SetGameTime(10000);
    HOLD_THE_WHEEL();

    ASSERT_EQ(RunLuauChunk(L, "g_currentMission.controlledVehicle = nil; VRCompanion:onLeaveVehicle(cab.vehicle)", "=leave"), 0);
    FRAMES(2);

    EXPECT_EQ(EvalLua(L, "cab.vehicle.setSteeringInput == StubSteer.original"), "true") << "the vehicle has its own copy back";
    ClearCalls(L);
    OtherDevicesSteer(L);
    EXPECT_EQ(CallsThatReachedTheVehicle(L), 3);
}

TEST_F(CompanionModTest, UnloadingTheMapTakesTheWrapOffTheClassAndTheVehicle) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, "ok", "copyOfOriginal = true"));
    SetGameTime(10000);
    HOLD_THE_WHEEL();
    ASSERT_EQ(EvalLua(L, "Drivable.setSteeringInput == StubSteer.original"), "false") << "the class is wrapped while the map is loaded";

    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:deleteMap()", "=deleteMap"), 0);

    EXPECT_EQ(EvalLua(L, "Drivable.setSteeringInput == StubSteer.original"), "true") << "the class has its own function back";
    EXPECT_EQ(EvalLua(L, "cab.vehicle.setSteeringInput == StubSteer.original"), "true") << "and so has the vehicle";
}

#define WHEEL_GRAB_GIVES_UP_WHEN_STEERING_INPUT_IS(variant) \
    do { \
        FakeTrackedHeadset headset; \
        fs25vr::VRBridge bridge(headset.manager, nullptr); \
        ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, (variant))); \
        SetGameTime(10000); \
        \
        TRY_TO_STEER(kRight); \
        \
        EXPECT_EQ(EvalLua(L, "VRCompanion:isWheelGrabAvailable()"), "false") << "Wheel Grab is unavailable"; \
        EXPECT_EQ(EvalLua(L, "VRCompanion:isSteeringWheelHeld()"), "false") << "and the Steering Wheel could not be taken hold of"; \
        EXPECT_EQ(CallsThatReachedTheVehicle(L), 0) << "Wheel Grab sent the vehicle no steering"; \
        EXPECT_EQ(CountLogLines("[Warning] Wheel Grab"), 1) << "one warning says why"; \
        TRY_TO_STEER(kRight); \
        EXPECT_EQ(CountLogLines("[Warning] Wheel Grab"), 1) << "and it is not repeated"; \
        \
        ASSERT_EQ(RunLuauChunk(L, "StubSteer.keyboard(cab.vehicle, 0.77); StubSteer.gamepad(cab.vehicle, 0.66)", "=otherDevices"), 0); \
        EXPECT_EQ(CallsWithValue(L, kKeyboardValue), 1) << "the keyboard still steers"; \
        EXPECT_EQ(CallsWithValue(L, kGamepadValue), 1) << "and the gamepad"; \
        EXPECT_NE(EvalLua(L, "VRCompanion:getWheelGrabDiagnostics()").find("steering input wrap: gave up"), std::string::npos) \
            << "the diagnostics say the wrap is not installed: " << EvalLua(L, "VRCompanion:getWheelGrabDiagnostics()"); \
    } while (0)

TEST_F(CompanionModTest, WithSetSteeringInputMissingWheelGrabIsUnavailableWarnsOnceAndOtherDevicesStillSteer) {
    WHEEL_GRAB_GIVES_UP_WHEN_STEERING_INPUT_IS("missing");
}

TEST_F(CompanionModTest, WithSetSteeringInputReshapedWheelGrabIsUnavailableWarnsOnceAndOtherDevicesStillSteer) {
    WHEEL_GRAB_GIVES_UP_WHEN_STEERING_INPUT_IS("reshaped");
}

int ExactLogLines(const std::string& line) {
    int count = 0;
    for (const auto& logged : s_capturedLogs) {
        if (logged == line) ++count;
    }
    return count;
}

std::string WheelGrabWarning(const std::string& problem) {
    return "[FS25_VR] [Warning] Wheel Grab disabled: " + problem
        + ". Steering from the keyboard, a gamepad or a Wheel Peripheral is unchanged.";
}

TEST_F(CompanionModTest, TheWheelGrabWarningSaysTheClassSteeringFunctionIsMissing) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, "missing"));
    SetGameTime(10000);
    TRY_TO_STEER(kRight);
    EXPECT_EQ(ExactLogLines(WheelGrabWarning("Drivable.setSteeringInput: it is missing")), 1);
}

TEST_F(CompanionModTest, TheWheelGrabWarningSaysHowTheClassSteeringFunctionIsReshaped) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, "reshaped"));
    SetGameTime(10000);
    TRY_TO_STEER(kRight);
    EXPECT_EQ(ExactLogLines(WheelGrabWarning(
                  "Drivable.setSteeringInput: it takes 2 parameters, not (vehicle, value, isAnalog, deviceCategory)")), 1);
}

TEST_F(CompanionModTest, TheWheelGrabWarningSaysHowTheVehiclesOwnCopyIsReshaped) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);
    ASSERT_EQ(RunLuauChunk(L, "cab.vehicle.setSteeringInput = function(vehicle) end", "=reshapedCopy"), 0);
    TRY_TO_STEER(kRight);
    EXPECT_EQ(ExactLogLines(WheelGrabWarning(
                  "the vehicle's setSteeringInput: it takes 1 parameters, not (vehicle, value, isAnalog, deviceCategory)")), 1);
}

TEST_F(CompanionModTest, TheWheelGrabWarningOfAGameWithoutDrivableSaysSo) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);
    ASSERT_EQ(RunLuauChunk(L, "_G.Drivable = nil", "=noDrivable"), 0);
    TRY_TO_STEER(kRight);
    EXPECT_EQ(ExactLogLines(WheelGrabWarning("Drivable is missing")), 1);
}

TEST_F(CompanionModTest, WhenWheelGrabsOwnSteeringCallKeepsRaisingWheelGrabGivesUpWithOneWarningAndOtherDevicesStillSteer) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, "raises"));
    SetGameTime(10000);

    TRY_TO_STEER(kRight);

    EXPECT_EQ(EvalLua(L, "VRCompanion:isWheelGrabAvailable()"), "false") << "Wheel Grab is unavailable";
    EXPECT_EQ(EvalLua(L, "VRCompanion:isSteeringWheelHeld()"), "false") << "and the Steering Wheel is not held";
    EXPECT_EQ(CountLogLines("[Warning] Wheel Grab disabled"), 1) << "one warning says so";
    EXPECT_EQ(CountLogLines("[Warning] Wheel Grab disabled: setSteeringInput raised"), 1) << "and says what went wrong";
    TRY_TO_STEER(kRight);
    EXPECT_EQ(CountLogLines("[Warning] Wheel Grab"), 1) << "and it is not repeated";

    ASSERT_EQ(RunLuauChunk(L, "StubSteer.keyboard(cab.vehicle, 0.77); StubSteer.gamepad(cab.vehicle, 0.66)", "=otherDevices"), 0);
    EXPECT_EQ(CallsWithValue(L, kKeyboardValue), 1) << "the keyboard still steers";
    EXPECT_EQ(CallsWithValue(L, kGamepadValue), 1) << "and the gamepad";
    EXPECT_EQ(EvalLua(L, "Drivable.setSteeringInput == StubSteer.original"), "true") << "the wrap is lifted off the class";
    EXPECT_NE(EvalLua(L, "VRCompanion:getWheelGrabDiagnostics()").find("steering input wrap: gave up"), std::string::npos)
        << EvalLua(L, "VRCompanion:getWheelGrabDiagnostics()");
}

TEST_F(CompanionModTest, ASteeringCallThatRaisesNowAndThenDoesNotSwitchWheelGrabOff) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);
    HOLD_THE_WHEEL();

    ASSERT_EQ(RunLuauChunk(L, "StubSteer.failNextWheelCalls(2)", "=failTwice"), 0);
    FRAMES(5);
    EXPECT_EQ(EvalLua(L, "VRCompanion:isSteeringWheelHeld()"), "true") << "two failures in a row did not end the hold";
    EXPECT_EQ(EvalLua(L, "VRCompanion:isWheelGrabAvailable()"), "true");
    EXPECT_EQ(CountLogLines("Wheel Grab disabled"), 0) << "and gave nothing up";
    ClearCalls(L);
    FRAMES(3);
    EXPECT_EQ(CallsThatReachedTheVehicle(L), 3) << "Wheel Grab's own call reached the vehicle every frame again";

    for (int round = 0; round < 3; ++round) {
        ASSERT_EQ(RunLuauChunk(L, "StubSteer.failNextWheelCalls(2)", "=failTwiceMore"), 0);
        FRAMES(3);
    }
    EXPECT_EQ(CountLogLines("Wheel Grab disabled"), 0) << "failures that never come three updates in a row gave nothing up";
    EXPECT_EQ(EvalLua(L, "VRCompanion:isSteeringWheelHeld()"), "true");
}
TEST_F(CompanionModTest, VrWheelGrabDiagnosticsReportsThatTheWrapIsInstalled) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);
    FRAMES(1);

    const std::string reply = EvalLua(L, "runCommand('vrWheelGrabDiagnostics')");

    EXPECT_NE(reply.find("steering input wrap: installed"), std::string::npos) << reply;
    EXPECT_EQ(CountLogLines("[FS25_VR] steering input wrap: installed"), 1) << "and the log lists it too";
}

TEST_F(CompanionModTest, TheWrapIsInstalledAgainWhenTheNextMapLoads) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, "ok", "copyOfOriginal = true"));
    SetGameTime(10000);
    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:deleteMap(); VRCompanion:loadMap('y')", "=reloadMap"), 0);

    HOLD_THE_WHEEL();
    ClearCalls(L);
    OtherDevicesSteer(L);

    EXPECT_EQ(CallsWithValue(L, kKeyboardValue), 0) << "other devices are dropped while held, on the second map as on the first";
}

}
#undef HOLD_THE_WHEEL
#undef LET_GO_OF_THE_WHEEL
#undef HANDS_WIN_WHILE_HELD
#undef WHEEL_GRAB_GIVES_UP_WHEN_STEERING_INPUT_IS

namespace shared_steering {

constexpr const char* kSentValue = "0.35";
constexpr int kUpdates = 300;
constexpr double kSlackBytes = 512.0;

void StartMod(lua_State* L, fs25vr::VRBridge& bridge, const std::string& equipOptions = "copyOfOriginal = true") {
    ASSERT_NO_FATAL_FAILURE(StartWheelGrabMod(L, bridge, SteerableCab(equipOptions)));
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrCabControls', 'on')", "=cabControlsOn"), 0);
}

void GamepadAndKeyboardSteer(lua_State* L) {
    EXPECT_EQ(RunLuauChunk(L, (std::string("StubSteer.keyboard(cab.vehicle, ") + kKeyboardValue + ")\n" +
                               "StubSteer.gamepad(cab.vehicle, " + kGamepadValue + ")\n").c_str(), "=otherDevices"), 0);
}

std::string Claim(lua_State* L, const std::string& owner, int hand) {
    return EvalLua(L, "tostring((VRCompanion:claimSteering('" + owner + "', " + std::to_string(hand) + ", cab.vehicle)))");
}

std::string Send(lua_State* L, const std::string& owner, const std::string& value) {
    return EvalLua(L, "tostring(VRCompanion:sendSteering('" + owner + "', cab.vehicle, " + value + "))");
}

void Release(lua_State* L, const std::string& owner, int hand) {
    EXPECT_EQ(RunLuauChunk(L, ("VRCompanion:releaseSteering('" + owner + "', " + std::to_string(hand) + ")").c_str(), "=release"), 0);
}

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

TEST_F(CompanionModTest, AnotherSubsystemCanClaimSteeringSendAValueAndReleaseItWhileGamepadSteeringLosesUntilTheRelease) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    GamepadAndKeyboardSteer(L);
    ASSERT_EQ(CallsThatReachedTheVehicle(L), 2) << "with nothing claimed the keyboard and the gamepad steer";

    ASSERT_EQ(Claim(L, "cabControls", kLeft), "true");
    ClearCalls(L);
    GamepadAndKeyboardSteer(L);
    EXPECT_EQ(CallsThatReachedTheVehicle(L), 0) << "while claimed the keyboard and the gamepad lose";

    EXPECT_EQ(Send(L, "cabControls", kSentValue), "false");
    EXPECT_EQ(CallsWithValue(L, kSentValue), 1) << "the claimant's own value reached the vehicle";
    EXPECT_EQ(RunLuauChunk(L, R"luau(
        local call = StubSteer.calls[1]
        assert(call.analog == true and call.category == InputDevice.CATEGORY.WHEEL, "sent as a Wheel Peripheral, analog")
    )luau", "=sentAsWheel"), 0);

    Release(L, "cabControls", kLeft);
    ClearCalls(L);
    GamepadAndKeyboardSteer(L);
    EXPECT_EQ(CallsWithValue(L, kKeyboardValue), 1) << "the game's own keyboard steering returns after the release";
    EXPECT_EQ(CallsWithValue(L, kGamepadValue), 1) << "and the gamepad's";
    EXPECT_EQ(EvalLua(L, "cab.vehicle.setSteeringInput == StubSteer.original"), "true") << "the vehicle has its own function back";
}

TEST_F(CompanionModTest, ASubsystemCannotSteerWithoutAClaimOrAfterReleasingIt) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));

    EXPECT_EQ(Send(L, "cabControls", kSentValue), "false");
    EXPECT_EQ(CallsThatReachedTheVehicle(L), 0) << "nothing is sent without a claim";

    ASSERT_EQ(Claim(L, "cabControls", kRight), "true");
    Release(L, "cabControls", kRight);
    Send(L, "cabControls", kSentValue);
    EXPECT_EQ(CallsThatReachedTheVehicle(L), 0) << "nothing is sent after the release";
}

TEST_F(CompanionModTest, WhileOneSubsystemHoldsSteeringAnotherSubsystemsClaimIsRefusedAndItsValueIsNotSent) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));

    ASSERT_EQ(Claim(L, "cabControls", kLeft), "true");
    EXPECT_EQ(Claim(L, "wheelGrab", kRight), "false") << "the claim that was there first wins";
    EXPECT_EQ(Claim(L, "cabControls", kRight), "true") << "a second hand of the same subsystem joins its claim";

    ClearCalls(L);
    Send(L, "wheelGrab", "0.9");
    EXPECT_EQ(CallsThatReachedTheVehicle(L), 0) << "the refused claimant sends nothing";
    Send(L, "cabControls", kSentValue);
    EXPECT_EQ(CallsWithValue(L, kSentValue), 1) << "the winning claimant still steers";

    Release(L, "cabControls", kLeft);
    EXPECT_EQ(Claim(L, "wheelGrab", kRight), "false") << "the claim stands while one of its hands is still on";
    Release(L, "cabControls", kRight);
    EXPECT_EQ(Claim(L, "wheelGrab", kRight), "true") << "and is free once every hand let go";
}

TEST_F(CompanionModTest, ASteeringWheelHeldByAHandKeepsAnotherSubsystemFromClaimingSteering) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);
    GRAB(kRight, RimPoint(L, kRimRadius, 0.0));
    TURN_HAND_TO(kRight, 0.2);
    TURN_HAND_TO(kRight, 0.4);
    ASSERT_EQ(EvalLua(L, "VRCompanion:isSteeringWheelHeld()"), "true");

    EXPECT_EQ(Claim(L, "cabControls", kLeft), "false") << "the held Steering Wheel wins";
}

TEST_F(CompanionModTest, AClaimByAnotherSubsystemKeepsAHandFromTakingTheSteeringWheel) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);
    ASSERT_EQ(Claim(L, "cabControls", kLeft), "true");
    ClearCalls(L);

    GRAB(kRight, RimPoint(L, kRimRadius, 0.0));
    TURN_HAND_TO(kRight, 0.2);
    TURN_HAND_TO(kRight, 0.4);

    EXPECT_EQ(EvalLua(L, "VRCompanion:isSteeringWheelHeld()"), "false") << "the squeeze did not take the Steering Wheel";
    EXPECT_EQ(CallsThatReachedTheVehicle(L), 0) << "and Wheel Grab sent no steering";
}

TEST_F(CompanionModTest, AClaimIsLostWhenTheSubsystemIsSwitchedOffSoOtherDevicesSteerAtOnce) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    ASSERT_EQ(Claim(L, "cabControls", kLeft), "true");

    EvalLua(L, "runCommand('vrCabControls', 'off')");
    ClearCalls(L);
    GamepadAndKeyboardSteer(L);

    EXPECT_EQ(CallsThatReachedTheVehicle(L), 2);
}

TEST_F(CompanionModTest, AClaimForAnUnknownSubsystemOrAnotherVehicleIsRefused) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));

    EXPECT_EQ(Claim(L, "nobody", kLeft), "false");
    EXPECT_EQ(EvalLua(L, "tostring((VRCompanion:claimSteering('cabControls', 0, nil)))"), "false");
    ASSERT_EQ(Claim(L, "cabControls", kLeft), "true");
    EXPECT_EQ(EvalLua(L, "tostring((VRCompanion:claimSteering('cabControls', 1, setmetatable({}, { __index = cab.vehicle }))))"),
              "false") << "a claim holds for one vehicle";
}

TEST_F(CompanionModTest, ASteeringClaimIsRefusedAndReasonGivenWhenSteeringInputIsNotSupported) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartWheelGrabMod(L, bridge, SteerableCab("")));
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrCabControls', 'on'); cab.vehicle.setSteeringInput = function(vehicle) end", "=reshape"), 0);

    EXPECT_EQ(EvalLua(L, "select(2, VRCompanion:claimSteering('cabControls', 0, cab.vehicle)) ~= nil and 'reason' or 'none'"), "reason");
    EXPECT_EQ(Claim(L, "cabControls", kLeft), "false");
}

TEST_F(CompanionModTest, WhenTheVehicleKeepsRaisingOnASentValueTheSharedPathGivesUpAndClaimsEnd) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, "copyOfOriginal = true"));
    ASSERT_EQ(Claim(L, "cabControls", kLeft), "true");
    ASSERT_EQ(RunLuauChunk(L, "StubSteer.failNextWheelCalls(3)", "=failThrice"), 0);

    EXPECT_EQ(Send(L, "cabControls", kSentValue), "false");
    EXPECT_EQ(Send(L, "cabControls", kSentValue), "false");
    EXPECT_EQ(Send(L, "cabControls", kSentValue), "true") << "the third failure in a row says it gave up";
    EXPECT_EQ(CountLogLines("[Warning] Wheel Grab disabled: setSteeringInput raised"), 1);
    EXPECT_EQ(Claim(L, "cabControls", kLeft), "false") << "no claim is possible after giving up";
}

TEST_F(CompanionModTest, ClaimingSendingAndReleasingSteeringAllocateNothingPerUpdate) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    ASSERT_EQ(Claim(L, "cabControls", kLeft), "true");
    ASSERT_EQ(RunLuauChunk(L, "StubSteer.recording = false; _G.theVehicle = cab.vehicle", "=stopRecording"), 0);

    EXPECT_LE(BytesAllocatedPerUpdates(L, "VRCompanion:sendSteering('cabControls', theVehicle, 0.35)"), kSlackBytes)
        << "sending steering allocated over " << kUpdates << " updates";
    EXPECT_LE(BytesAllocatedPerUpdates(L, "VRCompanion:claimSteering('cabControls', 0, theVehicle)"), kSlackBytes)
        << "renewing a claim allocated over " << kUpdates << " updates";
    EXPECT_LE(BytesAllocatedPerUpdates(L, "VRCompanion:updateWheelGrab(16.6)"), kSlackBytes)
        << "Wheel Grab's update allocated while another subsystem held the claim";
}

}

namespace two_hands {

int CallCount(lua_State* L) { return static_cast<int>(Number(L, "#StubSteer.calls")); }

double ValueFor540(double angle) { return -angle / kFullLock540; }

bool Held(lua_State* L) { return EvalLua(L, "VRCompanion:isSteeringWheelHeld()") == "true"; }

#define LET_GO(hand) \
    do { \
        headset.SetHandInputs((hand), Grip(0.0f)); \
        FRAMES(1); \
    } while (0)

#define TURN_HANDS_TO(rightAngle, leftAngle) \
    do { \
        headset.SetHandPose(kRight, HandAtWorld(RimAt(L, (rightAngle)))); \
        headset.SetHandPose(kLeft, HandAtWorld(RimAt(L, (leftAngle)))); \
        FRAMES(1); \
    } while (0)

#define SWEEP_HAND(hand, from, to, steps) \
    do { \
        for (int step_ = 1; step_ <= (steps); ++step_) { \
            TURN_HAND_TO((hand), (from) + ((to) - (from)) * step_ / (steps)); \
        } \
    } while (0)

TEST_F(CompanionModTest, EitherHandAloneGrabsTheSteeringWheelAndSteersIt) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    for (const uint32_t hand : { kLeft, kRight }) {
        const char* name = hand == kLeft ? "left" : "right";
        const int callsBefore = CallCount(L);
        GRAB(hand, RimAt(L, 0.5));
        SWEEP_HAND(hand, 0.5, 1.1, 6);
        FRAMES(30);
        EXPECT_NEAR(WheelAngle(L), 0.6, 0.02) << "the " << name << " hand alone turned the Steering Wheel as far as it turned";
        EXPECT_GT(CallCount(L), callsBefore) << "the vehicle was told to steer by the " << name << " hand";

        LET_GO(hand);
        FRAMES(60);
        ASSERT_NEAR(WheelAngle(L), 0.0, 0.01) << "the Steering Wheel went back to centre after the " << name << " hand let go";
    }
}

TEST_F(CompanionModTest, TwoHandsTurningTheSameWayTurnTheSteeringWheelByThatAngle) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    GRAB(kRight, RimAt(L, 0.5));
    GRAB(kLeft, RimAt(L, 0.5 + kPi));
    for (int step = 1; step <= 6; ++step) {
        TURN_HANDS_TO(0.5 + 0.1 * step, 0.5 + kPi + 0.1 * step);
    }
    FRAMES(30);

    EXPECT_NEAR(WheelAngle(L), 0.6, 0.02) << "two hands turning the same way turned the Steering Wheel by that angle, not twice it";
}

TEST_F(CompanionModTest, TwoHandsTurningByDifferentAmountsTurnTheSteeringWheelByTheirAverage) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    GRAB(kRight, RimAt(L, 0.0));
    GRAB(kLeft, RimAt(L, kPi));
    for (int step = 1; step <= 8; ++step) {
        TURN_HANDS_TO(0.1 * step, kPi + 0.025 * step);
    }
    FRAMES(30);
    EXPECT_NEAR(WheelAngle(L), 0.5, 0.02) << "the Steering Wheel turned by the average of 0.8 and 0.2";

    const double held = WheelAngle(L);
    const int callsBefore = CallCount(L);
    for (int step = 1; step <= 8; ++step) {
        TURN_HANDS_TO(0.8 + 0.05 * step, kPi + 0.2 - 0.05 * step);
    }
    FRAMES(30);
    EXPECT_NEAR(WheelAngle(L), held, 0.01) << "equal and opposite turns left the Steering Wheel still";
    EXPECT_GT(CallCount(L), callsBefore) << "the Steering Wheel was still held, and the vehicle kept being told to steer";
    EXPECT_NEAR(LastValue(L), ValueFor540(held), 0.002) << "what it was told is where the Steering Wheel is";
}

TEST_F(CompanionModTest, LettingGoWithOneHandLeavesTheOtherHandSteeringWithoutAJump) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    GRAB(kRight, RimAt(L, 0.0));
    GRAB(kLeft, RimAt(L, kPi));
    for (int step = 1; step <= 4; ++step) {
        TURN_HANDS_TO(0.1 * step, kPi + 0.1 * step);
    }
    FRAMES(30);
    ASSERT_NEAR(WheelAngle(L), 0.4, 0.02);
    const double valueBefore = LastValue(L);
    const int callsBefore = CallCount(L);

    LET_GO(kLeft);
    headset.SetHandPose(kLeft, HandAtWorld(Point{ 0.5, 1.1, 0.3 }));
    FRAMES(1);
    EXPECT_GT(CallCount(L), callsBefore) << "the other hand carried on steering";
    EXPECT_NEAR(LastValue(L), valueBefore, 0.002) << "no jump in what the vehicle was told when one hand let go";
    EXPECT_TRUE(Held(L));

    for (int step = 1; step <= 3; ++step) {
        TURN_HAND_TO(kRight, 0.4 + 0.1 * step);
    }
    FRAMES(30);
    EXPECT_NEAR(WheelAngle(L), 0.7, 0.02) << "the hand that kept holding turned the Steering Wheel on by its own turn";
}

TEST_F(CompanionModTest, ARegrabbingHandWhileTheOtherHoldsPicksUpFromTheSteeringWheelWithoutAJump) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    GRAB(kRight, RimAt(L, 0.0));
    GRAB(kLeft, RimAt(L, kPi));
    for (int step = 1; step <= 4; ++step) {
        TURN_HANDS_TO(0.1 * step, kPi + 0.1 * step);
    }
    FRAMES(30);
    ASSERT_NEAR(WheelAngle(L), 0.4, 0.02);

    LET_GO(kLeft);
    headset.SetHandPose(kLeft, HandAtWorld(RimAt(L, 2.0)));
    FRAMES(2);
    const double valueBefore = LastValue(L);
    headset.SetHandInputs(kLeft, Grip(1.0f));
    FRAMES(1);
    EXPECT_TRUE(EvalLua(L, "VRCompanion:isHandHoldingSteeringWheel(0)") == "true") << "the left hand has the Steering Wheel again";
    EXPECT_NEAR(LastValue(L), valueBefore, 0.002) << "regrabbing elsewhere did not move the Steering Wheel";
    FRAMES(30);
    EXPECT_NEAR(WheelAngle(L), 0.4, 0.02);

    for (int step = 1; step <= 5; ++step) {
        TURN_HANDS_TO(0.4 + 0.1 * step, 2.0 + 0.1 * step);
    }
    FRAMES(30);
    EXPECT_NEAR(WheelAngle(L), 0.9, 0.02) << "turning on from the new grip adds the turn to the Steering Wheel's own angle";
}

TEST_F(CompanionModTest, AHandTakingHoldWhileTheOtherTurnsLeavesTheOthersTurnWhole) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    GRAB(kRight, RimAt(L, 0.0));
    BRING_HAND(kLeft, RimAt(L, kPi));
    FRAMES(2);
    ASSERT_NEAR(LastValue(L), 0.0, 0.002) << "the right hand holds the Steering Wheel still";

    headset.SetHandPose(kRight, HandAtWorld(RimAt(L, 0.2)));
    headset.SetHandInputs(kLeft, Grip(1.0f));
    FRAMES(1);
    ASSERT_TRUE(Held(L));
    ASSERT_EQ(EvalLua(L, "VRCompanion:isHandHoldingSteeringWheel(0)"), "true") << "the left hand took hold";
    EXPECT_NEAR(LastValue(L), ValueFor540(0.2), 0.0005) << "the Steering Wheel was asked for the whole of the right hand's turn";

    TURN_HANDS_TO(0.4, kPi + 0.2);
    EXPECT_NEAR(LastValue(L), ValueFor540(0.2 + 0.2), 0.0005) << "both hands turned 0.2 more";
}

TEST_F(CompanionModTest, AHandLettingGoWhileTheOtherTurnsLeavesTheOthersTurnWholeAndIgnoresItsOwn) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    GRAB(kRight, RimAt(L, 0.0));
    GRAB(kLeft, RimAt(L, kPi));
    FRAMES(2);
    ASSERT_NEAR(LastValue(L), 0.0, 0.002);

    headset.SetHandInputs(kLeft, Grip(0.0f));
    headset.SetHandPose(kLeft, HandAtWorld(RimAt(L, kPi + 1.5)));
    headset.SetHandPose(kRight, HandAtWorld(RimAt(L, 0.2)));
    FRAMES(1);
    EXPECT_EQ(EvalLua(L, "VRCompanion:isHandHoldingSteeringWheel(0)"), "false") << "the left hand let go";
    EXPECT_NEAR(LastValue(L), ValueFor540(0.2), 0.0005) << "the Steering Wheel went by the right hand's turn alone";
}
TEST_F(CompanionModTest, AHandRegrabbingAfterLettingGoPicksUpFromTheSteeringWheelsCurrentAngleNotWhereTheLastGrabWasHeading) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, SteerableCab("steeringDuration = 100")));
    SetGameTime(10000);

    GRAB(kRight, RimAt(L, 0.0));
    SWEEP_HAND(kRight, 0.0, 2.0, 10);
    FRAMES(2);
    ASSERT_GT(WheelAngle(L), 0.0001) << "the Steering Wheel has begun to follow";
    ASSERT_LT(WheelAngle(L), 0.3) << "but is far behind the hand";
    LET_GO(kRight);
    TURN_HAND_TO(kRight, 4.0);

    headset.SetHandInputs(kRight, Grip(1.0f));
    FRAMES(1);
    const double wheelNow = WheelAngle(L);
    EXPECT_NEAR(LastValue(L), ValueFor540(wheelNow), 0.002)
        << "regrabbing asked for the Steering Wheel where it is, not where the last grab had been heading";

    TURN_HAND_TO(kRight, 4.3);
    EXPECT_NEAR(LastValue(L), ValueFor540(wheelNow + 0.3), 0.002) << "and turns on from there";
}

TEST_F(CompanionModTest, RepeatedHandOverHandTurnsWithOneHandReachFullLockOnA540DegreeSteeringWheel) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    int turns = 0;
    double reached = 0.0;
    double previousStart = 0.0;
    while (turns < 12 && reached < kFullLock540 - 0.02) {
        GRAB(kRight, RimAt(L, 0.0));
        SWEEP_HAND(kRight, 0.0, 3.0, 12);
        FRAMES(2);
        reached = WheelAngle(L);
        EXPECT_GT(reached, previousStart + 0.5) << "turn " << turns + 1 << " took the Steering Wheel on";
        previousStart = reached;
        ++turns;
        if (reached >= kFullLock540 - 0.02) break;
        LET_GO(kRight);
    }
    EXPECT_NEAR(reached, kFullLock540, 0.02) << "full lock reached";
    EXPECT_GT(turns, 1) << "no single turn of the hand does it";
    EXPECT_LT(turns, 12);
}

TEST_F(CompanionModTest, PassingTheSteeringWheelFromHandToHandReachesFullLockWithoutItEverCentring) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    uint32_t holder = kRight;
    uint32_t other = kLeft;
    double holderAngle = 0.0;
    GRAB(holder, RimAt(L, holderAngle));
    double reached = 0.0;
    int handOvers = 0;
    while (handOvers < 10 && reached < kFullLock540 - 0.02) {
        SWEEP_HAND(holder, holderAngle, holderAngle + 1.6, 8);
        holderAngle += 1.6;
        FRAMES(5);
        const double sofar = WheelAngle(L);
        EXPECT_GT(sofar, reached + 1.4) << "hand-over " << handOvers + 1 << " took the Steering Wheel on";
        reached = sofar;

        const double behind = holderAngle - 1.6;
        GRAB(other, RimAt(L, behind));
        FRAMES(5);
        EXPECT_NEAR(WheelAngle(L), reached, 0.05) << "the second hand taking hold did not move the Steering Wheel";
        LET_GO(holder);
        EXPECT_TRUE(Held(L)) << "the second hand holds the Steering Wheel";
        EXPECT_NEAR(WheelAngle(L), reached, 0.2) << "the first hand letting go did not move the Steering Wheel";

        std::swap(holder, other);
        holderAngle = behind;
        ++handOvers;
    }
    FRAMES(5);
    EXPECT_NEAR(WheelAngle(L), kFullLock540, 0.02) << "full lock reached with the Steering Wheel never let go";
    EXPECT_LT(handOvers, 10);
}

TEST_F(CompanionModTest, TheGrabEndsAndSteeringStopsBeingSentOnlyWhenTheLastHandLetsGo) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    GRAB(kRight, RimAt(L, 0.0));
    GRAB(kLeft, RimAt(L, kPi));
    for (int step = 1; step <= 4; ++step) {
        TURN_HANDS_TO(0.1 * step, kPi + 0.1 * step);
    }
    FRAMES(10);
    ASSERT_TRUE(Held(L));

    LET_GO(kLeft);
    int calls = CallCount(L);
    FRAMES(5);
    EXPECT_GT(CallCount(L), calls) << "one hand still holding: steering is still being sent";
    EXPECT_TRUE(Held(L)) << "and the Steering Wheel is still held";
    EXPECT_EQ(EvalLua(L, "VRCompanion:isHandHoldingSteeringWheel(0)"), "false");
    EXPECT_EQ(EvalLua(L, "VRCompanion:isHandHoldingSteeringWheel(1)"), "true");

    LET_GO(kRight);
    EXPECT_FALSE(Held(L)) << "the last hand let go: the grab ended";
    calls = CallCount(L);
    TURN_HAND_TO(kRight, 2.0);
    FRAMES(60);
    EXPECT_EQ(CallCount(L), calls) << "nothing was sent after the last hand let go";
    EXPECT_NEAR(WheelAngle(L), 0.0, 0.01) << "the game's own steering back centred the Steering Wheel";
}

TEST_F(CompanionModTest, TheFirstHandLettingGoWhileTheSecondHoldsAlsoLeavesTheSecondSteeringAfterwards) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    GRAB(kLeft, RimAt(L, 0.0));
    GRAB(kRight, RimAt(L, kPi));
    LET_GO(kLeft);
    EXPECT_TRUE(EvalLua(L, "VRCompanion:isHandHoldingSteeringWheel(1)") == "true");
    for (int step = 1; step <= 5; ++step) {
        TURN_HAND_TO(kRight, kPi + 0.2 * step);
    }
    FRAMES(30);
    EXPECT_NEAR(WheelAngle(L), 1.0, 0.02) << "the right hand steered alone after the left let go";
}

}
#undef LET_GO
#undef TURN_HANDS_TO
#undef SWEEP_HAND

namespace gain {

constexpr double kFullLock120 = 2.0943951;

void SetGain(lua_State* L, const std::string& gain) {
    ASSERT_EQ(RunLuauChunk(L, "VRCompanion.wheelGrabGain = " + gain, "=setGain"), 0);
}

double RoadWheelAngle(lua_State* L) { return Number(L, "StubSteer.roadWheelAngle(cab.vehicle)"); }

#define TURN_HANDS_TO(rightAngle, leftAngle) \
    do { \
        headset.SetHandPose(kRight, HandAtWorld(RimAt(L, (rightAngle)))); \
        headset.SetHandPose(kLeft, HandAtWorld(RimAt(L, (leftAngle)))); \
        FRAMES(1); \
    } while (0)

TEST_F(CompanionModTest, AtGainOneTheSteeringWheelTurnsAsFarAsTheHandDoes) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);
    EXPECT_EQ(EvalLua(L, "VRCompanion.wheelGrabGain"), "1");

    GRAB(kRight, RimAt(L, 0.5));
    for (int step = 1; step <= 6; ++step) {
        TURN_HAND_TO(kRight, 0.5 + 0.1 * step);
    }
    FRAMES(30);

    EXPECT_NEAR(WheelAngle(L), 0.6, 0.02);
}

TEST_F(CompanionModTest, AtGainTwoTheSteeringWheelTurnsTwiceAsFarAsTheHandAndTheVehicleIsToldSo) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    ASSERT_NO_FATAL_FAILURE(SetGain(L, "2.0"));
    SetGameTime(10000);

    GRAB(kRight, RimAt(L, 0.5));
    for (int step = 1; step <= 6; ++step) {
        TURN_HAND_TO(kRight, 0.5 + 0.1 * step);
    }
    FRAMES(30);

    EXPECT_NEAR(WheelAngle(L), 1.2, 0.02) << "the hand turned 0.6 rad and the Steering Wheel 1.2 rad";
    EXPECT_NEAR(LastValue(L), -1.2 / kFullLock540, 1e-6) << "the vehicle was told the doubled angle";

    TURN_HAND_TO(kRight, 0.5 - 0.2);
    FRAMES(30);
    EXPECT_NEAR(WheelAngle(L), -0.4, 0.03) << "turning back past the start also turns twice as far";
}

TEST_F(CompanionModTest, AtGainHalfTheSteeringWheelTurnsHalfAsFarAsTheHand) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    ASSERT_NO_FATAL_FAILURE(SetGain(L, "0.5"));
    SetGameTime(10000);

    GRAB(kRight, RimAt(L, 0.5));
    for (int step = 1; step <= 8; ++step) {
        TURN_HAND_TO(kRight, 0.5 + 0.1 * step);
    }
    FRAMES(30);

    EXPECT_NEAR(WheelAngle(L), 0.4, 0.02);
}

TEST_F(CompanionModTest, AtGainTwoTheSteeringWheelStopsAtFullLockWhenTheHandHasTurnedHalfAsFarAndTheStopPulsesOnce) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, SteerableCab("rotationDeg = 120")));
    ASSERT_NO_FATAL_FAILURE(SetGain(L, "2.0"));
    SetGameTime(10000);

    GRAB(kRight, RimAt(L, 0.0));
    ASSERT_EQ(headset.HapticPulses().size(), 1u);
    for (int step = 1; step <= 9; ++step) {
        TURN_HAND_TO(kRight, 0.1 * step);
    }
    FRAMES(30);
    EXPECT_EQ(headset.HapticPulses().size(), 1u) << "no stop pulse before the target reaches the stop";
    EXPECT_NEAR(WheelAngle(L), 1.8, 0.02);

    for (int step = 10; step <= 16; ++step) {
        TURN_HAND_TO(kRight, 0.1 * step);
    }
    FRAMES(30);
    EXPECT_EQ(headset.HapticPulses().size(), 2u) << "one pulse when the target reached full lock";
    EXPECT_NEAR(WheelAngle(L), kFullLock120, 0.01);
    EXPECT_NEAR(LastValue(L), -1.0, 1e-6) << "clamped at full lock";

    TURN_HAND_TO(kRight, 2.0);
    FRAMES(10);
    EXPECT_EQ(headset.HapticPulses().size(), 2u) << "no repeat while it stays at the stop";
}

TEST_F(CompanionModTest, OnATurnedSeatTheGainScalesTheTurnWithoutFlippingItsDirection) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, SteerableCab("turnedSeat = true")));
    ASSERT_NO_FATAL_FAILURE(SetGain(L, "2.0"));
    SetGameTime(10000);

    GRAB(kRight, RimAt(L, 0.5));
    for (int step = 1; step <= 6; ++step) {
        TURN_HAND_TO(kRight, 0.5 + 0.1 * step);
    }
    FRAMES(30);

    EXPECT_NEAR(WheelAngle(L), 1.2, 0.02) << "the Steering Wheel turned twice as far, the same way as the hand";
    EXPECT_NEAR(RoadWheelAngle(L), -1.2 / kFullLock540, 0.002) << "and the wheels on the ground steered the way a turned seat does";
    EXPECT_LT(LastValue(L), 0.0);
}

TEST_F(CompanionModTest, WithTwoHandsHoldingTheGainScalesTheirAveragedTurn) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    ASSERT_NO_FATAL_FAILURE(SetGain(L, "2.0"));
    SetGameTime(10000);

    GRAB(kRight, RimAt(L, 0.0));
    GRAB(kLeft, RimAt(L, kPi));
    for (int step = 1; step <= 8; ++step) {
        TURN_HANDS_TO(0.1 * step, kPi + 0.025 * step);
    }
    FRAMES(30);

    EXPECT_NEAR(WheelAngle(L), 1.0, 0.02) << "twice the average of 0.8 and 0.2";
}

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

std::string Gain(lua_State* L) { return EvalLua(L, "VRCompanion.wheelGrabGain"); }

std::string GainCommand(lua_State* L, const std::string& argument) {
    const std::string call = argument.empty() ? "runCommand('vrWheelGrabGain')" : "runCommand('vrWheelGrabGain', " + argument + ")";
    return EvalLua(L, call);
}

bool Contains(const std::string& text, const char* part) { return text.find(part) != std::string::npos; }

void StartInANewSession(lua_State*& L, fs25vr::VRBridge& bridge, const std::string& savedValue) {
    lua_close(L);
    L = luaL_newstate();
    luaL_openlibs(L);
    lua_pushcclosure(L, &MockPrint, "print", 0);
    lua_setglobal(L, "print");
    ASSERT_TRUE(bridge.Inject(L));
    ASSERT_EQ(LoadCompanionModChecked(L), 0);
    ASSERT_EQ(RunLuauChunk(L, StubChunk("console"), "=consoleStubs"), 0);
    ASSERT_EQ(RunLuauChunk(L, kXmlStubs, "=xmlStubs"), 0);
    ASSERT_EQ(RunLuauChunk(L, "savedXml['vrSettings.wheelGrabGain'] = " + savedValue + "; VRCompanion:loadMap('x')", "=loadMapAgain"), 0);
}

TEST_F(CompanionModTest, VrWheelGrabGainWithoutAnArgumentReportsTheGainAndTheUsage) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));

    std::string reply = GainCommand(L, "");
    EXPECT_TRUE(Contains(reply, "1.00")) << reply;
    EXPECT_TRUE(Contains(reply, "Usage: vrWheelGrabGain [<gain> | reset]")) << reply;
    GainCommand(L, "'2'");
    reply = GainCommand(L, "");
    EXPECT_TRUE(Contains(reply, "2.00")) << reply;
}

TEST_F(CompanionModTest, VrWheelGrabGainSetsFromHalfToThreeAndResetGoesBackToOne) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, SteerableCab(), kXmlStubs));

    for (const char* value : { "0.5", "1.5", "3", "3.0", "2.25" }) {
        const std::string reply = GainCommand(L, std::string("'") + value + "'");
        EXPECT_TRUE(Contains(reply, "(Saved)")) << value << ": " << reply;
        EXPECT_EQ(Number(L, "VRCompanion.wheelGrabGain"), std::stod(value)) << value;
    }
    const std::string reply = GainCommand(L, "'reset'");
    EXPECT_TRUE(Contains(reply, "1.00 (Saved)")) << reply;
    EXPECT_EQ(Gain(L), "1");
    EXPECT_EQ(Number(L, "savedXml['vrSettings.wheelGrabGain']"), 1.0);
}

TEST_F(CompanionModTest, VrWheelGrabGainRefusesWhatIsNotAFiniteNumberFromHalfToThreeWithTheUsageAndChangesNothing) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, SteerableCab(), kXmlStubs));
    GainCommand(L, "'1.5'");
    ASSERT_EQ(Number(L, "VRCompanion.wheelGrabGain"), 1.5);

    for (const char* value : { "abc", "nan", "NaN", "inf", "-inf", "0.4", "3.1", "0", "-1", "1e9" }) {
        const std::string reply = GainCommand(L, std::string("'") + value + "'");
        EXPECT_TRUE(Contains(reply, "Usage: vrWheelGrabGain [<gain> | reset]")) << value << ": " << reply;
        EXPECT_FALSE(Contains(reply, "(Saved)")) << value << ": " << reply;
        EXPECT_EQ(Number(L, "VRCompanion.wheelGrabGain"), 1.5) << value << " changed the gain";
        EXPECT_EQ(Number(L, "savedXml['vrSettings.wheelGrabGain']"), 1.5) << value << " was saved";
    }
}

TEST_F(CompanionModTest, TheGainIsSavedAcrossSessionsAndAMissingOrGarbageSavedValueLoadsAsOne) {
    {
        FakeTrackedHeadset headset;
        fs25vr::VRBridge bridge(headset.manager, nullptr);
        ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, SteerableCab(), kXmlStubs));
        GainCommand(L, "'2.5'");
        ASSERT_EQ(Number(L, "savedXml['vrSettings.wheelGrabGain']"), 2.5) << "the setting is written to the settings file";
    }

    for (const char* saved : { "2.5", "1.25" }) {
        FakeTrackedHeadset headset;
        fs25vr::VRBridge bridge(headset.manager, nullptr);
        ASSERT_NO_FATAL_FAILURE(StartInANewSession(L, bridge, saved));
        EXPECT_EQ(Number(L, "VRCompanion.wheelGrabGain"), std::stod(saved));
    }
    for (const char* saved : { "nil", "9", "0.1", "0/0", "math.huge", "-math.huge", "'fast'", "true" }) {
        FakeTrackedHeadset headset;
        fs25vr::VRBridge bridge(headset.manager, nullptr);
        ASSERT_NO_FATAL_FAILURE(StartInANewSession(L, bridge, saved));
        EXPECT_EQ(Gain(L), "1") << "a saved value of " << saved << " loaded as 1.0";
    }
}

TEST_F(CompanionModTest, VrWheelGrabDiagnosticsReportsTheGain) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, SteerableCab(), kXmlStubs));

    std::string reply = EvalLua(L, "runCommand('vrWheelGrabDiagnostics')");
    EXPECT_TRUE(Contains(reply, "gain: 1.00")) << reply;
    GainCommand(L, "'2.5'");
    s_capturedLogs.clear();
    reply = EvalLua(L, "runCommand('vrWheelGrabDiagnostics')");
    EXPECT_TRUE(Contains(reply, "gain: 2.50")) << reply;
    EXPECT_GT(CountLogLines("gain: 2.50"), 0) << "the game log got it too";
}

TEST_F(CompanionModTest, ResettingTheSettingsRestoresGainOne) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, SteerableCab(), kXmlStubs));
    GainCommand(L, "'2.5'");
    ASSERT_EQ(Number(L, "VRCompanion.wheelGrabGain"), 2.5);

    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:runSubsystemResetSettings()", "=resetSettings"), 0);
    EXPECT_EQ(Gain(L), "1");
}

}
#undef TURN_HANDS_TO

namespace gain_pull_away {

constexpr const char* kVirtualHandStubs = R"luau(
    function _G.handPosition(which)
        local node = StubModel.hands()[which]
        if node == nil then return nil end
        return StubScene.worldPosition(node)
    end
)luau";

void StartMod(lua_State* L, fs25vr::VRBridge& bridge, const std::string& gain, const std::string& scene = SteerableCab()) {
    StartOptions options;
    options.modelLoading = true;
    options.extraStubs = kVirtualHandStubs;
    ASSERT_NO_FATAL_FAILURE(StartWheelGrabMod(L, bridge, scene, options));
    ASSERT_EQ(RunLuauChunk(L, "VRCompanion.wheelGrabGain = " + gain, "=setGain"), 0);
}

Point HandDrawnAt(lua_State* L) {
    return { Number(L, "select(1, handPosition('right'))"), Number(L, "select(2, handPosition('right'))"),
             Number(L, "select(3, handPosition('right'))") };
}

double Distance(const Point& a, const Point& b) {
    return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z));
}

bool Holding(lua_State* L) { return EvalLua(L, "tostring(VRCompanion:isHandHoldingSteeringWheel(1))") == "true"; }

double PullAway(lua_State* L) { return Number(L, "VRCompanion.WHEEL_GRAB_PULL_AWAY_DISTANCE"); }

#define START(gain) \
    FakeTrackedHeadset headset; \
    fs25vr::VRBridge bridge(headset.manager, nullptr); \
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, (gain))); \
    SetGameTime(10000)

#define TURN_ALONG_THE_RIM(from, to) \
    do { \
        const double sign_ = ((to) >= (from)) ? 1.0 : -1.0; \
        for (double angle_ = (from); sign_ * ((to) - angle_) > 1e-9; ) { \
            angle_ += sign_ * 0.1; \
            TURN_HAND_TO(kRight, angle_); \
        } \
        FRAMES(40); \
    } while (0)

#define TURNED_FAR_ALONG_THE_RIM(handTurn) \
    do { \
        GRAB(kRight, RimPoint(L, kRimRadius, 0.5)); \
        ASSERT_TRUE(Holding(L)); \
        TURN_ALONG_THE_RIM(0.5, 0.5 + (handTurn)); \
        ASSERT_GT(Distance(HandDrawnAt(L), RimPoint(L, kRimRadius, 0.5 + (handTurn))), PullAway(L)) \
            << "the pin is further than the pull-away distance from the real hand"; \
    } while (0)

TEST_F(CompanionModTest, AtGainTwoAHandTurnedFarAlongTheRimKeepsHoldingAndSteeringKeepsArriving) {
    START("2.0");

    TURNED_FAR_ALONG_THE_RIM(2.5);

    EXPECT_TRUE(Holding(L)) << "the scaled lead is not a pull-away";
    EXPECT_NEAR(WheelAngle(L), 5.0, 0.05) << "the Steering Wheel turned twice as far as the hand, all of the way";
    const double callsBefore = Number(L, "#StubSteer.calls");
    TURN_ALONG_THE_RIM(3.0, 3.3);
    EXPECT_GT(Number(L, "#StubSteer.calls"), callsBefore);
    EXPECT_NEAR(WheelAngle(L), 5.6, 0.05) << "and the hand still steers";
}

TEST_F(CompanionModTest, AtGainHalfAHandTurnedFarAlongTheRimKeepsHoldingAndSteeringKeepsArriving) {
    START("0.5");

    TURNED_FAR_ALONG_THE_RIM(5.0);

    EXPECT_TRUE(Holding(L)) << "the lag behind the hand is not a pull-away";
    EXPECT_NEAR(WheelAngle(L), 2.5, 0.05);
    const double callsBefore = Number(L, "#StubSteer.calls");
    TURN_ALONG_THE_RIM(5.5, 5.9);
    EXPECT_GT(Number(L, "#StubSteer.calls"), callsBefore);
    EXPECT_NEAR(WheelAngle(L), 2.7, 0.05);
}

TEST_F(CompanionModTest, AtGainTwoAHandPulledAThirdOfAMetreOffTheRimAfterTurningLetsGoRadially) {
    START("2.0");
    TURNED_FAR_ALONG_THE_RIM(2.5);

    headset.SetHandPose(kRight, HandAtWorld(RimPoint(L, kRimRadius + 1.1 * PullAway(L), 3.0)));
    FRAMES(2);
    EXPECT_FALSE(Holding(L));
    const double calls = Number(L, "#StubSteer.calls");
    FRAMES(5);
    EXPECT_EQ(Number(L, "#StubSteer.calls"), calls) << "nothing steers the vehicle any more";
}

TEST_F(CompanionModTest, AtGainTwoAHandPulledAThirdOfAMetreOffTheRimPlaneAfterTurningLetsGo) {
    START("2.0");
    TURNED_FAR_ALONG_THE_RIM(2.5);

    headset.SetHandPose(kRight, HandAtWorld(RimPoint(L, kRimRadius, 3.0, 1.1 * PullAway(L))));
    FRAMES(2);
    EXPECT_FALSE(Holding(L));
}

TEST_F(CompanionModTest, AtGainTwoAHandNotQuiteThirtyCentimetresOffTheRimAfterTurningStillHolds) {
    START("2.0");
    TURNED_FAR_ALONG_THE_RIM(2.5);

    headset.SetHandPose(kRight, HandAtWorld(RimPoint(L, kRimRadius + 0.8 * PullAway(L), 3.0)));
    FRAMES(3);
    EXPECT_TRUE(Holding(L));
    headset.SetHandPose(kRight, HandAtWorld(RimPoint(L, kRimRadius, 3.0, 0.8 * PullAway(L))));
    FRAMES(3);
    EXPECT_TRUE(Holding(L));
}

TEST_F(CompanionModTest, AtGainHalfAHandPulledAThirdOfAMetreOffTheRimAfterTurningLetsGoRadiallyOrAcrossThePlane) {
    START("0.5");
    TURNED_FAR_ALONG_THE_RIM(5.0);

    headset.SetHandPose(kRight, HandAtWorld(RimPoint(L, kRimRadius, 5.5, 1.1 * PullAway(L))));
    FRAMES(2);
    EXPECT_FALSE(Holding(L)) << "across the plane";

    headset.SetHandInputs(kRight, Grip(0.0f));
    FRAMES(2);
    GRAB(kRight, RimPoint(L, kRimRadius, 5.5));
    ASSERT_TRUE(Holding(L));
    headset.SetHandPose(kRight, HandAtWorld(RimPoint(L, kRimRadius + 1.1 * PullAway(L), 5.5)));
    FRAMES(2);
    EXPECT_FALSE(Holding(L)) << "radially";
}

TEST_F(CompanionModTest, AtGainTwoTheVirtualHandIsDrawnAtItsPinCarriedThroughTheSteeringWheelsActualRotationWhileTurning) {
    START("2.0");

    GRAB(kRight, RimPoint(L, kRimRadius, 0.5));
    for (int step = 1; step <= 10; ++step) {
        TURN_HAND_TO(kRight, 0.5 + 0.1 * step);
        EXPECT_LT(Distance(HandDrawnAt(L), RimPoint(L, kRimRadius, 0.5 + WheelAngle(L))), 1e-3)
            << "on the rim where it grabbed, turned by what the Steering Wheel has turned so far (step " << step << ")";
    }
    FRAMES(30);
    EXPECT_NEAR(WheelAngle(L), 2.0, 0.03);
    EXPECT_LT(Distance(HandDrawnAt(L), RimPoint(L, kRimRadius, 0.5 + 2.0)), 1e-3);
    EXPECT_GT(Distance(HandDrawnAt(L), RimPoint(L, kRimRadius, 1.5)), 0.05) << "ahead of the real hand";
}

TEST_F(CompanionModTest, AtGainTwoPullAwayUsesTheMeasuredRimOfALargeSteeringWheelNotTheDefaultRing) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, "2.0", SteerableCab("bounds = 'large'")));
    SetGameTime(10000);

    GRAB(kRight, RimPoint(L, 0.30, 0.5));
    ASSERT_TRUE(Holding(L));
    TURN_ALONG_THE_RIM(0.5, 1.0);
    headset.SetHandPose(kRight, HandAtWorld(RimPoint(L, 0.33 + 0.8 * PullAway(L), 1.0)));
    FRAMES(3);
    EXPECT_TRUE(Holding(L)) << "80% of the pull-away distance outside the measured rim, which is far outside the default ring";

    headset.SetHandPose(kRight, HandAtWorld(RimPoint(L, 0.33 + 1.1 * PullAway(L), 1.0)));
    FRAMES(2);
    EXPECT_FALSE(Holding(L));
}

TEST_F(CompanionModTest, AtGainTwoPullAwayUsesTheDefaultRingWhenTheSteeringWheelIsNotMeasured) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, "2.0", SteerableCab("bounds = 'missing'")));
    SetGameTime(10000);

    GRAB(kRight, RimPoint(L, 0.20, 0.5));
    ASSERT_TRUE(Holding(L));
    headset.SetHandPose(kRight, HandAtWorld(RimPoint(L, 0.175 + 0.8 * PullAway(L), 0.5)));
    FRAMES(3);
    EXPECT_TRUE(Holding(L));
    headset.SetHandPose(kRight, HandAtWorld(RimPoint(L, 0.175 + 1.1 * PullAway(L), 0.5)));
    FRAMES(2);
    EXPECT_FALSE(Holding(L));
}

TEST_F(CompanionModTest, AtGainTwoTheDiagnosticsReportHowFarTheHoldingHandIsFromTheRim) {
    START("2.0");

    GRAB(kRight, RimPoint(L, kRimRadius, 0.5));
    headset.SetHandPose(kRight, HandAtWorld(RimPoint(L, kRimRadius + 0.12, 0.5)));
    FRAMES(2);

    const std::string report = EvalLua(L, "runCommand('vrWheelGrabDiagnostics')");
    EXPECT_NE(report.find("0.12 m from the rim"), std::string::npos) << report;
    EXPECT_EQ(report.find("from its pinned point"), std::string::npos) << report;
    EXPECT_GE(CountLogLines("0.12 m from the rim"), 1) << "also in the game log";
}

}
#undef START
#undef TURN_ALONG_THE_RIM
#undef TURNED_FAR_ALONG_THE_RIM

}
