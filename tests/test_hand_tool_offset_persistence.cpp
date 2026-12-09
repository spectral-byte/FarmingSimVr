#include "companion_mod_fixture.h"
#include "companion_mod_stubs.h"
#include <string>

namespace {

class HandToolOffsetPersistenceTest : public CompanionModTest {
protected:
    void SetUp() override {
        CompanionModTest::SetUp();
        ASSERT_TRUE(bridge_.Inject(L));
        ASSERT_EQ(LoadCompanionModChecked(L), 0);
        ASSERT_EQ(RunLuauChunk(L, StubChunk("console"), "=consoleStubs"), 0);
        ASSERT_EQ(RunLuauChunk(L, StubChunk("xml_settings"), "=xmlStubs"), 0);
        ASSERT_EQ(RunLuauChunk(L, R"luau(
            _G.createXMLFile = function() _G.savedXml = {}; return 1 end
            _G.shown = {}
            _G.g_currentMission = {
                showBlinkingWarning = function(self, text, ms) table.insert(_G.shown, text) end,
            }
            VRCompanion:loadMap('x')
            _G.shown = {}
            _G.savedOffsetKeys = function()
                local keys = {}
                for key in pairs(savedXml) do
                    if string.find(key, 'andToolOffset', 1, true) then table.insert(keys, key) end
                end
                table.sort(keys)
                return table.concat(keys, ' ')
            end
            _G.offset = function(kind) return VRCompanion.HAND_TOOL_HANDLE_OFFSETS[kind] end
        )luau", "=map"), 0);
    }

    std::string Command(const std::string& arguments) { return EvalLua(L, "runCommand('vrHandToolOffset'" + arguments + ")"); }

    void NextSession() { ASSERT_EQ(RunLuauChunk(L, "VRCompanion:loadConfiguration()", "=nextSession"), 0); }

    double Number(const std::string& expression) { return std::stod(EvalLua(L, expression)); }

    fs25vr::VRBridge bridge_{nullptr, nullptr};
};

}

TEST_F(HandToolOffsetPersistenceTest, ANudgeIsSavedAndComesBackInTheNextSession) {
    const double lanceX = Number("offset('lance').position.x");
    Command(", 'lance', 'nudge', '0.01', '0', '0'");
    ASSERT_NE(EvalLua(L, "savedOffsetKeys()"), "");

    ASSERT_EQ(RunLuauChunk(L, "offset('lance').position.x = 99", "=scramble"), 0);
    NextSession();
    EXPECT_NEAR(Number("offset('lance').position.x"), lanceX + 0.01, 1e-6);
}

TEST_F(HandToolOffsetPersistenceTest, ATurnIsSavedAndComesBackInTheNextSession) {
    Command(", 'chainsaw', 'turn', '0', '30', '0'");
    const double w = Number("offset('chainsaw').rotation.w");
    const double y = Number("offset('chainsaw').rotation.y");

    ASSERT_EQ(RunLuauChunk(L, "VRCompanion.HAND_TOOL_HANDLE_OFFSETS.chainsaw.rotation = { x = 0, y = 0, z = 0, w = 1 }", "=scramble"), 0);
    NextSession();
    EXPECT_NEAR(Number("offset('chainsaw').rotation.w"), w, 1e-6);
    EXPECT_NEAR(Number("offset('chainsaw').rotation.y"), y, 1e-6);
}

TEST_F(HandToolOffsetPersistenceTest, OnlyOffsetsThatDifferFromTheBuiltInDefaultAreWritten) {
    EXPECT_EQ(EvalLua(L, "savedOffsetKeys()"), "");
    Command(", 'flashlight', 'nudge', '0', '0.02', '0'");
    const std::string keys = EvalLua(L, "savedOffsetKeys()");
    EXPECT_NE(keys.find("flashlight"), std::string::npos) << keys;
    for (const char* other : { "lance", "chainsaw", "spraycan", "horsebrush", "fishingrod" }) {
        EXPECT_EQ(keys.find(other), std::string::npos) << other << " is at its default and is not written: " << keys;
    }
}

TEST_F(HandToolOffsetPersistenceTest, ANudgeBackToTheDefaultLeavesNothingWritten) {
    Command(", 'lance', 'nudge', '0.1', '0', '0'");
    Command(", 'lance', 'nudge', '-0.1', '0', '0'");
    EXPECT_EQ(EvalLua(L, "savedOffsetKeys()"), "");
}

TEST_F(HandToolOffsetPersistenceTest, AnEntryRemovedFromTheFileFallsBackToTheDefaultOnTheNextLoad) {
    const double lanceX = Number("offset('lance').position.x");
    Command(", 'lance', 'nudge', '0.05', '0', '0'");
    Command(", 'spraycan', 'nudge', '0.05', '0', '0'");
    const double sprayX = Number("offset('spraycan').position.x");
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        for key in pairs(savedXml) do
            if string.find(key, 'lance', 1, true) and string.find(key, 'andToolOffset', 1, true) then savedXml[key] = nil end
        end
    )luau", "=removeLance"), 0);

    NextSession();
    EXPECT_NEAR(Number("offset('lance').position.x"), lanceX, 1e-6);
    EXPECT_NEAR(Number("offset('spraycan').position.x"), sprayX, 1e-6);
}

TEST_F(HandToolOffsetPersistenceTest, ADirectCallOfTheLoadHookKeepsTheOffsetsTheFileDoesNotHave) {
    Command(", 'lance', 'nudge', '0.05', '0', '0'");
    const double lanceX = Number("offset('lance').position.x");
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        for key in pairs(savedXml) do
            if string.find(key, 'andToolOffset', 1, true) then savedXml[key] = nil end
        end
    )luau", "=removeOffsets"), 0);

    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:loadHandToolOffsets(2, { getFloat = getXMLFloat })", "=directLoad"), 0);
    EXPECT_NEAR(Number("offset('lance').position.x"), lanceX, 1e-6);
}

TEST_F(HandToolOffsetPersistenceTest, AToolResetGoesBackToTheDefaultAndIsSaved) {
    const double lanceX = Number("offset('lance').position.x");
    Command(", 'lance', 'nudge', '0.05', '0', '0'");
    Command(", 'lance', 'turn', '10', '20', '30'");

    const std::string answer = Command(", 'lance', 'reset'");
    EXPECT_EQ(answer.find("Usage"), std::string::npos) << answer;
    EXPECT_EQ(EvalLua(L, "savedOffsetKeys()"), "");
    NextSession();
    EXPECT_NEAR(Number("offset('lance').position.x"), lanceX, 1e-6);
}

TEST_F(HandToolOffsetPersistenceTest, ResetAloneResetsEveryToolAndIsSaved) {
    const double lanceX = Number("offset('lance').position.x");
    const double rodZ = Number("offset('fishingrod').position.z");
    Command(", 'lance', 'nudge', '0.05', '0', '0'");
    Command(", 'fishingrod', 'nudge', '0', '0', '0.05'");

    const std::string answer = Command(", 'reset'");
    EXPECT_EQ(answer.find("Usage"), std::string::npos) << answer;
    EXPECT_NEAR(Number("offset('lance').position.x"), lanceX, 1e-6);
    EXPECT_NEAR(Number("offset('fishingrod').position.z"), rodZ, 1e-6);
    EXPECT_EQ(EvalLua(L, "savedOffsetKeys()"), "");
    NextSession();
    EXPECT_NEAR(Number("offset('lance').position.x"), lanceX, 1e-6);
    EXPECT_NEAR(Number("offset('fishingrod').position.z"), rodZ, 1e-6);
}

TEST_F(HandToolOffsetPersistenceTest, SavingOffsetsLeavesTheOtherSettingsAsTheyWere) {
    EvalLua(L, "runCommand('vrToolHand', 'left')");
    EvalLua(L, "runCommand('vrChainsawReach', '1.5')");
    EvalLua(L, "runCommand('vrHandTools', 'off')");
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        _G.others = {}
        for key, value in pairs(savedXml) do
            if not string.find(key, 'andToolOffset', 1, true) then _G.others[key] = value end
        end
    )luau", "=others"), 0);

    Command(", 'horsebrush', 'nudge', '0.01', '0', '0'");
    Command(", 'horsebrush', 'reset'");
    Command(", 'chainsaw', 'turn', '5', '0', '0'");
    ASSERT_EQ(EvalLua(L, "tostring(savedXml['vrSettings.toolHand'])"), "left");
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        for key, value in pairs(others) do
            assert(savedXml[key] == value, key .. " changed")
        end
        for key in pairs(savedXml) do
            assert(others[key] ~= nil or string.find(key, 'andToolOffset', 1, true), key .. " is new")
        end
    )luau", "=compare"), 0);
}

TEST_F(HandToolOffsetPersistenceTest, SavedOffsetsAndTheOtherSettingsAreLoadedTogether) {
    EvalLua(L, "runCommand('vrToolHand', 'left')");
    Command(", 'lance', 'nudge', '0.02', '0', '0'");
    ASSERT_EQ(RunLuauChunk(L, "VRCompanion.toolHand = 1; VRCompanion.HAND_TOOL_HANDLE_OFFSETS.lance.position.x = 5", "=scramble"), 0);
    NextSession();
    EXPECT_EQ(EvalLua(L, "VRCompanion:getToolHand()"), "0");
}

TEST_F(HandToolOffsetPersistenceTest, ANudgeAnnouncesItSavedAndAResetAnnouncesTheReset) {
    Command(", 'lance', 'nudge', '0.01', '0', '0'");
    EXPECT_EQ(EvalLua(L, "table.concat(shown, '|')"), "VR Hand Tool offset: lance (Saved)");
    ASSERT_EQ(RunLuauChunk(L, "_G.shown = {}", "=clear"), 0);
    Command(", 'lance', 'reset'");
    EXPECT_EQ(EvalLua(L, "table.concat(shown, '|')"), "VR Hand Tool offset: lance reset (Saved)");
    ASSERT_EQ(RunLuauChunk(L, "_G.shown = {}", "=clear"), 0);
    Command(", 'reset'");
    EXPECT_EQ(EvalLua(L, "table.concat(shown, '|')"), "VR Hand Tool offsets: all reset (Saved)");
}

TEST_F(HandToolOffsetPersistenceTest, TheCommandDoesNotCallTheTuningSessionOnly) {
    const std::string usage = Command(", 'othermodtool'");
    EXPECT_EQ(usage.find("session only"), std::string::npos) << usage;
    EXPECT_NE(usage.find("reset"), std::string::npos) << usage;
    EXPECT_EQ(EvalLua(L, "tostring(registeredCommands['vrHandToolOffset'].desc:find('session only', 1, true))"), "nil");
}
