#include "cab_joystick_axes_support.h"
#include <string>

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

void StartMod(lua_State* L, fs25vr::VRBridge& bridge) {
    ASSERT_NO_FATAL_FAILURE(StartAxesMod(L, bridge, "StubCyl.gimbalCab({})\n", true, kXmlStubs));
}

std::string Command(lua_State* L, const std::string& command) {
    return EvalLua(L, "runCommand(" + command + ")");
}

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
