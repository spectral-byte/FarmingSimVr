#include "cab_joystick_test_support.h"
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
    StartOptions options;
    options.enabled = false;
    options.extraStubs = kXmlStubs;
    ASSERT_NO_FATAL_FAILURE(StartCabControlsMod(L, bridge, LoaderCab(), options));
}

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
