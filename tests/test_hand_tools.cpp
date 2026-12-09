#include "hand_tools_test_support.h"
#include "input/virtual_gamepad.h"
#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

namespace {

using namespace hand_tools_test;

constexpr const char* kPlacementHelpers = R"luau(
    function _G.isWhereTheGamePutsIt(tool)
        if getParent(tool.rootNode) ~= foot.cam.pitchNode then return false end
        local x, y, z = getTranslation(tool.rootNode)
        local p = StubHandTool.CAMERA_PLACEMENT
        return math.abs(x - p.x) < 1e-6 and math.abs(y - p.y) < 1e-6 and math.abs(z - p.z) < 1e-6
    end
    function _G.isInTheHand(tool, which) return isBelow(tool.rootNode, handHolder(which)) end
)luau";

}

#define LANCE_IN_THE_RIGHT_HAND() \
    FakeTrackedHeadset headset; \
    headset.SetHeadPose(HandAt(0.0f, 0.0f, 0.0f)); \
    fs25vr::VRBridge bridge(headset.manager, nullptr); \
    ASSERT_NO_FATAL_FAILURE(StartHandToolsMod(L, bridge)); \
    ASSERT_EQ(RunLuauChunk(L, kPlacementHelpers, "=placementHelpers"), 0); \
    SetGameTime(10000); \
    ASSERT_EQ(RunLuauChunk(L, hand_tools_test::kHoldLance, "=holdLance"), 0); \
    PICK_UP(kRight, 0.25f, -0.10f, -0.30f); \
    FRAMES(1); \
    ASSERT_EQ(EvalLua(L, "isInTheHand(lance, 'right')"), "true") << EvalLua(L, "VRCompanion:getHandToolsDiagnostics()")

TEST_F(CompanionModTest, TheLanceHeldOnFootHangsBelowTheRightVirtualHandAndFollowsItAcrossFrames) {
    FakeTrackedHeadset headset;
    headset.SetHeadPose(HandAt(0.0f, 0.0f, 0.0f));
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartHandToolsMod(L, bridge));
    SetGameTime(10000);
    ASSERT_NO_FATAL_FAILURE(HoldLance(L));

    PICK_UP(kRight, 0.25f, -0.10f, -0.30f);
    FRAMES(1);

    EXPECT_EQ(EvalLua(L, "isBelow(lance.rootNode, handHolder('right'))"), "true")
        << "the lance's root is linked below the right Virtual Hand: " << EvalLua(L, "VRCompanion:getHandToolsDiagnostics()");
    ASSERT_EQ(RunLuauChunk(L, "_G.before = { offsetInHolder(lance.rootNode, 'right') }; _G.handBefore = { getWorldTranslation(handHolder('right')) }", "=before"), 0);

    MOVE_HAND(kRight, 0.55f, 0.10f, -0.45f);
    FRAMES(1);

    EXPECT_EQ(RunLuauChunk(L, R"luau(
        local hx, hy, hz = getWorldTranslation(handHolder('right'))
        local moved = math.sqrt((hx - handBefore[1]) ^ 2 + (hy - handBefore[2]) ^ 2 + (hz - handBefore[3]) ^ 2)
        assert(moved > 0.3, "the hand moved " .. moved)
        local x, y, z = offsetInHolder(lance.rootNode, 'right')
        assert(math.abs(x - before[1]) < 1e-4 and math.abs(y - before[2]) < 1e-4 and math.abs(z - before[3]) < 1e-4,
            "the lance stayed where it was in the hand")
    )luau", "=follows"), 0);
}

TEST_F(CompanionModTest, TheVirtualHandHoldingTheLanceIsClosedAroundTheHandleAndItsIndexFingerStillFollowsTheTrigger) {
    FakeTrackedHeadset headset;
    headset.SetHeadPose(HandAt(0.0f, 0.0f, 0.0f));
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartHandToolsMod(L, bridge));
    SetGameTime(10000);
    PICK_UP(kRight, 0.25f, -0.10f, -0.30f);

    headset.SetHandInputs(kRight, Squeeze(0.0f, 1.0f));
    FRAMES(1);
    ASSERT_EQ(RunLuauChunk(L, "_G.fullGrip = fingerCurl('right', 'middle'); _G.fullGripRing = fingerCurl('right', 'ring'); _G.fullGripLittle = fingerCurl('right', 'little')", "=gripReference"), 0);
    headset.SetHandInputs(kRight, Squeeze(1.0f, 0.0f));
    FRAMES(1);
    ASSERT_EQ(RunLuauChunk(L, "_G.fullTrigger = fingerCurl('right', 'index')", "=triggerReference"), 0);

    ASSERT_NO_FATAL_FAILURE(HoldLance(L));
    headset.SetHandInputs(kRight, Squeeze(0.0f, 0.0f));
    FRAMES(2);
    EXPECT_EQ(RunLuauChunk(L, R"luau(
        assert(isBelow(lance.rootNode, handHolder('right')), "the lance is in the hand")
        for segment = 1, 3 do assert(fullGrip[segment] > 0.3, "the reference grip curls the finger") end
        for _, pair in ipairs({ { 'middle', fullGrip }, { 'ring', fullGripRing }, { 'little', fullGripLittle } }) do
            local curl = fingerCurl('right', pair[1])
            for segment = 1, 3 do
                assert(math.abs(curl[segment] - pair[2][segment]) < 1e-3,
                    pair[1] .. segment .. " is closed around the handle: " .. curl[segment] .. " against " .. pair[2][segment])
            end
        end
        local index = fingerCurl('right', 'index')
        for segment = 1, 3 do assert(math.abs(index[segment]) < 1e-3, "the index finger is open with the trigger released") end
    )luau", "=closedOnTheHandle"), 0);

    headset.SetHandInputs(kRight, Squeeze(0.5f, 0.0f));
    FRAMES(1);
    EXPECT_EQ(RunLuauChunk(L, R"luau(
        local index = fingerCurl('right', 'index')
        for segment = 1, 3 do
            assert(math.abs(index[segment] - fullTrigger[segment] * 0.5) < 1e-3, "the index finger follows the trigger: half pulled")
        end
    )luau", "=indexOnTheTrigger"), 0);
}

TEST_F(CompanionModTest, TheLanceIsWhereTheGamePutsItWhileTheToolHandIsSetDownOrUntrackedAndBackInTheHandWhenItIsUsedAgain) {
    LANCE_IN_THE_RIGHT_HAND();
    auto inTheHand = [&]() { return EvalLua(L, "isInTheHand(lance, 'right')"); };
    auto whereTheGamePutsIt = [&]() { return EvalLua(L, "isWhereTheGamePutsIt(lance)"); };

    AdvanceGameTime(3100);
    FRAMES(1);
    EXPECT_EQ(whereTheGamePutsIt(), "true") << "set down: the game's own attachToolToCamera put the lance in front of the view";
    EXPECT_EQ(inTheHand(), "false");
    PICK_UP(kRight, 0.25f, -0.10f, -0.30f);
    EXPECT_EQ(inTheHand(), "true") << "picked up again: the lance is back in the hand";
    EXPECT_EQ(whereTheGamePutsIt(), "false");

    headset.SetHandTracked(kRight, false);
    FRAMES(1);
    EXPECT_EQ(whereTheGamePutsIt(), "true") << "untracked: the lance is where the game puts it";
    headset.SetHandTracked(kRight, true);
    FRAMES(1);
    EXPECT_EQ(inTheHand(), "true") << "tracked again: back in the hand";

    headset.SetHandGripPose(kRight, HandAt(0.25f, -0.10f, -0.30f), false);
    FRAMES(1);
    EXPECT_EQ(whereTheGamePutsIt(), "true");
    headset.SetHandGripPose(kRight, HandAt(0.25f, -0.10f, -0.30f), true);
    FRAMES(1);
    EXPECT_EQ(inTheHand(), "true");
}

TEST_F(CompanionModTest, AnUnsupportedHandToolIsPlacedExactlyAsTheGamePlacesItAndTheVirtualHandIsEmpty) {
    FakeTrackedHeadset headset;
    headset.SetHeadPose(HandAt(0.0f, 0.0f, 0.0f));
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartHandToolsMod(L, bridge));
    ASSERT_EQ(RunLuauChunk(L, kPlacementHelpers, "=placementHelpers"), 0);
    SetGameTime(10000);
    ASSERT_NO_FATAL_FAILURE(HoldOtherModTool(L));
    PICK_UP(kRight, 0.25f, -0.10f, -0.30f);
    FRAMES(2);

    EXPECT_EQ(EvalLua(L, "isWhereTheGamePutsIt(otherTool)"), "true") << "the other mod's tool is in front of the view";
    EXPECT_EQ(EvalLua(L, "isInTheHand(otherTool, 'right')"), "false");
    EXPECT_EQ(EvalLua(L, "shown('right')"), "true") << "the Virtual Hand is there as ever";
    EXPECT_EQ(EvalLua(L, "VRCompanion:isHandHoldingHandTool(1)"), "false");

    ASSERT_EQ(RunLuauChunk(L, "_G.openMiddle = fingerCurl('right', 'middle')", "=openHand"), 0);
    for (int segment = 1; segment <= 3; ++segment) {
        EXPECT_NEAR(Number(L, "openMiddle[" + std::to_string(segment) + "]"), 0.0, 1e-3) << "the middle finger is open";
    }
    headset.SetHandInputs(kRight, Squeeze(0.0f, 1.0f));
    FRAMES(1);
    EXPECT_GT(Number(L, "fingerCurl('right', 'middle')[1]"), 0.3) << "and follows the grip as in an empty hand";
}

TEST_F(CompanionModTest, SwitchingFromTheLanceToAnUnsupportedToolAndBackMovesTheLanceOutOfTheHandAndIntoItAgain) {
    LANCE_IN_THE_RIGHT_HAND();
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.drop(lance); _G.otherTool = StubHandTool.otherModTool(foot.player); StubHandTool.hold(otherTool)", "=switchToOtherModTool"), 0);
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "isWhereTheGamePutsIt(otherTool)"), "true");
    EXPECT_EQ(EvalLua(L, "isInTheHand(lance, 'right')"), "false") << "the lance put away is not in the hand";
    EXPECT_EQ(EvalLua(L, "VRCompanion:isHandHoldingHandTool(1)"), "false");

    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.drop(otherTool); StubHandTool.hold(lance)", "=switchBack"), 0);
    FRAMES(1);
    EXPECT_EQ(EvalLua(L, "isInTheHand(lance, 'right')"), "true") << "the lance taken again goes into the hand";
    EXPECT_EQ(EvalLua(L, "VRCompanion:isHandHoldingHandTool(1)"), "true");
}

constexpr const char* kRemotePlayerHelpers = R"luau(
    -- another player of the session: not the local one, with a camera of their own, holding a lance in the game's way
    function _G.holdRemoteLance()
        local pitch = StubScene.newNode("remotePitch", 0, 4, 1.7, 4)
        local remote = setmetatable({ isOwner = false, camera = { isFirstPerson = true, pitchNode = pitch } }, { __index = _G.Player })
        _G.remoteLance = StubHandTool.makeTool(remote, "remoteLance", "spec_highPressureWasherLance")
        local spec = remoteLance.spec_highPressureWasherLance
        spec.raycastNode = StubScene.newNode("remoteNozzle", remoteLance.rootNode, 0, 0, 0.5)
        remoteLance.isHeld = true
        remoteLance.carryingPlayer = remote
        remoteLance:attachTool()
    end
    function _G.remoteLanceIsWhereTheGamePutsIt()
        local p = StubHandTool.CAMERA_PLACEMENT
        local x, y, z = getTranslation(remoteLance.rootNode)
        return getParent(remoteLance.rootNode) == remoteLance.carryingPlayer.camera.pitchNode
            and math.abs(x - p.x) < 1e-6 and math.abs(y - p.y) < 1e-6 and math.abs(z - p.z) < 1e-6
    end
)luau";

TEST_F(CompanionModTest, AnotherPlayersLanceIsNeverTakenIntoTheToolHandAndStaysWhereTheGamePutsIt) {
    FakeTrackedHeadset headset;
    headset.SetHeadPose(HandAt(0.0f, 0.0f, 0.0f));
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartHandToolsMod(L, bridge));
    ASSERT_EQ(RunLuauChunk(L, kRemotePlayerHelpers, "=remotePlayerHelpers"), 0);
    SetGameTime(10000);
    PICK_UP(kRight, 0.25f, -0.10f, -0.30f);
    ASSERT_EQ(RunLuauChunk(L, "holdRemoteLance()", "=holdRemoteLance"), 0);
    FRAMES(2);

    EXPECT_EQ(EvalLua(L, "remoteLanceIsWhereTheGamePutsIt()"), "true");
    EXPECT_EQ(EvalLua(L, "isBelow(remoteLance.rootNode, handHolder('right'))"), "false");
    EXPECT_EQ(EvalLua(L, "VRCompanion:isHandHoldingHandTool(1)"), "false");

    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(3);
    EXPECT_EQ(EvalLua(L, "#StubHandTool.useCalls"), "0") << "the Tool Hand's trigger does not use another player's lance";
}

TEST_F(CompanionModTest, AnotherPlayersToolAttachedWhileTheLocalPlayerHoldsTheLanceLeavesTheLocalLanceInTheHand) {
    LANCE_IN_THE_RIGHT_HAND();
    ASSERT_EQ(RunLuauChunk(L, kRemotePlayerHelpers, "=remotePlayerHelpers"), 0);
    ASSERT_EQ(RunLuauChunk(L, "holdRemoteLance()", "=holdRemoteLance"), 0);
    FRAMES(3);

    EXPECT_EQ(EvalLua(L, "remoteLanceIsWhereTheGamePutsIt()"), "true") << "the other player's lance is the game's";
    EXPECT_EQ(EvalLua(L, "isInTheHand(lance, 'right')"), "true") << "and ours stays in the Tool Hand";
    EXPECT_EQ(EvalLua(L, "VRCompanion:isHandHoldingHandTool(1)"), "true");

    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(3);
    EXPECT_EQ(EvalLua(L, "lance.spec_highPressureWasherLance.isActivated"), "true") << "the trigger washes with our lance";
    EXPECT_EQ(EvalLua(L, "remoteLance.spec_highPressureWasherLance.isActivated"), "nil") << "and not with theirs";
    EXPECT_EQ(RunLuauChunk(L, R"luau(
        assert(#StubHandTool.useCalls > 0)
        for _, call in ipairs(StubHandTool.useCalls) do assert(call.self == lance, "a use of " .. tostring(call.tool)) end
    )luau", "=onlyOurLance"), 0);
}

TEST_F(CompanionModTest, InThirdPersonTheLanceIsInTheGamesPlayerHandAndBackInTheToolHandInFirstPerson) {
    LANCE_IN_THE_RIGHT_HAND();

    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.thirdPerson(foot.player, true)", "=thirdPerson"), 0);
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "getParent(lance.rootNode) == foot.player.handNode"), "true") << "in the game's third person hand";
    EXPECT_EQ(EvalLua(L, "isInTheHand(lance, 'right')"), "false");

    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.thirdPerson(foot.player, false)", "=firstPerson"), 0);
    FRAMES(1);
    EXPECT_EQ(EvalLua(L, "isInTheHand(lance, 'right')"), "true");
}

TEST_F(CompanionModTest, WhileAMenuIsOpenTheLanceIsWhereTheGamePutsItAndBackInTheHandWhenItCloses) {
    LANCE_IN_THE_RIGHT_HAND();

    ASSERT_EQ(RunLuauChunk(L, "g_gui.visible = true", "=menu"), 0);
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "isWhereTheGamePutsIt(lance)"), "true");

    ASSERT_EQ(RunLuauChunk(L, "g_gui.visible = false", "=closeMenu"), 0);
    FRAMES(1);
    EXPECT_EQ(EvalLua(L, "isInTheHand(lance, 'right')"), "true");
}

TEST_F(CompanionModTest, SwitchingVrHandToolsOffMovesTheLanceOutOfTheHandAtOnceAndOnAgainPutsItBack) {
    LANCE_IN_THE_RIGHT_HAND();

    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrHandTools', 'off')", "=off"), 0);
    EXPECT_EQ(EvalLua(L, "isWhereTheGamePutsIt(lance)"), "true") << "off: the lance is where the game puts it";
    FRAMES(3);
    EXPECT_EQ(EvalLua(L, "isWhereTheGamePutsIt(lance)"), "true") << "and stays there however the hand moves";

    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.drop(lance); StubHandTool.hold(lance)", "=takeAgain"), 0);
    EXPECT_EQ(EvalLua(L, "isWhereTheGamePutsIt(lance)"), "true");

    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrHandTools', 'on')", "=on"), 0);
    EXPECT_EQ(EvalLua(L, "isInTheHand(lance, 'right')"), "true") << "on again: back in the hand";
}

TEST_F(CompanionModTest, WithMotionControllersOffTheLanceIsWhereTheGamePutsItAndComesBackWhenTheyAreOnAgain) {
    LANCE_IN_THE_RIGHT_HAND();

    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrMotionControllers', 'off')", "=off"), 0);
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "isWhereTheGamePutsIt(lance)"), "true");
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.drop(lance); StubHandTool.hold(lance)", "=takeAgain"), 0);
    EXPECT_EQ(EvalLua(L, "isWhereTheGamePutsIt(lance)"), "true") << "taken with Motion Controllers off: the game's placement";

    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrMotionControllers', 'on')", "=on"), 0);
    PICK_UP(kRight, 0.25f, -0.10f, -0.30f);
    EXPECT_EQ(EvalLua(L, "isInTheHand(lance, 'right')"), "true");
}

TEST_F(CompanionModTest, WhenTheInjectorOffersNoHandStatesTheLanceGoesBackToWhereTheGamePutsIt) {
    LANCE_IN_THE_RIGHT_HAND();

    ASSERT_EQ(RunLuauChunk(L, "VRBridge.getHandState = nil", "=noHandStates"), 0);
    FRAMES(2);

    EXPECT_EQ(EvalLua(L, "isWhereTheGamePutsIt(lance)"), "true");
}

#define HAND_TOOLS_GIVE_UP_WHEN_ATTACH_TO_CAMERA_IS(gameVariant) \
    do { \
        FakeTrackedHeadset headset; \
        headset.SetHeadPose(HandAt(0.0f, 0.0f, 0.0f)); \
        fs25vr::VRBridge bridge(headset.manager, nullptr); \
        StartOptions options; \
        options.variant = (gameVariant); \
        ASSERT_NO_FATAL_FAILURE(StartHandToolsMod(L, bridge, options)); \
        ASSERT_EQ(RunLuauChunk(L, kPlacementHelpers, "=placementHelpers"), 0); \
        SetGameTime(10000); \
        ASSERT_EQ(RunLuauChunk(L, hand_tools_test::kHoldLance, "=holdLance"), 0); \
        \
        PICK_UP(kRight, 0.25f, -0.10f, -0.30f); \
        FRAMES(3); \
        \
        EXPECT_EQ(EvalLua(L, "isWhereTheGamePutsIt(lance)"), "true") << "the game's Hand Tool works unchanged"; \
        EXPECT_EQ(EvalLua(L, "isInTheHand(lance, 'right')"), "false"); \
        EXPECT_EQ(CountLogLines("[Warning] Hand Tools"), 1) << "one warning says why"; \
        ASSERT_EQ(RunLuauChunk(L, "StubHandTool.drop(lance); StubHandTool.hold(lance)", "=takeAgain"), 0); \
        PICK_UP(kRight, 0.30f, -0.10f, -0.30f); \
        FRAMES(3); \
        EXPECT_EQ(CountLogLines("[Warning] Hand Tools"), 1) << "and it is not repeated"; \
        EXPECT_EQ(EvalLua(L, "isWhereTheGamePutsIt(lance)"), "true"); \
        EXPECT_NE(EvalLua(L, "VRCompanion:getHandToolsDiagnostics()").find("attachToolToCamera wrap: gave up"), std::string::npos) \
            << EvalLua(L, "VRCompanion:getHandToolsDiagnostics()"); \
    } while (0)

TEST_F(CompanionModTest, WithAttachToolToCameraMissingTheGamesHandToolsWorkUnchangedAndTheLogHasOneWarning) {
    HAND_TOOLS_GIVE_UP_WHEN_ATTACH_TO_CAMERA_IS("missing");
    EXPECT_EQ(EvalLua(L, "HandTool.attachToolToCamera"), "nil") << "the class is as the game made it";
}

TEST_F(CompanionModTest, WithAttachToolToCameraReshapedTheGamesHandToolsWorkUnchangedAndTheLogHasOneWarning) {
    HAND_TOOLS_GIVE_UP_WHEN_ATTACH_TO_CAMERA_IS("reshaped");
    EXPECT_EQ(EvalLua(L, "HandTool.attachToolToCamera == StubHandTool.originalAttachToolToCamera"), "true")
        << "the class function was never wrapped";
}

TEST_F(CompanionModTest, UnloadingTheMapPutsTheLanceBackAndTakesTheWrapOffTheClass) {
    LANCE_IN_THE_RIGHT_HAND();
    ASSERT_EQ(EvalLua(L, "HandTool.attachToolToCamera == StubHandTool.originalAttachToolToCamera"), "false") << "wrapped while the map is loaded";

    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:deleteMap()", "=deleteMap"), 0);

    EXPECT_EQ(EvalLua(L, "HandTool.attachToolToCamera == StubHandTool.originalAttachToolToCamera"), "true") << "the class has its own function back";
    EXPECT_EQ(EvalLua(L, "isWhereTheGamePutsIt(lance)"), "true") << "and the lance is not left hanging below a Virtual Hand that is deleted";
    EXPECT_EQ(EvalLua(L, "registeredCommands['vrHandTools']"), "nil");
    EXPECT_EQ(EvalLua(L, "registeredCommands['vrHandToolsDiagnostics']"), "nil");
}

TEST_F(CompanionModTest, AnotherModsLaterWrapOfAttachToolToCameraIsNeverUndone) {
    LANCE_IN_THE_RIGHT_HAND();
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        local inner = HandTool.attachToolToCamera
        _G.theirCalls = 0
        _G.theirWrap = function(...) _G.theirCalls = _G.theirCalls + 1 return inner(...) end
        HandTool.attachToolToCamera = _G.theirWrap
    )luau", "=anotherModWraps"), 0);

    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:deleteMap()", "=deleteMap"), 0);

    EXPECT_EQ(EvalLua(L, "HandTool.attachToolToCamera == theirWrap"), "true") << "the other mod's wrap is still the class function";
}

TEST_F(CompanionModTest, TheHandToolWrapIsInstalledAgainWhenTheNextMapLoads) {
    LANCE_IN_THE_RIGHT_HAND();
    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:deleteMap(); VRCompanion:loadMap('y')", "=reloadMap"), 0);
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.drop(lance); StubHandTool.hold(lance)", "=takeAgain"), 0);
    PICK_UP(kRight, 0.30f, -0.10f, -0.30f);
    FRAMES(1);

    EXPECT_EQ(EvalLua(L, "isInTheHand(lance, 'right')"), "true") << EvalLua(L, "VRCompanion:getHandToolsDiagnostics()");
}

TEST_F(CompanionModTest, VrHandToolsDiagnosticsLogsTheToolHandTheHeldHandToolWhetherItIsInTheHandAndWhereTheLookRayStarts) {
    LANCE_IN_THE_RIGHT_HAND();
    s_capturedLogs.clear();

    const std::string reply = EvalLua(L, "runCommand('vrHandToolsDiagnostics')");

    for (const char* expected : { "Hand Tools: on", "Tool Hand: right", "held Hand Tool: lance (supported)", "in the Tool Hand: yes",
                                  "look ray starts at (", "attachToolToCamera wrap: installed" }) {
        EXPECT_NE(reply.find(expected), std::string::npos) << "missing from the reply: " << expected << "\n" << reply;
        EXPECT_EQ(CountLogLines(std::string("[FS25_VR] ") + expected), 1) << "and from the log: " << expected;
    }

    AdvanceGameTime(3100);
    FRAMES(1);
    const std::string setDown = EvalLua(L, "runCommand('vrHandToolsDiagnostics')");
    EXPECT_NE(setDown.find("in the Tool Hand: no (the Tool Hand is not in use)"), std::string::npos) << setDown;

    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.drop(lance); _G.otherTool = StubHandTool.otherModTool(foot.player); StubHandTool.hold(otherTool)", "=otherTool"), 0);
    PICK_UP(kRight, 0.25f, -0.10f, -0.30f);
    const std::string unsupported = EvalLua(L, "runCommand('vrHandToolsDiagnostics')");
    EXPECT_NE(unsupported.find("held Hand Tool: unsupported"), std::string::npos) << unsupported;
    EXPECT_NE(unsupported.find("in the Tool Hand: no (the Hand Tool is not supported)"), std::string::npos) << unsupported;

    EXPECT_NE(EvalLua(L, "runCommand('vrPointerDiagnostics')").find("Tool Hand: right"), std::string::npos);
}

TEST_F(CompanionModTest, VrHandToolsWithoutAnArgumentSaysWhetherItIsOnAndAWrongArgumentSaysHowToUseIt) {
    LANCE_IN_THE_RIGHT_HAND();
    EXPECT_NE(EvalLua(L, "runCommand('vrHandTools')").find("Hand Tools are on"), std::string::npos);
    EXPECT_NE(EvalLua(L, "runCommand('vrHandTools', 'sideways')").find("Usage: vrHandTools"), std::string::npos);
    EXPECT_EQ(EvalLua(L, "isInTheHand(lance, 'right')"), "true") << "a wrong argument changes nothing";
}

TEST_F(CompanionModTest, VrHandToolsIsSavedAcrossSessions) {
    StartOptions saving;
    const std::string xmlStubs = StubChunk("xml_settings");
    saving.extraStubs = xmlStubs.c_str();
    std::string saved;
    {
        FakeTrackedHeadset headset;
        fs25vr::VRBridge bridge(headset.manager, nullptr);
        ASSERT_NO_FATAL_FAILURE(StartHandToolsMod(L, bridge, saving));
        EXPECT_EQ(EvalLua(L, "VRCompanion.handToolsEnabled"), "true") << "on by default";
        ASSERT_EQ(RunLuauChunk(L, "runCommand('vrHandTools', 'off')", "=off"), 0);
        saved = EvalLua(L, "savedXml['vrSettings.handTools']");
    }
    ASSERT_EQ(saved, "false") << "the setting is written to the settings file";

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
    ASSERT_EQ(RunLuauChunk(L, StubChunk("xml_settings"), "=xmlStubs"), 0);
    ASSERT_EQ(RunLuauChunk(L, "savedXml['vrSettings.handTools'] = false; VRCompanion:loadMap('x')", "=loadMapAgain"), 0);
    EXPECT_EQ(EvalLua(L, "VRCompanion.handToolsEnabled"), "false");

    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrHandTools', 'on')", "=on"), 0);
    EXPECT_EQ(EvalLua(L, "savedXml['vrSettings.handTools']"), "true");
}

TEST_F(CompanionModTest, ALeftMotionControllerPickedUpDoesNotTakeTheLance) {
    FakeTrackedHeadset headset;
    headset.SetHeadPose(HandAt(0.0f, 0.0f, 0.0f));
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartHandToolsMod(L, bridge));
    ASSERT_EQ(RunLuauChunk(L, kPlacementHelpers, "=placementHelpers"), 0);
    SetGameTime(10000);
    ASSERT_NO_FATAL_FAILURE(HoldLance(L));

    PICK_UP(kLeft, -0.25f, -0.10f, -0.30f);
    FRAMES(1);

    EXPECT_EQ(EvalLua(L, "isWhereTheGamePutsIt(lance)"), "true");
    EXPECT_EQ(EvalLua(L, "isInTheHand(lance, 'left')"), "false");
}

TEST_F(CompanionModTest, TheLanceInTheHandIsCarriedAlongByAFrameRenderedWithoutAnUpdateAfterThePlayerMoved) {
    FakeTrackedHeadset headset;
    headset.SetHeadPose(HandAt(0.0f, 0.0f, 0.0f));
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartHandToolsMod(L, bridge));
    SetGameTime(10000);
    ASSERT_NO_FATAL_FAILURE(HoldLance(L));
    PICK_UP(kRight, 0.25f, -0.10f, -0.30f);
    FRAMES(2);
    ASSERT_EQ(EvalLua(L, "isBelow(lance.rootNode, handHolder('right'))"), "true");
    ASSERT_EQ(RunLuauChunk(L, "_G.before = { getWorldTranslation(lance.rootNode) }", "=before"), 0);

    ASSERT_EQ(RunLuauChunk(L, "setTranslation(foot.parent, 0.12, 0, 0.05); StubScene.updateCamera()", "=moveWithoutUpdate"), 0);

    EXPECT_EQ(RunLuauChunk(L, R"luau(
        local x, y, z = getWorldTranslation(lance.rootNode)
        assert(math.abs(x - before[1] - 0.12) < 1e-3 and math.abs(y - before[2]) < 1e-3 and math.abs(z - before[3] - 0.05) < 1e-3,
            string.format("the lance moved by %.3f %.3f %.3f", x - before[1], y - before[2], z - before[3]))
    )luau", "=carriedAlong"), 0);
}

namespace {

class VirtualGamepadHandToolsTriggerTest : public CompanionModTest {
protected:
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge{ headset.manager, nullptr };

    void Start() {
        headset.SetHeadPose(HandAt(0.0f, 0.0f, 0.0f));
        ASSERT_NO_FATAL_FAILURE(StartHandToolsMod(L, bridge));
        ASSERT_EQ(RunLuauChunk(L, "runCommand('vrVirtualGamepad', 'on')", "=padOn"), 0);
        SetGameTime(10000);
    }

    void StartWithLanceInTheRightHand() {
        ASSERT_NO_FATAL_FAILURE(Start());
        ASSERT_NO_FATAL_FAILURE(HoldLance(L));
        PICK_UP(kRight, 0.25f, -0.10f, -0.30f);
        FRAMES(1);
        ASSERT_EQ(EvalLua(L, "VRCompanion:isHandHoldingHandTool(1)"), "true") << EvalLua(L, "VRCompanion:getHandToolsDiagnostics()");
    }

    XINPUT_GAMEPAD Pad() {
        XINPUT_STATE state{};
        EXPECT_EQ(bridge.GetVirtualGamepad().GetState(3, &state), static_cast<DWORD>(ERROR_SUCCESS));
        return state.Gamepad;
    }

    int UseCalls() { return static_cast<int>(Number(L, "#StubHandTool.useCalls")); }
    double LastUseValue() { return Number(L, "StubHandTool.useCalls[#StubHandTool.useCalls].value"); }
    bool Spraying() { return EvalLua(L, "lance.spec_highPressureWasherLance.isActivated") == "true"; }
    void ForgetUseCalls() { ASSERT_EQ(RunLuauChunk(L, "StubHandTool.useCalls = {}", "=forgetUseCalls"), 0); }
    std::string PointerHand() { return EvalLua(L, "VRCompanion:getPointerHand()"); }
};

}

TEST_F(VirtualGamepadHandToolsTriggerTest, HoldingTheToolHandsTriggerCallsTheLancesUseHandlerAsHeldAndLettingGoEndsTheUse) {
    StartWithLanceInTheRightHand();
    ForgetUseCalls();
    ASSERT_FALSE(Spraying());

    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(1);
    ASSERT_GE(UseCalls(), 1) << "the pull calls the use handler";
    EXPECT_GT(LastUseValue(), 0.0) << "as held";
    EXPECT_TRUE(Spraying());

    FRAMES(5);
    EXPECT_GT(LastUseValue(), 0.0);
    EXPECT_TRUE(Spraying()) << "it sprays for as long as the trigger is held";

    headset.SetHandInputs(kRight, Trigger(0.0f));
    FRAMES(1);
    EXPECT_EQ(LastUseValue(), 0.0) << "letting go ends the use";
    EXPECT_FALSE(Spraying());

    const int calls = UseCalls();
    FRAMES(3);
    EXPECT_FALSE(Spraying());
    EXPECT_EQ(UseCalls(), calls) << "and the handler is left alone while the trigger is up";
}

TEST_F(VirtualGamepadHandToolsTriggerTest, AHalfPulledTriggerSpraysOnlyOncePastTheThresholdAndKeepsSprayingUntilItIsMostlyReleased) {
    StartWithLanceInTheRightHand();

    headset.SetHandInputs(kRight, Trigger(0.3f));
    FRAMES(1);
    EXPECT_FALSE(Spraying()) << "a light touch is not a pull";
    headset.SetHandInputs(kRight, Trigger(0.7f));
    FRAMES(1);
    EXPECT_TRUE(Spraying());
    headset.SetHandInputs(kRight, Trigger(0.5f));
    FRAMES(1);
    EXPECT_TRUE(Spraying()) << "a trigger that rests half-way does not flicker";
    headset.SetHandInputs(kRight, Trigger(0.2f));
    FRAMES(1);
    EXPECT_FALSE(Spraying());
}

TEST_F(VirtualGamepadHandToolsTriggerTest, TheToolHandsTriggerReadsReleasedOnXInputWhileItHoldsTheLanceAndTheOtherHandsTriggerStillReachesThePad) {
    StartWithLanceInTheRightHand();

    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(2);
    ASSERT_TRUE(Spraying());
    EXPECT_EQ(Pad().bRightTrigger, 0) << "the trigger that sprays is not also a binding";

    headset.SetHandInputs(kLeft, Trigger(0.5f));
    FRAMES(1);
    EXPECT_EQ(Pad().bLeftTrigger, 128) << "the other hand's trigger keeps its binding";
    EXPECT_EQ(Pad().bRightTrigger, 0);
    EXPECT_NE(EvalLua(L, "runCommand('vrMotionControllerStatus')").find("the Companion Mod is using: right trigger"), std::string::npos)
        << EvalLua(L, "runCommand('vrMotionControllerStatus')");

    headset.SetHandInputs(kRight, Trigger(0.0f));
    FRAMES(1);
    EXPECT_EQ(Pad().bRightTrigger, 0);
}

TEST_F(VirtualGamepadHandToolsTriggerTest, ATriggerAlreadyHeldWhenTheLanceComesIntoTheHandKeepsItsBindingAndDoesNotSprayUntilLetGoAndPulledAgain) {
    ASSERT_NO_FATAL_FAILURE(Start());
    PICK_UP(kRight, 0.25f, -0.10f, -0.30f);
    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(2);
    ASSERT_EQ(Pad().bRightTrigger, 255);

    ASSERT_NO_FATAL_FAILURE(HoldLance(L));
    FRAMES(3);
    ASSERT_EQ(EvalLua(L, "VRCompanion:isHandHoldingHandTool(1)"), "true");
    EXPECT_EQ(Pad().bRightTrigger, 255) << "the trigger keeps its binding";
    EXPECT_FALSE(Spraying()) << "and does not spray";
    EXPECT_EQ(UseCalls(), 0);

    headset.SetHandInputs(kRight, Trigger(0.0f));
    FRAMES(1);
    EXPECT_EQ(Pad().bRightTrigger, 0);
    EXPECT_FALSE(Spraying());
    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(1);
    EXPECT_TRUE(Spraying()) << "pulled afresh it sprays";
    EXPECT_EQ(Pad().bRightTrigger, 0) << "and is not a binding";
}

TEST_F(VirtualGamepadHandToolsTriggerTest, ATriggerHeldWhenTheToolHandIsPickedUpWithTheLanceInHandKeepsItsBindingToo) {
    ASSERT_NO_FATAL_FAILURE(Start());
    ASSERT_NO_FATAL_FAILURE(HoldLance(L));
    headset.SetHandInputs(kRight, Trigger(1.0f));
    PICK_UP(kRight, 0.25f, -0.10f, -0.30f);
    FRAMES(2);

    ASSERT_EQ(EvalLua(L, "VRCompanion:isHandHoldingHandTool(1)"), "true");
    EXPECT_FALSE(Spraying());
    EXPECT_EQ(Pad().bRightTrigger, 255);
}

TEST_F(VirtualGamepadHandToolsTriggerTest, TheGamesOwnUseToolBindingStillCallsTheLancesHandlerWhileTheLanceIsInTheToolHand) {
    StartWithLanceInTheRightHand();
    ForgetUseCalls();

    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.pressUseBinding(lance, 1)", "=bindingDown"), 0);
    EXPECT_EQ(UseCalls(), 1);
    EXPECT_EQ(LastUseValue(), 1.0);
    EXPECT_TRUE(Spraying());
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.pressUseBinding(lance, 0)", "=bindingUp"), 0);
    EXPECT_EQ(LastUseValue(), 0.0);
    EXPECT_FALSE(Spraying());
}

TEST_F(VirtualGamepadHandToolsTriggerTest, AHeldStillSprayDoesNotDropTheLanceAndAfterLettingGoTheHandIsSetDownAsAlways) {
    StartWithLanceInTheRightHand();
    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(1);
    ASSERT_TRUE(Spraying());

    for (int second = 0; second < 6; ++second) {
        AdvanceGameTime(1000);
        FRAMES(1);
    }
    EXPECT_EQ(EvalLua(L, "VRCompanion:isHandHoldingHandTool(1)"), "true") << "six seconds of spraying with a still hand";
    EXPECT_TRUE(Spraying());
    EXPECT_EQ(Pad().bRightTrigger, 0);

    headset.SetHandInputs(kRight, Trigger(0.0f));
    FRAMES(1);
    AdvanceGameTime(3100);
    FRAMES(1);
    EXPECT_EQ(EvalLua(L, "VRCompanion:isHandHoldingHandTool(1)"), "false") << "set down after three still seconds without the trigger";
    EXPECT_EQ(Pad().bRightTrigger, 0);
    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(1);
    EXPECT_EQ(Pad().bRightTrigger, 255) << "set down, the trigger is the pad's again";
    EXPECT_FALSE(Spraying());
}

TEST_F(VirtualGamepadHandToolsTriggerTest, WhenTheToolHandLosesTrackingWhileSprayingTheSprayStopsAndTheTriggerIsThePadsAgain) {
    StartWithLanceInTheRightHand();
    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(2);
    ASSERT_TRUE(Spraying());

    headset.SetHandTracked(kRight, false);
    FRAMES(1);
    EXPECT_FALSE(Spraying()) << "an untracked hand does not leave the lance spraying";
    EXPECT_EQ(LastUseValue(), 0.0);

    headset.SetHandTracked(kRight, true);
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "VRCompanion:isHandHoldingHandTool(1)"), "true") << "and the lance is back in the hand";
}

TEST_F(VirtualGamepadHandToolsTriggerTest, PuttingTheLanceAwayWhileSprayingEndsTheUseAndTheTriggerGoesBackToThePad) {
    StartWithLanceInTheRightHand();
    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(2);
    ASSERT_TRUE(Spraying());

    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.drop(lance); _G.otherTool = StubHandTool.otherModTool(foot.player); StubHandTool.hold(otherTool)", "=switchTool"), 0);
    FRAMES(2);

    EXPECT_FALSE(Spraying());
    EXPECT_EQ(Pad().bRightTrigger, 0) << "the pull that sprayed stays off the pad until it is let go";
    headset.SetHandInputs(kRight, Trigger(0.0f));
    FRAMES(1);
    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(1);
    EXPECT_EQ(Pad().bRightTrigger, 255) << "pulled afresh with an unsupported tool in hand it is the pad's";
}

TEST_F(VirtualGamepadHandToolsTriggerTest, InTheWorldTheToolHandHoldingTheLanceIsNeverThePointerHandAndTheOtherHandIs) {
    StartWithLanceInTheRightHand();
    EXPECT_EQ(PointerHand(), "nil") << "the only hand in use holds the lance";

    PICK_UP(kLeft, -0.25f, -0.10f, -0.30f);
    EXPECT_EQ(PointerHand(), "0") << "the other hand points at Click Points";

    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(2);
    headset.SetHandInputs(kRight, Trigger(0.0f));
    FRAMES(1);
    EXPECT_EQ(PointerHand(), "0");
    EXPECT_NE(EvalLua(L, "VRCompanion:getPointerHand()"), "1");
}

TEST_F(VirtualGamepadHandToolsTriggerTest, InAMenuEitherHandCanPointEvenWhileTheToolHandHoldsTheLance) {
    StartWithLanceInTheRightHand();
    ASSERT_EQ(PointerHand(), "nil");

    ASSERT_EQ(RunLuauChunk(L, "g_gui.visible = true", "=menu"), 0);
    FRAMES(2);
    EXPECT_EQ(PointerHand(), "1") << "in a menu the right hand, the only one in use, points";

    PICK_UP(kLeft, -0.25f, -0.10f, -0.30f);
    headset.SetHandInputs(kLeft, Trigger(1.0f));
    FRAMES(2);
    headset.SetHandInputs(kLeft, Trigger(0.0f));
    FRAMES(1);
    EXPECT_EQ(PointerHand(), "0") << "and a pull on the other hand moves it there, as ever";

    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(2);
    EXPECT_EQ(PointerHand(), "1") << "either hand";

    ASSERT_EQ(RunLuauChunk(L, "g_gui.visible = false", "=closeMenu"), 0);
    headset.SetHandInputs(kRight, Trigger(0.0f));
    FRAMES(2);
    EXPECT_EQ(PointerHand(), "0") << "back in the world the Tool Hand holds the lance again and the other hand points";
}

TEST_F(VirtualGamepadHandToolsTriggerTest, WhileAStereoDialogShowsTheToolHandsTriggerDoesNotUseTheLanceAndReachesThePad) {
    StartWithLanceInTheRightHand();
    ForgetUseCalls();

    ASSERT_EQ(RunLuauChunk(L, R"luau(
        g_gui.visible = true
        g_gui.currentDialogName = "FishDialog"
        g_gui.dialogs = { { name = "FishDialog", target = {} } }
    )luau", "=openFishDialog"), 0);
    FRAMES(3);
    ASSERT_EQ(EvalLua(L, "VRCompanion:isStereoDialogShowing()"), "true");
    EXPECT_EQ(EvalLua(L, "VRCompanion:isHandHoldingHandTool(1)"), "true") << "the lance stays in the hand";

    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(3);
    EXPECT_EQ(UseCalls(), 0) << "the pull does not use the lance";
    EXPECT_FALSE(Spraying());
    EXPECT_EQ(Pad().bRightTrigger, 255) << "it reaches the dialog through the pad";

    headset.SetHandInputs(kRight, Trigger(0.0f));
    FRAMES(2);
    ASSERT_EQ(RunLuauChunk(L, "g_gui.visible = false; g_gui.currentDialogName = ''; g_gui.dialogs = {}", "=closeFishDialog"), 0);
    FRAMES(3);
    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(2);
    EXPECT_TRUE(Spraying()) << "and the trigger uses the lance again once the dialog has closed";
}

TEST_F(VirtualGamepadHandToolsTriggerTest, WithAnUnsupportedHandToolTheTriggerIsThePadsAndThePointerHandRulesAreAsBefore) {
    ASSERT_NO_FATAL_FAILURE(Start());
    ASSERT_NO_FATAL_FAILURE(HoldOtherModTool(L));
    PICK_UP(kRight, 0.25f, -0.10f, -0.30f);
    FRAMES(1);

    EXPECT_EQ(PointerHand(), "1") << "the right hand, the only one in use, points as with nothing in hand";
    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(2);
    EXPECT_EQ(Pad().bRightTrigger, 255) << "the trigger is the pad's";
    EXPECT_EQ(UseCalls(), 0) << "and the other mod's use handler is not called";
}

TEST_F(VirtualGamepadHandToolsTriggerTest, WithVrHandToolsOffTheTriggerIsThePadsAndThePointerHandRulesAreAsBefore) {
    StartWithLanceInTheRightHand();
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrHandTools', 'off')", "=off"), 0);
    FRAMES(1);

    EXPECT_EQ(PointerHand(), "1");
    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(2);
    EXPECT_EQ(Pad().bRightTrigger, 255);
    EXPECT_FALSE(Spraying());
    EXPECT_EQ(UseCalls(), 0);
}

TEST_F(VirtualGamepadHandToolsTriggerTest, WithTheToolHandSetDownTheTriggerIsThePadsAndItCanBeThePointerHandAgain) {
    StartWithLanceInTheRightHand();
    PICK_UP(kLeft, -0.25f, -0.10f, -0.30f);
    ASSERT_EQ(PointerHand(), "0");

    for (int step = 0; step < 4; ++step) {
        AdvanceGameTime(1000);
        MOVE_HAND(kLeft, -0.25f + 0.05f * static_cast<float>(step + 1), -0.10f, -0.30f);
    }
    ASSERT_EQ(EvalLua(L, "VRCompanion:isHandHoldingHandTool(1)"), "false") << "set down";
    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(2);
    EXPECT_EQ(Pad().bRightTrigger, 255);
    EXPECT_FALSE(Spraying());

    headset.SetHandInputs(kRight, Trigger(0.0f));
    PICK_UP(kRight, 0.25f, -0.10f, -0.30f);
    EXPECT_EQ(EvalLua(L, "VRCompanion:isHandHoldingHandTool(1)"), "true");
    EXPECT_EQ(PointerHand(), "0");
}


namespace {

constexpr const char* kRayHelpers = R"luau(
    function _G.targeterRay() return { StubHandTool.lastRay() } end
    function _G.headRay() return { StubHandTool.originalGetLookRay(foot.player) } end
    function _G.nozzleRay() return { StubHandTool.nozzleRay(lance) } end
    function _G.headRayOfTheGame()
        local x, y, z = getWorldTranslation(foot.cam.firstPersonCamera)
        local dx, dy, dz = StubScene.worldDirection(foot.cam.firstPersonCamera, 0, 0, -1)
        return { x, y, z, dx, dy, dz }
    end
    function _G.sameRay(a, b)
        for i = 1, 6 do
            if a[i] == nil or b[i] == nil or math.abs(a[i] - b[i]) > 1e-3 then return false end
        end
        return true
    end
    function _G.apart(a, b) return math.sqrt((a[1] - b[1]) ^ 2 + (a[2] - b[2]) ^ 2 + (a[3] - b[3]) ^ 2) end
    function _G.rayText(r) return r[1] and string.format("(%.3f %.3f %.3f) -> (%.3f %.3f %.3f)", table.unpack(r)) or "none" end
)luau";

}

#define LANCE_AIMING_IN_THE_RIGHT_HAND() \
    FakeTrackedHeadset headset; \
    headset.SetHeadPose(HandAt(0.0f, 0.0f, 0.0f)); \
    fs25vr::VRBridge bridge(headset.manager, nullptr); \
    ASSERT_NO_FATAL_FAILURE(StartHandToolsMod(L, bridge)); \
    ASSERT_EQ(RunLuauChunk(L, kRayHelpers, "=rayHelpers"), 0); \
    SetGameTime(10000); \
    ASSERT_EQ(RunLuauChunk(L, hand_tools_test::kHoldLance, "=holdLance"), 0); \
    PICK_UP(kRight, 0.25f, -0.10f, -0.30f); \
    FRAMES(2); \
    ASSERT_EQ(EvalLua(L, "VRCompanion:isHandHoldingHandTool(1)"), "true") << EvalLua(L, "VRCompanion:getHandToolsDiagnostics()")

#define AIM_HAND(hand, x, y, z, pitch, yaw) \
    do { \
        headset.SetHandPose((hand), hand_tools_test::HandAt((x), (y), (z), (pitch), (yaw))); \
        headset.SetHandGripPose((hand), hand_tools_test::HandAt((x), (y), (z), (pitch), (yaw))); \
    } while (0)

TEST_F(CompanionModTest, WithTheLanceInTheToolHandTheTargetersRayStartsAtTheNozzleAndPointsAlongItAndFollowsTheHandAcrossFrames) {
    LANCE_AIMING_IN_THE_RIGHT_HAND();

    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), nozzleRay())"), "true")
        << "the targeter cast " << EvalLua(L, "rayText(targeterRay())") << ", the nozzle is " << EvalLua(L, "rayText(nozzleRay())");
    EXPECT_GT(Number(L, "apart(targeterRay(), headRay())"), 0.2) << "and not from the head: the hand is held away from it";

    ASSERT_EQ(RunLuauChunk(L, "_G.before = targeterRay(); _G.nozzleBefore = nozzleRay()", "=before"), 0);
    AIM_HAND(kRight, 0.50f, 0.15f, -0.55f, 0.6f, 0.9f);
    FRAMES(2);

    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), nozzleRay())"), "true")
        << "the targeter cast " << EvalLua(L, "rayText(targeterRay())") << ", the nozzle is " << EvalLua(L, "rayText(nozzleRay())");
    EXPECT_EQ(EvalLua(L, "sameRay(nozzleBefore, nozzleRay())"), "false") << "the nozzle moved with the hand";
    EXPECT_GT(Number(L, "apart(before, targeterRay())"), 0.3) << "so the ray starts somewhere else now";
    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), headRay())"), "false");

    EXPECT_NEAR(Number(L, "targeterRay()[4]^2 + targeterRay()[5]^2 + targeterRay()[6]^2"), 1.0, 1e-3);
    EXPECT_LT(Number(L, "targeterRay()[4]*headRay()[4] + targeterRay()[5]*headRay()[5] + targeterRay()[6]*headRay()[6]"), 0.99)
        << "turned away from where the head looks";
}

TEST_F(CompanionModTest, WhileTheToolHandIsSetDownOrUntrackedTheTargetersRayIsTheHeadsAndTheToolsAgainWhenItIsPickedUp) {
    LANCE_AIMING_IN_THE_RIGHT_HAND();

    AdvanceGameTime(3100);
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), headRay())"), "true")
        << "set down: the targeter cast " << EvalLua(L, "rayText(targeterRay())") << ", the head's is " << EvalLua(L, "rayText(headRay())");

    PICK_UP(kRight, 0.25f, -0.10f, -0.30f);
    FRAMES(1);
    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), nozzleRay())"), "true") << "picked up again: the tool's ray";

    headset.SetHandTracked(kRight, false);
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), headRay())"), "true") << "untracked: the head's ray";
    headset.SetHandTracked(kRight, true);
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), nozzleRay())"), "true") << "tracked again: the tool's ray";

    headset.SetHandGripPose(kRight, HandAt(0.25f, -0.10f, -0.30f), false);
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), headRay())"), "true");
}

TEST_F(CompanionModTest, WithAnUnsupportedHandToolOrNoHandToolHeldTheTargetersRayIsTheHeads) {
    LANCE_AIMING_IN_THE_RIGHT_HAND();

    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.drop(lance); _G.otherTool = StubHandTool.otherModTool(foot.player); StubHandTool.hold(otherTool)", "=otherTool"), 0);
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), headRay())"), "true")
        << "another mod's tool is not supported: the targeter cast " << EvalLua(L, "rayText(targeterRay())");

    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.drop(otherTool)", "=putAway"), 0);
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), headRay())"), "true") << "no Hand Tool held";

    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.hold(lance)", "=lanceAgain"), 0);
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), nozzleRay())"), "true") << "the lance taken again: the tool's ray";
}

TEST_F(CompanionModTest, ALeftMotionControllerPickedUpDoesNotMoveTheTargetersRayToTheLance) {
    FakeTrackedHeadset headset;
    headset.SetHeadPose(HandAt(0.0f, 0.0f, 0.0f));
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartHandToolsMod(L, bridge));
    ASSERT_EQ(RunLuauChunk(L, kRayHelpers, "=rayHelpers"), 0);
    SetGameTime(10000);
    ASSERT_NO_FATAL_FAILURE(HoldLance(L));

    PICK_UP(kLeft, -0.25f, -0.10f, -0.30f);
    FRAMES(2);

    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), headRay())"), "true");
}

TEST_F(CompanionModTest, WithVrHandToolsOffOrMotionControllersOffTheTargetersRayIsTheHeadsAtOnce) {
    LANCE_AIMING_IN_THE_RIGHT_HAND();

    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrHandTools', 'off'); StubHandTool.tick(16.667)", "=off"), 0);
    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), headRay())"), "true") << "vrHandTools off: the head's ray";
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), headRay())"), "true") << "and it stays the head's however the hand moves";

    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrHandTools', 'on')", "=on"), 0);
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), nozzleRay())"), "true") << "on again: the tool's ray";

    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrMotionControllers', 'off'); StubHandTool.tick(16.667)", "=mcOff"), 0);
    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), headRay())"), "true") << "Motion Controllers off: the head's ray";
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), headRay())"), "true");

    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrMotionControllers', 'on')", "=mcOn"), 0);
    PICK_UP(kRight, 0.25f, -0.10f, -0.30f);
    FRAMES(1);
    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), nozzleRay())"), "true") << "Motion Controllers on again: the tool's ray";
}

TEST_F(CompanionModTest, AnotherPlayersLookRayIsNotTheLances) {
    LANCE_AIMING_IN_THE_RIGHT_HAND();
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        _G.other = setmetatable({ camera = foot.cam }, { __index = Player })
        _G.otherRay = { other:getLookRay() }
    )luau", "=otherPlayer"), 0);

    EXPECT_EQ(EvalLua(L, "sameRay(otherRay, headRay())"), "true");
}

#define HAND_TOOLS_GIVE_UP_WHEN_GET_LOOK_RAY_IS(gameVariant) \
    do { \
        FakeTrackedHeadset headset; \
        headset.SetHeadPose(HandAt(0.0f, 0.0f, 0.0f)); \
        fs25vr::VRBridge bridge(headset.manager, nullptr); \
        StartOptions options; \
        options.lookRayVariant = (gameVariant); \
        ASSERT_NO_FATAL_FAILURE(StartHandToolsMod(L, bridge, options)); \
        ASSERT_EQ(RunLuauChunk(L, kRayHelpers, "=rayHelpers"), 0); \
        SetGameTime(10000); \
        ASSERT_EQ(RunLuauChunk(L, hand_tools_test::kHoldLance, "=holdLance"), 0); \
        \
        PICK_UP(kRight, 0.25f, -0.10f, -0.30f); \
        FRAMES(3); \
        \
        EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), headRayOfTheGame())"), "true") \
            << "the targeter works as in the game: it cast " << EvalLua(L, "rayText(targeterRay())"); \
        EXPECT_EQ(CountLogLines("[Warning] Hand Tools"), 1) << "one warning says why"; \
        ASSERT_EQ(RunLuauChunk(L, "StubHandTool.drop(lance); StubHandTool.hold(lance)", "=takeAgain"), 0); \
        PICK_UP(kRight, 0.30f, -0.10f, -0.30f); \
        FRAMES(3); \
        EXPECT_EQ(CountLogLines("[Warning] Hand Tools"), 1) << "and it is not repeated"; \
        EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), headRayOfTheGame())"), "true"); \
        EXPECT_NE(EvalLua(L, "VRCompanion:getHandToolsDiagnostics()").find("getLookRay wrap: gave up"), std::string::npos) \
            << EvalLua(L, "VRCompanion:getHandToolsDiagnostics()"); \
    } while (0)


TEST_F(CompanionModTest, WithGetLookRayMissingTheTargeterWorksAsInTheGameAndTheLogHasOneWarning) {
    HAND_TOOLS_GIVE_UP_WHEN_GET_LOOK_RAY_IS("missing");
    EXPECT_EQ(EvalLua(L, "Player.getLookRay"), "nil") << "the class is as the game made it";
}

TEST_F(CompanionModTest, WithGetLookRayReshapedTheTargeterWorksAsInTheGameAndTheLogHasOneWarning) {
    HAND_TOOLS_GIVE_UP_WHEN_GET_LOOK_RAY_IS("reshaped");
}

TEST_F(CompanionModTest, UnloadingTheMapGivesPlayerGetLookRayBackAndAnotherModsLaterWrapIsNeverUndone) {
    LANCE_AIMING_IN_THE_RIGHT_HAND();
    ASSERT_EQ(EvalLua(L, "Player.getLookRay == StubHandTool.originalGetLookRay"), "false") << "wrapped while the map is loaded";

    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:deleteMap()", "=deleteMap"), 0);
    EXPECT_EQ(EvalLua(L, "Player.getLookRay == StubHandTool.originalGetLookRay"), "true") << "the class has its own function back";

    ASSERT_EQ(RunLuauChunk(L, R"luau(
        VRCompanion:loadMap('y')
        local inner = Player.getLookRay
        _G.theirWrap = function(...) return inner(...) end
        Player.getLookRay = _G.theirWrap
        VRCompanion:deleteMap()
    )luau", "=anotherModWraps"), 0);
    EXPECT_EQ(EvalLua(L, "Player.getLookRay == theirWrap"), "true") << "the other mod's wrap is still the class function";
}

constexpr const char* kFixedAim = R"luau(
    _G.fixedAim = { 0.5, 1.25, -2.0, 0, 0, -1 }
    _G.aimerAsked = 0
    function _G.aimerAnswers(player)
        _G.aimerAsked = _G.aimerAsked + 1
        _G.aimerAskedFor = player
        return table.unpack(_G.fixedAim)
    end
)luau";

#define NO_HAND_TOOL_START() \
    FakeTrackedHeadset headset; \
    headset.SetHeadPose(HandAt(0.0f, 0.0f, 0.0f)); \
    fs25vr::VRBridge bridge(headset.manager, nullptr); \
    ASSERT_NO_FATAL_FAILURE(StartHandToolsMod(L, bridge)); \
    ASSERT_EQ(RunLuauChunk(L, kRayHelpers, "=rayHelpers"), 0); \
    ASSERT_EQ(RunLuauChunk(L, kFixedAim, "=fixedAim"), 0); \
    SetGameTime(10000)

TEST_F(CompanionModTest, ASubsystemThatAimsAnswersTheTargetersRayAndTheHeadsIsTheFallbackWhenItDoesNot) {
    NO_HAND_TOOL_START();
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), headRay())"), "true") << "nobody aims: the head's ray";

    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:registerLookRayAimer('objectGrab', aimerAnswers)", "=register"), 0);
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), fixedAim)"), "true") << "it aims: the targeter cast " << EvalLua(L, "rayText(targeterRay())");
    EXPECT_EQ(EvalLua(L, "aimerAskedFor == foot.player"), "true") << "it is asked for the player whose ray the game wants";

    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:registerLookRayAimer('objectGrab', function() return nil end)", "=registerAgain"), 0);
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), headRay())"), "true") << "it no longer aims: the head's ray again";
}

TEST_F(CompanionModTest, TheHandToolsAreAskedFirstSoTheToolsRayWinsOverAnotherSubsystemsAndIsNeverAskedAround) {
    LANCE_AIMING_IN_THE_RIGHT_HAND();
    ASSERT_EQ(RunLuauChunk(L, kFixedAim, "=fixedAim"), 0);
    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:registerLookRayAimer('objectGrab', aimerAnswers)", "=register"), 0);
    FRAMES(2);

    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), nozzleRay())"), "true") << "the tool's ray: " << EvalLua(L, "rayText(targeterRay())");
    EXPECT_EQ(EvalLua(L, "aimerAsked"), "0") << "the first answer ends the asking";

    AdvanceGameTime(3100);
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), fixedAim)"), "true") << "the targeter cast " << EvalLua(L, "rayText(targeterRay())");
}

TEST_F(CompanionModTest, ASubsystemThatRaisesWhenAskedLeavesTheTargetersRayTheHeads) {
    NO_HAND_TOOL_START();
    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:registerLookRayAimer('objectGrab', function() error('broken') end)", "=register"), 0);
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), headRay())"), "true") << "the targeter cast " << EvalLua(L, "rayText(targeterRay())");
}

TEST_F(CompanionModTest, ASubsystemThatRaisesWhenAskedIsLoggedOnceByNameWithTheErrorHoweverManyFramesFollow) {
    NO_HAND_TOOL_START();
    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:registerLookRayAimer('objectGrab', function() error('broken aimer') end)", "=register"), 0);
    FRAMES(30);
    EXPECT_EQ(CountLogLines("[FS25_VR] [Warning] Look ray aimer 'objectGrab' raised: "), 1) << "once, however many frames";
    EXPECT_EQ(CountLogLines("broken aimer"), 1) << "with the error";
    EXPECT_EQ(CountLogLines("Look ray aimer 'handTools'"), 0) << "Hand Tools did not raise";
}

TEST_F(CompanionModTest, AnAimerThatRaisesIsLoggedOnceForEachNameAndTheNextAimerStillAimsAfterIt) {
    NO_HAND_TOOL_START();
    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:registerLookRayAimer('handTools', function() error('first broke') end); "
                              "VRCompanion:registerLookRayAimer('objectGrab', aimerAnswers)", "=register"), 0);
    FRAMES(10);
    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), fixedAim)"), "true") << "the raise falls through to the next subsystem: " << EvalLua(L, "rayText(targeterRay())");
    EXPECT_EQ(CountLogLines("Look ray aimer 'handTools' raised"), 1);

    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:registerLookRayAimer('objectGrab', function() error('second broke') end)", "=registerAgain"), 0);
    FRAMES(10);
    EXPECT_EQ(CountLogLines("Look ray aimer 'handTools' raised"), 1) << "still once";
    EXPECT_EQ(CountLogLines("Look ray aimer 'objectGrab' raised"), 1) << "the second aimer has its own warning";
    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), headRay())"), "true");
}

TEST_F(CompanionModTest, ThereIsStillOneWrapOfGetLookRayHoweverManySubsystemsAreRegistered) {
    NO_HAND_TOOL_START();
    ASSERT_EQ(RunLuauChunk(L, "_G.wrapped = Player.getLookRay", "=wrapped"), 0);
    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:registerLookRayAimer('objectGrab', aimerAnswers); VRCompanion:loadMap('again')", "=register"), 0);
    EXPECT_EQ(EvalLua(L, "Player.getLookRay == wrapped"), "true") << "registering does not wrap again";
    EXPECT_EQ(EvalLua(L, "Player.getLookRay == StubHandTool.originalGetLookRay"), "false");
    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:deleteMap()", "=deleteMap"), 0);
    EXPECT_EQ(EvalLua(L, "Player.getLookRay == StubHandTool.originalGetLookRay"), "true") << "and one lift gives the game's function back";
}

TEST_F(CompanionModTest, DescribeLookRayFindsGLocalPlayerWhenMissionPlayerIsNil) {
    NO_HAND_TOOL_START();
    ASSERT_EQ(RunLuauChunk(L, "g_currentMission.player = nil", "=clearMissionPlayer"), 0);
    FRAMES(1);
    const std::string diagnostics = EvalLua(L, "VRCompanion:getHandToolsDiagnostics()");
    EXPECT_NE(diagnostics.find("look ray starts at"), std::string::npos) << diagnostics;
    EXPECT_EQ(diagnostics.find("look ray: unknown"), std::string::npos) << diagnostics;
}

namespace {

class VirtualGamepadHandToolsLeftHandTest : public CompanionModTest {
protected:
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge{ headset.manager, nullptr };

    void Start() {
        headset.SetHeadPose(HandAt(0.0f, 0.0f, 0.0f));
        StartOptions options;
        const std::string xmlStubs = StubChunk("xml_settings");
        options.extraStubs = xmlStubs.c_str();
        ASSERT_NO_FATAL_FAILURE(StartHandToolsMod(L, bridge, options));
        ASSERT_EQ(RunLuauChunk(L, "runCommand('vrVirtualGamepad', 'on')", "=padOn"), 0);
        SetGameTime(10000);
    }

    void StartWithLanceAndBothHandsUp(const char* toolHand) {
        ASSERT_NO_FATAL_FAILURE(Start());
        ASSERT_NO_FATAL_FAILURE(HoldLance(L));
        const std::string command = std::string("runCommand('vrToolHand', '") + toolHand + "')";
        ASSERT_EQ(RunLuauChunk(L, command.c_str(), "=toolHand"), 0);
        PICK_UP(kLeft, -0.25f, -0.10f, -0.30f);
        PICK_UP(kRight, 0.25f, -0.10f, -0.30f);
        FRAMES(1);
    }

    XINPUT_GAMEPAD Pad() {
        XINPUT_STATE state{};
        EXPECT_EQ(bridge.GetVirtualGamepad().GetState(3, &state), static_cast<DWORD>(ERROR_SUCCESS));
        return state.Gamepad;
    }

    bool InTheHand(const char* which) { return EvalLua(L, std::string("isBelow(lance.rootNode, handHolder('") + which + "'))") == "true"; }
    bool Spraying() { return EvalLua(L, "lance.spec_highPressureWasherLance.isActivated") == "true"; }
    std::string PointerHand() { return EvalLua(L, "VRCompanion:getPointerHand()"); }
    std::string Diagnostics() { return EvalLua(L, "VRCompanion:getHandToolsDiagnostics()"); }
};

}

TEST_F(VirtualGamepadHandToolsLeftHandTest, TheToolHandIsTheRightHandByDefaultAndTheCommandReportsIt) {
    ASSERT_NO_FATAL_FAILURE(Start());
    EXPECT_EQ(EvalLua(L, "VRCompanion:getToolHand()"), "1");
    const std::string status = EvalLua(L, "runCommand('vrToolHand')");
    EXPECT_NE(status.find("right"), std::string::npos) << status;
    EXPECT_NE(Diagnostics().find("Tool Hand: right"), std::string::npos) << Diagnostics();
}

TEST_F(VirtualGamepadHandToolsLeftHandTest, VrToolHandChoosesTheHandAndRejectsAnythingElse) {
    ASSERT_NO_FATAL_FAILURE(Start());
    EXPECT_NE(EvalLua(L, "runCommand('vrToolHand', 'left')").find("left"), std::string::npos);
    EXPECT_EQ(EvalLua(L, "VRCompanion:getToolHand()"), "0");
    EXPECT_NE(Diagnostics().find("Tool Hand: left"), std::string::npos) << Diagnostics();
    EXPECT_NE(EvalLua(L, "runCommand('vrToolHand')").find("left"), std::string::npos);

    const std::string usage = EvalLua(L, "runCommand('vrToolHand', 'sideways')");
    EXPECT_NE(usage.find("Usage"), std::string::npos) << usage;
    EXPECT_EQ(EvalLua(L, "VRCompanion:getToolHand()"), "0") << "an argument that is neither hand changes nothing";

    EXPECT_NE(EvalLua(L, "runCommand('vrToolHand', 'right')").find("right"), std::string::npos);
    EXPECT_EQ(EvalLua(L, "VRCompanion:getToolHand()"), "1");
}

TEST_F(VirtualGamepadHandToolsLeftHandTest, TheToolHandIsSavedAcrossSessions) {
    {
        ASSERT_NO_FATAL_FAILURE(Start());
        ASSERT_EQ(RunLuauChunk(L, "runCommand('vrToolHand', 'left')", "=left"), 0);
        EXPECT_EQ(EvalLua(L, "savedXml['vrSettings.toolHand']"), "left") << "the choice is written to the settings file";
    }

    lua_close(L);
    L = luaL_newstate();
    luaL_openlibs(L);
    lua_pushcclosure(L, &MockPrint, "print", 0);
    lua_setglobal(L, "print");
    FakeTrackedHeadset secondHeadset;
    fs25vr::VRBridge secondBridge(secondHeadset.manager, nullptr);
    ASSERT_TRUE(secondBridge.Inject(L));
    ASSERT_EQ(LoadCompanionModChecked(L), 0);
    ASSERT_EQ(RunLuauChunk(L, StubChunk("console"), "=consoleStubs"), 0);
    ASSERT_EQ(RunLuauChunk(L, StubChunk("xml_settings"), "=xmlStubs"), 0);
    ASSERT_EQ(RunLuauChunk(L, "savedXml['vrSettings.toolHand'] = 'left'; VRCompanion:loadMap('x')", "=loadMapAgain"), 0);
    EXPECT_EQ(EvalLua(L, "VRCompanion:getToolHand()"), "0");

    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrToolHand', 'right')", "=right"), 0);
    EXPECT_EQ(EvalLua(L, "savedXml['vrSettings.toolHand']"), "right");
}

TEST_F(VirtualGamepadHandToolsLeftHandTest, WithTheLeftChosenTheLanceHangsBelowTheLeftVirtualHandAndFollowsIt) {
    ASSERT_NO_FATAL_FAILURE(Start());
    ASSERT_NO_FATAL_FAILURE(HoldLance(L));
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrToolHand', 'left')", "=left"), 0);
    PICK_UP(kLeft, -0.25f, -0.10f, -0.30f);
    FRAMES(1);

    ASSERT_TRUE(InTheHand("left")) << Diagnostics();
    EXPECT_FALSE(InTheHand("right"));
    EXPECT_EQ(EvalLua(L, "VRCompanion:isHandHoldingHandTool(0)"), "true");
    EXPECT_EQ(EvalLua(L, "VRCompanion:isHandHoldingHandTool(1)"), "false");
    ASSERT_EQ(RunLuauChunk(L, "_G.before = { offsetInHolder(lance.rootNode, 'left') }", "=before"), 0);

    MOVE_HAND(kLeft, -0.55f, 0.10f, -0.45f);
    EXPECT_EQ(RunLuauChunk(L, R"luau(
        local x, y, z = offsetInHolder(lance.rootNode, 'left')
        assert(math.abs(x - before[1]) < 1e-4 and math.abs(y - before[2]) < 1e-4 and math.abs(z - before[3]) < 1e-4,
            "the lance stayed where it was in the left hand")
    )luau", "=follows"), 0);
}

TEST_F(VirtualGamepadHandToolsLeftHandTest, WithTheLeftChosenAnUnusedRightHandDoesNotCarryTheLanceAndTheLeftOneTakesItWhenPickedUp) {
    ASSERT_NO_FATAL_FAILURE(Start());
    ASSERT_NO_FATAL_FAILURE(HoldLance(L));
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrToolHand', 'left')", "=left"), 0);
    PICK_UP(kRight, 0.25f, -0.10f, -0.30f);
    FRAMES(1);
    EXPECT_FALSE(InTheHand("right")) << "the right hand is not the Tool Hand";
    EXPECT_FALSE(InTheHand("left")) << "and the left one is not picked up";
    EXPECT_EQ(EvalLua(L, "getParent(lance.rootNode) == foot.cam.pitchNode"), "true") << "the lance is where the game puts it";
    PICK_UP(kLeft, -0.25f, -0.10f, -0.30f);
    EXPECT_TRUE(InTheHand("left"));
}

TEST_F(VirtualGamepadHandToolsLeftHandTest, WithTheLeftChosenTheLeftTriggerUsesTheLanceAndReadsReleasedOnLTWhileTheRightTriggerKeepsItsBinding) {
    ASSERT_NO_FATAL_FAILURE(StartWithLanceAndBothHandsUp("left"));
    ASSERT_TRUE(InTheHand("left")) << Diagnostics();

    headset.SetHandInputs(kLeft, Trigger(1.0f));
    FRAMES(2);
    EXPECT_TRUE(Spraying()) << "the left trigger sprays";
    EXPECT_EQ(Pad().bLeftTrigger, 0) << "and is not also a binding";

    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(2);
    EXPECT_EQ(Pad().bRightTrigger, 255) << "the right trigger keeps its binding";
    EXPECT_EQ(Pad().bLeftTrigger, 0);
    EXPECT_TRUE(Spraying());
    EXPECT_NE(EvalLua(L, "runCommand('vrMotionControllerStatus')").find("the Companion Mod is using: left trigger"), std::string::npos)
        << EvalLua(L, "runCommand('vrMotionControllerStatus')");

    headset.SetHandInputs(kLeft, Trigger(0.0f));
    FRAMES(1);
    EXPECT_FALSE(Spraying()) << "letting go ends the spray";
}

TEST_F(VirtualGamepadHandToolsLeftHandTest, WithTheLeftChosenARightTriggerPullDoesNotSprayTheLance) {
    ASSERT_NO_FATAL_FAILURE(StartWithLanceAndBothHandsUp("left"));
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.useCalls = {}", "=forget"), 0);
    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(2);
    EXPECT_FALSE(Spraying());
    EXPECT_EQ(EvalLua(L, "#StubHandTool.useCalls"), "0");
    EXPECT_EQ(Pad().bRightTrigger, 255);
}

TEST_F(VirtualGamepadHandToolsLeftHandTest, WithTheLeftChosenAndTheLanceInHandTheRightHandIsThePointerHandInTheWorld) {
    ASSERT_NO_FATAL_FAILURE(StartWithLanceAndBothHandsUp("left"));
    ASSERT_TRUE(InTheHand("left")) << Diagnostics();
    EXPECT_EQ(PointerHand(), "1") << "the free right hand points at Click Points";

    headset.SetHandInputs(kLeft, Trigger(1.0f));
    FRAMES(2);
    headset.SetHandInputs(kLeft, Trigger(0.0f));
    FRAMES(1);
    EXPECT_EQ(PointerHand(), "1");
}

TEST_F(VirtualGamepadHandToolsLeftHandTest, WithTheLeftChosenInAMenuEitherHandCanStillPointWhileTheLeftHoldsTheLance) {
    ASSERT_NO_FATAL_FAILURE(StartWithLanceAndBothHandsUp("left"));
    ASSERT_EQ(RunLuauChunk(L, "g_gui.visible = true", "=menu"), 0);
    headset.SetHandInputs(kLeft, Trigger(1.0f));
    FRAMES(2);
    EXPECT_EQ(PointerHand(), "0") << "in a menu the left hand can point";
    ASSERT_EQ(RunLuauChunk(L, "g_gui.visible = false", "=closeMenu"), 0);
    headset.SetHandInputs(kLeft, Trigger(0.0f));
    FRAMES(2);
    EXPECT_EQ(PointerHand(), "1");
}

TEST_F(VirtualGamepadHandToolsLeftHandTest, SwitchingToTheLeftWhileHoldingTheLanceMovesTheToolTheTriggerUseAndThePointingRuleOnTheNextFrame) {
    ASSERT_NO_FATAL_FAILURE(StartWithLanceAndBothHandsUp("right"));
    ASSERT_TRUE(InTheHand("right")) << Diagnostics();
    ASSERT_EQ(PointerHand(), "0");

    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrToolHand', 'left')", "=left"), 0);
    FRAMES(1);

    EXPECT_TRUE(InTheHand("left")) << "the lance is in the left hand: " << Diagnostics();
    EXPECT_FALSE(InTheHand("right"));
    EXPECT_EQ(PointerHand(), "1") << "the right hand, free now, is the Pointer Hand";

    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(2);
    EXPECT_FALSE(Spraying()) << "the right trigger no longer sprays";
    EXPECT_EQ(Pad().bRightTrigger, 255) << "it is the pad's again";
    headset.SetHandInputs(kRight, Trigger(0.0f));
    headset.SetHandInputs(kLeft, Trigger(1.0f));
    FRAMES(2);
    EXPECT_TRUE(Spraying()) << "the left one does";
    EXPECT_EQ(Pad().bLeftTrigger, 0);
}

TEST_F(VirtualGamepadHandToolsLeftHandTest, SwitchingBackToTheRightMovesEverythingBackAndASprayInProgressEnds) {
    ASSERT_NO_FATAL_FAILURE(StartWithLanceAndBothHandsUp("left"));
    headset.SetHandInputs(kLeft, Trigger(1.0f));
    FRAMES(2);
    ASSERT_TRUE(Spraying());

    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrToolHand', 'right')", "=right"), 0);
    FRAMES(1);
    EXPECT_FALSE(Spraying()) << "the spray ends with the move: the held trigger is not the Tool Hand's any more";
    EXPECT_TRUE(InTheHand("right")) << Diagnostics();
    EXPECT_EQ(PointerHand(), "0");

    headset.SetHandInputs(kLeft, Trigger(0.0f));
    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(2);
    EXPECT_TRUE(Spraying());
    EXPECT_EQ(Pad().bRightTrigger, 0);
}

TEST_F(VirtualGamepadHandToolsLeftHandTest, SwitchingToAHandThatIsSetDownLeavesTheLanceWhereTheGamePutsItUntilThatHandIsPickedUp) {
    ASSERT_NO_FATAL_FAILURE(Start());
    ASSERT_NO_FATAL_FAILURE(HoldLance(L));
    PICK_UP(kRight, 0.25f, -0.10f, -0.30f);
    FRAMES(1);
    ASSERT_TRUE(InTheHand("right")) << Diagnostics();

    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrToolHand', 'left')", "=left"), 0);
    FRAMES(1);
    EXPECT_FALSE(InTheHand("right"));
    EXPECT_FALSE(InTheHand("left"));
    EXPECT_EQ(EvalLua(L, "getParent(lance.rootNode) == foot.cam.pitchNode"), "true") << "back where the game puts it";

    PICK_UP(kLeft, -0.25f, -0.10f, -0.30f);
    EXPECT_TRUE(InTheHand("left"));
}


namespace {

class VirtualGamepadHandToolsOffsetTuningTest : public CompanionModTest {
protected:
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge{ headset.manager, nullptr };

    void StartWithTheLanceInTheRightHand() {
        headset.SetHeadPose(HandAt(0.0f, 0.0f, 0.0f));
        StartOptions options;
        ASSERT_NO_FATAL_FAILURE(StartHandToolsMod(L, bridge, options));
        SetGameTime(10000);
        ASSERT_NO_FATAL_FAILURE(HoldLance(L));
        PICK_UP(kRight, 0.25f, -0.10f, -0.30f);
        FRAMES(1);
        ASSERT_EQ(EvalLua(L, "isBelow(lance.rootNode, handHolder('right'))"), "true");
        ASSERT_EQ(RunLuauChunk(L, "_G.marker = StubScene.newNode('marker', lance.rootNode, 0, 0, 1, 0, 0, 0)", "=marker"), 0);
    }

    std::string Command(const std::string& arguments) { return EvalLua(L, "runCommand('vrHandToolOffset'" + arguments + ")"); }

    std::vector<double> Placement() {
        std::vector<double> values;
        for (const char* node : { "lance.rootNode", "marker" }) {
            for (const char* axis : { "1", "2", "3" }) {
                values.push_back(Number(L, std::string("select(") + axis + ", offsetInHolder(" + node + ", 'right'))"));
            }
        }
        return values;
    }
};

}

TEST_F(VirtualGamepadHandToolsOffsetTuningTest, WithoutArgumentsTheCommandListsEveryToolsOffsetAndHowToChangeIt) {
    ASSERT_NO_FATAL_FAILURE(StartWithTheLanceInTheRightHand());
    const std::string text = Command("");
    for (const char* kind : { "lance", "flashlight", "chainsaw" }) {
        EXPECT_NE(text.find(kind), std::string::npos) << kind << " is listed: " << text;
    }
    EXPECT_NE(text.find("nudge"), std::string::npos) << text;
    EXPECT_NE(text.find("turn"), std::string::npos) << text;
    EXPECT_NE(text.find("reset"), std::string::npos) << text;
}

TEST_F(VirtualGamepadHandToolsOffsetTuningTest, NudgeMovesTheToolInTheHandAtOnceByTheMetresGivenAndKeepsItsDirection) {
    ASSERT_NO_FATAL_FAILURE(StartWithTheLanceInTheRightHand());
    const std::vector<double> before = Placement();

    const std::string answer = Command(", 'lance', 'nudge', '0.01', '-0.02', '0.03'");
    EXPECT_EQ(answer.find("Usage"), std::string::npos) << answer;
    const std::vector<double> after = Placement();
    ASSERT_EQ(before.size(), 6u);
    ASSERT_EQ(after.size(), 6u);
    EXPECT_NEAR(after[0] - before[0], 0.01, 1e-4);
    EXPECT_NEAR(after[1] - before[1], -0.02, 1e-4);
    EXPECT_NEAR(after[2] - before[2], 0.03, 1e-4);
    for (int axis = 0; axis < 3; ++axis) {
        EXPECT_NEAR((after[3 + axis] - after[axis]), (before[3 + axis] - before[axis]), 1e-4);
    }
    EXPECT_NE(answer.find("0.01"), std::string::npos) << "the answer carries the new numbers to write down: " << answer;
}

TEST_F(VirtualGamepadHandToolsOffsetTuningTest, TurnRollsTheToolInTheHandAboutTheHandsAxesInDegreesAndKeepsItsPlace) {
    ASSERT_NO_FATAL_FAILURE(StartWithTheLanceInTheRightHand());
    const std::vector<double> before = Placement();
    EXPECT_NEAR(before[4] - before[1], -1.0, 1e-3);

    const std::string answer = Command(", 'lance', 'turn', '90', '0', '0'");
    EXPECT_EQ(answer.find("Usage"), std::string::npos) << answer;
    const std::vector<double> after = Placement();
    EXPECT_NEAR(after[0], before[0], 1e-4) << "the root stays where it was in the hand";
    EXPECT_NEAR(after[1], before[1], 1e-4);
    EXPECT_NEAR(after[2], before[2], 1e-4);
    // A quarter turn about the hand's X axis takes the fingertip direction (-Y) onto -Z (toward the thumb) or +Z.
    EXPECT_NEAR(after[4] - after[1], 0.0, 1e-3);
    EXPECT_NEAR(std::abs(after[5] - after[2]), 1.0, 1e-3);
    EXPECT_NEAR(after[3] - after[0], 0.0, 1e-3);
}

TEST_F(VirtualGamepadHandToolsOffsetTuningTest, ResetPutsTheToolBackWhereTheModHasIt) {
    ASSERT_NO_FATAL_FAILURE(StartWithTheLanceInTheRightHand());
    const std::vector<double> before = Placement();
    Command(", 'lance', 'nudge', '0.05', '0.05', '0.05'");
    Command(", 'lance', 'turn', '30', '40', '50'");
    ASSERT_GT(std::abs(Placement()[0] - before[0]), 0.01);

    const std::string answer = Command(", 'lance', 'reset'");
    EXPECT_EQ(answer.find("Usage"), std::string::npos) << answer;
    const std::vector<double> after = Placement();
    for (size_t i = 0; i < before.size(); ++i) {
        EXPECT_NEAR(after[i], before[i], 1e-4) << "value " << i;
    }
}

TEST_F(VirtualGamepadHandToolsOffsetTuningTest, ANudgeStaysForTheNextTimeTheToolIsTakenIntoTheHandAndOnlyForThatTool) {
    ASSERT_NO_FATAL_FAILURE(StartWithTheLanceInTheRightHand());
    const std::vector<double> before = Placement();
    Command(", 'lance', 'nudge', '0.04', '0', '0'");

    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.drop(lance); StubHandTool.hold(lance)", "=redo"), 0);
    FRAMES(2);
    ASSERT_EQ(EvalLua(L, "isBelow(lance.rootNode, handHolder('right'))"), "true");
    EXPECT_NEAR(Placement()[0] - before[0], 0.04, 1e-4);

    EXPECT_NEAR(Number(L, "VRCompanion.HAND_TOOL_HANDLE_OFFSETS.chainsaw.position.x"), 0.056, 1e-6) << "the chainsaw's offset is not touched";
}

TEST_F(VirtualGamepadHandToolsOffsetTuningTest, ABadToolActionOrNumberAnswersWithUsageAndChangesNothing) {
    ASSERT_NO_FATAL_FAILURE(StartWithTheLanceInTheRightHand());
    const std::vector<double> before = Placement();
    for (const char* arguments : { ", 'othermodtool', 'nudge', '0', '0', '0'", ", 'lance', 'wiggle', '0', '0', '0'", ", 'lance', 'nudge', 'a', '0', '0'",
                                   ", 'lance', 'nudge', '0.1'", ", 'lance', 'turn'", ", 'lance', 'nudge', '9', '0', '0'" }) {
        const std::string answer = Command(arguments);
        EXPECT_NE(answer.find("Usage"), std::string::npos) << arguments << " -> " << answer;
    }
    const std::vector<double> after = Placement();
    for (size_t i = 0; i < before.size(); ++i) {
        EXPECT_NEAR(after[i], before[i], 1e-6) << "value " << i;
    }
}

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

namespace {

constexpr const char* kProbeTag = "[FS25_VR] Hand Tool probe: ";

class VirtualGamepadHandToolsDescribeUnsupportedTest : public CompanionModTest {
protected:
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge{ headset.manager, nullptr };

    void StartHolding(const std::string& toolOptions = "{}") {
        headset.SetHeadPose(HandAt(0.0f, 0.0f, 0.0f));
        ASSERT_NO_FATAL_FAILURE(StartHandToolsMod(L, bridge));
        SetGameTime(10000);
        ASSERT_EQ(RunLuauChunk(L, "_G.otherTool = StubHandTool.otherModTool(foot.player, " + toolOptions + "); StubHandTool.hold(otherTool)",
                               "=holdOtherModTool"), 0);
    }

    std::string RunCommand() {
        s_capturedLogs.clear();
        return EvalLua(L, "runCommand('vrHandToolsDiagnostics')");
    }
    std::vector<std::string> Probe() {
        std::vector<std::string> lines;
        for (const auto& line : s_capturedLogs) {
            if (line.rfind(kProbeTag, 0) == 0) lines.push_back(line.substr(std::string(kProbeTag).size()));
        }
        return lines;
    }
    static bool AnyLineHas(const std::vector<std::string>& lines, const std::string& text) {
        for (const auto& line : lines) {
            if (line.find(text) != std::string::npos) return true;
        }
        return false;
    }
    static std::string LineWith(const std::vector<std::string>& lines, std::initializer_list<const char*> texts) {
        for (const auto& line : lines) {
            bool all = true;
            for (const char* text : texts) all = all && line.find(text) != std::string::npos;
            if (all) return line;
        }
        return "";
    }
    static std::string Joined(const std::vector<std::string>& lines) {
        std::string all;
        for (const auto& line : lines) all += line + "\n";
        return all;
    }
};

}

TEST_F(VirtualGamepadHandToolsDescribeUnsupportedTest, HoldingAnotherModsToolTheCommandLogsTheToolsConfigFileName) {
    ASSERT_NO_FATAL_FAILURE(StartHolding());

    RunCommand();

    const auto lines = Probe();
    EXPECT_TRUE(AnyLineHas(lines, "config file: mods/FS25_OtherMod/handTools/otherModTool.xml")) << Joined(lines);
}

TEST_F(VirtualGamepadHandToolsDescribeUnsupportedTest, EverySpecTableIsLoggedOneLevelDeepWithEachFieldsNameTypeAndShortValue) {
    ASSERT_NO_FATAL_FAILURE(StartHolding());

    RunCommand();

    const auto lines = Probe();
    EXPECT_FALSE(LineWith(lines, { "spec_otherModTool.charge (number) = 5" }).empty()) << Joined(lines);
    EXPECT_FALSE(LineWith(lines, { "spec_otherModTool.isReeling (boolean) = false" }).empty()) << Joined(lines);
    EXPECT_FALSE(LineWith(lines, { "spec_otherModTool.lines (table) = 3 keys" }).empty()) << "a table by its key count: " << Joined(lines);
    EXPECT_FALSE(LineWith(lines, { "spec_otherModTool.onBite (function)" }).empty()) << Joined(lines);
    EXPECT_FALSE(LineWith(lines, { "spec_otherModLine.length (number) = 12.5" }).empty()) << "every spec_ table, not only the first: " << Joined(lines);

    const std::string label = LineWith(lines, { "spec_otherModTool.label (string)" });
    EXPECT_NE(label.find("\"A rather long"), std::string::npos) << label;
    EXPECT_EQ(label.find("written to the log file"), std::string::npos) << "a long string is cut short: " << label;

    const std::string node = LineWith(lines, { "spec_otherModTool.bobberNode (number)" });
    EXPECT_NE(node.find("\"otherModBobber\""), std::string::npos) << "a node is named: " << node;
}

TEST_F(VirtualGamepadHandToolsDescribeUnsupportedTest, EachSpecializationsGlobalClassIsLoggedWithItsFunctionNamesHandlersKeptOnTheClassOnlyIncluded) {
    ASSERT_NO_FATAL_FAILURE(StartHolding());

    RunCommand();

    const auto lines = Probe();
    const std::string line = LineWith(lines, { "class OtherModHandTool", "otherModTool" });
    EXPECT_NE(line.find("onUseAction"), std::string::npos) << "the use handler is on the class only: " << Joined(lines);
    EXPECT_NE(line.find("onRollAction"), std::string::npos) << Joined(lines);
    EXPECT_EQ(LineWith(lines, { "spec_otherModLine", "class" }), "") << "a spec table without a class has no class line: " << Joined(lines);
}

TEST_F(VirtualGamepadHandToolsDescribeUnsupportedTest, TheFunctionsOnTheToolsTypeAreLogged) {
    ASSERT_NO_FATAL_FAILURE(StartHolding());

    RunCommand();

    const auto lines = Probe();
    const std::string line = LineWith(lines, { "type otherModTool", "functions" });
    EXPECT_NE(line.find("getFloatDepth"), std::string::npos) << Joined(lines);
    EXPECT_NE(line.find("isOtherModReeling"), std::string::npos) << Joined(lines);
}

TEST_F(VirtualGamepadHandToolsDescribeUnsupportedTest, EveryRegisteredActionEventIsLoggedWithItsCallbacksNameAndTheEdgesItFiresOn) {
    ASSERT_NO_FATAL_FAILURE(StartHolding());

    RunCommand();

    const auto lines = Probe();
    const std::string use = LineWith(lines, { "action event ACTIVATE_HANDTOOL" });
    EXPECT_NE(use.find("OtherModHandTool.onUseAction"), std::string::npos) << "the callback is named from the class: " << Joined(lines);
    EXPECT_NE(use.find("press"), std::string::npos) << use;
    EXPECT_NE(use.find("release"), std::string::npos) << use;
    EXPECT_EQ(use.find("every frame"), std::string::npos) << use;

    const std::string roll = LineWith(lines, { "action event AXIS_ROTATE_HANDTOOL" });
    EXPECT_NE(roll.find("OtherModHandTool.onRollAction"), std::string::npos) << Joined(lines);
    EXPECT_NE(roll.find("every frame"), std::string::npos) << roll;
    EXPECT_EQ(roll.find("press"), std::string::npos) << roll;
    EXPECT_EQ(roll.find("release"), std::string::npos) << roll;

    const std::string nudge = LineWith(lines, { "action event AXIS_OTHERMOD_NUDGE" });
    EXPECT_NE(nudge.find("callback not found"), std::string::npos) << "a callback that is on no class is said so: " << Joined(lines);
    EXPECT_NE(nudge.find("release"), std::string::npos) << nudge;
    EXPECT_EQ(nudge.find("press"), std::string::npos) << nudge;
}

TEST_F(VirtualGamepadHandToolsDescribeUnsupportedTest, TheNodesBelowTheToolsRootAreLoggedByNameToAFixedDepth) {
    ASSERT_NO_FATAL_FAILURE(StartHolding());

    RunCommand();

    const auto lines = Probe();
    EXPECT_FALSE(LineWith(lines, { "node otherModRoot/otherModFirstPerson" }).empty()) << Joined(lines);
    EXPECT_FALSE(LineWith(lines, { "node otherModRoot/otherModRod/otherModGuide" }).empty()) << Joined(lines);
    const std::string tip = LineWith(lines, { "node otherModRoot/otherModRod/otherModGuide/otherModTip" });
    EXPECT_FALSE(tip.empty()) << Joined(lines);
    EXPECT_NE(tip.find("1 child not listed"), std::string::npos) << "the depth cut is said: " << tip;
    EXPECT_EQ(Joined(lines).find("otherModFloat"), std::string::npos) << "below the depth, a node is not named: " << Joined(lines);
}

TEST_F(VirtualGamepadHandToolsDescribeUnsupportedTest, TheLogSaysWhetherTheGamePlacedTheToolThroughAttachToolToCamera) {
    ASSERT_NO_FATAL_FAILURE(StartHolding());
    RunCommand();
    EXPECT_FALSE(LineWith(Probe(), { "placement: through attachToolToCamera" }).empty()) << Joined(Probe());

    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.thirdPerson(foot.player, true)", "=thirdPerson"), 0);
    RunCommand();
    EXPECT_FALSE(LineWith(Probe(), { "placement: not through attachToolToCamera" }).empty()) << Joined(Probe());
    EXPECT_TRUE(LineWith(Probe(), { "placement: through attachToolToCamera" }).empty());
}

TEST_F(VirtualGamepadHandToolsDescribeUnsupportedTest, AToolTheGameNeverPlacedThroughTheCameraIsDescribedToo) {
    headset.SetHeadPose(HandAt(0.0f, 0.0f, 0.0f));
    ASSERT_NO_FATAL_FAILURE(StartHandToolsMod(L, bridge));
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.thirdPerson(foot.player, true)", "=thirdPerson"), 0);
    ASSERT_EQ(RunLuauChunk(L, "_G.otherTool = StubHandTool.otherModTool(foot.player); StubHandTool.hold(otherTool)", "=hold"), 0);

    RunCommand();

    const auto lines = Probe();
    EXPECT_FALSE(LineWith(lines, { "config file: mods/FS25_OtherMod" }).empty()) << Joined(lines);
    EXPECT_FALSE(LineWith(lines, { "placement: not through attachToolToCamera" }).empty()) << Joined(lines);
}

TEST_F(VirtualGamepadHandToolsDescribeUnsupportedTest, WithoutThePlacementWrapThePlacementPathIsSaidToBeUnknownNotToBeAnotherPath) {
    headset.SetHeadPose(HandAt(0.0f, 0.0f, 0.0f));
    StartOptions options;
    options.variant = "missing";
    ASSERT_NO_FATAL_FAILURE(StartHandToolsMod(L, bridge, options));
    ASSERT_EQ(RunLuauChunk(L, "_G.otherTool = StubHandTool.otherModTool(foot.player); StubHandTool.hold(otherTool)", "=hold"), 0);
    ASSERT_EQ(EvalLua(L, "tostring(StubHandTool.cameraAttaches)"), "1") << "the game did place the tool in front of the camera";

    RunCommand();

    const auto lines = Probe();
    EXPECT_FALSE(LineWith(lines, { "config file: mods/FS25_OtherMod" }).empty()) << "the tool is described all the same: " << Joined(lines);
    EXPECT_FALSE(LineWith(lines, { "placement: unknown (the placement wrap is not installed)" }).empty()) << Joined(lines);
    EXPECT_TRUE(LineWith(lines, { "not through attachToolToCamera" }).empty()) << Joined(lines);
}

TEST_F(VirtualGamepadHandToolsDescribeUnsupportedTest, TheOneLineAnswerStaysTheSameAndOnlySaysTheToolIsUnsupported) {
    ASSERT_NO_FATAL_FAILURE(StartHolding());

    const std::string reply = RunCommand();

    EXPECT_EQ(reply, EvalLua(L, "VRCompanion:getHandToolsDiagnostics()")) << "the answer is the one-line diagnostics";
    EXPECT_NE(reply.find("held Hand Tool: unsupported | in the Tool Hand: no (the Hand Tool is not supported)"), std::string::npos) << reply;
    EXPECT_EQ(reply.find("probe"), std::string::npos) << "the description goes to the log, not into the answer: " << reply;
    EXPECT_EQ(reply.find("config file"), std::string::npos) << reply;
}

TEST_F(VirtualGamepadHandToolsDescribeUnsupportedTest, WithNothingHeldTheCommandLogsExactlyTheLinesItsAnswerHas) {
    headset.SetHeadPose(HandAt(0.0f, 0.0f, 0.0f));
    ASSERT_NO_FATAL_FAILURE(StartHandToolsMod(L, bridge));
    SetGameTime(10000);

    const std::string reply = RunCommand();

    EXPECT_NE(reply.find("held Hand Tool: none"), std::string::npos) << reply;
    EXPECT_TRUE(Probe().empty()) << Joined(Probe());
    int fields = 1;
    for (size_t at = reply.find(" | "); at != std::string::npos; at = reply.find(" | ", at + 3)) ++fields;
    EXPECT_EQ(static_cast<int>(s_capturedLogs.size()), fields) << reply;
}

TEST_F(VirtualGamepadHandToolsDescribeUnsupportedTest, WithASupportedToolHeldTheCommandLogsExactlyTheLinesItsAnswerHas) {
    headset.SetHeadPose(HandAt(0.0f, 0.0f, 0.0f));
    ASSERT_NO_FATAL_FAILURE(StartHandToolsMod(L, bridge));
    SetGameTime(10000);
    ASSERT_NO_FATAL_FAILURE(HoldLance(L));

    const std::string reply = RunCommand();

    EXPECT_NE(reply.find("held Hand Tool: lance (supported)"), std::string::npos) << reply;
    EXPECT_TRUE(Probe().empty()) << Joined(Probe());
    int fields = 1;
    for (size_t at = reply.find(" | "); at != std::string::npos; at = reply.find(" | ", at + 3)) ++fields;
    EXPECT_EQ(static_cast<int>(s_capturedLogs.size()), fields) << reply;
}

TEST_F(VirtualGamepadHandToolsDescribeUnsupportedTest, AnotherPlayersToolIsNeverDescribed) {
    headset.SetHeadPose(HandAt(0.0f, 0.0f, 0.0f));
    ASSERT_NO_FATAL_FAILURE(StartHandToolsMod(L, bridge));
    SetGameTime(10000);
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        local pitch = StubScene.newNode("remotePitch", 0, 4, 1.7, 4)
        local remote = setmetatable({ isOwner = false, camera = { isFirstPerson = true, pitchNode = pitch } }, { __index = _G.Player })
        _G.remoteTool = StubHandTool.makeTool(remote, "remoteTool", "spec_remoteTool")
        remoteTool.configFileName = "mods/FS25_Remote/handTools/remote.xml"
        remoteTool.isHeld = true
        remoteTool.carryingPlayer = remote
        remote.currentHandTool = remoteTool
        remoteTool:attachTool()
    )luau", "=remoteTool"), 0);

    const std::string reply = RunCommand();

    EXPECT_NE(reply.find("held Hand Tool: none"), std::string::npos) << reply;
    EXPECT_TRUE(Probe().empty()) << Joined(Probe());
    for (const auto& line : s_capturedLogs) EXPECT_EQ(line.find("remote.xml"), std::string::npos) << line;
}

TEST_F(VirtualGamepadHandToolsDescribeUnsupportedTest, AnotherPlayersToolAttachedWhileTheLocalPlayerHoldsOneDoesNotReplaceTheLocalDescription) {
    ASSERT_NO_FATAL_FAILURE(StartHolding());
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        local pitch = StubScene.newNode("remotePitch", 0, 4, 1.7, 4)
        local remote = setmetatable({ isOwner = false, camera = { isFirstPerson = true, pitchNode = pitch } }, { __index = _G.Player })
        _G.remoteTool = StubHandTool.makeTool(remote, "remoteTool", "spec_remoteTool")
        remoteTool.configFileName = "mods/FS25_Remote/handTools/remote.xml"
        remoteTool.isHeld = true
        remoteTool.carryingPlayer = remote
        remote.currentHandTool = remoteTool
        remoteTool:attachTool()
    )luau", "=remoteTool"), 0);

    RunCommand();

    const auto lines = Probe();
    EXPECT_FALSE(LineWith(lines, { "config file: mods/FS25_OtherMod" }).empty()) << Joined(lines);
    EXPECT_TRUE(LineWith(lines, { "remote.xml" }).empty()) << Joined(lines);
}

TEST_F(VirtualGamepadHandToolsDescribeUnsupportedTest, ASpecTableThatThrowsWhenReadGivesAPartialDescriptionAndNoError) {
    ASSERT_NO_FATAL_FAILURE(StartHolding("{ brokenSpec = true }"));

    std::string reply;
    ASSERT_NO_THROW(reply = RunCommand());

    EXPECT_NE(reply.find("held Hand Tool: unsupported"), std::string::npos) << "the command still answers: " << reply;
    const auto lines = Probe();
    EXPECT_FALSE(LineWith(lines, { "spec_otherModBroken.first (number) = 1" }).empty()) << "what can be read of the table is there: " << Joined(lines);
    EXPECT_FALSE(LineWith(lines, { "spec_otherModBroken.last (number) = 2" }).empty()) << Joined(lines);
    EXPECT_FALSE(LineWith(lines, { "spec_otherModBroken.gone", "could not be read", "is gone" }).empty()) << "what cannot says so: " << Joined(lines);
    EXPECT_FALSE(LineWith(lines, { "spec_otherModTool.charge (number) = 5" }).empty()) << "and the other tables are described as ever";
    EXPECT_FALSE(LineWith(lines, { "node otherModRoot/otherModRod" }).empty()) << "and so are the nodes";
    for (const auto& line : s_capturedLogs) EXPECT_EQ(line.find("Error"), std::string::npos) << line;
}

namespace {

int LeftOutCount(const std::string& line) {
    const size_t more = line.find(" more ");
    if (more == std::string::npos) return -1;
    size_t first = more;
    while (first > 0 && std::isdigit(static_cast<unsigned char>(line[first - 1]))) --first;
    return first == more ? -1 : std::stoi(line.substr(first, more - first));
}

int CountLinesStartingWith(const std::vector<std::string>& lines, const std::string& prefix) {
    int count = 0;
    for (const auto& line : lines) count += line.rfind(prefix, 0) == 0 ? 1 : 0;
    return count;
}

}

TEST_F(VirtualGamepadHandToolsDescribeUnsupportedTest, ASpecTableWithManyFieldsIsCutAndTheLeftOutCountIsLogged) {
    ASSERT_NO_FATAL_FAILURE(StartHolding("{ extraSpecFields = 100 }"));

    RunCommand();

    const auto lines = Probe();
    const int shown = CountLinesStartingWith(lines, "spec_otherModTool.");
    EXPECT_GT(shown, 5) << "a good part of the table is there";
    EXPECT_LT(shown, 106) << "but not all of it";
    const int leftOut = LeftOutCount(LineWith(lines, { "spec_otherModTool: ", "more fields left out" }));
    EXPECT_GT(leftOut, 0) << Joined(lines);
    EXPECT_EQ(shown + leftOut, 106) << "what is shown and what is left out are the fields of the table";
    EXPECT_EQ(CountLinesStartingWith(lines, "spec_otherModLine."), 1) << "another spec table has its own cap";
}

TEST_F(VirtualGamepadHandToolsDescribeUnsupportedTest, ASpecTableOfAFewDozenFieldsIsShownWholeSoTheFieldsThatSortLastAreThere) {
    ASSERT_NO_FATAL_FAILURE(StartHolding("{ extraSpecFields = 80 }"));

    RunCommand();

    const auto lines = Probe();
    EXPECT_FALSE(LineWith(lines, { "spec_otherModTool.extra80 (number) = 80" }).empty()) << Joined(lines);
    EXPECT_TRUE(LineWith(lines, { "spec_otherModTool: ", "more fields left out" }).empty()) << "nothing was cut: " << Joined(lines);
}

TEST_F(VirtualGamepadHandToolsDescribeUnsupportedTest, ASmallTableFieldIsOpenedOneLevelWithEachEntrysNameTypeAndShortValue) {
    ASSERT_NO_FATAL_FAILURE(StartHolding("{ nestedTables = true }"));

    RunCommand();

    const auto lines = Probe();
    EXPECT_FALSE(LineWith(lines, { "spec_otherModTool.nested (table) = 3 keys" }).empty()) << "the table's own line stays: " << Joined(lines);
    EXPECT_FALSE(LineWith(lines, { "spec_otherModTool.nested.speed (number) = 2.5" }).empty()) << Joined(lines);
    EXPECT_FALSE(LineWith(lines, { "spec_otherModTool.nested.name (string) = \"reel\"" }).empty()) << Joined(lines);
    EXPECT_FALSE(LineWith(lines, { "spec_otherModTool.nested.inner (table) = 1 keys" }).empty()) << Joined(lines);
    EXPECT_FALSE(LineWith(lines, { "spec_otherModTool.lines.1 (number) = 1" }).empty()) << "a list too: " << Joined(lines);
    EXPECT_TRUE(LineWith(lines, { "nested.inner.deep" }).empty()) << "but only one level: " << Joined(lines);
    EXPECT_TRUE(LineWith(lines, { "spec_otherModTool.emptyTable." }).empty()) << Joined(lines);
}

TEST_F(VirtualGamepadHandToolsDescribeUnsupportedTest, ABigTableIsOnlyCountedNotOpened) {
    ASSERT_NO_FATAL_FAILURE(StartHolding("{ bigTable = 100 }"));

    RunCommand();

    const auto lines = Probe();
    EXPECT_FALSE(LineWith(lines, { "spec_otherModTool.bigTable (table) = 100 keys" }).empty()) << Joined(lines);
    EXPECT_EQ(CountLinesStartingWith(lines, "spec_otherModTool.bigTable."), 0) << "a table past the cap is not opened";
}

TEST_F(VirtualGamepadHandToolsDescribeUnsupportedTest, AnEntityNamedLikeAFileIsNotCalledANode) {
    ASSERT_NO_FATAL_FAILURE(StartHolding("{ pathNamedNode = true }"));

    RunCommand();

    const auto lines = Probe();
    const std::string image = LineWith(lines, { "spec_otherModTool.guiImage (number)" });
    ASSERT_FALSE(image.empty()) << Joined(lines);
    EXPECT_EQ(image.find("(node"), std::string::npos) << "a number that is an id of an image or a sound is a number: " << image;
    EXPECT_NE(LineWith(lines, { "spec_otherModTool.bobberNode (number)" }).find("(node \"otherModBobber\")"), std::string::npos)
        << "a node is still named";
}

TEST_F(VirtualGamepadHandToolsDescribeUnsupportedTest, TheEnginesRootNodeIdAsAPlainNumberIsNotCalledANode) {
    ASSERT_NO_FATAL_FAILURE(StartHolding());
    ASSERT_EQ(RunLuauChunk(L, "StubScene.nodes[1] = { name = 'RootNode', parent = 0 }; otherTool.spec_otherModTool.direction = 1", "=root"), 0);

    RunCommand();

    const auto lines = Probe();
    const std::string direction = LineWith(lines, { "spec_otherModTool.direction (number)" });
    EXPECT_EQ(direction, "spec_otherModTool.direction (number) = 1") << "an id of 1 is far more often a count or a direction";
}

TEST_F(VirtualGamepadHandToolsDescribeUnsupportedTest, AClassWithManyFunctionsIsCutAndTheLeftOutCountIsLogged) {
    ASSERT_NO_FATAL_FAILURE(StartHolding("{ extraClassFunctions = 100 }"));

    RunCommand();

    const auto lines = Probe();
    const std::string line = LineWith(lines, { "class OtherModHandTool", "more left out" });
    ASSERT_FALSE(line.empty()) << Joined(lines);
    const size_t listStart = line.find("functions: ") + std::string("functions: ").size();
    const std::string list = line.substr(listStart, line.find(" (and ") - listStart);
    int shown = 1;
    for (size_t at = list.find(", "); at != std::string::npos; at = list.find(", ", at + 2)) ++shown;
    EXPECT_GT(shown, 5);
    EXPECT_LT(shown, 102);
    EXPECT_EQ(shown + LeftOutCount(line), 102) << line;
}

TEST_F(VirtualGamepadHandToolsDescribeUnsupportedTest, ATreeWithManyNodesIsCutAndTheLeftOutCountIsLogged) {
    // Within three levels the tool has FirstPerson, Rod, Guide, Tip and 100 more children of the root: 104 nodes.
    ASSERT_NO_FATAL_FAILURE(StartHolding("{ extraNodes = 100 }"));

    RunCommand();

    const auto lines = Probe();
    const int shown = CountLinesStartingWith(lines, "node otherModRoot/");
    EXPECT_GT(shown, 3);
    EXPECT_LT(shown, 104);
    const int leftOut = LeftOutCount(LineWith(lines, { "node tree: ", "more nodes left out" }));
    EXPECT_GT(leftOut, 0) << Joined(lines);
    EXPECT_EQ(shown + leftOut, 104);
}

TEST_F(VirtualGamepadHandToolsDescribeUnsupportedTest, ANodeThatCannotBeReadMidwayKeepsTheNodesAlreadyNamedAndTheLeftOutCount) {
    ASSERT_NO_FATAL_FAILURE(StartHolding("{ extraNodes = 100, brokenNode = true }"));

    std::string reply;
    ASSERT_NO_THROW(reply = RunCommand());

    EXPECT_NE(reply.find("held Hand Tool: unsupported"), std::string::npos) << "the command still answers: " << reply;
    const auto lines = Probe();
    EXPECT_FALSE(LineWith(lines, { "node otherModRoot/otherModRod/otherModGuide" }).empty()) << "the nodes named so far stay: " << Joined(lines);
    const int shown = CountLinesStartingWith(lines, "node otherModRoot/");
    const int leftOut = LeftOutCount(LineWith(lines, { "node tree: ", "more nodes left out" }));
    EXPECT_GT(leftOut, 0) << "the count of what was left out before the failure is kept: " << Joined(lines);
    EXPECT_EQ(shown + leftOut, 104) << "what is shown and what is left out are the nodes read before the failure";
    EXPECT_FALSE(LineWith(lines, { "node tree", "could not be read", "is gone" }).empty()) << "and the failure is said: " << Joined(lines);
    EXPECT_FALSE(LineWith(lines, { "spec_otherModTool.charge (number) = 5" }).empty()) << "and the rest of the description goes on";
}

TEST_F(VirtualGamepadHandToolsDescribeUnsupportedTest, ARunIsCappedInLinesTheMostUsefulLinesSurviveAndTheLeftOutCountIsLogged) {
    ASSERT_NO_FATAL_FAILURE(StartHolding("{ extraSpecTables = 25 }"));

    RunCommand();

    const auto lines = Probe();
    const std::string leftOutLine = LineWith(lines, { "more lines left out" });
    const int leftOut = LeftOutCount(leftOutLine);
    EXPECT_GT(leftOut, 0) << "the cut is said";
    const int shown = static_cast<int>(lines.size()) - 1;
    EXPECT_EQ(lines.back(), leftOutLine) << "and it is the last line";
    EXPECT_EQ(lines.size(), 400u) << "the cap is on the run, the left-out line included";
    EXPECT_LT(shown, 500);
    EXPECT_GE(shown + leftOut, 500) << "what is shown and what is left out are at least the fields of the 25 tables";
    EXPECT_FALSE(LineWith(lines, { "config file" }).empty()) << "the first lines survive";
    EXPECT_FALSE(LineWith(lines, { "class OtherModHandTool" }).empty());
    EXPECT_FALSE(LineWith(lines, { "action event ACTIVATE_HANDTOOL" }).empty());
    EXPECT_FALSE(LineWith(lines, { "placement:" }).empty());
}

TEST_F(VirtualGamepadHandToolsDescribeUnsupportedTest, TheStubsUnreadableNodeNameIsRestoredWhenTheToolIsPutAway) {
    ASSERT_NO_FATAL_FAILURE(StartHolding("{ brokenSpec = true, brokenNode = true }"));
    ASSERT_EQ(RunLuauChunk(L, "_G.brokenSpecNode = otherTool.spec_otherModBroken.gone; _G.engineGetName = StubHandTool.engineGetName", "=nodes"), 0);
    EXPECT_EQ(EvalLua(L, "tostring((pcall(getName, brokenSpecNode)))"), "false") << "the name cannot be read while the tool is held";

    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.drop(otherTool)", "=drop"), 0);

    EXPECT_EQ(EvalLua(L, "tostring((pcall(getName, brokenSpecNode)))"), "true") << "and can once it is put away";
    EXPECT_EQ(EvalLua(L, "getName(brokenSpecNode)"), "otherModBroken");
    EXPECT_EQ(EvalLua(L, "tostring(getName == engineGetName)"), "true") << "the engine's own function is back, not a wrapper of it";
}

namespace {

constexpr const char* kSnapshotHelpers = R"luau(
    function _G.snapshot()
        local parts = {}
        local function add(text) parts[#parts + 1] = text end
        local function functionsOf(label, t)
            local names = {}
            for name, value in pairs(t) do names[#names + 1] = tostring(name) .. "=" .. tostring(value) end
            table.sort(names)
            add(label .. ": " .. table.concat(names, ";"))
        end
        functionsOf("HandTool", _G.HandTool)
        functionsOf("Player", _G.Player)
        functionsOf("PlayerTargeter", _G.PlayerTargeter)
        functionsOf("OtherModHandTool", _G.OtherModHandTool)
        functionsOf("type", otherTool.type.functions)
        functionsOf("tool", otherTool)
        for index, event in ipairs(otherTool.actionEvents) do functionsOf("event" .. index, event) end
        for name, spec in pairs(otherTool) do
            if type(name) == "string" and name:sub(1, 5) == "spec_" then functionsOf(name, spec) end
        end
        add("parent " .. tostring(getParent(otherTool.rootNode)))
        add("translation " .. table.concat({ getTranslation(otherTool.rootNode) }, ","))
        add("world " .. table.concat({ getWorldTranslation(otherTool.rootNode) }, ","))
        add("uses " .. #StubHandTool.useCalls)
        return table.concat(parts, "\n")
    end
)luau";

}

TEST_F(VirtualGamepadHandToolsDescribeUnsupportedTest, RunningTheCommandChangesNothingAboutTheToolNorInstallsAWrapOnTheGamesFunctions) {
    ASSERT_NO_FATAL_FAILURE(StartHolding());
    ASSERT_EQ(RunLuauChunk(L, kSnapshotHelpers, "=snapshotHelpers"), 0);
    ASSERT_EQ(RunLuauChunk(L, "_G.before = snapshot()", "=before"), 0);

    RunCommand();
    ASSERT_FALSE(Probe().empty());
    RunCommand();

    ASSERT_EQ(RunLuauChunk(L, "_G.after = snapshot()", "=after"), 0);
    EXPECT_EQ(EvalLua(L, "before == after"), "true") << "before:\n" << EvalLua(L, "before") << "\nafter:\n" << EvalLua(L, "after");
    EXPECT_GT(EvalLua(L, "#before").size(), 0u);
}

TEST_F(VirtualGamepadHandToolsDescribeUnsupportedTest, TheToolsPlacementLookRayAndTriggerAreTheSameBeforeAndAfterTheCommand) {
    ASSERT_NO_FATAL_FAILURE(StartHolding());
    PICK_UP(kRight, 0.25f, -0.10f, -0.30f);
    FRAMES(2);
    const std::string placement = "tostring(getParent(otherTool.rootNode)) .. ':' .. table.concat({ getWorldTranslation(otherTool.rootNode) }, ',')";
    const std::string ray = "table.concat({ StubHandTool.lastRay() }, ',')";
    const std::string placementBefore = EvalLua(L, placement);
    const std::string rayBefore = EvalLua(L, ray);
    ASSERT_NE(rayBefore, "");
    EXPECT_EQ(EvalLua(L, "isBelow(otherTool.rootNode, foot.cam.pitchNode)"), "true") << "the game's placement, in front of the camera";

    RunCommand();
    FRAMES(2);

    EXPECT_EQ(EvalLua(L, placement), placementBefore) << "the tool stays where the game put it";
    EXPECT_EQ(EvalLua(L, ray), rayBefore) << "the look ray is the head's, as before";

    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.useCalls = {}", "=forgetUses"), 0);
    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(3);
    EXPECT_EQ(EvalLua(L, "#StubHandTool.useCalls"), "0") << "the Tool Hand's trigger does not use another mod's tool";
    RunCommand();
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "#StubHandTool.useCalls"), "0");
    headset.SetHandInputs(kRight, Trigger(0.0f));
    FRAMES(2);
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.pressUseBinding(otherTool, 1); StubHandTool.pressUseBinding(otherTool, 0)", "=binding"), 0);
    EXPECT_EQ(EvalLua(L, "#StubHandTool.useCalls"), "2") << "the game's handler is still called on press and release, once each";
    EXPECT_EQ(EvalLua(L, "StubHandTool.useCalls[1].value"), "1");
    EXPECT_EQ(EvalLua(L, "StubHandTool.useCalls[2].value"), "0");
}

TEST_F(VirtualGamepadHandToolsDescribeUnsupportedTest, RunningTheCommandAgainAfterSomethingHappenedShowsWhatChanged) {
    ASSERT_NO_FATAL_FAILURE(StartHolding());
    RunCommand();
    EXPECT_FALSE(LineWith(Probe(), { "spec_otherModTool.isReeling (boolean) = false" }).empty());

    ASSERT_EQ(RunLuauChunk(L, "otherTool.spec_otherModTool.isReeling = true; otherTool.spec_otherModTool.charge = 9", "=cast"), 0);
    RunCommand();

    const auto lines = Probe();
    EXPECT_FALSE(LineWith(lines, { "spec_otherModTool.isReeling (boolean) = true" }).empty()) << Joined(lines);
    EXPECT_FALSE(LineWith(lines, { "spec_otherModTool.charge (number) = 9" }).empty()) << Joined(lines);
}

namespace {

constexpr const char* kHapticsHelpers = R"luau(
    function _G.barRay() return { StubHandTool.barRay(saw) } end
    function _G.plantTreeAtTheBar() _G.barTree = StubHandTool.treeAcross(barRay(), 0.3, 0.15) end
    function _G.sawState()
        local s = saw.spec_chainsaw.currentCutState
        if s == ChainsawCutState.CUTTING then return "cutting" end
        if s == ChainsawCutState.DELIMBING then return "delimbing" end
        return "idle"
    end
)luau";

// A hand held so that the grip frame's fingers (and the bar along them) point level, the way a chainsaw is held.
constexpr float kBarForward = 1.4f;

class VirtualGamepadHandToolsHapticsTest : public CompanionModTest {
protected:
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge{ headset.manager, nullptr };
    std::string stubs;
    std::string gameStubs;

    void Start() {
        headset.SetHeadPose(HandAt(0.0f, 0.0f, 0.0f));
        stubs = StubChunk("xml_settings") + ChainsawStubs();
        gameStubs = FlashlightGame();
        StartOptions options;
        options.extraStubs = stubs.c_str();
        options.gameStubs = gameStubs.c_str();
        ASSERT_NO_FATAL_FAILURE(StartHandToolsMod(L, bridge, options));
        ASSERT_EQ(RunLuauChunk(L, kHapticsHelpers, "=hapticsHelpers"), 0);
        ASSERT_EQ(RunLuauChunk(L, "runCommand('vrVirtualGamepad', 'on')", "=padOn"), 0);
        SetGameTime(10000);
    }

    void AimHand(uint32_t hand, float x, float y, float z, float pitch, float yaw) {
        headset.SetHandPose(hand, HandAt(x, y, z, pitch, yaw));
        headset.SetHandGripPose(hand, HandAt(x, y, z, pitch, yaw));
    }

    void PickUpToolHand(uint32_t hand) {
        const float side = hand == kRight ? 1.0f : -1.0f;
        PICK_UP(hand, 0.25f * side, -0.35f, -0.30f);
        AimHand(hand, 0.25f * side, -0.35f, -0.30f, kBarForward, 0.9f * side);
        FRAMES(2);
        ASSERT_EQ(EvalLua(L, std::string("VRCompanion:isHandHoldingHandTool(") + std::to_string(hand) + ")"), "true")
            << EvalLua(L, "VRCompanion:getHandToolsDiagnostics()");
    }

    void HoldTheChainsawIn(uint32_t hand) {
        ASSERT_NO_FATAL_FAILURE(Start());
        ASSERT_NO_FATAL_FAILURE(HoldChainsaw(L));
        ASSERT_EQ(RunLuauChunk(L, hand == kLeft ? "runCommand('vrToolHand', 'left')" : "runCommand('vrToolHand', 'right')", "=toolHand"), 0);
        ASSERT_NO_FATAL_FAILURE(PickUpToolHand(hand));
    }

    void HoldTheLanceIn(uint32_t hand) {
        ASSERT_NO_FATAL_FAILURE(Start());
        ASSERT_NO_FATAL_FAILURE(HoldLance(L));
        ASSERT_EQ(RunLuauChunk(L, hand == kLeft ? "runCommand('vrToolHand', 'left')" : "runCommand('vrToolHand', 'right')", "=toolHand"), 0);
        ASSERT_NO_FATAL_FAILURE(PickUpToolHand(hand));
    }

    void HoldTheFlashlightIn(uint32_t hand) {
        ASSERT_NO_FATAL_FAILURE(Start());
        ASSERT_NO_FATAL_FAILURE(HoldFlashlight(L));
        ASSERT_EQ(RunLuauChunk(L, hand == kLeft ? "runCommand('vrToolHand', 'left')" : "runCommand('vrToolHand', 'right')", "=toolHand"), 0);
        ASSERT_NO_FATAL_FAILURE(PickUpToolHand(hand));
    }

    size_t PulsesTo(int hand) const {
        size_t count = 0;
        for (const auto& pulse : headset.HapticPulses()) {
            if (pulse.hand == hand) ++count;
        }
        return count;
    }
    float StrongestTo(int hand) const {
        float strongest = 0.0f;
        for (const auto& pulse : headset.HapticPulses()) {
            if (pulse.hand == hand) strongest = std::max(strongest, pulse.amplitude);
        }
        return strongest;
    }
    float WeakestTo(int hand) const {
        float weakest = 1.0f;
        for (const auto& pulse : headset.HapticPulses()) {
            if (pulse.hand == hand) weakest = std::min(weakest, pulse.amplitude);
        }
        return weakest;
    }
    void ForgetPulses() { headset.runtime->controllers.hapticPulses.clear(); }

    int LongestSilenceTo(int hand, int frames) {
        int longest = 0, current = 0;
        for (int i = 0; i < frames; ++i) {
            const size_t before = PulsesTo(hand);
            FRAMES(1);
            if (PulsesTo(hand) > before) {
                current = 0;
            } else {
                longest = std::max(longest, ++current);
            }
        }
        return longest;
    }

    bool Spraying() { return EvalLua(L, "lance.spec_highPressureWasherLance.isActivated") == "true"; }
    std::string SawState() { return EvalLua(L, "sawState()"); }
    std::string Dump() { return EvalLua(L, "VRCompanion:getHandToolsDiagnostics()"); }
};

}

TEST_F(VirtualGamepadHandToolsHapticsTest, TheChainsawInTheToolHandIsSilentUntilTheTriggerIsHeldThenBuzzesItLightly) {
    ASSERT_NO_FATAL_FAILURE(HoldTheChainsawIn(kRight));
    ForgetPulses();
    FRAMES(10);
    ASSERT_EQ(SawState(), "idle");
    EXPECT_EQ(PulsesTo(kRight), 0u) << "a saw that is only held does not buzz the Tool Hand, as a lance that is not spraying";

    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(2);
    ASSERT_EQ(SawState(), "delimbing") << "no tree for the bar: the motor revs";
    ForgetPulses();
    FRAMES(10);
    EXPECT_GE(PulsesTo(kRight), 3u) << "the revving motor buzzes it";
    EXPECT_GT(WeakestTo(kRight), 0.0f);
    EXPECT_LT(StrongestTo(kRight), 0.5f) << "lightly";
    EXPECT_EQ(PulsesTo(kLeft), 0u) << "and only that hand";

    headset.SetHandInputs(kRight, Trigger(0.0f));
    FRAMES(3);
    ForgetPulses();
    FRAMES(10);
    EXPECT_EQ(SawState(), "idle");
    EXPECT_EQ(PulsesTo(kRight), 0u) << "and letting go of the trigger ends the buzz";
}

TEST_F(VirtualGamepadHandToolsHapticsTest, TheChainsawsBuzzEndsWhenTheToolHandIsUntrackedOrTheChainsawIsPutAway) {
    ASSERT_NO_FATAL_FAILURE(HoldTheChainsawIn(kRight));
    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(5);
    ASSERT_GE(PulsesTo(kRight), 1u);

    headset.SetHandTracked(kRight, false);
    FRAMES(3);
    ForgetPulses();
    FRAMES(10);
    EXPECT_EQ(PulsesTo(kRight), 0u) << "an untracked Tool Hand is not pulsed";

    headset.SetHandTracked(kRight, true);
    FRAMES(5);
    ASSERT_GE(PulsesTo(kRight), 1u) << "and it buzzes again once the hand is back and the trigger is still held";
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.drop(saw)", "=drop"), 0);
    FRAMES(3);
    ForgetPulses();
    FRAMES(10);
    EXPECT_EQ(PulsesTo(kRight), 0u) << "no chainsaw in the hand, no buzz";
}

TEST_F(VirtualGamepadHandToolsHapticsTest, TheBuzzIsContinuousNotASinglePulse) {
    ASSERT_NO_FATAL_FAILURE(HoldTheChainsawIn(kRight));
    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(2);
    ASSERT_EQ(SawState(), "delimbing");
    ForgetPulses();
    const int silence = LongestSilenceTo(kRight, 30);
    EXPECT_LE(silence, 3) << "frames of 16.7 ms without a pulse in the longest gap";
    ASSERT_GE(PulsesTo(kRight), 5u);
    const double frameMs = 16.667;
    const double durationMs = static_cast<double>(headset.HapticPulses().front().duration) / 1.0e6;
    EXPECT_GE(durationMs, (silence + 1) * frameMs - 1.0) << "a pulse covers the gap to the next one";
}

TEST_F(VirtualGamepadHandToolsHapticsTest, CuttingBuzzesTheToolHandHarderThanRevvingDoes) {
    ASSERT_NO_FATAL_FAILURE(HoldTheChainsawIn(kRight));
    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(2);
    ASSERT_EQ(SawState(), "delimbing");
    ForgetPulses();
    FRAMES(6);
    const float revving = StrongestTo(kRight);
    ASSERT_GT(revving, 0.0f);

    headset.SetHandInputs(kRight, Trigger(0.0f));
    FRAMES(4);
    ASSERT_EQ(RunLuauChunk(L, "plantTreeAtTheBar()", "=plantTree"), 0);
    FRAMES(2);
    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(2);
    ASSERT_EQ(SawState(), "cutting") << Dump();
    ForgetPulses();
    FRAMES(6);
    ASSERT_EQ(SawState(), "cutting");
    EXPECT_GT(WeakestTo(kRight), revving) << "while it cuts every pulse is stronger than the revving";
    EXPECT_LE(StrongestTo(kRight), 1.0f);
    EXPECT_EQ(PulsesTo(kLeft), 0u);
}

TEST_F(VirtualGamepadHandToolsHapticsTest, LettingGoOfTheTriggerAfterACutEndsTheBuzz) {
    ASSERT_NO_FATAL_FAILURE(HoldTheChainsawIn(kRight));
    ASSERT_EQ(RunLuauChunk(L, "plantTreeAtTheBar()", "=plantTree"), 0);
    FRAMES(2);
    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(2);
    ASSERT_EQ(SawState(), "cutting");
    ForgetPulses();
    FRAMES(4);
    const float cutting = WeakestTo(kRight);

    headset.SetHandInputs(kRight, Trigger(0.0f));
    FRAMES(4);
    ForgetPulses();
    FRAMES(8);
    EXPECT_EQ(SawState(), "idle");
    EXPECT_EQ(PulsesTo(kRight), 0u) << "the trigger is let go: the saw is only held again, so silent";
    EXPECT_GT(cutting, 0.0f);
}

TEST_F(VirtualGamepadHandToolsHapticsTest, TheLanceSprayingPulsesTheToolHandSteadilyAndItStopsWhenTheSprayDoes) {
    ASSERT_NO_FATAL_FAILURE(HoldTheLanceIn(kRight));
    ForgetPulses();
    FRAMES(5);
    EXPECT_EQ(PulsesTo(kRight), 0u) << "a lance that is not spraying is silent";

    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(2);
    ASSERT_TRUE(Spraying());
    ForgetPulses();
    const int silence = LongestSilenceTo(kRight, 30);
    EXPECT_GE(PulsesTo(kRight), 5u);
    EXPECT_LE(silence, 3) << "steady: no long gaps";
    EXPECT_GT(WeakestTo(kRight), 0.0f);
    EXPECT_FLOAT_EQ(WeakestTo(kRight), StrongestTo(kRight));
    EXPECT_EQ(PulsesTo(kLeft), 0u) << "the other hand gets nothing";

    headset.SetHandInputs(kRight, Trigger(0.0f));
    FRAMES(3);
    ASSERT_FALSE(Spraying());
    ForgetPulses();
    FRAMES(10);
    EXPECT_EQ(PulsesTo(kRight), 0u) << "they stop when spraying stops";
}

TEST_F(VirtualGamepadHandToolsHapticsTest, TheFlashlightSendsNoPulsesWhetherItIsSwitchedOnOrOffAndNeitherHandIsPulsed) {
    ASSERT_NO_FATAL_FAILURE(HoldTheFlashlightIn(kRight));
    ForgetPulses();
    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(5);
    ASSERT_EQ(EvalLua(L, "flashlight.spec_flashlight.isActive"), "true") << "the pull switched it on";
    headset.SetHandInputs(kRight, Trigger(0.0f));
    FRAMES(5);
    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(5);
    headset.SetHandInputs(kRight, Trigger(0.0f));
    FRAMES(5);
    EXPECT_EQ(PulsesTo(kRight), 0u);
    EXPECT_EQ(PulsesTo(kLeft), 0u);
}

TEST_F(VirtualGamepadHandToolsHapticsTest, TheLeftToolHandIsTheOneThatBuzzesNotTheRightOne) {
    ASSERT_NO_FATAL_FAILURE(HoldTheLanceIn(kLeft));
    PICK_UP(kRight, 0.25f, -0.35f, -0.30f);
    ForgetPulses();
    headset.SetHandInputs(kLeft, Trigger(1.0f));
    FRAMES(2);
    ASSERT_TRUE(Spraying());
    ForgetPulses();
    FRAMES(10);
    EXPECT_GE(PulsesTo(kLeft), 3u);
    EXPECT_EQ(PulsesTo(kRight), 0u);
}

TEST_F(VirtualGamepadHandToolsHapticsTest, TheOtherHandsOwnTriggerDoesNotBuzzAnythingWhileTheToolHandIsQuiet) {
    ASSERT_NO_FATAL_FAILURE(HoldTheLanceIn(kRight));
    PICK_UP(kLeft, -0.25f, -0.35f, -0.30f);
    ForgetPulses();
    headset.SetHandInputs(kLeft, Trigger(1.0f));
    FRAMES(10);
    EXPECT_EQ(PulsesTo(kLeft), 0u);
    EXPECT_EQ(PulsesTo(kRight), 0u);
}

TEST_F(VirtualGamepadHandToolsHapticsTest, ASprayBeingStoppedWhenTheToolHandLosesTrackingStopsTheBuzz) {
    ASSERT_NO_FATAL_FAILURE(HoldTheLanceIn(kRight));
    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(3);
    ASSERT_TRUE(Spraying());
    ForgetPulses();
    FRAMES(4);
    ASSERT_GE(PulsesTo(kRight), 1u);

    headset.SetHandTracked(kRight, false);
    FRAMES(3);
    ForgetPulses();
    FRAMES(10);
    EXPECT_EQ(PulsesTo(kRight), 0u) << "an untracked Tool Hand is not pulsed";
}

TEST_F(VirtualGamepadHandToolsHapticsTest, WithHandToolsOffTheToolHandIsNotBuzzed) {
    ASSERT_NO_FATAL_FAILURE(HoldTheChainsawIn(kRight));
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrHandTools', 'off')", "=handToolsOff"), 0);
    FRAMES(2);
    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(3);
    ForgetPulses();
    FRAMES(10);
    EXPECT_EQ(PulsesTo(kRight), 0u);
    EXPECT_EQ(PulsesTo(kLeft), 0u);
}

TEST_F(VirtualGamepadHandToolsHapticsTest, TurningHandToolsOffWhileTheChainsawBuzzesStopsTheBuzzAtOnce) {
    ASSERT_NO_FATAL_FAILURE(HoldTheChainsawIn(kRight));
    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(4);
    ASSERT_EQ(SawState(), "delimbing");
    ForgetPulses();
    FRAMES(4);
    ASSERT_GE(PulsesTo(kRight), 1u);

    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrHandTools', 'off')", "=handToolsOff"), 0);
    FRAMES(3);
    ForgetPulses();
    FRAMES(10);
    EXPECT_EQ(PulsesTo(kRight), 0u);
}

TEST_F(VirtualGamepadHandToolsHapticsTest, WithMotionControllersOffNothingBuzzes) {
    ASSERT_NO_FATAL_FAILURE(HoldTheLanceIn(kRight));
    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(3);
    ASSERT_TRUE(Spraying());
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrMotionControllers', 'off')", "=motionControllersOff"), 0);
    FRAMES(3);
    ForgetPulses();
    FRAMES(10);
    EXPECT_EQ(PulsesTo(kRight), 0u);
    EXPECT_EQ(PulsesTo(kLeft), 0u);
}

TEST_F(VirtualGamepadHandToolsHapticsTest, AnUnsupportedToolInTheToolHandDoesNotBuzzIt) {
    ASSERT_NO_FATAL_FAILURE(Start());
    ASSERT_NO_FATAL_FAILURE(HoldOtherModTool(L));
    PICK_UP(kRight, 0.25f, -0.35f, -0.30f);
    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(3);
    ForgetPulses();
    FRAMES(10);
    EXPECT_EQ(PulsesTo(kRight), 0u);
    EXPECT_EQ(PulsesTo(kLeft), 0u);
}

TEST_F(VirtualGamepadHandToolsHapticsTest, TheLancePutAwayWhileItSpraysStopsTheBuzz) {
    ASSERT_NO_FATAL_FAILURE(HoldTheLanceIn(kRight));
    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(3);
    ASSERT_TRUE(Spraying());
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.drop(lance)", "=drop"), 0);
    FRAMES(3);
    ForgetPulses();
    FRAMES(10);
    EXPECT_EQ(PulsesTo(kRight), 0u) << "no tool in the hand, no buzz";
}
