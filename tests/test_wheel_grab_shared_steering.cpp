#include "wheel_grab_test_support.h"
#include <string>

namespace {

using namespace wheel_grab_test;

constexpr const char* kKeyboardValue = "0.77";
constexpr const char* kGamepadValue = "0.66";
constexpr const char* kSentValue = "0.35";
constexpr int kUpdates = 300;
constexpr double kSlackBytes = 512.0;

void StartMod(lua_State* L, fs25vr::VRBridge& bridge, const std::string& equipOptions = "copyOfOriginal = true") {
    ASSERT_NO_FATAL_FAILURE(StartWheelGrabMod(L, bridge, SteerableCab(equipOptions)));
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrCabControls', 'on')", "=cabControlsOn"), 0);
}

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
