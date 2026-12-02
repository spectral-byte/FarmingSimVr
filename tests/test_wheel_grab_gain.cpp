#include "wheel_grab_test_support.h"
#include <string>

namespace {

using namespace wheel_grab_test;

constexpr double kFullLock120 = 2.0943951;
constexpr double kFullLock540 = 3.0 * kPi;

void StartMod(lua_State* L, fs25vr::VRBridge& bridge, const std::string& scene = SteerableCab(), const char* extraStubs = "") {
    StartOptions options;
    options.noPullAway = true;
    options.extraStubs = extraStubs;
    ASSERT_NO_FATAL_FAILURE(StartWheelGrabMod(L, bridge, scene, options));
}

void SetGain(lua_State* L, const std::string& gain) {
    ASSERT_EQ(RunLuauChunk(L, "VRCompanion.wheelGrabGain = " + gain, "=setGain"), 0);
}

Point RimAt(lua_State* L, double angle) { return RimPoint(L, kRimRadius, angle); }

double RoadWheelAngle(lua_State* L) { return Number(L, "StubSteer.roadWheelAngle(cab.vehicle)"); }

double LastValue(lua_State* L) { return Number(L, "StubSteer.calls[#StubSteer.calls].value"); }

}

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

namespace {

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
