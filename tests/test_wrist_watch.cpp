#include "companion_mod_fixture.h"
#include "companion_mod_stubs.h"
#include "wrist_watch_test_support.h"
#include <string>

namespace {

using fs25vr::FakeOpenXrControllers;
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
    _G.runCommand = function(name, ...)
        local command = _G.registeredCommands[name]
        assert(command ~= nil, name .. " is not registered")
        return command.target[command.method](command.target, ...)
    end
    _G.Input = { MOUSE_BUTTON_NONE = 0, MOUSE_BUTTON_LEFT = 1 }
    _G.g_gui = {
        visible = false,
        getIsGuiVisible = function(self) return self.visible end,
        mouseEvent = function() end,
    }
)luau";

void StartMod(lua_State* L, fs25vr::VRBridge& bridge, const char* scene = "StubScene.cab({})", int hour = 14, int minute = 35,
              const char* beforeLoad = "") {
    ASSERT_TRUE(bridge.Inject(L));
    ASSERT_EQ(LoadCompanionModChecked(L), 0);
    ASSERT_EQ(RunLuauChunk(L, StubChunk("scene_graph"), "=sceneGraph"), 0);
    ASSERT_EQ(RunLuauChunk(L, StubChunk("model_loading"), "=modelLoading"), 0);
    ASSERT_EQ(RunLuauChunk(L, StubChunk("wrist_watch_text"), "=wristWatchText"), 0);
    ASSERT_EQ(RunLuauChunk(L, StubChunk("mission_environment"), "=missionEnvironment"), 0);
    ASSERT_EQ(RunLuauChunk(L, StubChunk("farm_money"), "=farmMoney"), 0);
    ASSERT_EQ(RunLuauChunk(L, StubChunk("xml_settings"), "=xmlSettings"), 0);
    ASSERT_EQ(RunLuauChunk(L, StubChunk("interactive_control"), "=interactiveControl"), 0);
    ASSERT_EQ(RunLuauChunk(L, kConsoleStubs, "=consoleStubs"), 0);
    ASSERT_EQ(RunLuauChunk(L, wrist_watch_test::kWatchHelpers, "=watchHelpers"), 0);
    ASSERT_EQ(RunLuauChunk(L, "StubIC.install('ok')", "=installIc"), 0);
    ASSERT_EQ(RunLuauChunk(L, scene, "=scene"), 0);
    ASSERT_EQ(RunLuauChunk(L, "StubEnvironment.set(" + std::to_string(hour) + ", " + std::to_string(minute) + ")", "=clock"), 0);
    ASSERT_EQ(RunLuauChunk(L, beforeLoad, "=beforeLoad"), 0);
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

TEST_F(CompanionModTest, TheWristWatchIsOnTheLeftWristByDefaultAndShowsTheGameTimeAloneOnItsFirstLine) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, "StubScene.cab({ x = 100, y = 2, z = 50, yaw = 0.7 })", 14, 35));
    SetGameTime(10000);
    PICK_UP_BOTH_HANDS();

    EXPECT_EQ(EvalLua(L, "watchParent() == handNode('left')"), "true") << "worn below the left Virtual Hand";
    EXPECT_EQ(EvalLua(L, "watchIsShown()"), "true");
    EXPECT_EQ(EvalLua(L, "StubWatchText.shown(1)"), "14:35");
    EXPECT_EQ(EvalLua(L, "StubWatchText.shown(2)"), "");
    EXPECT_EQ(EvalLua(L, "StubWatchText.shown(3)"), "");
}

TEST_F(CompanionModTest, TheWristWatchStaysOnItsWristWhenTheToolHandIsSwappedAndMovesAtOnceWhenVrWristWatchNamesTheOtherWrist) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);
    PICK_UP_BOTH_HANDS();
    ASSERT_EQ(EvalLua(L, "watchParent() == handNode('left')"), "true");

    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrToolHand', 'left')", "=toolHandLeft"), 0);
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "watchParent() == handNode('left')"), "true") << "the Tool Hand does not move the watch";

    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrWristWatch', 'right')", "=right"), 0);
    EXPECT_EQ(EvalLua(L, "tostring(watchParent() == handNode('right')) .. tostring(watchIsShown())"), "truetrue") << "moved in the same update";
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrToolHand', 'right')", "=toolHandRight"), 0);
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "watchParent() == handNode('right')"), "true") << "worn on the Tool Hand's wrist when chosen";

    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrWristWatch', 'LEFT')", "=left"), 0);
    FRAMES(1);
    EXPECT_EQ(EvalLua(L, "watchParent() == handNode('left')"), "true");
    EXPECT_EQ(EvalLua(L, "#StubModel.watchClones"), "1") << "the same watch moved, none was made";
}

TEST_F(CompanionModTest, TheWristWatchSitsOnTheBackOfEachWristFacingOutAndReadingAlongTheArmWithoutAnyScale) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);
    PICK_UP_BOTH_HANDS();

    ASSERT_EQ(RunLuauChunk(L, R"luau(
        local function near(a, b) return math.abs(a - b) < 1e-4 end
        local function sub(a, b) return { a[1] - b[1], a[2] - b[2], a[3] - b[3] } end
        local function dot(a, b) return a[1] * b[1] + a[2] * b[2] + a[3] * b[3] end
        local function cross(a, b) return { a[2] * b[3] - a[3] * b[2], a[3] * b[1] - a[1] * b[3], a[1] * b[2] - a[2] * b[1] } end
        local function check(a, b, what)
            for i = 1, 3 do assert(near(a[i], b[i]), string.format("%s: %.4f %.4f %.4f, expected %.4f %.4f %.4f", what, a[1], a[2], a[3], b[1], b[2], b[3])) end
        end
        local function placement(which, thumbSide, readSign, glovePoint)
            local holder = handNode(which)
            local model = StubModel.model(holder)
            local function gripOfGlove(x, y, z) return { StubModel.pointInAncestor(model, holder, x, y, z) } end
            local function gripOfWatch(x, y, z) return { StubModel.pointInAncestor(StubModel.watch(), holder, x, y, z) } end
            local gloveOrigin = gripOfGlove(0, 0, 0)
            local watchOrigin = gripOfWatch(0, 0, 0)
            check(watchOrigin, gripOfGlove(glovePoint[1], glovePoint[2], glovePoint[3]), which .. " watch origin: on the back of the wrist, over the cuff")
            local x, y, z = sub(gripOfWatch(1, 0, 0), watchOrigin), sub(gripOfWatch(0, 1, 0), watchOrigin), sub(gripOfWatch(0, 0, 1), watchOrigin)
            check(z, sub(gripOfGlove(0, 1, 0), gloveOrigin), which .. " face looks out of the back of the hand")
            check(x, sub(gripOfGlove(0, 0, readSign), gloveOrigin), which .. " text reads along the arm, left to right with the forearm across the chest")
            check(y, sub(gripOfGlove(-thumbSide, 0, 0), gloveOrigin), which .. " top of the text is away from the thumb")
            assert(near(dot(cross(x, y), z), 1), which .. " rotation is proper: the text is not mirrored")
            return watchOrigin
        end
        local left = placement("left", 1, -1, { 0.006, 0.004, 0.064 })
        runCommand("vrWristWatch", "right")
        VRCompanion:update(16)
        local right = placement("right", -1, 1, { -0.006, 0.004, 0.064 })
        assert(near(right[1], -left[1]) and near(right[2], left[2]) and near(right[3], left[3]), "the right placement is the left one mirrored across the grip frame's X plane")
        assert(#StubModel.scaledNodes(StubModel.watch()) == 0, "no node at, above or below the watch has a scale")
        assert(StubModel.setScaleCalls == 0, "nothing was scaled")
    )luau", "=placement"), 0);
}

TEST_F(CompanionModTest, TheWristWatchIsShownAndHiddenExactlyWithItsVirtualHand) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);
    PICK_UP_BOTH_HANDS();
    auto handAndWatch = [&]() { return EvalLua(L, "tostring(handIsShown('left')) .. ' ' .. tostring(watchIsShown())"); };
    ASSERT_EQ(handAndWatch(), "true true");

    struct Case { const char* name; const char* enter; const char* leave; bool pickUpAgain; };
    const Case cases[] = {
        { "a menu", "g_gui.visible = true", "g_gui.visible = false", false },
        { "2D Floating Window Mode", "VRCompanion:set2DViewActive(true)", "VRCompanion:set2DViewActive(false)", false },
        { "Pass-Through Mode", "VRCompanion:setPassThroughMode(true)", "VRCompanion:setPassThroughMode(false)", false },
        { "vrMotionControllers off", "runCommand('vrMotionControllers', 'off')", "runCommand('vrMotionControllers', 'on')", true },
    };
    for (const Case& c : cases) {
        SCOPED_TRACE(c.name);
        ASSERT_EQ(RunLuauChunk(L, c.enter, "=enter"), 0);
        FRAMES(2);
        EXPECT_EQ(handAndWatch(), "false false") << "no watch in " << c.name;
        ASSERT_EQ(RunLuauChunk(L, c.leave, "=leave"), 0);
        FRAMES(2);
        if (c.pickUpAgain) PICK_UP_BOTH_HANDS();
        EXPECT_EQ(handAndWatch(), "true true") << "the watch is back with the hand after " << c.name;
    }

    AdvanceGameTime(3100);
    FRAMES(1);
    EXPECT_EQ(handAndWatch(), "false false") << "set down";
    PICK_UP_BOTH_HANDS();
    EXPECT_EQ(handAndWatch(), "true true");

    headset.SetHandGripPose(kLeft, HandAt(-0.25f, -0.10f, -0.20f), false);
    FRAMES(1);
    EXPECT_EQ(handAndWatch(), "false false") << "grip pose untracked";
    headset.SetHandGripPose(kLeft, HandAt(-0.25f, -0.10f, -0.20f), true);
    FRAMES(1);
    EXPECT_EQ(handAndWatch(), "true true");
}

TEST_F(CompanionModTest, EveryHudStateAndTheHudToggleActionLeaveTheWristWatchAlone) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);
    PICK_UP_BOTH_HANDS();
    ASSERT_EQ(RunLuauChunk(L, "_G.watchBefore = watchNode(); _G.parentBefore = watchParent()", "=remember"), 0);

    for (int state = 0; state <= 2; ++state) {
        SCOPED_TRACE(state);
        ASSERT_EQ(RunLuauChunk(L, "VRCompanion:setHudState(" + std::to_string(state) + ")", "=setHudState"), 0);
        FRAMES(2);
        EXPECT_EQ(EvalLua(L, "tostring(watchIsShown()) .. tostring(watchNode() == watchBefore) .. tostring(watchParent() == parentBefore)"), "truetruetrue");
        EXPECT_EQ(EvalLua(L, "StubWatchText.shown(1)"), "14:35");
    }
    for (int press = 0; press < 3; ++press) {
        ASSERT_EQ(RunLuauChunk(L, "VRCompanion:onHudToggleAction()", "=toggle"), 0);
        FRAMES(2);
        EXPECT_EQ(EvalLua(L, "tostring(watchIsShown()) .. tostring(watchNode() == watchBefore) .. tostring(watchParent() == parentBefore)"), "truetruetrue");
    }
}

TEST_F(CompanionModTest, TheWristWatchWritesTheTimeAgainOnlyWhenTheHourOrTheMinuteChanged) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, "StubScene.cab({})", 9, 5));
    SetGameTime(10000);
    PICK_UP_BOTH_HANDS();
    EXPECT_EQ(EvalLua(L, "StubWatchText.shown(1)"), "09:05") << "24 h, two digits each";
    const std::string writes = EvalLua(L, "StubWatchText.setTextCalls()");
    FRAMES(30);
    EXPECT_EQ(EvalLua(L, "StubWatchText.setTextCalls()"), writes) << "nothing is written while the time stands";

    ASSERT_EQ(RunLuauChunk(L, "StubEnvironment.set(9, 6)", "=nextMinute"), 0);
    FRAMES(1);
    EXPECT_EQ(EvalLua(L, "StubWatchText.shown(1)"), "09:06");
    ASSERT_EQ(RunLuauChunk(L, "StubEnvironment.set(23, 59)", "=lateEvening"), 0);
    FRAMES(1);
    EXPECT_EQ(EvalLua(L, "StubWatchText.shown(1)"), "23:59");
    ASSERT_EQ(RunLuauChunk(L, "StubEnvironment.set(0, 0)", "=midnight"), 0);
    FRAMES(1);
    EXPECT_EQ(EvalLua(L, "StubWatchText.shown(1)"), "00:00");
    EXPECT_EQ(EvalLua(L, "StubWatchText.setTextCalls()"), std::to_string(std::stoi(writes) + 3)) << "one write for each change";
    EXPECT_EQ(EvalLua(L, "StubWatchText.shown(2) .. StubWatchText.shown(3)"), "") << "the other lines stay blank";

    ASSERT_EQ(RunLuauChunk(L, "StubEnvironment.remove()", "=noEnvironment"), 0);
    FRAMES(3);
    EXPECT_EQ(EvalLua(L, "StubWatchText.shown(1)"), "00:00") << "no environment yet: the face keeps what it showed";
}

TEST_F(CompanionModTest, TheWristWatchShowsTheGameTimeScaleBesideTheTimeAndWritesItAgainOnlyWhenItChanged) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, "StubScene.cab({})", 9, 5));
    SetGameTime(10000);
    PICK_UP_BOTH_HANDS();
    ASSERT_EQ(EvalLua(L, "StubWatchText.shown(1)"), "09:05") << "a game that answers no time scale shows the time alone";

    ASSERT_EQ(RunLuauChunk(L, "StubEnvironment.setTimeScale(5)", "=scale5"), 0);
    FRAMES(1);
    EXPECT_EQ(EvalLua(L, "StubWatchText.shown(1)"), "09:05 x5");
    const std::string writes = EvalLua(L, "StubWatchText.setTextCalls()");
    FRAMES(30);
    EXPECT_EQ(EvalLua(L, "StubWatchText.setTextCalls()"), writes) << "nothing is written while the time and its scale stand";

    ASSERT_EQ(RunLuauChunk(L, "StubEnvironment.setTimeScale(120)", "=scale120"), 0);
    FRAMES(1);
    EXPECT_EQ(EvalLua(L, "StubWatchText.shown(1)"), "09:05 x120") << "a three-digit scale fits with room to spare";
    ASSERT_EQ(RunLuauChunk(L, "StubEnvironment.setTimeScale(0.5)", "=scaleHalf"), 0);
    FRAMES(1);
    EXPECT_EQ(EvalLua(L, "StubWatchText.shown(1)"), "09:05 x0.5");
    ASSERT_EQ(RunLuauChunk(L, "StubEnvironment.setTimeScale(1); StubEnvironment.set(9, 6)", "=scale1"), 0);
    FRAMES(1);
    EXPECT_EQ(EvalLua(L, "StubWatchText.shown(1)"), "09:06 x1");
    EXPECT_EQ(EvalLua(L, "StubWatchText.setTextCalls()"), std::to_string(std::stoi(writes) + 3)) << "one write for each change";

    ASSERT_EQ(RunLuauChunk(L, "StubEnvironment.setTimeScale(6000)", "=sleeping"), 0);
    FRAMES(1);
    EXPECT_EQ(EvalLua(L, "StubWatchText.shown(1)"), "09:06 x6000");
    ASSERT_EQ(RunLuauChunk(L, "StubEnvironment.setTimeScale(600000)", "=noRoomForTheSpace"), 0);
    FRAMES(1);
    EXPECT_EQ(EvalLua(L, "StubWatchText.shown(1)"), "09:06x600000") << "a scale too long for the space drops the space";
    ASSERT_EQ(RunLuauChunk(L, "StubEnvironment.setTimeScale(6000000)", "=tooLong"), 0);
    FRAMES(1);
    EXPECT_EQ(EvalLua(L, "StubWatchText.shown(1)"), "09:06") << "a scale that does not fit at all leaves the time alone";

    ASSERT_EQ(RunLuauChunk(L, "StubEnvironment.setTimeScale('raises')", "=raises"), 0);
    FRAMES(3);
    EXPECT_EQ(EvalLua(L, "StubWatchText.shown(1)"), "09:06") << "a raising scale read shows the time alone";
    EXPECT_EQ(CountLogLines("Wrist Watch: reading the time scale raised"), 1);
    ASSERT_EQ(RunLuauChunk(L, "StubEnvironment.setTimeScale(2)", "=back"), 0);
    FRAMES(1);
    EXPECT_EQ(EvalLua(L, "StubWatchText.shown(1)"), "09:06 x2");
}

TEST_F(CompanionModTest, TheWristWatchModelIsLoadedOncePerMapAndDeletedWhenTheMapUnloads) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);
    PICK_UP_BOTH_HANDS();
    ASSERT_EQ(RunLuauChunk(L, "g_gui.visible = true", "=menu"), 0);
    FRAMES(3);
    ASSERT_EQ(RunLuauChunk(L, "g_gui.visible = false", "=closeMenu"), 0);
    FRAMES(3);
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrWristWatch', 'right')", "=right"), 0);
    FRAMES(3);
    EXPECT_EQ(EvalLua(L, "#StubModel.watchLoads"), "1");
    EXPECT_EQ(EvalLua(L, "#StubModel.watchClones"), "1");
    EXPECT_EQ(EvalLua(L, "StubModel.watchLoads[1].filename:find('models/WristWatch.i3d', 1, true) ~= nil"), "true");
    EXPECT_EQ(EvalLua(L, "tostring(StubModel.watchLoads[1].addPhysics)"), "false") << "no physics";
    EXPECT_EQ(EvalLua(L, "StubWatchText.fontRequests[1]"), "DIGIT");
    EXPECT_EQ(EvalLua(L, "StubWatchText.liveLines()"), "3");

    ASSERT_EQ(RunLuauChunk(L, R"luau(
        _G.fileBefore, _G.watchBefore, _G.linesBefore = StubModel.watchLoads[1].root, StubModel.watch(), StubWatchText.liveLines()
        VRCompanion:deleteMap()
    )luau", "=unloadMap"), 0);
    EXPECT_EQ(EvalLua(L, "tostring(StubModel.deleted[fileBefore]) .. tostring(StubModel.deleted[watchBefore])"), "truetrue") << "the file and the clone are gone";
    EXPECT_EQ(EvalLua(L, "StubWatchText.liveLines()"), "0");
    EXPECT_EQ(EvalLua(L, "StubModel.watch() == nil"), "true");

    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:loadMap('y')", "=loadAnotherMap"), 0);
    SetGameTime(20000);
    PICK_UP_BOTH_HANDS();
    EXPECT_EQ(EvalLua(L, "#StubModel.watchLoads"), "2");
    EXPECT_EQ(EvalLua(L, "tostring(watchIsShown()) .. StubWatchText.shown(1)"), "true14:35");
}

TEST_F(CompanionModTest, AMissingWristWatchModelLogsOnceAndLeavesNoWatchWhileTheVirtualHandsWork) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, "StubScene.cab({})", 14, 35, "StubModel.missingFiles = { ['WristWatch.i3d'] = true }"));
    SetGameTime(10000);
    PICK_UP_BOTH_HANDS();
    FRAMES(30);
    EXPECT_EQ(EvalLua(L, "watchNode() == nil"), "true");
    EXPECT_EQ(EvalLua(L, "#StubModel.watchLoads"), "0") << "the engine is not asked to load a file that is not there";
    EXPECT_EQ(EvalLua(L, "handIsShown('left') and handIsShown('right')"), "true") << "the Virtual Hands are unaffected";
    EXPECT_EQ(CountLogLines("[FS25_VR] Wrist Watch:"), 1);
    EXPECT_EQ(CountLogLines("WristWatch.i3d"), 1) << "naming the file";
}

TEST_F(CompanionModTest, AWristWatchModelThatFailsToLoadLogsOnceAndLeavesNoWatchWhileTheVirtualHandsWork) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, "StubScene.cab({})", 14, 35, "StubModel.failFiles = { ['WristWatch.i3d'] = true }"));
    SetGameTime(10000);
    PICK_UP_BOTH_HANDS();
    FRAMES(30);
    EXPECT_EQ(EvalLua(L, "watchNode() == nil"), "true");
    EXPECT_EQ(EvalLua(L, "handIsShown('left') and handIsShown('right')"), "true");
    EXPECT_EQ(CountLogLines("[FS25_VR] Wrist Watch:"), 1);
    EXPECT_EQ(CountLogLines("failed to load"), 1);
}

TEST_F(CompanionModTest, AMissingFontLogsOnceLeavesNoWristWatchAndTheWristWatchAppearsWhenTheFontsHaveLoaded) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, "StubScene.cab({})", 14, 35, "StubWatchText.fontAvailable = false"));
    SetGameTime(10000);
    PICK_UP_BOTH_HANDS();
    FRAMES(30);
    EXPECT_EQ(EvalLua(L, "watchNode() == nil"), "true") << "no watch without a font";
    EXPECT_EQ(EvalLua(L, "handIsShown('left') and handIsShown('right')"), "true");
    EXPECT_EQ(CountLogLines("[FS25_VR] Wrist Watch:"), 1);
    EXPECT_EQ(CountLogLines("DIGIT"), 1) << "naming the font";

    ASSERT_EQ(RunLuauChunk(L, "StubWatchText.fontAvailable = true", "=fontsLoaded"), 0);
    FRAMES(1);
    EXPECT_EQ(EvalLua(L, "tostring(watchIsShown()) .. StubWatchText.shown(1)"), "true14:35");
    EXPECT_EQ(CountLogLines("[FS25_VR] Wrist Watch:"), 1) << "nothing more in the log";
}

TEST_F(CompanionModTest, TheWristWatchComesBackOnTheNewHandWhenTheVirtualHandsAreDeletedAndRebuilt) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);
    PICK_UP_BOTH_HANDS();
    ASSERT_EQ(RunLuauChunk(L, "_G.oldHolder = handNode('left'); delete(oldHolder)", "=deleteHands"), 0);
    FRAMES(1);
    PICK_UP_BOTH_HANDS();
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "tostring(handNode('left') ~= oldHolder) .. tostring(watchParent() == handNode('left')) .. tostring(watchIsShown())"), "truetruetrue");
    EXPECT_EQ(EvalLua(L, "StubWatchText.shown(1)"), "14:35") << "the face is written again";
    EXPECT_EQ(EvalLua(L, "#StubModel.watchLoads"), "1") << "from the model already loaded";
    EXPECT_EQ(EvalLua(L, "StubWatchText.liveLines()"), "3");
}

TEST_F(CompanionModTest, TheWristWatchIsAtTheSamePlaceInBothEyesUnderAlternateFrameRendering) {
    FakeTrackedHeadset headset;
    headset.manager->SetIpd(0.064f);
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, "StubScene.cab({ x = 10, z = 20, yaw = 0.3 })"));
    RegisterTestSetFrameParity(bridge);
    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:setRenderingMode('AFR'); VRBridge.latchPendingRenderingMode()", "=afr"), 0);
    SetGameTime(10000);
    PICK_UP(kLeft, -0.30f, -0.10f, -0.40f, -0.25f, -0.10f, -0.20f);

    ASSERT_EQ(RunLuauChunk(L, "VRBridge.setFrameParity(0)", "=leftEye"), 0);
    FRAMES(2);
    ASSERT_EQ(RunLuauChunk(L, "_G.leftEye = { StubScene.worldPosition(watchNode()) }; _G.leftEyeCamera = { StubScene.worldPosition(getCamera()) }", "=readLeft"), 0);
    ASSERT_EQ(RunLuauChunk(L, "VRBridge.setFrameParity(1)", "=rightEye"), 0);
    FRAMES(2);
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        local right = { StubScene.worldPosition(watchNode()) }
        local camera = { StubScene.worldPosition(getCamera()) }
        assert(watchIsShown() and #leftEye == 3, "shown in both eyes")
        assert(math.abs(camera[1] - leftEyeCamera[1]) + math.abs(camera[3] - leftEyeCamera[3]) > 0.03, "the camera is at the other eye")
        for i = 1, 3 do assert(math.abs(leftEye[i] - right[i]) < 1e-6, "component " .. i .. " differs between the eyes") end
    )luau", "=sameInBothEyes"), 0);
}

TEST_F(CompanionModTest, TheWristWatchIsOnePlacementForBothPassesUnderSequentialDualPassAndRidesWithAFrameRenderedWithoutAnUpdate) {
    FakeTrackedHeadset headset;
    headset.manager->SetIpd(0.064f);
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, "_G.cabScene = StubScene.cab({ x = 10, z = 20, yaw = 0.3 })"));
    RegisterTestSetFrameParity(bridge);
    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:setRenderingMode('DualPass'); VRBridge.latchPendingRenderingMode(); VRBridge.setSubPassIndex(0)", "=sdp"), 0);
    SetGameTime(10000);
    PICK_UP(kLeft, -0.30f, -0.10f, -0.40f, -0.25f, -0.10f, -0.20f);
    FRAMES(2);

    ASSERT_EQ(RunLuauChunk(L, R"luau(
        local seen = {}
        for pass = 0, 1 do
            VRBridge.setSubPassIndex(pass)
            StubScene.updateCamera()
            assert(watchIsShown(), "shown in pass " .. pass)
            seen[pass] = { StubScene.worldPosition(watchNode()) }
        end
        for i = 1, 3 do assert(math.abs(seen[0][i] - seen[1][i]) < 1e-6, "component " .. i .. " differs between the passes") end
        local before = seen[1]
        setTranslation(cabScene.parent, 10.12, 0, 20.05)
        StubScene.updateCamera()
        local after = { StubScene.worldPosition(watchNode()) }
        assert(math.abs(after[1] - before[1] - 0.12) < 1e-3 and math.abs(after[3] - before[3] - 0.05) < 1e-3,
            "the watch moved with the vehicle although no update ran")
    )luau", "=sameInBothPasses"), 0);
}

TEST_F(CompanionModTest, OnFootTheWristWatchShowsTheFarmsMoneyOnItsSecondLineInTheGamesFormatWithoutTheCurrencySymbol) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, "StubScene.onFoot({})", 14, 35, "StubFarm.set(1234567)"));
    SetGameTime(10000);
    PICK_UP_BOTH_HANDS();

    EXPECT_EQ(EvalLua(L, "StubWatchText.shown(1)"), "14:35");
    EXPECT_EQ(EvalLua(L, "StubWatchText.shown(2)"), "1,234,567") << "no decimals, the game's thousands separator";
    EXPECT_EQ(EvalLua(L, "StubWatchText.shown(3)"), "") << "the third line stays blank on foot";

    ASSERT_EQ(RunLuauChunk(L, "StubFarm.setLocale('de'); StubFarm.set(1234568)", "=german"), 0);
    FRAMES(1);
    EXPECT_EQ(EvalLua(L, "StubWatchText.shown(2)"), "1.234.568") << "a German game shows the German separators";
}

TEST_F(CompanionModTest, AnAmountTooLongForTheLineIsShortenedToMillionsWithTwoDecimalsAndAnMInTheGamesDecimalSeparatorAndANegativeBalanceKeepsItsSign) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, "StubScene.onFoot({})", 14, 35, "StubFarm.set(0)"));
    SetGameTime(10000);
    PICK_UP_BOTH_HANDS();

    const auto shown = [&](const char* locale, const char* balance) {
        EXPECT_EQ(RunLuauChunk(L, std::string("StubFarm.setLocale('") + locale + "'); StubFarm.set(" + balance + ")", "=balance"), 0);
        FRAMES(1);
        return EvalLua(L, "StubWatchText.shown(2)");
    };

    EXPECT_EQ(shown("en", "0"), "0");
    EXPECT_EQ(shown("en", "9999999"), "9,999,999") << "nine characters fit";
    EXPECT_EQ(shown("en", "-1234567"), "-1,234,567");
    EXPECT_EQ(shown("en", "123456789"), "123,456,789") << "eleven characters fit";
    EXPECT_EQ(shown("en", "-123456789"), "-123,456,789") << "twelve characters fit, the minus included";
    EXPECT_EQ(shown("en", "1234567890"), "1,234.57M") << "thirteen do not: millions, rounded to two decimals";
    EXPECT_EQ(shown("en", "1250000000"), "1,250.00M");
    EXPECT_EQ(shown("de", "1234567890"), "1.234,57M") << "the decimal separator is the game's";
    EXPECT_EQ(shown("de", "-1234567890"), "-1.234,57M") << "a negative balance keeps its sign when shortened";
    EXPECT_EQ(shown("de", "-1234"), "-1.234");
    EXPECT_EQ(shown("de", "-0.4"), "0") << "a balance that rounds to nothing carries no sign";
    EXPECT_EQ(shown("en", "1234567.6"), "1,234,568") << "whole units";
}

TEST_F(CompanionModTest, TheMoneyLineFollowsTheFarmsMoneyAndIsWrittenOnlyWhenTheAmountChanged) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, "StubScene.onFoot({})", 14, 35, "StubFarm.set(50000)"));
    SetGameTime(10000);
    PICK_UP_BOTH_HANDS();
    EXPECT_EQ(EvalLua(L, "StubWatchText.shown(2)"), "50,000");

    const std::string writes = EvalLua(L, "StubWatchText.setTextCalls()");
    const std::string formats = EvalLua(L, "StubFarm.formatCalls");
    FRAMES(30);
    EXPECT_EQ(EvalLua(L, "StubWatchText.setTextCalls()"), writes) << "nothing is written while the money stands";
    EXPECT_EQ(EvalLua(L, "StubFarm.formatCalls"), formats) << "and no text is built";

    ASSERT_EQ(RunLuauChunk(L, "StubFarm.set(49250)", "=spent"), 0);
    FRAMES(1);
    EXPECT_EQ(EvalLua(L, "StubWatchText.shown(2)"), "49,250");
    EXPECT_EQ(EvalLua(L, "StubWatchText.setTextCalls()"), std::to_string(std::stoi(writes) + 1)) << "one write for the change";
}

TEST_F(CompanionModTest, EnteringAVehicleTakesTheMoneyLineOffTheFaceAndLeavingBringsItBackWithTheCurrentAmount) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, "StubScene.onFoot({})", 14, 35, "StubFarm.set(50000)"));
    SetGameTime(10000);
    PICK_UP_BOTH_HANDS();
    ASSERT_EQ(EvalLua(L, "StubWatchText.shown(2)"), "50,000");

    ASSERT_EQ(RunLuauChunk(L, "StubScene.cab({})", "=enter"), 0);
    FRAMES(1);
    EXPECT_EQ(EvalLua(L, "StubWatchText.shown(1)"), "14:35") << "the time stays";
    EXPECT_EQ(EvalLua(L, "StubWatchText.shown(2)"), "") << "no money line in a vehicle";
    EXPECT_EQ(EvalLua(L, "StubWatchText.shown(3)"), "");

    ASSERT_EQ(RunLuauChunk(L, "StubFarm.set(61000)", "=earned"), 0);
    FRAMES(5);
    EXPECT_EQ(EvalLua(L, "StubWatchText.shown(2)"), "") << "still none while driving";

    ASSERT_EQ(RunLuauChunk(L, "StubScene.onFoot({})", "=leave"), 0);
    FRAMES(1);
    EXPECT_EQ(EvalLua(L, "StubWatchText.shown(2)"), "61,000") << "back on foot with what the farm has now";
}

TEST_F(CompanionModTest, AWatchWithoutAFarmToReadLeavesTheMoneyLineBlankAndRaisesNothing) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, "StubScene.onFoot({})", 14, 35, "StubFarm.set(50000); StubFarm.spectate()"));
    SetGameTime(10000);
    PICK_UP_BOTH_HANDS();
    FRAMES(3);
    EXPECT_EQ(EvalLua(L, "StubWatchText.shown(1)"), "14:35");
    EXPECT_EQ(EvalLua(L, "StubWatchText.shown(2)"), "") << "a spectator has no farm money";

    ASSERT_EQ(RunLuauChunk(L, "StubFarm.farmId = 1; StubFarm.available = false", "=noFarm"), 0);
    FRAMES(3);
    EXPECT_EQ(EvalLua(L, "StubWatchText.shown(2)"), "") << "the farm manager does not know the farm yet";

    ASSERT_EQ(RunLuauChunk(L, "StubFarm.available = true", "=farmKnown"), 0);
    FRAMES(1);
    EXPECT_EQ(EvalLua(L, "StubWatchText.shown(2)"), "50,000");
}

TEST_F(CompanionModTest, NoCurrencySymbolReachesTheWristWatchFaceBecauseNoFontTheGameShipsCanDrawOne) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, "StubScene.onFoot({})", 14, 35, "StubFarm.set(0)"));
    SetGameTime(10000);
    PICK_UP_BOTH_HANDS();

    ASSERT_EQ(RunLuauChunk(L, R"luau(
        local function drawable(text) return text:find("^[%d%.,%-M]*$") ~= nil end
        for _, locale in ipairs({ "en", "de" }) do
            StubFarm.setLocale(locale)
            for _, balance in ipairs({ 5, 48250, 1234567, 98765432, 987654321, 1234567890, -48250, -98765432, -987654321, -1234567890 }) do
                StubFarm.set(balance)
                VRCompanion:updateWristWatch(16.6)
                local text = StubWatchText.shown(2)
                assert(text ~= "" and drawable(text), locale .. " " .. balance .. " shows " .. text)
                assert(#text <= 12, locale .. " " .. balance .. " does not fit: " .. text)
            end
        end
    )luau", "=noSymbol"), 0);
}

TEST_F(CompanionModTest, TheMoneyLineKeepsTheGamesThousandsGroupingWhenItIsASpaceANoBreakSpaceOrANarrowNoBreakSpaceAndStillDropsTheSymbol) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, "StubScene.onFoot({})", 14, 35, "StubFarm.set(0)"));
    SetGameTime(10000);
    PICK_UP_BOTH_HANDS();

    const auto shown = [&](const char* locale, const char* balance) {
        EXPECT_EQ(RunLuauChunk(L, std::string("StubFarm.setLocale('") + locale + "'); StubFarm.set(" + balance + ")", "=balance"), 0);
        FRAMES(1);
        return EvalLua(L, "StubWatchText.shown(2)");
    };

    EXPECT_EQ(shown("fr", "1234567"), "1 234 567") << "a narrow no-break space groups, a plain space is drawn";
    EXPECT_EQ(shown("fr", "-1234567"), "-1 234 567");
    EXPECT_EQ(shown("fr", "1234"), "1 234");
    EXPECT_EQ(shown("fr", "5"), "5");
    EXPECT_EQ(shown("pl", "1234567"), "1 234 567") << "a no-break space groups and a symbol the formatter adds anyway is dropped with the space before it";
    EXPECT_EQ(shown("cs", "1234567"), "1 234 567") << "a plain space groups";
    EXPECT_EQ(shown("fr", "1234567890"), "1 234,57M") << "thirteen characters do not fit: millions, grouped the game's way";
    EXPECT_EQ(shown("cs", "-123456789"), "-123 456 789") << "twelve characters fit";
    EXPECT_EQ(EvalLua(L, "tostring(StubWatchText.shown(2):find('[\\128-\\255]') == nil)"), "true") << "only characters the font can draw";
}

TEST_F(CompanionModTest, ARaisingMoneyReadLeavesTheSecondLineAsItWasAndIsLoggedOnce) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, "StubScene.onFoot({})", 14, 35, "StubFarm.set(50000)"));
    SetGameTime(10000);
    PICK_UP_BOTH_HANDS();
    ASSERT_EQ(EvalLua(L, "StubWatchText.shown(2)"), "50,000");

    ASSERT_EQ(RunLuauChunk(L, "StubFarm.raises.format = true; StubFarm.set(61000)", "=formatRaises"), 0);
    FRAMES(10);
    EXPECT_EQ(EvalLua(L, "StubWatchText.shown(2)"), "50,000") << "the line stays";
    EXPECT_EQ(EvalLua(L, "StubWatchText.shown(1)"), "14:35") << "the time goes on";
    EXPECT_EQ(CountLogLines("Wrist Watch: reading the money raised"), 1);

    ASSERT_EQ(RunLuauChunk(L, "StubFarm.raises.format = nil; StubFarm.raises.balance = true; StubFarm.set(62000)", "=balanceRaises"), 0);
    FRAMES(10);
    EXPECT_EQ(EvalLua(L, "StubWatchText.shown(2)"), "50,000");
    EXPECT_EQ(CountLogLines("Wrist Watch: reading the money raised"), 1) << "one log line for the line, not one for each cause";

    ASSERT_EQ(RunLuauChunk(L, "StubFarm.raises.balance = nil", "=recovered"), 0);
    FRAMES(1);
    EXPECT_EQ(EvalLua(L, "StubWatchText.shown(2)"), "62,000") << "the line catches up when the read stops raising";
    for (const auto& line : s_capturedLogs) EXPECT_EQ(line.find("[Error]"), std::string::npos) << line;
}

TEST_F(CompanionModTest, VrWristWatchOffHidesAndUnlinksTheWatchInTheSameUpdateAndAWristNamedShowsItAgainOnThatWrist) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);
    PICK_UP_BOTH_HANDS();
    ASSERT_EQ(EvalLua(L, "watchIsShown()"), "true") << "a new install has the watch on";
    ASSERT_EQ(RunLuauChunk(L, "_G.watchBefore = watchNode()", "=remember"), 0);

    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrWristWatch', 'off')", "=off"), 0);
    EXPECT_EQ(EvalLua(L, "tostring(watchIsShown()) .. tostring(StubModel.isShown(watchBefore)) .. tostring(watchParent())"), "falsefalse0")
        << "hidden and unlinked at once";
    FRAMES(5);
    EXPECT_EQ(EvalLua(L, "tostring(watchIsShown()) .. tostring(watchParent())"), "false0") << "and it stays so";
    EXPECT_EQ(EvalLua(L, "tostring(handIsShown('left') and handIsShown('right'))"), "true") << "the Virtual Hands are unaffected";

    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrToolHand', 'left')", "=toolHandLeft"), 0);
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "tostring(watchIsShown()) .. tostring(watchParent())"), "false0") << "a Tool Hand swap does not bring it back";

    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrWristWatch', 'right')", "=right"), 0);
    EXPECT_EQ(EvalLua(L, "tostring(watchIsShown()) .. tostring(watchParent() == handNode('right'))"), "truetrue")
        << "back at once, on the wrist named";
    EXPECT_EQ(EvalLua(L, "tostring(watchNode() == watchBefore) .. #StubModel.watchClones .. StubWatchText.shown(1)"), "true114:35")
        << "the same watch, with its face";
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "tostring(watchIsShown()) .. tostring(watchParent() == handNode('right'))"), "truetrue");
}

TEST_F(CompanionModTest, AWristWatchSwitchedOffBeforeTheHandsAppearIsNeverBuiltAndAWristNamedPutsItThere) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrWristWatch', 'off')", "=off"), 0);
    SetGameTime(10000);
    PICK_UP_BOTH_HANDS();
    FRAMES(3);
    EXPECT_EQ(EvalLua(L, "tostring(watchIsShown()) .. #StubModel.watchClones .. StubWatchText.liveLines()"), "false00") << "nothing is built while it is off";

    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrWristWatch', 'right')", "=right"), 0);
    FRAMES(1);
    EXPECT_EQ(EvalLua(L, "tostring(watchParent() == handNode('right')) .. tostring(watchIsShown()) .. StubWatchText.shown(1)"), "truetrue14:35");
}

TEST_F(CompanionModTest, VrWristWatchWithoutAnArgumentReportsItsWristOrOffAndTheTextOfEachLineAndChangesNothing) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, "StubScene.cab({})", 9, 5));
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        _G.shownTexts = {}
        g_currentMission.showBlinkingWarning = function(_, text) table.insert(_G.shownTexts, text) end
    )luau", "=notifications"), 0);
    SetGameTime(10000);
    PICK_UP_BOTH_HANDS();

    const std::string on = EvalLua(L, "runCommand('vrWristWatch')");
    EXPECT_NE(on.find("is on the left wrist"), std::string::npos) << on;
    EXPECT_NE(on.find("09:05"), std::string::npos) << "the first line's text: " << on;
    EXPECT_NE(on.find("vrWristWatch <off|left|right>"), std::string::npos) << "with the usage: " << on;

    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrWristWatch', 'right')", "=right"), 0);
    ASSERT_EQ(RunLuauChunk(L, "StubEnvironment.set(23, 59)", "=clock"), 0);
    FRAMES(1);
    const std::string moved = EvalLua(L, "runCommand('vrWristWatch', 'status')");
    EXPECT_NE(moved.find("is on the right wrist"), std::string::npos) << moved;
    EXPECT_NE(moved.find("23:59"), std::string::npos) << "what the line was last given: " << moved;
    EXPECT_EQ(moved.find("09:05"), std::string::npos) << moved;

    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrWristWatch', 'off')", "=off"), 0);
    ASSERT_EQ(RunLuauChunk(L, "_G.shownTexts = {}", "=forgetNotification"), 0);
    const std::string off = EvalLua(L, "runCommand('vrWristWatch')");
    EXPECT_NE(off.find("is off"), std::string::npos) << off;
    EXPECT_EQ(off.find("wrist."), std::string::npos) << "an off watch names no wrist: " << off;
    EXPECT_EQ(EvalLua(L, "#shownTexts"), "0") << "a report shows no notification";
    EXPECT_EQ(EvalLua(L, "tostring(watchIsShown())"), "false") << "and changes nothing";
    EXPECT_NE(EvalLua(L, "runCommand('vrWristWatch', 'status')").find("is off"), std::string::npos) << "the watch is still off";
}

TEST_F(CompanionModTest, VrWristWatchWithoutAnArgumentReportsTheMoneyLineAndAWatchSwitchedOffWritesNoMoneyLine) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, "StubScene.onFoot({})", 14, 35, "StubFarm.set(50000)"));
    SetGameTime(10000);
    PICK_UP_BOTH_HANDS();

    const std::string report = EvalLua(L, "runCommand('vrWristWatch')");
    EXPECT_NE(report.find("50,000"), std::string::npos) << "the money line is in the report: " << report;

    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrWristWatch', 'off')", "=off"), 0);
    const std::string writes = EvalLua(L, "StubWatchText.setTextCalls()");
    ASSERT_EQ(RunLuauChunk(L, "StubFarm.set(61000)", "=earned"), 0);
    FRAMES(5);
    EXPECT_EQ(EvalLua(L, "StubWatchText.setTextCalls()"), writes) << "an off watch writes no line";
    EXPECT_EQ(EvalLua(L, "StubWatchText.shown(2)"), "50,000");
}

TEST_F(CompanionModTest, VrWristWatchRefusesAnInvalidArgumentWithTheUsageAndChangesNothingSavesNothingAndShowsNothing) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        _G.shownTexts = {}
        g_currentMission.showBlinkingWarning = function(_, text) table.insert(_G.shownTexts, text) end
        _G.savedXml['vrSettings.wristWatch'] = nil
    )luau", "=notifications"), 0);
    SetGameTime(10000);
    PICK_UP_BOTH_HANDS();

    for (const char* argument : { "perhaps", "2", "on", "lefty" }) {
        SCOPED_TRACE(argument);
        EXPECT_EQ(EvalLua(L, std::string("runCommand('vrWristWatch', '") + argument + "')"), "Usage: vrWristWatch <off|left|right>");
    }
    EXPECT_EQ(EvalLua(L, "#shownTexts"), "0");
    EXPECT_EQ(EvalLua(L, "tostring(watchIsShown())"), "true");
    EXPECT_NE(EvalLua(L, "runCommand('vrWristWatch')").find("is on the left wrist"), std::string::npos);
    EXPECT_EQ(EvalLua(L, "tostring(savedXml['vrSettings.wristWatch'])"), "nil");
}

TEST_F(CompanionModTest, VrWristWatchShowsOneNotificationForEachChangeAndSavesTheSetting) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        _G.shownTexts = {}
        g_currentMission.showBlinkingWarning = function(_, text) table.insert(_G.shownTexts, text) end
        _G.reply = runCommand('vrWristWatch', 'off')
    )luau", "=off"), 0);
    EXPECT_EQ(EvalLua(L, "#shownTexts"), "1");
    EXPECT_NE(EvalLua(L, "shownTexts[1]").find("Wrist Watch"), std::string::npos);
    EXPECT_EQ(EvalLua(L, "tostring(savedXml['vrSettings.wristWatch'])"), "off");
    EXPECT_NE(EvalLua(L, "reply").find("off"), std::string::npos);

    ASSERT_EQ(RunLuauChunk(L, "_G.reply = runCommand('vrWristWatch', 'right')", "=right"), 0);
    EXPECT_EQ(EvalLua(L, "#shownTexts"), "2");
    EXPECT_EQ(EvalLua(L, "tostring(savedXml['vrSettings.wristWatch'])"), "right");
    EXPECT_EQ(EvalLua(L, "reply"), "Wrist Watch set to: right (Saved)");
}
