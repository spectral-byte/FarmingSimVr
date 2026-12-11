#include "companion_mod_fixture.h"
#include <string>

namespace {

const char* kEngineStubs = R"luau(
    _G.present = {}
    _G.addConsoleCommand = function(cmd) _G.present[cmd] = true end
    _G.removeConsoleCommand = function(cmd) _G.present[cmd] = nil end
    _G.getUserProfileAppPath = function() return "C:/mockAppPath/" end
    _G.createFolder = function() end
    _G.SETTINGS_PATH = "C:/mockAppPath/modSettings/FS25_VRCompanion/settings.xml"

    _G.xmlFiles = {}
    local handles = {}
    _G.createXMLFile = function(_, path)
        local store = {}
        handles[#handles + 1] = { path = path, store = store }
        return #handles
    end
    _G.loadXMLFile = function(_, path)
        if _G.xmlFiles[path] == nil then return 0 end
        local store = {}
        for k, v in pairs(_G.xmlFiles[path]) do store[k] = v end
        handles[#handles + 1] = { path = path, store = store }
        return #handles
    end
    _G.saveXMLFile = function(h) _G.xmlFiles[handles[h].path] = handles[h].store end
    _G.delete = function() end
    local function setter(kind)
        return function(h, key, value)
            assert(type(value) == kind, "set " .. key .. " with a " .. type(value))
            handles[h].store[key] = value
        end
    end
    _G.setXMLFloat = setter("number")
    _G.setXMLInt = setter("number")
    _G.setXMLBool = setter("boolean")
    _G.setXMLString = setter("string")
    local function getter(kind)
        return function(h, key)
            local value = handles[h].store[key]
            if type(value) == kind then return value end
            return nil
        end
    end
    _G.getXMLFloat = getter("number")
    _G.getXMLInt = getter("number")
    _G.getXMLBool = getter("boolean")
    _G.getXMLString = function(h, key)
        local value = handles[h].store[key]
        if type(value) == "string" then return value end
        if type(value) == "boolean" then return tostring(value) end
        return nil
    end
    _G.hasXMLProperty = function(h, key)
        for k in pairs(handles[h].store) do
            if string.sub(k, 1, #key) == key then return true end
        end
        return false
    end

    -- The file's keys and values, one "key=value" per line, sorted
    _G.dumpSettings = function(path)
        local lines = {}
        for k, v in pairs(_G.xmlFiles[path] or {}) do
            local text = type(v) == "number" and string.format("%.4g", v) or tostring(v)
            lines[#lines + 1] = k .. "=" .. text
        end
        table.sort(lines)
        return table.concat(lines, "\n")
    end
)luau";

int CountLines(const std::string& text) {
    int count = 0;
    for (const auto& line : s_capturedLogs) {
        if (line.find(text) != std::string::npos) ++count;
    }
    return count;
}

class SubsystemSettingsTest : public CompanionModTest {
protected:
    void SetUp() override {
        CompanionModTest::SetUp();
        ASSERT_TRUE(bridge_.Inject(L));
        ASSERT_EQ(LoadCompanionModChecked(L), 0);
        ASSERT_EQ(RunLuauChunk(L, kEngineStubs, "=subsystemSettingsStubs"), 0);
    }

    fs25vr::VRBridge bridge_{nullptr, nullptr};
};

}

TEST_F(SubsystemSettingsTest, ASavedFileHoldsTheSameKeysAndValuesAsBeforeTheRegistry) {
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        local commands = {}
        _G.addConsoleCommand = function(name, _, method, target) commands[name] = { method = method, target = target } end
        VRCompanion:loadMap("testMap")
        local function run(name, ...)
            local command = commands[name]
            assert(command ~= nil, name .. " is not registered")
            command.target[command.method](command.target, ...)
        end
        run("vrMotionControllers", "off")
        run("vrPointerCone", "7")
        run("vrPointerLabels", "off")
        run("vrWheelGrab", "off")
        run("vrWheelGrabGain", "2")
        run("vrWristWatch", "off")
        run("vrCabControls", "on")
        run("vrHandTools", "off")
        run("vrToolHand", "left")
        run("vrChainsawReach", "0.15")
        run("vrObjectGrab", "off")
        run("vrFishCatch", "sell")
        run("vrDesktopMirror", "off")
        run("vrFovOverscan", "10")
        run("vrMenuDistance", "2.5")
        run("vrMouseConfinement", "off")
        run("vrDialogDepth", "3")
        VRCompanion.virtualGamepadEnabled = true
        VRCompanion.virtualGamepadDefaultsWritten = true
        VRCompanion.virtualGamepadRecenterMigrated = true
        VRCompanion.seatOffsets = { ["data/tractor.xml"] = { [2] = { forward = 0.1, up = 0.2, right = -0.1 } } }
        assert(VRCompanion:saveConfiguration(SETTINGS_PATH))
        _G.saved = dumpSettings(SETTINGS_PATH)
    )luau", "=saveEverySetting"), 0);
    EXPECT_EQ(EvalLua(L, "saved"),
        "vrSettings.cabControls=true\n"
        "vrSettings.cabControlsDeadzone=2\n"
        "vrSettings.cabControlsFullDeflection=20\n"
        "vrSettings.chainsawReach=0.15\n"
        "vrSettings.desktopMirror=false\n"
        "vrSettings.dlssNearClipCab=0.1\n"
        "vrSettings.dlssNearClipOnFoot=0.15\n"
        "vrSettings.dlssNearClipOutside=0\n"
        "vrSettings.fishCatchAnswer=sell\n"
        "vrSettings.fovOverscan=10\n"
        "vrSettings.handTools=false\n"
        "vrSettings.hudConvergenceDepth=2.5\n"
        "vrSettings.hudGroupControlsMarginHorizontal=0.3\n"
        "vrSettings.hudGroupControlsMarginVertical=0.3\n"
        "vrSettings.hudGroupControlsScale=0.82\n"
        "vrSettings.hudGroupInfoMarginHorizontal=0.3\n"
        "vrSettings.hudGroupInfoMarginVertical=0.3\n"
        "vrSettings.hudGroupInfoScale=0.82\n"
        "vrSettings.hudGroupMapMarginHorizontal=0.3\n"
        "vrSettings.hudGroupMapMarginVertical=0.22\n"
        "vrSettings.hudGroupMapScale=0.82\n"
        "vrSettings.hudGroupSpeedometerMarginHorizontal=0.3\n"
        "vrSettings.hudGroupSpeedometerMarginVertical=0.2\n"
        "vrSettings.hudGroupSpeedometerScale=0.82\n"
        "vrSettings.hudGroups.controls.expanded=true\n"
        "vrSettings.hudGroups.controls.showFull=true\n"
        "vrSettings.hudGroups.controls.showStreamlined=false\n"
        "vrSettings.hudGroups.info.showFull=true\n"
        "vrSettings.hudGroups.info.showStreamlined=false\n"
        "vrSettings.hudGroups.map.showFull=true\n"
        "vrSettings.hudGroups.map.showStreamlined=false\n"
        "vrSettings.hudGroups.speedometer.showFull=true\n"
        "vrSettings.hudGroups.speedometer.showStreamlined=true\n"
        "vrSettings.hudSafeAreaHorizontal=0.3\n"
        "vrSettings.hudSafeAreaVertical=0.22\n"
        "vrSettings.hudState=Hidden\n"
        "vrSettings.menuDistance=2.5\n"
        "vrSettings.motionControllers=false\n"
        "vrSettings.mouseConfinement=false\n"
        "vrSettings.objectGrab=false\n"
        "vrSettings.pointerConeDegrees=7\n"
        "vrSettings.pointerLabels=false\n"
        "vrSettings.recenterVrTrackingSpace=true\n"
        "vrSettings.renderingMode=DualPass\n"
        "vrSettings.seatOffsets.seatOffset(0)#camera=2\n"
        "vrSettings.seatOffsets.seatOffset(0)#forward=0.1\n"
        "vrSettings.seatOffsets.seatOffset(0)#right=-0.1\n"
        "vrSettings.seatOffsets.seatOffset(0)#up=0.2\n"
        "vrSettings.seatOffsets.seatOffset(0)#vehicle=data/tractor.xml\n"
        "vrSettings.showHudLoadNotification=false\n"
        "vrSettings.snapTurnAngle=90\n"
        "vrSettings.stereoDialogDepth=3\n"
        "vrSettings.toolHand=left\n"
        "vrSettings.virtualGamepad=true\n"
        "vrSettings.virtualGamepadDefaultsWritten=true\n"
        "vrSettings.virtualGamepadDpad=right\n"
        "vrSettings.virtualGamepadRecenterMigrated=true\n"
        "vrSettings.virtualGamepadRumble=0.5\n"
        "vrSettings.virtualGamepadTrackpad=false\n"
        "vrSettings.wheelGrab=false\n"
        "vrSettings.wheelGrabGain=2\n"
        "vrSettings.wristWatch=off");
}

TEST_F(SubsystemSettingsTest, AnOldFileLoadsToTheSameSettingsAndTheSameVRBridgeCallsAtMapLoad) {
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        xmlFiles[SETTINGS_PATH] = {
            ["vrSettings.motionControllers"] = false,
            ["vrSettings.pointerConeDegrees"] = 7,
            ["vrSettings.pointerLabels"] = false,
            ["vrSettings.wheelGrab"] = false,
            ["vrSettings.wheelGrabGain"] = 1.5,
            ["vrSettings.wristWatch"] = "right",
            ["vrSettings.handTools"] = false,
            ["vrSettings.toolHand"] = "left",
            ["vrSettings.chainsawReach"] = "0.15",
            ["vrSettings.objectGrab"] = false,
            ["vrSettings.virtualGamepad"] = true,
            ["vrSettings.virtualGamepadDefaultsWritten"] = true,
            ["vrSettings.virtualGamepadRecenterMigrated"] = true,
            ["vrSettings.fishCatchAnswer"] = "release",
            ["vrSettings.desktopMirror"] = false,
            ["vrSettings.fovOverscan"] = 12,
            ["vrSettings.menuDistance"] = 3,
            ["vrSettings.mouseConfinement"] = false,
            ["vrSettings.stereoDialogDepth"] = 4,
            ["vrSettings.seatOffsets.seatOffset(0)#vehicle"] = "data/tractor.xml",
            ["vrSettings.seatOffsets.seatOffset(0)#camera"] = 2,
            ["vrSettings.seatOffsets.seatOffset(0)#forward"] = 0.1,
            ["vrSettings.seatOffsets.seatOffset(0)#up"] = 0.2,
            ["vrSettings.seatOffsets.seatOffset(0)#right"] = -0.1,
            ["vrSettings.renderingMode"] = "DualPass",
            ["vrSettings.hudState"] = "Full",
            ["vrSettings.snapTurnAngle"] = 45,
            ["vrSettings.hudSafeAreaHorizontal"] = 0.25,
            ["vrSettings.dlssNearClipCab"] = 0.3,
        }
        local calls = {}
        for name, fn in pairs(VRBridge) do
            if type(fn) == "function" and string.sub(name, 1, 3) ~= "get" and string.sub(name, 1, 2) ~= "is" then
                VRBridge[name] = function(...)
                    local args = {}
                    for i = 1, select("#", ...) do
                        local a = select(i, ...)
                        args[i] = type(a) == "number" and string.format("%.4g", a) or tostring(a)
                    end
                    calls[#calls + 1] = name .. "(" .. table.concat(args, ",") .. ")"
                    return fn(...)
                end
            end
        end
        local oldFile = {}
        for k, v in pairs(xmlFiles[SETTINGS_PATH]) do oldFile[k] = v end
        VRCompanion:loadMap("testMap")
        _G.bridgeCalls = table.concat(calls, "\n")

        -- What the mod loaded, seen as it hands it back: saved to a second file, every key of the old file holds its value.
        local resavedPath = "C:/mockAppPath/modSettings/FS25_VRCompanion/resaved.xml"
        assert(VRCompanion:saveConfiguration(resavedPath))
        local function text(v) return type(v) == "number" and string.format("%.4g", v) or tostring(v) end
        local differences = {}
        for k, v in pairs(oldFile) do
            local resaved = xmlFiles[resavedPath][k]
            if text(resaved) ~= text(v) then
                differences[#differences + 1] = k .. ": " .. text(v) .. " -> " .. text(resaved)
            end
        end
        table.sort(differences)
        _G.differences = table.concat(differences, "\n")
    )luau", "=loadOldFile"), 0);
    EXPECT_EQ(EvalLua(L, "differences"), "") << "the old file's values, saved again after loading it";
    EXPECT_EQ(EvalLua(L, "bridgeCalls"),
        "set2DViewActive(false)\n"
        "handshake(nil," + EvalLua(L, "VRCompanion.VERSION") + ")\n"
        "setMenuVisible(false)\n"
        "resetTemporalHistory()\n"
        "setRenderingMode(SequentialDualPass)\n"
        "setDesktopMirror(false)\n"
        "setFovOverscan(12)\n"
        "setMenuDistance(3)\n"
        "setMouseConfinement(false)\n"
        "setDlssNearClip(0.15)");
}

TEST_F(SubsystemSettingsTest, ASubsystemRegisteredWithSaveAndLoadHooksHasItsValueWrittenOnSaveAndReadBackOnLoad) {
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        VRCompanion.probeLevel = 0.75
        VRCompanion:registerSubsystem("probe", {
            saveSettings = function(self, xmlFile, xml)
                _G.saveSawSelf = (self == VRCompanion)
                xml.setFloat(xmlFile, "vrSettings.probeLevel", self.probeLevel)
            end,
            loadSettings = function(self, xmlFile, xml)
                _G.loadSawSelf = (self == VRCompanion)
                local loaded = xml.getFloat(xmlFile, "vrSettings.probeLevel")
                if loaded ~= nil then self.probeLevel = loaded end
            end,
        })
        assert(VRCompanion:saveConfiguration(SETTINGS_PATH))
        assert(xmlFiles[SETTINGS_PATH]["vrSettings.probeLevel"] == 0.75, "the value is in the file")

        VRCompanion.probeLevel = 0.1
        VRCompanion:loadConfiguration(SETTINGS_PATH)
        _G.levelAfterLoad = VRCompanion.probeLevel
    )luau", "=probeRoundTrip"), 0);
    EXPECT_EQ(EvalLua(L, "levelAfterLoad"), "0.75");
    EXPECT_EQ(EvalLua(L, "saveSawSelf"), "true");
    EXPECT_EQ(EvalLua(L, "loadSawSelf"), "true");
}

TEST_F(SubsystemSettingsTest, ASaveOrLoadHookThatRaisesIsLoggedOnceAndTheOtherSubsystemsStillSaveAndLoad) {
    ExpectHookErrors();
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        VRCompanion:registerSubsystem("alpha", {
            saveSettings = function() error("alpha save failed") end,
            loadSettings = function() error("alpha load failed") end,
        })
        VRCompanion:registerSubsystem("beta", {
            saveSettings = function(self, xmlFile, xml) xml.setString(xmlFile, "vrSettings.beta", "saved") end,
            loadSettings = function(self, xmlFile, xml) _G.betaLoaded = xml.getString(xmlFile, "vrSettings.beta") end,
        })
        for _ = 1, 3 do
            assert(VRCompanion:saveConfiguration(SETTINGS_PATH), "the save goes on past the hook that raised")
            VRCompanion:loadConfiguration(SETTINGS_PATH)
        end
        _G.fishCatchSaved = xmlFiles[SETTINGS_PATH]["vrSettings.fishCatchAnswer"]
    )luau", "=raisingSettingsHooks"), 0);
    EXPECT_EQ(CountLines("[FS25_VR] [Error] Subsystem 'alpha' saveSettings hook raised: "), 1) << "three saves, one line";
    EXPECT_EQ(CountLines("[FS25_VR] [Error] Subsystem 'alpha' loadSettings hook raised: "), 1) << "three loads, one line";
    EXPECT_EQ(CountLines("alpha save failed"), 1) << "the error text is in the line";
    EXPECT_EQ(CountLines("Subsystem 'beta'"), 0);
    EXPECT_EQ(EvalLua(L, "betaLoaded"), "saved") << "the subsystem after the one that raised saved and loaded";
    EXPECT_EQ(EvalLua(L, "fishCatchSaved"), "ask") << "and so did the mod's own subsystems";
}

TEST_F(SubsystemSettingsTest, SaveAndLoadHooksRunInRegistrationOrder) {
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        local order = {}
        for _, name in ipairs({ "first", "second", "third" }) do
            VRCompanion:registerSubsystem(name, {
                saveSettings = function() table.insert(order, name .. ":save") end,
                loadSettings = function() table.insert(order, name .. ":load") end,
            })
        end
        assert(VRCompanion:saveConfiguration(SETTINGS_PATH))
        VRCompanion:loadConfiguration(SETTINGS_PATH)
        _G.hookOrder = table.concat(order, ",")
    )luau", "=settingsHookOrder"), 0);
    EXPECT_EQ(EvalLua(L, "hookOrder"), "first:save,second:save,third:save,first:load,second:load,third:load");
}

TEST_F(SubsystemSettingsTest, ASaveOrLoadHookThatIsNotAFunctionRaisesWhenTheSubsystemRegisters) {
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        for _, hookName in ipairs({ "saveSettings", "loadSettings" }) do
            local ok, err = pcall(function() VRCompanion:registerSubsystem("probe", { [hookName] = "vrSettings.probe" }) end)
            assert(not ok, hookName .. ": registering must raise")
            assert(string.find(tostring(err), hookName, 1, true), "the message names the hook: " .. tostring(err))
            assert(string.find(tostring(err), "probe", 1, true), "and the subsystem: " .. tostring(err))
        end
        -- Nothing was left behind: a save and a load run
        assert(VRCompanion:saveConfiguration(SETTINGS_PATH))
        VRCompanion:loadConfiguration(SETTINGS_PATH)
    )luau", "=settingsHookValidation"), 0);
}

TEST_F(SubsystemSettingsTest, PointerLabelsAreOffWhenTheKeyIsAbsentOrUnreadableAndTheSavedValueComesBackOnTheNextMap) {
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        local commands = {}
        _G.addConsoleCommand = function(name, _, method, target) commands[name] = { method = method, target = target } end
        local function loaded(file)
            xmlFiles[SETTINGS_PATH] = file
            VRCompanion:loadMap("testMap")
            local value = VRCompanion.pointerLabelsEnabled
            VRCompanion:deleteMap()
            return value
        end
        _G.absent = loaded({})
        _G.unreadable = loaded({ ["vrSettings.pointerLabels"] = "perhaps" })
        _G.savedOff = loaded({ ["vrSettings.pointerLabels"] = false })
        _G.savedOffAsText = loaded({ ["vrSettings.pointerLabels"] = "off" })
        _G.savedOn = loaded({ ["vrSettings.pointerLabels"] = true })

        xmlFiles[SETTINGS_PATH] = {}
        VRCompanion:loadMap("testMap")
        local command = commands["vrPointerLabels"]
        command.target[command.method](command.target, "on")
        VRCompanion:deleteMap()
        VRCompanion.pointerLabelsEnabled = false
        VRCompanion:loadMap("testMap")
        _G.afterSaveAndReload = VRCompanion.pointerLabelsEnabled
    )luau", "=pointerLabelsPersistence"), 0);
    EXPECT_EQ(EvalLua(L, "tostring(absent)"), "false");
    EXPECT_EQ(EvalLua(L, "tostring(unreadable)"), "false");
    EXPECT_EQ(EvalLua(L, "tostring(savedOff)"), "false");
    EXPECT_EQ(EvalLua(L, "tostring(savedOffAsText)"), "false");
    EXPECT_EQ(EvalLua(L, "tostring(savedOn)"), "true");
    EXPECT_EQ(EvalLua(L, "tostring(afterSaveAndReload)"), "true");
}

TEST_F(SubsystemSettingsTest, TheWristWatchIsOnTheLeftWristWhenTheKeyIsAbsentUnreadableOrAnOldOnAndAResetOfTheSettingsPutsItBackThere) {
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        local commands = {}
        _G.addConsoleCommand = function(name, _, method, target) commands[name] = { method = method, target = target } end
        local function loaded(file)
            xmlFiles[SETTINGS_PATH] = file
            VRCompanion:loadMap("testMap")
            local value = VRCompanion.wristWatchWrist
            VRCompanion:deleteMap()
            return value
        end
        _G.absent = loaded({})
        _G.unreadable = loaded({ ["vrSettings.wristWatch"] = "perhaps" })
        _G.savedOff = loaded({ ["vrSettings.wristWatch"] = "off" })
        _G.savedRight = loaded({ ["vrSettings.wristWatch"] = "Right" })
        _G.savedLeft = loaded({ ["vrSettings.wristWatch"] = "left" })
        _G.oldOff = loaded({ ["vrSettings.wristWatch"] = false })
        _G.oldOn = loaded({ ["vrSettings.wristWatch"] = true })

        xmlFiles[SETTINGS_PATH] = {}
        VRCompanion:loadMap("testMap")
        local command = commands["vrWristWatch"]
        command.target[command.method](command.target, "right")
        _G.savedByTheCommand = xmlFiles[SETTINGS_PATH]["vrSettings.wristWatch"]
        VRCompanion:deleteMap()
        VRCompanion.wristWatchWrist = "left"
        VRCompanion:loadMap("testMap")
        _G.afterSaveAndReload = VRCompanion.wristWatchWrist
        VRCompanion:runSubsystemResetSettings()
        _G.afterReset = VRCompanion.wristWatchWrist
    )luau", "=wristWatchPersistence"), 0);
    EXPECT_EQ(EvalLua(L, "tostring(absent)"), "left");
    EXPECT_EQ(EvalLua(L, "tostring(unreadable)"), "left");
    EXPECT_EQ(EvalLua(L, "tostring(savedOff)"), "off");
    EXPECT_EQ(EvalLua(L, "tostring(savedRight)"), "right");
    EXPECT_EQ(EvalLua(L, "tostring(savedLeft)"), "left");
    EXPECT_EQ(EvalLua(L, "tostring(oldOff)"), "off") << "an off saved by the on/off switch stays off";
    EXPECT_EQ(EvalLua(L, "tostring(oldOn)"), "left") << "an on saved by the on/off switch is the default wrist";
    EXPECT_EQ(EvalLua(L, "tostring(savedByTheCommand)"), "right");
    EXPECT_EQ(EvalLua(L, "tostring(afterSaveAndReload)"), "right");
    EXPECT_EQ(EvalLua(L, "tostring(afterReset)"), "left");
}
