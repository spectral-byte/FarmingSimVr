#include "companion_mod_fixture.h"
#include "companion_mod_stubs.h"
#include <string>

namespace {

const char* kHudStubs = R"luau(
    _G.shown = {}
    _G.makeDisplay = function(width, height)
        return {
            width = width, height = height, isVisible = true,
            setPosition = function(self, x, y) self.position = { x = x, y = y } end,
            setScale = function(self, s) self.scale = s end,
            setIsVisible = function(self, v) self.isVisible = v end,
        }
    end
    _G.hud = {
        setIsVisible = function(self, v) self.isVisible = v end,
        ingameMap = makeDisplay(0.20, 0.20),
        speedMeter = makeDisplay(0.15, 0.10),
        gameInfo = makeDisplay(0.20, 0.12),
        inputHelp = makeDisplay(0.25, 0.30),
        contextAction = makeDisplay(0.30, 0.04),
    }
    _G.g_currentMission = {
        hud = _G.hud,
        showBlinkingWarning = function(self, text) table.insert(_G.shown, text) end,
    }

    _G.copy = function(t)
        local c = {}
        for k, v in pairs(t) do c[k] = v end
        return c
    end

    _G.isHudKey = function(key)
        return string.find(key, "^vrSettings%.hudSafeArea") ~= nil
            or string.find(key, "^vrSettings%.hudGroup%u") ~= nil
            or string.find(key, "^vrSettings%.hudConvergenceDepth$") ~= nil
            or string.find(key, "^vrSettings%.showHudLoadNotification$") ~= nil
            or string.find(key, "^vrSettings%.hudGroups%.%a+%.show") ~= nil
    end

    _G.displayLayout = function()
        local out = {}
        for name, display in pairs(_G.hud) do
            if type(display) == "table" then
                out[name] = {
                    x = display.position and display.position.x, y = display.position and display.position.y,
                    scale = display.scale, visible = display.isVisible,
                }
            end
        end
        return out
    end

    _G.sameLayout = function(a, b)
        for name, entry in pairs(a) do
            local other = b[name]
            for _, field in ipairs({ "x", "y", "scale", "visible" }) do
                if entry[field] ~= other[field] then
                    return false, name .. "." .. field .. ": " .. tostring(entry[field]) .. " vs " .. tostring(other[field])
                end
            end
        end
        return true
    end

    _G.diffKeys = function(a, b, wanted)
        local problems = {}
        local seen = {}
        for k in pairs(a) do seen[k] = true end
        for k in pairs(b) do seen[k] = true end
        for k in pairs(seen) do
            if wanted(k) and a[k] ~= b[k] then
                problems[#problems + 1] = k .. ": " .. tostring(a[k]) .. " vs " .. tostring(b[k])
            end
        end
        table.sort(problems)
        return table.concat(problems, "; ")
    end

    _G.messUpTheHud = function()
        runCommand("vrHudSafeArea", "0.05", "0.04")
        runCommand("vrHudGroup", "speedometer", "0.1", "0.1", "1.4")
        runCommand("vrHudGroup", "map", "0.12", "0.13", "0.6")
        runCommand("vrHudGroup", "info", "0.2", "0.15", "1.1")
        runCommand("vrHudGroup", "controls", "0.25", "0.35", "1.3")
        runCommand("vrHudGroupShow", "map", "streamlined", "on")
        runCommand("vrHudGroupShow", "speedometer", "full", "off")
        runCommand("vrHudGroupShow", "info", "streamlined", "on")
        runCommand("vrHudGroupShow", "controls", "full", "off")
        runCommand("vrHudDepth", "4.2")
        runCommand("vrHudLoadNotification", "true")
    end
)luau";

class HudResetTest : public CompanionModTest {
protected:
    void SetUp() override {
        CompanionModTest::SetUp();
        ASSERT_TRUE(bridge_.Inject(L));
        ASSERT_EQ(LoadCompanionModChecked(L), 0);
        ASSERT_EQ(RunLuauChunk(L, StubChunk("console"), "=consoleStubs"), 0);
        ASSERT_EQ(RunLuauChunk(L, StubChunk("xml_settings_per_file"), "=xmlStubs"), 0);
        ASSERT_EQ(RunLuauChunk(L, kHudStubs, "=hudStubs"), 0);
        ASSERT_EQ(RunLuauChunk(L, R"luau(
            VRCompanion:loadMap("mapUS")
            VRCompanion:setHudState(VRCompanion.HUD_STATE_FULL)
            assert(VRCompanion:saveConfiguration(SETTINGS_PATH))
            _G.newInstall = copy(xmlFiles[SETTINGS_PATH])
            _G.newInstallLayout = displayLayout()
        )luau", "=loadMap"), 0);
    }

    fs25vr::VRBridge bridge_{nullptr, nullptr};
};

}

TEST_F(HudResetTest, VrHudResetIsRegisteredWithTheOtherCoreCommands) {
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        local command = registeredCommands["vrHudReset"]
        assert(command ~= nil, "vrHudReset must be registered on map load")
        assert(command.method == "consoleCommandHudReset", command.method)
        assert(string.find(command.desc, "vrHudReset", 1, true) ~= nil, command.desc)
    )luau", "=registered"), 0);
}

TEST_F(HudResetTest, ItRestoresEveryHudSettingToWhatANewInstallGetsAndSavesThem) {
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        messUpTheHud()
        assert(diffKeys(xmlFiles[SETTINGS_PATH], newInstall, isHudKey) ~= "", "the mess must have changed the saved HUD settings")

        runCommand("vrHudReset")

        local problems = diffKeys(xmlFiles[SETTINGS_PATH], newInstall, isHudKey)
        assert(problems == "", "saved HUD settings differ from a new install: " .. problems)

        local area = VRCompanion:getHudSafeArea()
        assert(area.horizontal == VRCompanion.DEFAULT_HUD_SAFE_AREA_HORIZONTAL and area.vertical == VRCompanion.DEFAULT_HUD_SAFE_AREA_VERTICAL)
        assert(VRCompanion.hudConvergenceDepth == VRCompanion.DEFAULT_HUD_DEPTH)
        assert(VRCompanion.showHudLoadNotification == VRCompanion.DEFAULT_SHOW_HUD_LOAD_NOTIFICATION)
        for _, name in ipairs(VRCompanion.HUD_GROUP_NAMES) do
            local layout, defaults = VRCompanion:getHudGroupLayout(name), VRCompanion.DEFAULT_HUD_GROUP_LAYOUTS[name]
            assert(layout.marginX == defaults.marginX and layout.marginY == defaults.marginY and layout.scale == defaults.scale, name)
            assert(VRCompanion.HUD_GROUPS[name].streamlined == VRCompanion.DEFAULT_HUD_GROUP_STREAMLINED[name], name)
            assert(VRCompanion.HUD_GROUPS[name].full == VRCompanion.DEFAULT_HUD_GROUP_FULL[name], name)
        end
    )luau", "=reset"), 0);
}

TEST_F(HudResetTest, TheNewLayoutIsAppliedAtOnce) {
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        messUpTheHud()
        assert(not sameLayout(displayLayout(), newInstallLayout), "the mess must have moved the HUD")

        runCommand("vrHudReset")

        local same, where = sameLayout(displayLayout(), newInstallLayout)
        assert(same, "the HUD on screen is not the default layout: " .. tostring(where))
    )luau", "=applied"), 0);
}

TEST_F(HudResetTest, NothingButTheHudSettingsChangesInSettingsXml) {
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        runCommand("vrMenuDistance", "3.5")
        runCommand("vrMotionControllers", "off")
        runCommand("vrSnapTurnAngle", "45")
        runCommand("vrHudState", "1")
        VRCompanion.seatOffsets = { ["data/tractor.xml"] = { [2] = { forward = 0.1, up = 0.2, right = -0.1 } } }
        messUpTheHud()
        assert(VRCompanion:saveConfiguration(SETTINGS_PATH))
        local before = copy(xmlFiles[SETTINGS_PATH])
        assert(before["vrSettings.menuDistance"] == 3.5 and before["vrSettings.motionControllers"] == false)
        assert(before["vrSettings.seatOffsets.seatOffset(0)#forward"] ~= nil)

        runCommand("vrHudReset")

        local problems = diffKeys(xmlFiles[SETTINGS_PATH], before, function(key) return not isHudKey(key) end)
        assert(problems == "", "settings other than the HUD changed: " .. problems)

        VRCompanion.menuDistance, VRCompanion.seatOffsets = nil, {}
        VRCompanion:loadConfiguration()
        assert(VRCompanion.menuDistance == 3.5)
        assert(VRCompanion:getSeatOffset("data/tractor.xml", 2) == 0.1)
        assert(VRCompanion.persistedHudState == VRCompanion.HUD_STATE_STREAMLINED)
        assert(VRCompanion.hudConvergenceDepth == VRCompanion.DEFAULT_HUD_DEPTH)
    )luau", "=untouched"), 0);
}

TEST_F(HudResetTest, ItConfirmsOnScreenOnceAndInTheConsole) {
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        messUpTheHud()
        shown = {}
        _G.reply = runCommand("vrHudReset")
        assert(#shown == 1, "one notification expected, got " .. #shown)
        assert(type(reply) == "string" and string.find(reply, "HUD", 1, true) ~= nil, tostring(reply))
    )luau", "=confirms"), 0);
}
