#include "companion_mod_fixture.h"
#include "companion_mod_stubs.h"
#include "wrist_watch_test_support.h"
#include <string>

namespace {

using fs25vr::FakeTrackedHeadset;
using fs25vr::HeadPose;
using fs25vr::Vector3;

constexpr uint32_t kLeft = 0;
constexpr uint32_t kRight = 1;

HeadPose HandAt(float x, float y, float z) {
    HeadPose pose;
    pose.position = Vector3(x, y, z);
    pose.isValid = true;
    pose.positionTracked = true;
    pose.orientationTracked = true;
    return pose;
}

constexpr const char* kConsoleStubs = R"luau(
    _G.registeredCommands = {}
    _G.addConsoleCommand = function(name, desc, method, target)
        _G.registeredCommands[name] = { desc = desc, method = method, target = target }
    end
    _G.removeConsoleCommand = function(name) _G.registeredCommands[name] = nil end
    _G.Input = { MOUSE_BUTTON_NONE = 0, MOUSE_BUTTON_LEFT = 1 }
    _G.g_gui = {
        visible = false,
        getIsGuiVisible = function(self) return self.visible end,
        mouseEvent = function() end,
    }
)luau";

void StartMod(lua_State* L, fs25vr::VRBridge& bridge, const std::string& scene = "_G.scene = StubScene.cab({})") {
    ASSERT_TRUE(bridge.Inject(L));
    ASSERT_EQ(LoadCompanionModChecked(L), 0);
    ASSERT_EQ(RunLuauChunk(L, StubChunk("scene_graph"), "=sceneGraph"), 0);
    ASSERT_EQ(RunLuauChunk(L, StubChunk("model_loading"), "=modelLoading"), 0);
    ASSERT_EQ(RunLuauChunk(L, StubChunk("wrist_watch_text"), "=wristWatchText"), 0);
    ASSERT_EQ(RunLuauChunk(L, StubChunk("wrist_watch_vehicle"), "=wristWatchVehicle"), 0);
    ASSERT_EQ(RunLuauChunk(L, StubChunk("mission_environment"), "=missionEnvironment"), 0);
    ASSERT_EQ(RunLuauChunk(L, StubChunk("xml_settings"), "=xmlSettings"), 0);
    ASSERT_EQ(RunLuauChunk(L, StubChunk("interactive_control"), "=interactiveControl"), 0);
    ASSERT_EQ(RunLuauChunk(L, kConsoleStubs, "=consoleStubs"), 0);
    ASSERT_EQ(RunLuauChunk(L, wrist_watch_test::kWatchHelpers, "=watchHelpers"), 0);
    ASSERT_EQ(RunLuauChunk(L, "StubIC.install('ok')", "=installIc"), 0);
    ASSERT_EQ(RunLuauChunk(L, scene, "=scene"), 0);
    ASSERT_EQ(RunLuauChunk(L, "StubEnvironment.set(14, 35)", "=clock"), 0);
    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:loadMap('x')", "=loadMap"), 0);
}

void PreFrame(lua_State* L) {
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        if StubScene.updateCamera then StubScene.updateCamera() end
        if StubIC.tick then StubIC.tick() end
    )luau", "=preFrame"), 0);
}

int CountLogLines(const std::string& text) {
    int count = 0;
    for (const auto& line : s_capturedLogs) {
        if (line.find(text) != std::string::npos) ++count;
    }
    return count;
}

}

#define FRAMES(count) \
    for (int frame_ = 0; frame_ < (count); ++frame_) { PreFrame(L); NextFrame(&headset); }

#define PICK_UP(hand, aimX, aimY, aimZ, gripX, gripY, gripZ) \
    do { \
        headset.SetHandPose((hand), HandAt((aimX) - 0.1f, (aimY), (aimZ))); \
        FRAMES(1); \
        headset.SetHandPose((hand), HandAt((aimX), (aimY), (aimZ))); \
        headset.SetHandGripPose((hand), HandAt((gripX), (gripY), (gripZ))); \
        FRAMES(1); \
    } while (0)

#define PICK_UP_BOTH_HANDS() \
    do { \
        PICK_UP(kRight, 0.30f, -0.20f, -0.40f, 0.25f, -0.10f, -0.20f); \
        PICK_UP(kLeft, -0.30f, -0.20f, -0.40f, -0.25f, -0.10f, -0.20f); \
    } while (0)

#define WATCH_IN_A_VEHICLE(scene) \
    FakeTrackedHeadset headset; \
    fs25vr::VRBridge bridge(headset.manager, nullptr); \
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, scene)); \
    SetGameTime(10000); \
    PICK_UP_BOTH_HANDS(); \
    ASSERT_EQ(EvalLua(L, "watchIsShown()"), "true")

#define EXPECT_FACE(line2, line3) \
    EXPECT_EQ(EvalLua(L, "StubWatchText.shown(2)"), (line2)); \
    EXPECT_EQ(EvalLua(L, "StubWatchText.shown(3)"), (line3))

TEST_F(CompanionModTest, TheWristWatchShowsOnlyTheFuelPercentageOnTheSecondLineOfADieselAnElectricAndAMethaneVehicle) {
    WATCH_IN_A_VEHICLE("_G.scene = StubScene.cab({}); StubFill.tractor(scene.vehicle, { diesel = 78 })");
    EXPECT_FACE("78%", "");
    EXPECT_EQ(EvalLua(L, "StubWatchText.shown(1)"), "14:35") << "the time stays on the first line";

    ASSERT_EQ(RunLuauChunk(L, R"luau(
        StubFill.equip(scene.vehicle, { units = { { fillType = "ELECTRICCHARGE", level = 91, capacity = 100 } },
                                        consumers = { ELECTRICCHARGE = 1 } })
    )luau", "=electric"), 0);
    FRAMES(1);
    EXPECT_FACE("91%", "") << "the electric charge, with no name";

    ASSERT_EQ(RunLuauChunk(L, R"luau(
        StubFill.equip(scene.vehicle, { units = { { fillType = "METHANE", level = 40, capacity = 200 } },
                                        consumers = { METHANE = 1 } })
    )luau", "=methane"), 0);
    FRAMES(1);
    EXPECT_FACE("20%", "") << "of its own capacity, with no name";
}

TEST_F(CompanionModTest, TheWristWatchLeavesTheFuelLineBlankInAVehicleThatBurnsNothing) {
    WATCH_IN_A_VEHICLE("_G.scene = StubScene.cab({}); StubFill.tractor(scene.vehicle, { diesel = 50 })");
    ASSERT_EQ(EvalLua(L, "StubWatchText.shown(2)"), "50%");

    ASSERT_EQ(RunLuauChunk(L, "StubFill.equip(scene.vehicle, { units = {}, consumers = {} })", "=noFuel"), 0);
    FRAMES(1);
    EXPECT_FACE("", "");

    ASSERT_EQ(RunLuauChunk(L, "StubFill.equip(scene.vehicle, { units = {} })", "=notMotorized"), 0);
    FRAMES(1);
    EXPECT_FACE("", "") << "a vehicle without the consumer functions is not a failure";

    ASSERT_EQ(RunLuauChunk(L, "scene.vehicle.fill = nil; scene.vehicle.getConsumerFillUnitIndex = nil; scene.vehicle.getFillLevelInformation = nil", "=bare"), 0);
    FRAMES(3);
    EXPECT_FACE("", "");
    for (const auto& line : s_capturedLogs) EXPECT_EQ(line.find("raised"), std::string::npos) << line;
}

TEST_F(CompanionModTest, TheWristWatchShowsACombinesOwnTankByNameAndTheTrailerItPullsAsAPercentageBesideTheFuel) {
    WATCH_IN_A_VEHICLE(R"luau(
        _G.scene = StubScene.cab({})
        _G.header = StubFill.trailer({ units = {} })
        StubFill.tractor(scene.vehicle, { diesel = 60, def = 10, air = 100, implements = { header },
            units = { { fillType = "WHEAT", level = 6400, capacity = 10000 } } })
    )luau");
    EXPECT_FACE("60%", "Wheat 64%") << "a header has no fill level of its own";

    ASSERT_EQ(RunLuauChunk(L, R"luau(
        scene.vehicle.fill.implements = { header, StubFill.trailer({ units = { { fillType = "WHEAT", level = 25, capacity = 100 } } }) }
    )luau", "=trailerBehind"), 0);
    FRAMES(1);
    EXPECT_FACE("60% 25%", "Wheat 64%") << "the combine's own tank keeps the third line, the trailer goes beside the fuel";
}

TEST_F(CompanionModTest, TheWristWatchShowsTheFirstImplementInAttachOrderByNameAndTheNextBesideTheFuel) {
    WATCH_IN_A_VEHICLE(R"luau(
        _G.scene = StubScene.cab({})
        _G.first = StubFill.trailer({ units = { { fillType = "BARLEY", level = 25, capacity = 100 } } })
        _G.second = StubFill.trailer({ units = { { fillType = "SILAGE", level = 50, capacity = 100 } } })
        StubFill.tractor(scene.vehicle, { diesel = 78, implements = { first } })
    )luau");
    EXPECT_FACE("78%", "Barley 25%");

    ASSERT_EQ(RunLuauChunk(L, "scene.vehicle.fill.implements = { first, second }", "=secondTrailer"), 0);
    FRAMES(1);
    EXPECT_FACE("78% 50%", "Barley 25%");

    ASSERT_EQ(RunLuauChunk(L, "scene.vehicle.fill.implements = { second, first }", "=otherOrder"), 0);
    FRAMES(1);
    EXPECT_FACE("78% 25%", "Silage 50%") << "the order the game answers in decides, not the fill type";

    ASSERT_EQ(RunLuauChunk(L, "second.fill.units[1].level = 51", "=secondFiller"), 0);
    FRAMES(1);
    EXPECT_FACE("78% 25%", "Silage 51%");
}

TEST_F(CompanionModTest, TheWristWatchShowsASeedersSelectedSeedByNameAndItsFertilizerAsAPercentageBesideTheFuel) {
    WATCH_IN_A_VEHICLE(R"luau(
        _G.scene = StubScene.cab({})
        _G.seeder = StubFill.trailer({ units = {
            { fillType = "WHEAT", level = 640, capacity = 1000 },
            { fillType = "FERTILIZER", level = 300, capacity = 1000 } } })
        StubFill.tractor(scene.vehicle, { diesel = 78, def = 10, implements = { seeder } })
    )luau");
    EXPECT_FACE("78% 30%", "Wheat 64%") << "the game shows the seed unit as the selected seed";

    ASSERT_EQ(RunLuauChunk(L, "seeder.fill.units[1].fillType = 'BARLEY'", "=otherSeed"), 0);
    FRAMES(1);
    EXPECT_FACE("78% 30%", "Barley 64%") << "choosing another seed renames the line";

    ASSERT_EQ(RunLuauChunk(L, "seeder.fill.units[2].level = 0", "=fertilizerUsedUp"), 0);
    FRAMES(1);
    EXPECT_FACE("78% 0%", "Barley 64%") << "an empty unit is still a fill level";

    ASSERT_EQ(RunLuauChunk(L, "seeder.fill.units[2].capacity = 0", "=noFertilizerTank"), 0);
    FRAMES(1);
    EXPECT_FACE("78%", "Barley 64%") << "no second fill level: the fuel alone";

    ASSERT_EQ(RunLuauChunk(L, R"luau(
        StubFill.language = "de"
        seeder.fill.units[1].fillType = "WHEAT"
        seeder.fill.units[2].capacity = 1000
        seeder.fill.units[2].level = 500
    )luau", "=german"), 0);
    FRAMES(1);
    EXPECT_FACE("78% 50%", "Weizen 64%");
}

TEST_F(CompanionModTest, TheWristWatchPutsAsManyFurtherFillLevelsBesideTheFuelAsTheLineHoldsWholeInTheGamesOrder) {
    WATCH_IN_A_VEHICLE(R"luau(
        _G.scene = StubScene.cab({})
        _G.cart = StubFill.trailer({ units = {
            { fillType = "SEEDS", level = 64, capacity = 100 },
            { fillType = "FERTILIZER", level = 30, capacity = 100 },
            { fillType = "WATER", level = 12, capacity = 100 } } })
        StubFill.tractor(scene.vehicle, { diesel = 78, implements = { cart } })
    )luau");
    EXPECT_FACE("78% 30% 12%", "Seeds 64%") << "eleven characters: both fit";

    ASSERT_EQ(RunLuauChunk(L, "scene.vehicle.fill.units[1].level = 100; for _, unit in ipairs(cart.fill.units) do unit.level = 100 end", "=full"), 0);
    FRAMES(1);
    EXPECT_FACE("100% 100%", "Seeds 100%") << "the second would make fourteen: it is left off, never cut";

    ASSERT_EQ(RunLuauChunk(L, R"luau(
        scene.vehicle.fill.units[1].level = 78
        for _, unit in ipairs(cart.fill.units) do unit.level = 5 end
        table.insert(cart.fill.units, { fillType = "STRAW", level = 5, capacity = 100 })
        table.insert(cart.fill.units, { fillType = "SILAGE", level = 5, capacity = 100 })
    )luau", "=five"), 0);
    FRAMES(1);
    EXPECT_FACE("78% 5% 5% 5%", "Seeds 5%") << "four further fill levels: the three that fit";

    ASSERT_EQ(RunLuauChunk(L, R"luau(
        StubFill.equip(scene.vehicle, { units = {}, consumers = {}, implements = { cart } })
    )luau", "=noFuel"), 0);
    FRAMES(1);
    EXPECT_FACE("5% 5% 5% 5%", "Seeds 5%") << "with no fuel the further fill levels have the line to themselves";
}

TEST_F(CompanionModTest, TheWristWatchRewritesOnlyTheLineWhoseFillLevelChangedAndAsksForATitleOnlyForTheThirdLine) {
    WATCH_IN_A_VEHICLE(R"luau(
        _G.scene = StubScene.cab({})
        _G.seeder = StubFill.trailer({ units = {
            { fillType = "WHEAT", level = 640, capacity = 1000 },
            { fillType = "FERTILIZER", level = 300, capacity = 1000 } } })
        StubFill.tractor(scene.vehicle, { diesel = 78, implements = { seeder } })
    )luau");
    ASSERT_EQ(EvalLua(L, "StubWatchText.shown(2) .. '|' .. StubWatchText.shown(3)"), "78% 30%|Wheat 64%");
    const std::string writes = EvalLua(L, "StubWatchText.setTextCalls()");
    const std::string titles = EvalLua(L, "StubFill.titleCalls");
    FRAMES(30);
    EXPECT_EQ(EvalLua(L, "StubWatchText.setTextCalls()"), writes) << "nothing is written while the levels stand";
    EXPECT_EQ(EvalLua(L, "StubFill.titleCalls"), titles) << "and no title is asked for";

    ASSERT_EQ(RunLuauChunk(L, "seeder.fill.units[2].level = 302", "=belowAPercent"), 0);
    FRAMES(1);
    EXPECT_EQ(EvalLua(L, "StubWatchText.setTextCalls()"), writes) << "a change below one percent writes nothing";
    ASSERT_EQ(RunLuauChunk(L, "seeder.fill.units[2].level = 290", "=fertilizerUsed"), 0);
    FRAMES(1);
    EXPECT_FACE("78% 29%", "Wheat 64%");
    EXPECT_EQ(EvalLua(L, "StubWatchText.setTextCalls()"), std::to_string(std::stoi(writes) + 1)) << "one write, on the second line";
    EXPECT_EQ(EvalLua(L, "StubFill.titleCalls"), titles) << "the third line did not change: no title";

    ASSERT_EQ(RunLuauChunk(L, "seeder.fill.units[1].level = 630", "=seedUsed"), 0);
    FRAMES(1);
    EXPECT_FACE("78% 29%", "Wheat 63%");
    EXPECT_EQ(EvalLua(L, "StubWatchText.setTextCalls()"), std::to_string(std::stoi(writes) + 2)) << "one write, on the third line";
}

TEST_F(CompanionModTest, TheWristWatchNeverChoosesTheVehiclesOwnDefOrAirButChoosesAnImplementsAndSkipsUnitsWithoutCapacity) {
    WATCH_IN_A_VEHICLE(R"luau(
        _G.scene = StubScene.cab({})
        StubFill.tractor(scene.vehicle, { diesel = 40, def = 5, air = 100 })
    )luau");
    EXPECT_FACE("40%", "") << "DEF and air are the vehicle's own consumers: nothing to show";

    ASSERT_EQ(RunLuauChunk(L, R"luau(
        _G.sprayer = StubFill.trailer({ units = {
            { fillType = "DEF", level = 10, capacity = 20 },
            { fillType = "FERTILIZER", level = 0, capacity = 0 },
            { fillType = "WATER", level = 300, capacity = 400 } } })
        scene.vehicle.fill.implements = { sprayer }
    )luau", "=sprayer"), 0);
    FRAMES(1);
    EXPECT_FACE("40%", "Water 75%") << "the Implement's DEF is the vehicle's own consumer type too, and a unit with no capacity is skipped";

    ASSERT_EQ(RunLuauChunk(L, "StubFill.tractor(scene.vehicle, { diesel = 40, implements = { sprayer } })", "=noDefConsumer"), 0);
    FRAMES(1);
    EXPECT_FACE("40% 75%", "DEF 50%") << "a vehicle that does not consume DEF shows an Implement's, and the water beside the fuel";

    ASSERT_EQ(RunLuauChunk(L, "sprayer.fill.units[1].capacity = 0", "=noCapacity"), 0);
    FRAMES(1);
    EXPECT_FACE("40%", "Water 75%") << "a unit with no capacity is skipped";
}

TEST_F(CompanionModTest, TheWristWatchShowsOnlyThePercentageForAnEmptyUnitThatTakesSeveralFillTypesAndNothingWhenThereIsNothingToShow) {
    WATCH_IN_A_VEHICLE(R"luau(
        _G.scene = StubScene.cab({})
        StubFill.tractor(scene.vehicle, { diesel = 40, units = {
            { level = 0, capacity = 8000, supported = { WHEAT = true, BARLEY = true } } } })
    )luau");
    EXPECT_FACE("40%", "0%");

    ASSERT_EQ(RunLuauChunk(L, R"luau(
        scene.vehicle.fill.units[2] = { level = 0, capacity = 8000, supported = { WHEAT = true } }
    )luau", "=oneType"), 0);
    FRAMES(1);
    EXPECT_FACE("40%", "Wheat 0%") << "an empty unit that takes one type reports that type";

    ASSERT_EQ(RunLuauChunk(L, "scene.vehicle.fill.units[2] = nil", "=nothing"), 0);
    FRAMES(1);
    EXPECT_FACE("40%", "");
}

TEST_F(CompanionModTest, TheWristWatchCutsALongNameToTheLineAndKeepsThePercentageWhateverItsLength) {
    WATCH_IN_A_VEHICLE(R"luau(
        _G.scene = StubScene.cab({})
        StubFill.tractor(scene.vehicle, { diesel = 78, units = {
            { fillType = "LIQUIDMANURE", level = 64, capacity = 100 } } })
    )luau");
    EXPECT_FACE("78%", "Liquid m 64%");

    ASSERT_EQ(RunLuauChunk(L, "scene.vehicle.fill.units[2].level = 100; scene.vehicle.fill.units[1].level = 100", "=full"), 0);
    FRAMES(1);
    EXPECT_FACE("100%", "Liquid 100%") << "three digits and the percent sign still fit, and a cut that ends on a space leaves no gap";

    ASSERT_EQ(RunLuauChunk(L, "scene.vehicle.fill.units[2].level = 5; scene.vehicle.fill.units[1].level = 5", "=low"), 0);
    FRAMES(1);
    EXPECT_FACE("5%", "Liquid ma 5%") << "the name is cut to what the percentage leaves, nothing more";

    ASSERT_EQ(RunLuauChunk(L, R"luau(
        StubFill.tractor(scene.vehicle, { diesel = 78, units = { { fillType = "SUGARBEET", level = 64, capacity = 100 } } })
    )luau", "=sugarBeet"), 0);
    FRAMES(1);
    EXPECT_FACE("78%", "Sugar be 64%") << "the cut is by characters, not by words";
}

TEST_F(CompanionModTest, TheWristWatchWritesGermanFillTypeTitlesWithTheirUmlautsAsLettersTheFontCanDraw) {
    WATCH_IN_A_VEHICLE(R"luau(
        _G.scene = StubScene.cab({})
        StubFill.language = "de"
        StubFill.tractor(scene.vehicle, { diesel = 5, units = { { fillType = "FERTILIZER", level = 5, capacity = 100 } } })
    )luau");
    EXPECT_FACE("5%", "Duenger 5%");

    const struct { const char* fillType; const char* expected; } titles[] = {
        { "OIL", "Oel 5%" }, { "CHAFF", "Haeckselg 5%" }, { "LIQUIDMANURE", "Guelle 5%" }, { "CLOVER", "Weissklee 5%" },
        { "SUGARBEET", "Zuckerrue 5%" }, { "WHEAT", "Weizen 5%" },
    };
    for (const auto& title : titles) {
        const std::string chunk = std::string("StubFill.tractor(scene.vehicle, { diesel = 5, units = { { fillType = '") + title.fillType +
                                  "', level = 5, capacity = 100 } } })";
        ASSERT_EQ(RunLuauChunk(L, chunk, "=german"), 0);
        FRAMES(1);
        EXPECT_EQ(EvalLua(L, "StubWatchText.shown(3)"), std::string(title.expected)) << title.fillType;
    }

    ASSERT_EQ(RunLuauChunk(L, R"luau(
        StubFill.titles.WHEAT.fr = "Bl\195\169"
        StubFill.titles.BARLEY.fr = "\208\159\209\136"
        StubFill.language = "fr"
        StubFill.tractor(scene.vehicle, { diesel = 5, units = { { fillType = "WHEAT", level = 6, capacity = 100 } } })
    )luau", "=french"), 0);
    FRAMES(1);
    EXPECT_EQ(EvalLua(L, "StubWatchText.shown(3)"), "Ble 6%") << "an accent drops to its plain letter";
    ASSERT_EQ(RunLuauChunk(L, "StubFill.tractor(scene.vehicle, { diesel = 5, units = { { fillType = 'BARLEY', level = 5, capacity = 100 } } })", "=cyrillic"), 0);
    FRAMES(1);
    EXPECT_EQ(EvalLua(L, "StubWatchText.shown(3)"), "5%") << "letters the font has no look-alike for are left out, not drawn as gaps";
}

TEST_F(CompanionModTest, TheWristWatchShowsTheVehicleLinesInAnOutsideCameraAndLeavingTheVehicleGivesBackTheBlankOnFootFace) {
    WATCH_IN_A_VEHICLE(R"luau(
        _G.scene = StubScene.outside({})
        scene.vehicle = g_currentMission.controlledVehicle
        StubFill.tractor(scene.vehicle, { diesel = 78, units = { { fillType = "WHEAT", level = 64, capacity = 100 } } })
    )luau");
    EXPECT_FACE("78%", "Wheat 64%");

    ASSERT_EQ(RunLuauChunk(L, "StubScene.onFoot({})", "=leave"), 0);
    FRAMES(1);
    EXPECT_FACE("", "");
    EXPECT_EQ(EvalLua(L, "StubWatchText.shown(1)"), "14:35") << "the time stays";

    ASSERT_EQ(RunLuauChunk(L, "StubScene.cab({}); StubFill.tractor(g_currentMission.controlledVehicle, { diesel = 78, units = { { fillType = 'WHEAT', level = 64, capacity = 100 } } })", "=enterAgain"), 0);
    FRAMES(1);
    EXPECT_FACE("78%", "Wheat 64%") << "the same values are written again after the face was cleared";
}

TEST_F(CompanionModTest, TheWristWatchWritesAVehicleLineOnlyWhenTheFillTypeOrThePercentageChangedAndBuildsNoTitleOtherwise) {
    WATCH_IN_A_VEHICLE(R"luau(
        _G.scene = StubScene.cab({})
        StubFill.tractor(scene.vehicle, { diesel = 78, units = { { fillType = "WHEAT", level = 640, capacity = 1000 } } })
    )luau");
    ASSERT_NO_FATAL_FAILURE(FRAMES(1));
    const std::string writes = EvalLua(L, "StubWatchText.setTextCalls()");
    const std::string titles = EvalLua(L, "StubFill.titleCalls");
    const std::string asked = EvalLua(L, "StubFill.informationCalls");
    FRAMES(30);
    EXPECT_EQ(EvalLua(L, "StubWatchText.setTextCalls()"), writes) << "nothing is written while nothing changed";
    EXPECT_EQ(EvalLua(L, "StubFill.titleCalls"), titles) << "no title is looked up either";
    EXPECT_NE(EvalLua(L, "StubFill.informationCalls"), asked) << "the game is asked every update";

    ASSERT_EQ(RunLuauChunk(L, "scene.vehicle.fill.units[2].level = 641; scene.vehicle.fill.units[1].level = 78.4", "=sameIntegers"), 0);
    FRAMES(3);
    EXPECT_EQ(EvalLua(L, "StubWatchText.setTextCalls()"), writes) << "a change below one percent is no change";

    ASSERT_EQ(RunLuauChunk(L, "scene.vehicle.fill.units[2].level = 650", "=wheat65"), 0);
    FRAMES(1);
    EXPECT_FACE("78%", "Wheat 65%");
    EXPECT_EQ(EvalLua(L, "StubWatchText.setTextCalls()"), std::to_string(std::stoi(writes) + 1)) << "one write for one changed line";

    ASSERT_EQ(RunLuauChunk(L, "scene.vehicle.fill.units[2].fillType = 'BARLEY'", "=barley65"), 0);
    FRAMES(1);
    EXPECT_FACE("78%", "Barley 65%") << "a new fill type at the same percentage is a change";
}

TEST_F(CompanionModTest, ARaisingGameCallLeavesTheWristWatchLineAsItWasAndIsLoggedOncePerLine) {
    WATCH_IN_A_VEHICLE(R"luau(
        _G.scene = StubScene.cab({})
        StubFill.tractor(scene.vehicle, { diesel = 78, units = { { fillType = "WHEAT", level = 64, capacity = 100 } } })
    )luau");
    ASSERT_EQ(RunLuauChunk(L, "StubFill.raises.fuel = true; scene.vehicle.fill.units[1].level = 10; scene.vehicle.fill.units[2].level = 50", "=fuelRaises"), 0);
    FRAMES(10);
    EXPECT_FACE("78%", "Wheat 50%") << "the fuel line stays, the other line goes on";
    EXPECT_EQ(CountLogLines("Wrist Watch: reading the fuel raised"), 1);
    EXPECT_EQ(CountLogLines("reading the fill level"), 0);

    ASSERT_EQ(RunLuauChunk(L, "StubFill.raises.fuel = nil; StubFill.raises.fill = true; scene.vehicle.fill.units[2].level = 40", "=fillRaises"), 0);
    FRAMES(10);
    EXPECT_FACE("10%", "Wheat 50%") << "the fuel line catches up, the fill line stays";
    EXPECT_EQ(CountLogLines("Wrist Watch: reading the fuel raised"), 1);
    EXPECT_EQ(CountLogLines("Wrist Watch: reading the fill level raised"), 1);

    ASSERT_EQ(RunLuauChunk(L, "StubFill.raises.fill = nil; StubFill.raises.title = true; scene.vehicle.fill.units[2].level = 30", "=titleRaises"), 0);
    FRAMES(10);
    EXPECT_FACE("10%", "Wheat 50%") << "a title that raises is the line's failure too";

    ASSERT_EQ(RunLuauChunk(L, "StubFill.raises.title = nil", "=recovered"), 0);
    FRAMES(1);
    EXPECT_FACE("10%", "Wheat 30%");
    EXPECT_EQ(EvalLua(L, "StubWatchText.shown(1)"), "14:35");
}

TEST_F(CompanionModTest, LeavingAVehicleWhoseEveryReadRaisedStillClearsTheFaceAndBringsTheMoneyBack) {
    WATCH_IN_A_VEHICLE("StubScene.onFoot({})");
    ASSERT_EQ(RunLuauChunk(L, StubChunk("farm_money"), "=farmMoney"), 0);
    ASSERT_EQ(RunLuauChunk(L, "StubFarm.set(50000)", "=balance"), 0);
    FRAMES(1);
    ASSERT_EQ(EvalLua(L, "StubWatchText.shown(2)"), "50,000");

    const char* enterRaising = "StubScene.cab({}); StubFill.tractor(g_currentMission.controlledVehicle, { diesel = 78, units = { { fillType = 'WHEAT', level = 64, capacity = 100 } } }); StubFill.raises.fuel = true; StubFill.raises.fill = true";
    ASSERT_EQ(RunLuauChunk(L, enterRaising, "=enterRaising"), 0);
    FRAMES(3);
    EXPECT_FACE("", "") << "nothing could be read, and the money is not a vehicle's line";

    ASSERT_EQ(RunLuauChunk(L, "StubScene.onFoot({})", "=leave"), 0);
    FRAMES(1);
    EXPECT_FACE("50,000", "");

    ASSERT_EQ(RunLuauChunk(L, "StubScene.cab({}); StubFill.tractor(g_currentMission.controlledVehicle, { diesel = 78, units = { { fillType = 'WHEAT', level = 64, capacity = 100 } } }); StubFill.raises.fuel = nil; StubFill.raises.fill = nil", "=enterReading"), 0);
    FRAMES(1);
    ASSERT_EQ(EvalLua(L, "StubWatchText.shown(2) .. '|' .. StubWatchText.shown(3)"), "78%|Wheat 64%");
    ASSERT_EQ(RunLuauChunk(L, "StubFill.raises.fuel = true; StubFill.raises.fill = true", "=everyReadRaises"), 0);
    FRAMES(3);
    EXPECT_FACE("78%", "Wheat 64%") << "the face keeps what it showed";
    ASSERT_EQ(RunLuauChunk(L, "StubScene.onFoot({})", "=leaveAgain"), 0);
    FRAMES(1);
    EXPECT_FACE("50,000", "") << "and is cleared on leaving all the same";
}

TEST_F(CompanionModTest, TheWristWatchRoundsHalvesUpKeepsTheEntriesOfTheThreeArgumentCallsAndNeverShowsMoreThanAHundredPercent) {
    WATCH_IN_A_VEHICLE(R"luau(
        _G.scene = StubScene.cab({})
        StubFill.tractor(scene.vehicle, { diesel = 78, units = {
            { fillType = "WHEAT", level = 5, capacity = 200, threeArguments = true } } })
    )luau");
    EXPECT_FACE("78%", "Wheat 3%") << "2.5 percent rounds up";

    ASSERT_EQ(RunLuauChunk(L, "scene.vehicle.fill.units[2].level = 4; scene.vehicle.fill.units[1].level = 78.4", "=lower"), 0);
    FRAMES(1);
    EXPECT_FACE("78%", "Wheat 2%");

    ASSERT_EQ(RunLuauChunk(L, "scene.vehicle.fill.units[2].level = 250; scene.vehicle.fill.units[1].level = 100.2", "=over"), 0);
    FRAMES(1);
    EXPECT_FACE("100%", "Wheat 100%");
}

TEST_F(CompanionModTest, TheWristWatchHandsLine2OverBetweenTheMoneyOnFootAndTheFuelInAVehicleEvenWhenTheBalanceDidNotChange) {
    WATCH_IN_A_VEHICLE("StubScene.onFoot({})");
    ASSERT_EQ(RunLuauChunk(L, StubChunk("farm_money"), "=farmMoney"), 0);
    ASSERT_EQ(RunLuauChunk(L, "StubFarm.set(50000)", "=balance"), 0);
    FRAMES(1);
    EXPECT_FACE("50,000", "") << "on foot: the money on line 2, line 3 blank";

    const char* enter = "StubScene.cab({}); StubFill.tractor(g_currentMission.controlledVehicle, { diesel = 78, units = { { fillType = 'WHEAT', level = 64, capacity = 100 } } })";
    ASSERT_EQ(RunLuauChunk(L, enter, "=enter"), 0);
    FRAMES(1);
    EXPECT_FACE("78%", "Wheat 64%") << "entering replaces the money line on the first update";

    ASSERT_EQ(RunLuauChunk(L, "StubScene.onFoot({})", "=leave"), 0);
    FRAMES(1);
    EXPECT_FACE("50,000", "") << "leaving shows the unchanged money on the first on-foot update and clears line 3";

    ASSERT_EQ(RunLuauChunk(L, enter, "=enterAgain"), 0);
    FRAMES(1);
    EXPECT_FACE("78%", "Wheat 64%") << "and entering again replaces it again";
}
