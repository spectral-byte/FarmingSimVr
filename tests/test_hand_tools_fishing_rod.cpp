#include "hand_tools_test_support.h"
#include "input/virtual_gamepad.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace {

using namespace hand_tools_test;

constexpr const char* kFishingRodHelpers = R"luau(
    function _G.isWhereTheGamePutsIt(tool)
        if getParent(tool.rootNode) ~= foot.cam.pitchNode then return false end
        local x, y, z = getTranslation(tool.rootNode)
        local p = StubHandTool.CAMERA_PLACEMENT
        return math.abs(x - p.x) < 1e-6 and math.abs(y - p.y) < 1e-6 and math.abs(z - p.z) < 1e-6
    end
    function _G.isInTheHand(tool, which) return isBelow(tool.rootNode, handHolder(which)) end
    function _G.rodFaceRay() return { StubHandTool.rodFaceRay(rod) } end
    function _G.headRay() return { StubHandTool.originalGetLookRay(foot.player) } end
    function _G.targeterRay() return { StubHandTool.lastRay() } end
    function _G.sameRay(a, b)
        for i = 1, 6 do
            if a[i] == nil or b[i] == nil or math.abs(a[i] - b[i]) > 1e-3 then return false end
        end
        return true
    end
    function _G.rayText(r) return r[1] and string.format("(%.3f %.3f %.3f) -> (%.3f %.3f %.3f)", table.unpack(r)) or "none" end
    function _G.useCalls(action)
        local values = {}
        for _, call in ipairs(StubHandTool.useCalls) do
            if call.tool == "fishingRod" and call.action == action then table.insert(values, tostring(call.value)) end
        end
        return table.concat(values, ",")
    end
)luau";

constexpr float kAimPitch = 1.2f;
constexpr float kAimYaw = 1.0f;

class VirtualGamepadHandToolsFishingRodTest : public CompanionModTest {
protected:
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge{ headset.manager, nullptr };
    std::string stubs;

    void Start(const char* variant = "ok") {
        headset.SetHeadPose(HandAt(0.0f, 0.0f, 0.0f));
        stubs = StubChunk("xml_settings") + FishingRodStubs(variant);
        StartOptions options;
        options.extraStubs = stubs.c_str();
        ASSERT_NO_FATAL_FAILURE(StartHandToolsMod(L, bridge, options));
        ASSERT_EQ(RunLuauChunk(L, kFishingRodHelpers, "=fishingRodHelpers"), 0);
        ASSERT_EQ(RunLuauChunk(L, "runCommand('vrVirtualGamepad', 'on')", "=padOn"), 0);
        ASSERT_EQ(RunLuauChunk(L, "_G.overlayRenderBeforeTheRod = Overlay.render", "=overlayRender"), 0);
        SetGameTime(10000);
    }

    void StartWithTheRodInTheRightHand() {
        ASSERT_NO_FATAL_FAILURE(Start());
        ASSERT_NO_FATAL_FAILURE(HoldFishingRod(L));
        PICK_UP(kRight, 0.25f, -0.10f, -0.30f);
        AimTheHand(kRight, 0.25f, -0.10f, -0.30f);
        FRAMES(1);
        ASSERT_EQ(InTheHand("right"), "true") << Dump();
    }

    void AimTheHand(uint32_t hand, float x, float y, float z) {
        headset.SetHandPose(hand, HandAt(x, y, z, kAimPitch, kAimYaw));
        headset.SetHandGripPose(hand, HandAt(x, y, z, kAimPitch, kAimYaw));
    }

    void HoldOnFor(int seconds) {
        for (int second = 0; second < seconds; ++second) {
            AdvanceGameTime(1000);
            MOVE_HAND(kRight, 0.25f + 0.02f * static_cast<float>(second % 2), -0.10f, -0.30f);
        }
    }

    std::string InTheHand(const char* which) { return EvalLua(L, std::string("isInTheHand(rod, '") + which + "')"); }
    std::string WhereTheGamePutsIt() { return EvalLua(L, "isWhereTheGamePutsIt(rod)"); }
    std::string Dump() { return EvalLua(L, "VRCompanion:getHandToolsDiagnostics()"); }
    std::string RodState() { return EvalLua(L, "StubHandTool.rodState(rod)"); }
    std::string UseCalls() { return EvalLua(L, "useCalls('ACTIVATE_HANDTOOL')"); }

    XINPUT_GAMEPAD Pad() {
        XINPUT_STATE state{};
        EXPECT_EQ(bridge.GetVirtualGamepad().GetState(3, &state), static_cast<DWORD>(ERROR_SUCCESS));
        return state.Gamepad;
    }
};

}

TEST_F(VirtualGamepadHandToolsFishingRodTest, TheRodHeldOnFootHangsBelowTheRightVirtualHandWithItsHandleOffsetAndFollowsIt) {
    ASSERT_NO_FATAL_FAILURE(StartWithTheRodInTheRightHand());
    EXPECT_EQ(WhereTheGamePutsIt(), "false");
    EXPECT_EQ(RunLuauChunk(L, R"luau(
        local offset = VRCompanion.HAND_TOOL_HANDLE_OFFSETS.fishingrod
        assert(offset ~= nil, "the rod has a handle offset")
        local x, y, z = getTranslation(rod.rootNode)
        assert(getParent(rod.rootNode) == handHolder('right'), "linked straight below the Virtual Hand's holder")
        assert(math.abs(x - offset.position.x) < 1e-6 and math.abs(y - offset.position.y) < 1e-6 and math.abs(z - offset.position.z) < 1e-6,
            "at the handle offset")
    )luau", "=offset"), 0);
    ASSERT_EQ(RunLuauChunk(L, "_G.before = { offsetInHolder(rod.rootNode, 'right') }", "=before"), 0);

    MOVE_HAND(kRight, 0.55f, 0.10f, -0.45f);
    FRAMES(1);
    EXPECT_EQ(RunLuauChunk(L, R"luau(
        local x, y, z = offsetInHolder(rod.rootNode, 'right')
        assert(math.abs(x - before[1]) < 1e-4 and math.abs(y - before[2]) < 1e-4 and math.abs(z - before[3]) < 1e-4,
            "the rod stayed where it was in the hand")
    )luau", "=follows"), 0);
    EXPECT_NE(Dump().find("held Hand Tool: fishingrod (supported)"), std::string::npos) << Dump();
}

TEST_F(VirtualGamepadHandToolsFishingRodTest, ARodWithNoStateYetWhenTheGameAttachesItGoesIntoTheHandAndStaysWithoutAWarning) {
    ASSERT_NO_FATAL_FAILURE(Start());
    ASSERT_NO_FATAL_FAILURE(HoldFishingRod(L));
    ASSERT_EQ(EvalLua(L, "StubHandTool.rodSpec(rod).state == nil"), "true") << "no state at the attach";
    PICK_UP(kRight, 0.25f, -0.10f, -0.30f);
    FRAMES(1);
    EXPECT_EQ(InTheHand("right"), "true") << Dump();
    HoldOnFor(10);
    EXPECT_EQ(InTheHand("right"), "true") << Dump();
    EXPECT_EQ(RodState(), "idle");
    EXPECT_EQ(CountLogLines("[Warning] Hand Tools"), 0);
}

TEST_F(VirtualGamepadHandToolsFishingRodTest, TheRodIsWhereTheGamePutsItSetDownUntrackedOutOfFirstPersonOrWithHandToolsOffAndBackInTheHandAfterwards) {
    ASSERT_NO_FATAL_FAILURE(StartWithTheRodInTheRightHand());

    AdvanceGameTime(3100);
    FRAMES(1);
    EXPECT_EQ(WhereTheGamePutsIt(), "true") << "set down: the game's own attachToolToCamera put the rod in front of the view";
    PICK_UP(kRight, 0.25f, -0.10f, -0.30f);
    EXPECT_EQ(InTheHand("right"), "true") << "picked up again";

    headset.SetHandTracked(kRight, false);
    FRAMES(1);
    EXPECT_EQ(WhereTheGamePutsIt(), "true") << "untracked";
    headset.SetHandTracked(kRight, true);
    FRAMES(1);
    EXPECT_EQ(InTheHand("right"), "true") << "tracked again";

    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.thirdPerson(foot.player, true)", "=thirdPerson"), 0);
    FRAMES(1);
    EXPECT_EQ(InTheHand("right"), "false") << "third person: the game's own hold";
    EXPECT_EQ(EvalLua(L, "tostring(getParent(rod.rootNode) == foot.player.handNode)"), "true");
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.thirdPerson(foot.player, false)", "=firstPerson"), 0);
    FRAMES(1);
    EXPECT_EQ(InTheHand("right"), "true") << "first person again";

    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrHandTools', 'off')", "=off"), 0);
    FRAMES(1);
    EXPECT_EQ(WhereTheGamePutsIt(), "true") << "vrHandTools off";
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrHandTools', 'on')", "=on"), 0);
    FRAMES(1);
    EXPECT_EQ(InTheHand("right"), "true") << "vrHandTools on";
}

TEST_F(VirtualGamepadHandToolsFishingRodTest, WithTheLeftHandChosenAsTheToolHandTheRodGoesIntoTheLeftVirtualHandWithTheSameOffset) {
    ASSERT_NO_FATAL_FAILURE(Start());
    ASSERT_NO_FATAL_FAILURE(HoldFishingRod(L));
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrToolHand', 'left')", "=toolHandLeft"), 0);
    PICK_UP(kLeft, -0.25f, -0.10f, -0.30f);
    FRAMES(1);

    EXPECT_EQ(InTheHand("left"), "true") << Dump();
    EXPECT_EQ(RunLuauChunk(L, R"luau(
        local offset = VRCompanion.HAND_TOOL_HANDLE_OFFSETS.fishingrod
        local x, y, z = getTranslation(rod.rootNode)
        assert(getParent(rod.rootNode) == handHolder('left'), "linked straight below the left Virtual Hand's holder")
        assert(math.abs(x - offset.position.x) < 1e-6 and math.abs(y - offset.position.y) < 1e-6 and math.abs(z - offset.position.z) < 1e-6,
            "at the same handle offset")
    )luau", "=offset"), 0);
    PICK_UP(kRight, 0.25f, -0.10f, -0.30f);
    EXPECT_EQ(InTheHand("left"), "true") << "the other hand being picked up does not take it";
    EXPECT_EQ(InTheHand("right"), "false");
}

TEST_F(VirtualGamepadHandToolsFishingRodTest, WithTheRodInTheToolHandTheTargetersRayRunsFromItsRootTheWayItsFacePointsAndIsTheHeadsOtherwise) {
    ASSERT_NO_FATAL_FAILURE(StartWithTheRodInTheRightHand());
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), rodFaceRay())"), "true")
        << "from the rod's root the way its face points, with nothing behind it: " << EvalLua(L, "rayText(targeterRay())") << " against "
        << EvalLua(L, "rayText(rodFaceRay())");
    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), headRay())"), "false");

    AimTheHand(kRight, 0.45f, 0.10f, -0.50f);
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), rodFaceRay())"), "true") << "it follows the hand";

    headset.SetHandTracked(kRight, false);
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), headRay())"), "true") << "untracked: the head's ray, " << EvalLua(L, "rayText(targeterRay())");
    headset.SetHandTracked(kRight, true);
    FRAMES(2);
    AdvanceGameTime(3100);
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), headRay())"), "true") << "set down: the head's ray";
}

TEST_F(VirtualGamepadHandToolsFishingRodTest, APullCallsTheRodsHandlerOnceWith1HoldingCallsNothingMoreAndTheLetGoCallsItOnceWith0ThrowingTheCast) {
    ASSERT_NO_FATAL_FAILURE(StartWithTheRodInTheRightHand());
    FRAMES(2);

    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(1);
    EXPECT_EQ(UseCalls(), "1") << "the pull: once, as the game's ACTIVATE_HANDTOOL press";
    EXPECT_EQ(EvalLua(L, "tostring(StubHandTool.useCalls[1].self == rod)"), "true") << "with the rod as self, off the class";
    EXPECT_EQ(RodState(), "charging");
    EXPECT_EQ(Pad().bRightTrigger, 0) << "the trigger that fishes is not also a binding";

    FRAMES(60);
    EXPECT_EQ(UseCalls(), "1") << "holding calls nothing more";
    EXPECT_EQ(RodState(), "charging");
    EXPECT_GT(Number(L, "StubHandTool.rodSpec(rod).state.angleScale"), 0.5) << "the cast charges while the trigger is held";
    EXPECT_EQ(Pad().bRightTrigger, 0);

    ASSERT_EQ(RunLuauChunk(L, "_G.rayAtTheCast = rodFaceRay()", "=rayAtTheCast"), 0);
    headset.SetHandInputs(kRight, Trigger(0.0f));
    FRAMES(1);
    EXPECT_EQ(UseCalls(), "1,0") << "the let-go: once, as the game's release";
    EXPECT_EQ(RodState(), "waiting") << "the cast is thrown";
    EXPECT_EQ(Number(L, "#StubHandTool.casts"), 1.0);
    EXPECT_EQ(EvalLua(L, "sameRay(StubHandTool.casts[1].ray, rayAtTheCast)"), "true")
        << "thrown the way the rod's face points: " << EvalLua(L, "rayText(StubHandTool.casts[1].ray)");
    FRAMES(10);
    EXPECT_EQ(UseCalls(), "1,0") << "and nothing while the trigger stays let go";
}

TEST_F(VirtualGamepadHandToolsFishingRodTest, TheSameTriggerHooksABitingFishReelsWhileHeldAndLandsTheCatch) {
    ASSERT_NO_FATAL_FAILURE(StartWithTheRodInTheRightHand());
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.setRodState(rod, 'waiting')", "=lineOut"), 0);
    FRAMES(2);
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.biteRod(rod)", "=bite"), 0);
    FRAMES(1);

    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(1);
    EXPECT_EQ(RodState(), "reeling") << "a pull in the hook window hooks the fish";
    FRAMES(200);
    EXPECT_EQ(RodState(), "caught") << "holding the trigger reels the fish in";
    headset.SetHandInputs(kRight, Trigger(0.0f));
    FRAMES(1);
    EXPECT_EQ(UseCalls(), "1,0") << "one press and one release for the whole reel";
    EXPECT_EQ(EvalLua(L, "StubHandTool.rodSpec(rod).item.name"), "fishingItem_trout");
}

TEST_F(VirtualGamepadHandToolsFishingRodTest, ATriggerAlreadyHeldWhenTheRodComesIntoTheHandKeepsItsBindingAndDoesNothingUntilLetGo) {
    ASSERT_NO_FATAL_FAILURE(Start());
    PICK_UP(kRight, 0.25f, -0.10f, -0.30f);
    AimTheHand(kRight, 0.25f, -0.10f, -0.30f);
    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(2);
    ASSERT_EQ(Pad().bRightTrigger, 255);

    ASSERT_NO_FATAL_FAILURE(HoldFishingRod(L));
    FRAMES(30);
    ASSERT_EQ(InTheHand("right"), "true") << Dump();
    EXPECT_EQ(Pad().bRightTrigger, 255) << "the trigger keeps its binding";
    EXPECT_EQ(UseCalls(), "") << "and the rod does not charge on its own";
    EXPECT_EQ(RodState(), "idle");

    headset.SetHandInputs(kRight, Trigger(0.0f));
    FRAMES(1);
    EXPECT_EQ(UseCalls(), "") << "nor cast when it is let go";
    EXPECT_EQ(Pad().bRightTrigger, 0);
    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(1);
    EXPECT_EQ(UseCalls(), "1") << "pulled afresh it charges";
    EXPECT_EQ(Pad().bRightTrigger, 0) << "and is not a binding";
}

TEST_F(VirtualGamepadHandToolsFishingRodTest, TheRodLeavingTheHandMidPullSendsTheReleaseWhichThrowsTheChargedCast) {
    ASSERT_NO_FATAL_FAILURE(StartWithTheRodInTheRightHand());
    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(20);
    ASSERT_EQ(RodState(), "charging");

    headset.SetHandTracked(kRight, false);
    FRAMES(1);
    EXPECT_EQ(UseCalls(), "1,0") << "the hand lost tracking mid-pull: the release is sent";
    EXPECT_EQ(RodState(), "waiting") << "and the charged cast is thrown, not left charging";
    FRAMES(10);
    EXPECT_EQ(UseCalls(), "1,0") << "once";

    headset.SetHandTracked(kRight, true);
    headset.SetHandInputs(kRight, Trigger(0.0f));
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.setRodState(rod, 'idle'); StubHandTool.useCalls = {}", "=lineIn"), 0);
    FRAMES(2);
    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(5);
    ASSERT_EQ(UseCalls(), "1");
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrHandTools', 'off')", "=off"), 0);
    EXPECT_EQ(UseCalls(), "1,0") << "vrHandTools off mid-pull";
}

TEST_F(VirtualGamepadHandToolsFishingRodTest, TheGamesOwnBindingsStillFishWhileTheRodIsInTheHandAndTheSecondaryActionIsNeverTheTriggers) {
    ASSERT_NO_FATAL_FAILURE(StartWithTheRodInTheRightHand());
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.pressUseBinding(rod, 1)", "=bindingDown"), 0);
    FRAMES(10);
    EXPECT_EQ(RodState(), "charging") << "the game's binding charges";
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.pressUseBinding(rod, 0)", "=bindingUp"), 0);
    EXPECT_EQ(RodState(), "waiting") << "and casts";

    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(5);
    headset.SetHandInputs(kRight, Trigger(0.0f));
    FRAMES(1);
    EXPECT_EQ(EvalLua(L, "useCalls('ACTIVATE_HANDTOOL_SECONDARY')"), "") << "the trigger never calls the secondary action";
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.pressSecondaryBinding(rod, 1); StubHandTool.pressSecondaryBinding(rod, 0)", "=secondary"), 0);
    EXPECT_EQ(EvalLua(L, "useCalls('ACTIVATE_HANDTOOL_SECONDARY')"), "1,0") << "the game's own secondary binding still reaches the rod";
}

TEST_F(VirtualGamepadHandToolsFishingRodTest, TheRodsStateIsReadFromItsKeysIdleChargingWaitingBiteReelingAndCaughtWithItsLineAndBend) {
    ASSERT_NO_FATAL_FAILURE(StartWithTheRodInTheRightHand());
    ASSERT_EQ(RunLuauChunk(L, "function _G.readRod() return table.concat({ tostring(select(1, VRCompanion:getFishingRodState())), "
                              "tostring(select(2, VRCompanion:getFishingRodState())), "
                              "string.format('%.2f', select(3, VRCompanion:getFishingRodState())) }, ' ') end", "=readRod"), 0);
    auto read = [&]() { return EvalLua(L, "readRod()"); };

    EXPECT_EQ(read(), "idle false 0.00");
    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(5);
    EXPECT_EQ(read(), "charging false 0.00");
    headset.SetHandInputs(kRight, Trigger(0.0f));
    FRAMES(1);
    EXPECT_EQ(read(), "waiting true 0.00") << "the cast: the line is out";
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.biteRod(rod)", "=bite"), 0);
    FRAMES(1);
    EXPECT_EQ(read(), "bite true 0.00");
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.setFishPull(rod, 0.9)", "=pull"), 0);
    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(2);
    EXPECT_EQ(read(), "reeling true 0.90") << "hooked and reeled: the rod bends with the fish's pull";
    headset.SetHandInputs(kRight, Trigger(0.0f));
    FRAMES(2);
    EXPECT_EQ(read(), "reeling true 0.30") << "the reel let go: the rod bends less";
    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(200);
    EXPECT_EQ(read(), "caught false 0.00") << "landed: the line is in";
}

TEST_F(VirtualGamepadHandToolsFishingRodTest, WithTheLineOutAStateWithNoneOfTheKnownKeysIsReelingOnlyWhileTheRodBends) {
    ASSERT_NO_FATAL_FAILURE(StartWithTheRodInTheRightHand());
    auto read = [&]() {
        return EvalLua(L, "(function() local s, l, b = VRCompanion:getFishingRodState(); return string.format('%s %s %.2f', tostring(s), tostring(l), b) end)()");
    };
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.setRodState(rod, 'waiting'); StubHandTool.setRodState(rod, 'reeling')", "=hooked"), 0);
    ASSERT_EQ(Number(L, "StubHandTool.rodSpec(rod).rodBendFactor"), 0.0) << "hooked, before the fish pulls";
    EXPECT_EQ(read(), "unknown false 0.00") << "the line out and the rod straight is no evidence of reeling";

    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.rodSpec(rod).state = StubHandTool.rodSpec(rod).states[7]", "=unseenState"), 0);
    EXPECT_EQ(read(), "unknown false 0.00") << "a state the dump never showed, with the line out";

    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.setRodState(rod, 'reeling'); StubHandTool.rodSpec(rod).rodBendFactor = 0.4", "=pulling"), 0);
    EXPECT_EQ(read(), "reeling true 0.40") << "the fish bends the rod";
}

TEST_F(VirtualGamepadHandToolsFishingRodTest, TheRodsStateIsNilForAnyOtherToolAndForNoTool) {
    ASSERT_NO_FATAL_FAILURE(Start());
    EXPECT_EQ(EvalLua(L, "tostring(VRCompanion:getFishingRodState())"), "nil") << "nothing held";
    ASSERT_NO_FATAL_FAILURE(HoldLance(L));
    FRAMES(1);
    EXPECT_EQ(EvalLua(L, "tostring(VRCompanion:getFishingRodState())"), "nil") << "the lance held";
}

TEST_F(VirtualGamepadHandToolsFishingRodTest, ARodSpecThatCannotBeReadIsUnknownWithoutAnError) {
    ASSERT_NO_FATAL_FAILURE(StartWithTheRodInTheRightHand());
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        _G.spec = StubHandTool.rodSpec(rod)
        _G.kept = { state = spec.state, fishingLine = spec.fishingLine, rodBendFactor = spec.rodBendFactor }
        function _G.readAfter(change)
            StubHandTool.setRodState(rod, 'waiting')
            change()
            local ok, state, lineOut, bend = pcall(function() return VRCompanion:getFishingRodState() end)
            for key, value in pairs(kept) do spec[key] = value end
            setmetatable(spec, nil)
            if not ok then return "error: " .. tostring(state) end
            return string.format("%s %s %s", tostring(state), tostring(lineOut), tostring(bend))
        end
    )luau", "=readAfter"), 0);
    const char* changes[] = {
        "function() spec.state = nil end",
        "function() spec.state = 'waiting' end",
        "function() spec.fishingLine = nil end",
        "function() spec.fishingLine = { isInitialized = 'yes' } end",
        "function() spec.rodBendFactor = nil end",
        "function() spec.state = nil; setmetatable(spec, { __index = function(_, key) error('reshaped: ' .. key) end }) end",
        "function() rod['spec_pdlc_highlandsFishingPack.fishingRod'] = setmetatable({}, { __index = function() error('reshaped') end }) end",
    };
    for (const char* change : changes) {
        EXPECT_EQ(EvalLua(L, std::string("readAfter(") + change + ")"), "unknown false 0") << change;
        ASSERT_EQ(RunLuauChunk(L, "rod['spec_pdlc_highlandsFishingPack.fishingRod'] = spec", "=restore"), 0);
    }
    EXPECT_EQ(EvalLua(L, "readAfter(function() end)"), "waiting true 0") << "readable again";
}

TEST_F(VirtualGamepadHandToolsFishingRodTest, WithTheLineOutAStillToolHandStaysInUsePastTheTimeoutAndTheRodStaysInItsVirtualHand) {
    ASSERT_NO_FATAL_FAILURE(StartWithTheRodInTheRightHand());
    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(5);
    headset.SetHandInputs(kRight, Trigger(0.0f));
    FRAMES(1);
    ASSERT_EQ(RodState(), "waiting");

    for (int second = 0; second < 25; ++second) {
        AdvanceGameTime(1000);
        FRAMES(1);
    }
    EXPECT_EQ(InTheHand("right"), "true") << "25 still seconds waiting for a bite: " << Dump();
    EXPECT_EQ(EvalLua(L, "VRCompanion:isHandInUse(1)"), "true");

    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.biteRod(rod)", "=bite"), 0);
    FRAMES(1);
    AdvanceGameTime(3100);
    FRAMES(1);
    EXPECT_EQ(InTheHand("right"), "true") << "the bite, with the hand still";
    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(1);
    headset.SetHandInputs(kRight, Trigger(0.0f));
    FRAMES(1);
    ASSERT_EQ(RodState(), "reeling");
    AdvanceGameTime(3100);
    FRAMES(1);
    EXPECT_EQ(InTheHand("right"), "true") << "reeling with the reel let go, the hand still";
}

TEST_F(VirtualGamepadHandToolsFishingRodTest, WithTheLineInAStillToolHandIsSetDownAfterTheTimeoutAsBefore) {
    ASSERT_NO_FATAL_FAILURE(StartWithTheRodInTheRightHand());
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.setRodState(rod, 'waiting')", "=lineOut"), 0);
    FRAMES(1);
    AdvanceGameTime(3100);
    FRAMES(1);
    ASSERT_EQ(InTheHand("right"), "true");

    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.setRodState(rod, 'caught')", "=landed"), 0);
    FRAMES(1);
    AdvanceGameTime(3100);
    FRAMES(1);
    EXPECT_EQ(WhereTheGamePutsIt(), "true") << "caught, the line in: set down after three still seconds";
    EXPECT_EQ(EvalLua(L, "VRCompanion:isHandInUse(1)"), "false");

    PICK_UP(kRight, 0.25f, -0.10f, -0.30f);
    ASSERT_EQ(InTheHand("right"), "true");
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.setRodState(rod, 'charging')", "=charging"), 0);
    FRAMES(1);
    AdvanceGameTime(3100);
    FRAMES(1);
    EXPECT_EQ(WhereTheGamePutsIt(), "true") << "charging with the game's own binding, the line in: set down as before";
}

TEST_F(VirtualGamepadHandToolsFishingRodTest, LosingTrackingWithTheLineOutSetsTheToolHandDownAndGivesTheRodBack) {
    ASSERT_NO_FATAL_FAILURE(StartWithTheRodInTheRightHand());
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.setRodState(rod, 'waiting')", "=lineOut"), 0);
    FRAMES(1);

    headset.SetHandTracked(kRight, false);
    FRAMES(1);
    EXPECT_EQ(WhereTheGamePutsIt(), "true") << "untracked with the line out";
    EXPECT_EQ(EvalLua(L, "VRCompanion:isHandInUse(1)"), "false");
    AdvanceGameTime(3100);
    FRAMES(1);
    EXPECT_EQ(WhereTheGamePutsIt(), "true") << "and it stays the game's";

    headset.SetHandTracked(kRight, true);
    PICK_UP(kRight, 0.25f, -0.10f, -0.30f);
    EXPECT_EQ(InTheHand("right"), "true") << "tracked and picked up again";
    AdvanceGameTime(3100);
    FRAMES(1);
    EXPECT_EQ(InTheHand("right"), "true") << "the line still out: kept in use again";
}

TEST_F(VirtualGamepadHandToolsFishingRodTest, WithTheRodsStateUnreadableAStillToolHandIsSetDownAfterTheTimeoutEvenWithTheLineOut) {
    ASSERT_NO_FATAL_FAILURE(StartWithTheRodInTheRightHand());
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.setRodState(rod, 'waiting'); StubHandTool.rodSpec(rod).rodBendFactor = 'bent'", "=unreadable"), 0);
    ASSERT_EQ(EvalLua(L, "VRCompanion:getFishingRodState()"), "unknown");
    FRAMES(1);
    AdvanceGameTime(3100);
    FRAMES(1);
    EXPECT_EQ(WhereTheGamePutsIt(), "true") << "the line out but the state unknown: set down as before";
}

TEST_F(VirtualGamepadHandToolsFishingRodTest, TheLineOutKeepsOnlyTheToolHandInUse) {
    ASSERT_NO_FATAL_FAILURE(StartWithTheRodInTheRightHand());
    PICK_UP(kLeft, -0.25f, -0.10f, -0.30f);
    ASSERT_EQ(EvalLua(L, "VRCompanion:isHandInUse(0)"), "true");
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.setRodState(rod, 'waiting')", "=lineOut"), 0);
    FRAMES(1);
    AdvanceGameTime(3100);
    FRAMES(1);
    EXPECT_EQ(EvalLua(L, "VRCompanion:isHandInUse(0)"), "false") << "the left hand lies still";
    EXPECT_EQ(EvalLua(L, "VRCompanion:isHandInUse(1)"), "true") << "the right hand holds the rod with its line out";
}

TEST_F(VirtualGamepadHandToolsFishingRodTest, WithTheLeftHandChosenAsTheToolHandTheLineOutKeepsTheLeftHandInUse) {
    ASSERT_NO_FATAL_FAILURE(Start());
    ASSERT_NO_FATAL_FAILURE(HoldFishingRod(L));
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrToolHand', 'left')", "=toolHandLeft"), 0);
    PICK_UP(kLeft, -0.25f, -0.10f, -0.30f);
    PICK_UP(kRight, 0.25f, -0.10f, -0.30f);
    ASSERT_EQ(InTheHand("left"), "true") << Dump();
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.setRodState(rod, 'waiting')", "=lineOut"), 0);
    FRAMES(1);
    AdvanceGameTime(3100);
    FRAMES(1);
    EXPECT_EQ(InTheHand("left"), "true") << "the left Tool Hand waits for a bite, still";
    EXPECT_EQ(EvalLua(L, "VRCompanion:isHandInUse(1)"), "false") << "the right hand lies still";
}

TEST_F(VirtualGamepadHandToolsFishingRodTest, TheRodsChargeMeterWaitingHintAndHookPromptAreStillDrawnWhileItIsInTheToolHand) {
    ASSERT_NO_FATAL_FAILURE(StartWithTheRodInTheRightHand());
    auto draws = [&]() {
        EXPECT_EQ(RunLuauChunk(L, "StubHandTool.draw()", "=draw"), 0);
        return EvalLua(L, "StubHandTool.rendering(rod)");
    };

    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(5);
    EXPECT_EQ(draws(), "castingChargeOverlay") << "charging in the hand: the charge meter";
    headset.SetHandInputs(kRight, Trigger(0.0f));
    FRAMES(1);
    ASSERT_EQ(InTheHand("right"), "true");
    EXPECT_EQ(draws(), "waitForBiteOverlay") << "waiting: the hint";
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.biteRod(rod)", "=bite"), 0);
    FRAMES(1);
    EXPECT_EQ(draws(), "hookFishOverlay") << "a bite: the \"Hook fish\" prompt";
    EXPECT_NE(Dump().find("centre overlays held back: no"), std::string::npos) << Dump();
}

TEST_F(VirtualGamepadHandToolsFishingRodTest, TheMinigamesLayoutAndOverlaysMoveTogetherForTheRodsDrawSoItIsInViewAndInLine) {
    ASSERT_NO_FATAL_FAILURE(StartWithTheRodInTheRightHand());
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        function _G.drawnScreen()
            StubHandTool.draw()
            local parts = {}
            for _, e in ipairs(StubHandTool.screen) do table.insert(parts, string.format("%s@%.3f,%.3f", e.what, e.x, e.y)) end
            return table.concat(parts, " ")
        end
    )luau", "=screen"), 0);

    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(5);
    EXPECT_EQ(EvalLua(L, "drawnScreen()"), "castingCharge.dds@0.450,0.450") << "the charge meter stays";
    headset.SetHandInputs(kRight, Trigger(0.0f));
    FRAMES(1);
    EXPECT_EQ(EvalLua(L, "drawnScreen()"), "Wait for a bite@0.500,0.400") << "and so does the hint";

    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.setRodState(rod, 'reeling')", "=reel"), 0);
    FRAMES(1);
    ASSERT_EQ(RodState(), "reeling");
    const char* minigame = "panel@0.550,0.350 progressBar.png@0.555,0.360 fishTargetBar.png@0.585,0.360 fish.png@0.590,0.500 "
                           "targetLine@0.590,0.500 hook.png@0.655,0.320 hookLine@0.660,0.350";
    EXPECT_EQ(EvalLua(L, "drawnScreen()"), minigame) << "the panel (0.65 to 0.75) and all in it: 0.10 in and 0.05 down";
    for (int frame = 0; frame < 30; ++frame) EvalLua(L, "drawnScreen()");
    EXPECT_EQ(EvalLua(L, "drawnScreen()"), minigame) << "and no further, however many frames: the fish and the hook do not drift";
    EXPECT_EQ(EvalLua(L, R"luau((function()
        local s = StubHandTool.rodSpec(rod).state
        return string.format('%.3f %.3f %.3f,%.3f %.3f', s.posX, s.hookLineX, s.fishOverlay.x, s.fishOverlay.y, s.progressBarOverlay.x)
    end)())luau"), "0.650 0.760 0.690,0.550 0.655") << "the layout and the Overlays are back where the rod keeps them";

    ASSERT_EQ(RunLuauChunk(L, R"luau(
        StubHandTool.screen = {}
        Overlay.new('gui.png', 0.77, 0.32, 0.003, 0.30):render()
        Overlay.new('speedometer.dds', 0.80, 0.10, 0.10, 0.10):render()
    )luau", "=elsewhere"), 0);
    EXPECT_EQ(EvalLua(L, R"luau(string.format('%.3f,%.3f %.3f,%.3f', StubHandTool.screen[1].x, StubHandTool.screen[1].y,
        StubHandTool.screen[2].x, StubHandTool.screen[2].y))luau"), "0.770,0.320 0.800,0.100");
}

TEST_F(VirtualGamepadHandToolsFishingRodTest, TheRodsOverlaysAreWhereTheRodDrawsThemWithHandToolsOffInThe2DViewAndForAnotherPlayersRod) {
    ASSERT_NO_FATAL_FAILURE(StartWithTheRodInTheRightHand());
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        StubHandTool.setRodState(rod, 'reeling')
        function _G.barAt()
            StubHandTool.draw()
            StubHandTool.draw()
            return string.format("%.3f", StubHandTool.screen[1].x)
        end
    )luau", "=reel"), 0);
    EXPECT_EQ(EvalLua(L, "barAt()"), "0.550");

    headset.SetHandTracked(kRight, false);
    FRAMES(1);
    ASSERT_EQ(WhereTheGamePutsIt(), "true");
    EXPECT_EQ(EvalLua(L, "barAt()"), "0.550") << "the rod out of the hand: still pulled in, the minigame is on the screen all the same";
    headset.SetHandTracked(kRight, true);
    FRAMES(1);

    ASSERT_EQ(RunLuauChunk(L, "VRCompanion.is2DViewActive = true", "=2d"), 0);
    EXPECT_EQ(EvalLua(L, "barAt()"), "0.650") << "the 2D view";
    ASSERT_EQ(RunLuauChunk(L, "VRCompanion.is2DViewActive = false", "=vr"), 0);
    EXPECT_EQ(EvalLua(L, "barAt()"), "0.550");

    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrHandTools', 'off')", "=off"), 0);
    FRAMES(1);
    EXPECT_EQ(EvalLua(L, "barAt()"), "0.650") << "Hand Tools off";
    EXPECT_EQ(EvalLua(L, "StubHandTool.fishingRodClass.onDraw == StubHandTool.fishingRodOriginalOnDraw"), "true")
        << "and the rod's draw is the game's own again";
    EXPECT_EQ(EvalLua(L, "Overlay.render == overlayRenderBeforeTheRod"), "true") << "and Overlay.render is as it was before the rod";
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrHandTools', 'on')", "=on"), 0);
    FRAMES(1);

    EXPECT_EQ(EvalLua(L, "barAt()"), "0.550") << "on again";

    ASSERT_EQ(RunLuauChunk(L, R"luau(
        local pitch = StubScene.newNode("remotePitch", 0, 4, 1.7, 4)
        _G.remote = setmetatable({ isOwner = false, camera = { isFirstPerson = true, pitchNode = pitch } }, { __index = _G.Player })
        _G.remoteRod = StubHandTool.fishingRod(remote)
        remoteRod.isHeld = true
        remoteRod.carryingPlayer = remote
        remoteRod:attachTool()
        StubHandTool.setRodState(remoteRod, 'reeling')
    )luau", "=holdRemoteRod"), 0);
    FRAMES(1);
    EXPECT_EQ(EvalLua(L, R"luau((function()
        StubHandTool.screen = {}
        StubHandTool.fishingRodClass.onDraw(remoteRod)
        return string.format("%.3f", StubHandTool.screen[1].x)
    end)())luau"), "0.650") << "another player's rod";
}

TEST_F(VirtualGamepadHandToolsFishingRodTest, VrHandToolOffsetFishingRodMovesAndTurnsTheRodInTheHandAndResetPutsItBack) {
    ASSERT_NO_FATAL_FAILURE(StartWithTheRodInTheRightHand());
    ASSERT_EQ(RunLuauChunk(L, "_G.before = { offsetInHolder(rod.rootNode, 'right') }; _G.tipBefore = { offsetInHolder(StubHandTool.rodSpec(rod).tipLine, 'right') }", "=before"), 0);

    EXPECT_NE(EvalLua(L, "runCommand('vrHandToolOffset', 'fishingrod', 'nudge', 0.02, 0, 0)").find("fishingrod: position"), std::string::npos);
    EXPECT_EQ(RunLuauChunk(L, R"luau(
        local x, y, z = offsetInHolder(rod.rootNode, 'right')
        assert(math.abs(x - before[1] - 0.02) < 1e-4 and math.abs(y - before[2]) < 1e-4 and math.abs(z - before[3]) < 1e-4,
            "the rod moved 2 cm along the hand's x: " .. (x - before[1]))
    )luau", "=nudged"), 0);

    EvalLua(L, "runCommand('vrHandToolOffset', 'fishingrod', 'turn', 0, 30, 0)");
    EXPECT_EQ(RunLuauChunk(L, R"luau(
        local x, y, z = offsetInHolder(StubHandTool.rodSpec(rod).tipLine, 'right')
        local moved = math.sqrt((x - tipBefore[1]) ^ 2 + (y - tipBefore[2]) ^ 2 + (z - tipBefore[3]) ^ 2)
        assert(moved > 0.5, "turned, the rod's tip swung round in the hand: " .. moved)
    )luau", "=turned"), 0);

    EvalLua(L, "runCommand('vrHandToolOffset', 'fishingrod', 'reset')");
    EXPECT_EQ(RunLuauChunk(L, R"luau(
        local x, y, z = offsetInHolder(rod.rootNode, 'right')
        assert(math.abs(x - before[1]) < 1e-4 and math.abs(y - before[2]) < 1e-4 and math.abs(z - before[3]) < 1e-4, "back where it was")
        local tx, ty, tz = offsetInHolder(StubHandTool.rodSpec(rod).tipLine, 'right')
        assert(math.abs(tx - tipBefore[1]) < 1e-4 and math.abs(ty - tipBefore[2]) < 1e-4 and math.abs(tz - tipBefore[3]) < 1e-4, "and turned back")
    )luau", "=reset"), 0);
    EXPECT_NE(EvalLua(L, "runCommand('vrHandToolOffset')").find("fishingrod"), std::string::npos) << "the list of tools names it";
    EXPECT_NE(EvalLua(L, "runCommand('vrHandToolOffset', 'fishingrod', 'wiggle')").find("fishingrod"), std::string::npos) << "and so does the usage";
}

TEST_F(VirtualGamepadHandToolsFishingRodTest, TheDiagnosticsShowTheRodAsASupportedKindAndNoLongerDescribeItInHandToolProbeLines) {
    ASSERT_NO_FATAL_FAILURE(StartWithTheRodInTheRightHand());
    s_capturedLogs.clear();
    const std::string answer = EvalLua(L, "runCommand('vrHandToolsDiagnostics')");

    EXPECT_NE(answer.find("held Hand Tool: fishingrod (supported)"), std::string::npos) << answer;
    EXPECT_NE(answer.find("in the Tool Hand: yes"), std::string::npos) << answer;
    EXPECT_NE(answer.find("from the tool"), std::string::npos) << answer;
    EXPECT_EQ(CountLogLines("Hand Tool probe:"), 0) << "the rod is supported: no probe dump";

    AdvanceGameTime(3100);
    FRAMES(1);
    s_capturedLogs.clear();
    EvalLua(L, "runCommand('vrHandToolsDiagnostics')");
    EXPECT_EQ(CountLogLines("Hand Tool probe:"), 0) << "not even out of the hand";
}

TEST_F(VirtualGamepadHandToolsFishingRodTest, AnotherPlayersRodIsNeverTakenIntoTheToolHandNorUsedByTheTrigger) {
    ASSERT_NO_FATAL_FAILURE(StartWithTheRodInTheRightHand());
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        local pitch = StubScene.newNode("remotePitch", 0, 4, 1.7, 4)
        _G.remote = setmetatable({ isOwner = false, camera = { isFirstPerson = true, pitchNode = pitch } }, { __index = _G.Player })
        _G.remoteRod = StubHandTool.fishingRod(remote)
        remoteRod.isHeld = true
        remoteRod.carryingPlayer = remote
        remoteRod:attachTool()
    )luau", "=holdRemoteRod"), 0);
    FRAMES(2);

    EXPECT_EQ(EvalLua(L, "tostring(getParent(remoteRod.rootNode) == remote.camera.pitchNode)"), "true") << "where the game put it";
    EXPECT_EQ(EvalLua(L, "isBelow(remoteRod.rootNode, handHolder('right'))"), "false");
    EXPECT_EQ(InTheHand("right"), "true") << "the local player's rod stays in the hand";
    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(2);
    ASSERT_EQ(UseCalls(), "1");
    EXPECT_EQ(EvalLua(L, "tostring(StubHandTool.useCalls[1].self == rod)"), "true") << "the trigger uses the local player's rod only";
}

TEST_F(VirtualGamepadHandToolsFishingRodTest, AGameWithoutTheDlcLogsNoWarningAndItsHandToolsWorkAsBefore) {
    headset.SetHeadPose(HandAt(0.0f, 0.0f, 0.0f));
    ASSERT_NO_FATAL_FAILURE(StartHandToolsMod(L, bridge));
    SetGameTime(10000);
    ASSERT_NO_FATAL_FAILURE(HoldLance(L));
    PICK_UP(kRight, 0.25f, -0.10f, -0.30f);
    FRAMES(2);

    EXPECT_EQ(EvalLua(L, "VRCompanion:isHandHoldingHandTool(1)"), "true") << Dump();
    EvalLua(L, "runCommand('vrHandToolsDiagnostics')");
    std::string warnings;
    for (const auto& line : s_capturedLogs) {
        if (line.find("[Warning]") != std::string::npos) warnings += line + "\n";
    }
    EXPECT_EQ(CountLogLines("[Warning] Hand Tools"), 0) << warnings;
}

#define EXPECT_THE_GAMES_ROD_AND_ONE_WARNING() \
    do { \
        ASSERT_NO_FATAL_FAILURE(HoldFishingRod(L)); \
        PICK_UP(kRight, 0.25f, -0.10f, -0.30f); \
        AimTheHand(kRight, 0.25f, -0.10f, -0.30f); \
        FRAMES(2); \
        EXPECT_EQ(CountLogLines("[Warning] Hand Tools"), 1) << "exactly one warning"; \
        EXPECT_EQ(CountLogLines("onActivateAction"), 1) << "that names the handler"; \
        EXPECT_EQ(InTheHand("right"), "false") << "the rod is given back to the game"; \
        EXPECT_EQ(WhereTheGamePutsIt(), "true"); \
        EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), headRay())"), "true") << "and aimed by looking"; \
        headset.SetHandInputs(kRight, Trigger(1.0f)); \
        FRAMES(5); \
        EXPECT_EQ(Pad().bRightTrigger, 255) << "the trigger is the pad's"; \
        EXPECT_EQ(UseCalls(), "") << "and uses nothing"; \
        headset.SetHandInputs(kRight, Trigger(0.0f)); \
        ASSERT_EQ(RunLuauChunk(L, "StubHandTool.drop(rod); StubHandTool.hold(rod)", "=again"), 0); \
        FRAMES(2); \
        EvalLua(L, "runCommand('vrHandToolsDiagnostics')"); \
        EXPECT_EQ(CountLogLines("[Warning] Hand Tools"), 1) << "and the warning is not repeated"; \
    } while (0)

TEST_F(VirtualGamepadHandToolsFishingRodTest, WithTheRodsHandlerMissingTheRodIsTheGamesAndTheLogHasOneWarning) {
    ASSERT_NO_FATAL_FAILURE(Start("missing"));
    EXPECT_THE_GAMES_ROD_AND_ONE_WARNING();
}

TEST_F(VirtualGamepadHandToolsFishingRodTest, WithTheRodsHandlerReshapedTheRodIsTheGamesAndTheLogHasOneWarning) {
    ASSERT_NO_FATAL_FAILURE(Start("reshaped"));
    EXPECT_THE_GAMES_ROD_AND_ONE_WARNING();
}

#define EXPECT_A_RESHAPED_ROD_IS_THE_GAMES_WITH_ONE_WARNING(reshape, named) \
    do { \
        ASSERT_NO_FATAL_FAILURE(Start()); \
        ASSERT_EQ(RunLuauChunk(L, "_G.rod = StubHandTool.fishingRod(foot.player); local spec = StubHandTool.rodSpec(rod); " reshape \
                                  "; StubHandTool.hold(rod)", "=reshapedRod"), 0); \
        PICK_UP(kRight, 0.25f, -0.10f, -0.30f); \
        FRAMES(2); \
        EXPECT_EQ(CountLogLines("[Warning] Hand Tools"), 0) << "not yet"; \
        EXPECT_EQ(InTheHand("right"), "true") << "in the hand meanwhile: " << Dump(); \
        HoldOnFor(4); \
        EXPECT_EQ(CountLogLines("[Warning] Hand Tools"), 0) << "not after 4 s"; \
        HoldOnFor(2); \
        AimTheHand(kRight, 0.25f, -0.10f, -0.30f); \
        FRAMES(2); \
        EXPECT_EQ(CountLogLines("[Warning] Hand Tools"), 1) << "exactly one warning"; \
        EXPECT_EQ(CountLogLines(named), 1) << "that names " << named; \
        EXPECT_EQ(InTheHand("right"), "false") << "the rod is given back to the game"; \
        EXPECT_EQ(WhereTheGamePutsIt(), "true"); \
        headset.SetHandInputs(kRight, Trigger(1.0f)); \
        FRAMES(5); \
        EXPECT_EQ(Pad().bRightTrigger, 255) << "the trigger is the pad's"; \
        EXPECT_EQ(UseCalls(), "") << "and uses nothing"; \
        headset.SetHandInputs(kRight, Trigger(0.0f)); \
        ASSERT_EQ(RunLuauChunk(L, "StubHandTool.drop(rod); StubHandTool.hold(rod)", "=again"), 0); \
        FRAMES(2); \
        EvalLua(L, "runCommand('vrHandToolsDiagnostics')"); \
        EXPECT_EQ(CountLogLines("[Warning] Hand Tools"), 1) << "and the warning is not repeated"; \
        EXPECT_EQ(InTheHand("right"), "false"); \
    } while (0)

TEST_F(VirtualGamepadHandToolsFishingRodTest, WithTheRodsStateReshapedTheRodIsTheGamesAndTheLogHasOneWarningNamingIt) {
    EXPECT_A_RESHAPED_ROD_IS_THE_GAMES_WITH_ONE_WARNING("spec.state = 'idle'", "fishingRod.state:");
}

TEST_F(VirtualGamepadHandToolsFishingRodTest, WithTheRodsFishingLineRenamedTheRodIsTheGamesAndTheLogHasOneWarningNamingIt) {
    EXPECT_A_RESHAPED_ROD_IS_THE_GAMES_WITH_ONE_WARNING("spec.line = spec.fishingLine; spec.fishingLine = nil", "fishingRod.fishingLine:");
}

TEST_F(VirtualGamepadHandToolsFishingRodTest, WithTheRodsLineFlagReshapedTheRodIsTheGamesAndTheLogHasOneWarningNamingIt) {
    EXPECT_A_RESHAPED_ROD_IS_THE_GAMES_WITH_ONE_WARNING("spec.fishingLine.isInitialized = 'no'", "fishingRod.fishingLine.isInitialized:");
}

TEST_F(VirtualGamepadHandToolsFishingRodTest, WithTheRodsBendRenamedTheRodIsTheGamesAndTheLogHasOneWarningNamingIt) {
    EXPECT_A_RESHAPED_ROD_IS_THE_GAMES_WITH_ONE_WARNING("spec.bendFactor = spec.rodBendFactor; spec.rodBendFactor = nil", "fishingRod.rodBendFactor:");
}

TEST_F(VirtualGamepadHandToolsFishingRodTest, WithTheRodsBobberPositionMissingTheRodIsTheGamesAndTheLogHasOneWarningNamingIt) {
    EXPECT_A_RESHAPED_ROD_IS_THE_GAMES_WITH_ONE_WARNING("rod.getBobberPosition = 42", "getBobberPosition:");
}

TEST_F(VirtualGamepadHandToolsFishingRodTest, AReshapedRodLeavesTheOtherHandToolsInTheToolHand) {
    ASSERT_NO_FATAL_FAILURE(Start("reshaped"));
    ASSERT_NO_FATAL_FAILURE(HoldFishingRod(L));
    PICK_UP(kRight, 0.25f, -0.10f, -0.30f);
    FRAMES(2);
    ASSERT_EQ(CountLogLines("[Warning] Hand Tools"), 1);

    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.drop(rod)", "=putAway"), 0);
    ASSERT_NO_FATAL_FAILURE(HoldLance(L));
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "isInTheHand(lance, 'right')"), "true") << "the lance still goes into the hand: " << Dump();
}

namespace {

class VirtualGamepadHandToolsFishingRodHapticsTest : public CompanionModTest {
protected:
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge{ headset.manager, nullptr };
    std::string stubs;

    void Start() {
        headset.SetHeadPose(HandAt(0.0f, 0.0f, 0.0f));
        stubs = StubChunk("xml_settings") + FishingRodStubs("ok");
        StartOptions options;
        options.extraStubs = stubs.c_str();
        ASSERT_NO_FATAL_FAILURE(StartHandToolsMod(L, bridge, options));
        ASSERT_EQ(RunLuauChunk(L, "runCommand('vrVirtualGamepad', 'on')", "=padOn"), 0);
        SetGameTime(10000);
    }

    void HoldTheRodIn(uint32_t hand) {
        ASSERT_NO_FATAL_FAILURE(Start());
        ASSERT_NO_FATAL_FAILURE(HoldFishingRod(L));
        ASSERT_EQ(RunLuauChunk(L, hand == kLeft ? "runCommand('vrToolHand', 'left')" : "runCommand('vrToolHand', 'right')", "=toolHand"), 0);
        const uint32_t other = hand == kRight ? kLeft : kRight;
        const float side = hand == kRight ? 1.0f : -1.0f;
        PICK_UP(other, -0.25f * side, -0.10f, -0.30f);
        PICK_UP(hand, 0.25f * side, -0.10f, -0.30f);
        FRAMES(1);
        ASSERT_EQ(EvalLua(L, std::string("VRCompanion:isHandHoldingHandTool(") + std::to_string(hand) + ")"), "true") << Dump();
    }

    // A full cast thrown with the Tool Hand's trigger (held to charge, let go to throw): the rod waits for a bite with about 22 m
    // of line out, which a held reel takes about two seconds to bring in.
    void Cast(uint32_t hand) {
        headset.SetHandInputs(hand, Trigger(1.0f));
        FRAMES(90);
        headset.SetHandInputs(hand, Trigger(0.0f));
        FRAMES(1);
        ASSERT_EQ(RodState(), "waiting") << Dump();
    }

    void WaitForABiteIn(uint32_t hand) {
        ASSERT_NO_FATAL_FAILURE(HoldTheRodIn(hand));
        ASSERT_NO_FATAL_FAILURE(Cast(hand));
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

    std::string RodState() { return EvalLua(L, "StubHandTool.rodState(rod)"); }
    std::string Dump() { return EvalLua(L, "VRCompanion:getHandToolsDiagnostics()"); }
};

}

TEST_F(VirtualGamepadHandToolsFishingRodHapticsTest, ABiteMakesTheToolHandPulseRepeatedlyForAsLongAsTheHookWindowLastsThenStop) {
    ASSERT_NO_FATAL_FAILURE(WaitForABiteIn(kRight));
    ForgetPulses();
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.biteRod(rod)", "=bite"), 0);

    std::vector<int> pulseFrames;
    int frames = 0;
    while (RodState() == "bite" && frames < 200) {
        const size_t before = PulsesTo(kRight);
        FRAMES(1);
        ++frames;
        if (PulsesTo(kRight) > before) pulseFrames.push_back(frames);
    }
    ASSERT_EQ(RodState(), "waiting") << "not hooked in the window: the fish got away";
    ASSERT_GE(pulseFrames.size(), 3u) << "a pulse, repeated";
    EXPECT_LE(pulseFrames.front(), 1) << "at once when the fish bites";
    EXPECT_GE(pulseFrames.back(), frames - 15) << "and on until the window is nearly over (" << frames << " frames)";
    EXPECT_EQ(PulsesTo(kLeft), 0u) << "the other hand feels nothing";

    ForgetPulses();
    FRAMES(30);
    EXPECT_EQ(PulsesTo(kRight), 0u) << "the window over, the rod waits again: silent";
}

TEST_F(VirtualGamepadHandToolsFishingRodHapticsTest, TheBitesPulsesAreSharpAndApartNotABuzz) {
    ASSERT_NO_FATAL_FAILURE(WaitForABiteIn(kRight));
    ForgetPulses();
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.biteRod(rod)", "=bite"), 0);
    std::vector<int> pulseFrames;
    for (int frame = 1; frame <= 40; ++frame) {
        const size_t before = PulsesTo(kRight);
        FRAMES(1);
        if (PulsesTo(kRight) > before) pulseFrames.push_back(frame);
    }
    ASSERT_EQ(RodState(), "bite") << "still in the hook window";
    ASSERT_GE(pulseFrames.size(), 3u);
    EXPECT_GE(WeakestTo(kRight), 0.7f) << "strong";

    const double frameMs = 16.667;
    int shortestGap = 1000;
    for (size_t i = 1; i < pulseFrames.size(); ++i) shortestGap = std::min(shortestGap, pulseFrames[i] - pulseFrames[i - 1]);
    double longestMs = 0.0;
    for (const auto& pulse : headset.HapticPulses()) longestMs = std::max(longestMs, static_cast<double>(pulse.duration) / 1.0e6);
    EXPECT_LT(longestMs, (shortestGap - 1) * frameMs) << "each pulse is over well before the next: the hand is quiet in between";
}

TEST_F(VirtualGamepadHandToolsFishingRodHapticsTest, ReelingBuzzesTheToolHandMoreAsTheRodBendsMore) {
    ASSERT_NO_FATAL_FAILURE(WaitForABiteIn(kRight));
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.setFishPull(rod, 0.2); StubHandTool.biteRod(rod)", "=bite"), 0);
    FRAMES(2);
    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(2);
    ASSERT_EQ(RodState(), "reeling");
    ASSERT_EQ(EvalLua(L, "string.format('%.2f', select(3, VRCompanion:getFishingRodState()))"), "0.20") << "a light pull";
    ForgetPulses();
    const int silence = LongestSilenceTo(kRight, 12);
    EXPECT_LE(silence, 3) << "a buzz: no long gaps";
    ASSERT_GE(PulsesTo(kRight), 3u) << "reeling buzzes the Tool Hand";
    const float light = StrongestTo(kRight);
    EXPECT_GT(WeakestTo(kRight), 0.0f);

    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.setFishPull(rod, 0.8)", "=pullHarder"), 0);
    FRAMES(2);
    ASSERT_EQ(EvalLua(L, "string.format('%.2f', select(3, VRCompanion:getFishingRodState()))"), "0.80") << "the rod bent further";
    ForgetPulses();
    FRAMES(10);
    ASSERT_GE(PulsesTo(kRight), 3u);
    EXPECT_GT(WeakestTo(kRight), light) << "every pulse stronger than at the light pull";
    EXPECT_LE(StrongestTo(kRight), 1.0f);
    const float hard = WeakestTo(kRight);

    headset.SetHandInputs(kRight, Trigger(0.0f));
    FRAMES(2);
    ASSERT_EQ(RodState(), "reeling");
    ForgetPulses();
    FRAMES(10);
    EXPECT_GE(PulsesTo(kRight), 3u) << "still reeling, still buzzing";
    EXPECT_GT(WeakestTo(kRight), 0.0f);
    EXPECT_LT(StrongestTo(kRight), hard) << "less, as the rod bends less";
    EXPECT_EQ(PulsesTo(kLeft), 0u) << "the other hand feels nothing";
}

TEST_F(VirtualGamepadHandToolsFishingRodHapticsTest, LandingTheFishEndsTheBuzz) {
    ASSERT_NO_FATAL_FAILURE(WaitForABiteIn(kRight));
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.biteRod(rod)", "=bite"), 0);
    FRAMES(2);
    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(2);
    ASSERT_EQ(RodState(), "reeling");
    ForgetPulses();
    FRAMES(5);
    ASSERT_GE(PulsesTo(kRight), 1u) << "buzzing while it reels";
    for (int frame = 0; frame < 300 && RodState() == "reeling"; ++frame) FRAMES(1);
    ASSERT_EQ(RodState(), "caught") << "the held reel brought the fish in";
    FRAMES(1);
    ForgetPulses();
    FRAMES(10);
    EXPECT_EQ(PulsesTo(kRight), 0u) << "caught, the line in: silent";
}

TEST_F(VirtualGamepadHandToolsFishingRodHapticsTest, TheRodIsSilentWhileIdleChargingAndWaiting) {
    ASSERT_NO_FATAL_FAILURE(HoldTheRodIn(kRight));
    ForgetPulses();
    FRAMES(10);
    ASSERT_EQ(RodState(), "idle");
    EXPECT_EQ(PulsesTo(kRight), 0u) << "idle";

    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(30);
    ASSERT_EQ(RodState(), "charging");
    EXPECT_EQ(PulsesTo(kRight), 0u) << "charging a cast with the trigger held";

    headset.SetHandInputs(kRight, Trigger(0.0f));
    FRAMES(1);
    ASSERT_EQ(RodState(), "waiting");
    for (int second = 0; second < 5; ++second) {
        AdvanceGameTime(1000);
        FRAMES(10);
    }
    EXPECT_EQ(EvalLua(L, "VRCompanion:isHandHoldingHandTool(1)"), "true") << "the rod still in the still hand: " << Dump();
    EXPECT_EQ(PulsesTo(kRight), 0u) << "waiting for a bite";
    EXPECT_EQ(PulsesTo(kLeft), 0u);
}

TEST_F(VirtualGamepadHandToolsFishingRodHapticsTest, AnUnreadableStateBuzzesNothingEvenInABiteOrWhileReeling) {
    ASSERT_NO_FATAL_FAILURE(WaitForABiteIn(kRight));
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.biteRod(rod); StubHandTool.rodSpec(rod).rodBendFactor = 'bent'", "=unreadableBite"), 0);
    ASSERT_EQ(EvalLua(L, "VRCompanion:getFishingRodState()"), "unknown");
    ForgetPulses();
    FRAMES(10);
    ASSERT_EQ(RodState(), "bite");
    EXPECT_EQ(PulsesTo(kRight), 0u) << "a bite the mod cannot read";

    ASSERT_EQ(RunLuauChunk(L, R"luau(
        StubHandTool.setRodState(rod, 'reeling')
        StubHandTool.rodSpec(rod).fishingLine = { isInitialized = 'yes' }
    )luau", "=unreadableReeling"), 0);
    FRAMES(1);
    ASSERT_EQ(EvalLua(L, "VRCompanion:getFishingRodState()"), "unknown");
    ForgetPulses();
    FRAMES(10);
    EXPECT_EQ(PulsesTo(kRight), 0u) << "reeling the mod cannot read";
    EXPECT_EQ(PulsesTo(kLeft), 0u);
}

TEST_F(VirtualGamepadHandToolsFishingRodHapticsTest, TheLeftToolHandIsTheOneThatFeelsTheBiteAndTheReelingNotTheRightOne) {
    ASSERT_NO_FATAL_FAILURE(WaitForABiteIn(kLeft));
    ForgetPulses();
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.biteRod(rod)", "=bite"), 0);
    FRAMES(20);
    EXPECT_GE(PulsesTo(kLeft), 2u) << "the bite";
    EXPECT_EQ(PulsesTo(kRight), 0u);

    headset.SetHandInputs(kLeft, Trigger(1.0f));
    FRAMES(2);
    ASSERT_EQ(RodState(), "reeling");
    ForgetPulses();
    FRAMES(10);
    EXPECT_GE(PulsesTo(kLeft), 3u) << "the reeling";
    EXPECT_EQ(PulsesTo(kRight), 0u);
}

TEST_F(VirtualGamepadHandToolsFishingRodHapticsTest, TheRodOutOfTheToolHandBuzzesNothing) {
    ASSERT_NO_FATAL_FAILURE(WaitForABiteIn(kRight));
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.biteRod(rod)", "=bite"), 0);
    FRAMES(2);
    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(2);
    ASSERT_EQ(RodState(), "reeling");

    headset.SetHandTracked(kRight, false);
    FRAMES(3);
    ForgetPulses();
    FRAMES(10);
    EXPECT_EQ(PulsesTo(kRight), 0u) << "untracked: the rod is the game's again";
    EXPECT_EQ(PulsesTo(kLeft), 0u);

    headset.SetHandTracked(kRight, true);
    FRAMES(3);
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrHandTools', 'off')", "=handToolsOff"), 0);
    FRAMES(3);
    ForgetPulses();
    FRAMES(10);
    EXPECT_EQ(PulsesTo(kRight), 0u) << "Hand Tools off";
    EXPECT_EQ(PulsesTo(kLeft), 0u);
}

TEST_F(VirtualGamepadHandToolsFishingRodHapticsTest, AnotherPlayersRodBuzzesNothing) {
    ASSERT_NO_FATAL_FAILURE(WaitForABiteIn(kRight));
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        local pitch = StubScene.newNode("remotePitch", 0, 4, 1.7, 4)
        _G.remote = setmetatable({ isOwner = false, camera = { isFirstPerson = true, pitchNode = pitch } }, { __index = _G.Player })
        _G.remoteRod = StubHandTool.fishingRod(remote)
        remoteRod.isHeld = true
        remoteRod.carryingPlayer = remote
        remoteRod:attachTool()
        StubHandTool.setRodState(remoteRod, 'bite')
    )luau", "=remoteBite"), 0);
    ForgetPulses();
    FRAMES(10);
    EXPECT_EQ(PulsesTo(kRight), 0u) << "another player's bite";
    EXPECT_EQ(PulsesTo(kLeft), 0u);

    ASSERT_EQ(RunLuauChunk(L, R"luau(
        StubHandTool.setRodState(remoteRod, 'reeling')
        StubHandTool.rodSpec(remoteRod).rodBendFactor = 0.9
    )luau", "=remoteReeling"), 0);
    ForgetPulses();
    FRAMES(10);
    EXPECT_EQ(PulsesTo(kRight), 0u) << "another player's reeling";
    EXPECT_EQ(PulsesTo(kLeft), 0u);
    EXPECT_EQ(RodState(), "waiting") << "the local player's rod still waits";
}

namespace {

constexpr const char* kRodTag = "[FS25_VR] fishing rod ";

constexpr const char* kRodDiagnosticsHelpers = R"luau(
    function _G.headRay() return { StubHandTool.originalGetLookRay(foot.player) } end
    function _G.useCalls(action)
        local values = {}
        for _, call in ipairs(StubHandTool.useCalls) do
            if call.tool == "fishingRod" and call.action == action then table.insert(values, tostring(call.value)) end
        end
        return table.concat(values, ",")
    end
)luau";

struct Triple {
    bool found = false;
    double x = 0, y = 0, z = 0;
};

class VirtualGamepadHandToolsFishingRodDiagnosticsTest : public CompanionModTest {
protected:
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge{ headset.manager, nullptr };
    std::string stubs;

    void Start() {
        headset.SetHeadPose(HandAt(0.0f, 0.0f, 0.0f));
        stubs = StubChunk("xml_settings") + FishingRodStubs("ok");
        StartOptions options;
        options.extraStubs = stubs.c_str();
        ASSERT_NO_FATAL_FAILURE(StartHandToolsMod(L, bridge, options));
        ASSERT_EQ(RunLuauChunk(L, kRodDiagnosticsHelpers, "=rodDiagnosticsHelpers"), 0);
        SetGameTime(10000);
    }

    void StartWithTheRodInTheRightHand() {
        ASSERT_NO_FATAL_FAILURE(Start());
        ASSERT_NO_FATAL_FAILURE(HoldFishingRod(L));
        PICK_UP(kRight, 0.25f, -0.10f, -0.30f);
        headset.SetHandPose(kRight, HandAt(0.25f, -0.10f, -0.30f, kAimPitch, kAimYaw));
        headset.SetHandGripPose(kRight, HandAt(0.25f, -0.10f, -0.30f, kAimPitch, kAimYaw));
        FRAMES(2);
        ASSERT_EQ(EvalLua(L, "VRCompanion:isHandHoldingHandTool(1)"), "true") << EvalLua(L, "VRCompanion:getHandToolsDiagnostics()");
    }

    std::string RunCommand() {
        s_capturedLogs.clear();
        return EvalLua(L, "runCommand('vrHandToolsDiagnostics')");
    }
    std::vector<std::string> RodLines() {
        std::vector<std::string> lines;
        for (const auto& line : s_capturedLogs) {
            if (line.rfind(kRodTag, 0) == 0) lines.push_back(line.substr(std::string(kRodTag).size()));
        }
        return lines;
    }
    std::string RodLine(const std::string& field) {
        for (const auto& line : RodLines()) {
            if (line.rfind(field, 0) == 0) return line.substr(field.size());
        }
        return "";
    }
    std::string Log() {
        std::string all;
        for (const auto& line : s_capturedLogs) all += line + "\n";
        return all;
    }
    static Triple After(const std::string& line, const std::string& label) {
        Triple t;
        const size_t at = line.find(label);
        if (at == std::string::npos) return t;
        t.found = sscanf_s(line.c_str() + at + label.size(), " (%lf, %lf, %lf)", &t.x, &t.y, &t.z) == 3;
        return t;
    }
};

}

TEST_F(VirtualGamepadHandToolsFishingRodDiagnosticsTest, WithTheRodInTheHandTheCommandLogsItsStateForEachOfTheRodsStates) {
    ASSERT_NO_FATAL_FAILURE(StartWithTheRodInTheRightHand());
    const std::pair<const char*, const char*> states[] = {
        { "idle", "idle" }, { "charging", "charging" }, { "waiting", "line out" }, { "bite", "bite" },
        { "reeling", "reeling" }, { "caught", "caught" },
    };
    for (const auto& [stubState, logged] : states) {
        ASSERT_EQ(RunLuauChunk(L, std::string("StubHandTool.setRodState(rod, '") + stubState + "')", "=setRodState"), 0);
        FRAMES(1);
        RunCommand();
        EXPECT_EQ(RodLine("state: "), logged) << stubState << ":\n" << Log();
    }
}

TEST_F(VirtualGamepadHandToolsFishingRodDiagnosticsTest, TheCommandLogsWhatTheRodsLastDrawInEachStateRenderedAndHowItWasMoved) {
    ASSERT_NO_FATAL_FAILURE(StartWithTheRodInTheRightHand());
    RunCommand();
    EXPECT_EQ(RodLine("screen draw: "), "none yet") << Log();
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.draw(); StubHandTool.setRodState(rod, 'reeling'); rod:setRodBendFactor(0.5); StubHandTool.draw()", "=draws"), 0);
    RunCommand();
    EXPECT_EQ(RodLine("screen draw: "), "idle: nothing rendered, nothing moved; "
                                        "reeling: 4 rendered (0 unmoved), x 0.655 to 0.770, y 0.370 to 0.710, "
                                        "9 layout numbers and 6 Overlays moved by -0.100, -0.050")
        << Log();
}

TEST_F(VirtualGamepadHandToolsFishingRodDiagnosticsTest, WhileTheRodReelsTheCommandLogsItsStateFieldsAndItsSpecNumbers) {
    ASSERT_NO_FATAL_FAILURE(StartWithTheRodInTheRightHand());
    RunCommand();
    EXPECT_EQ(RodLine("reeling state: "), "") << "idle: " << Log();

    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.setRodState(rod, 'reeling')", "=reel"), 0);
    FRAMES(1);
    RunCommand();
    const std::string fields = RodLine("reeling state: ");
    EXPECT_NE(fields.find("fishTargetBarOverlay = Overlay fishTargetBar.png (0.6850, 0.4100, 0.0500, 0.3000), "), std::string::npos)
        << fields;
    EXPECT_NE(fields.find("posX = 0.6500, posY = 0.4000, "), std::string::npos) << fields;
    EXPECT_EQ(fields.find("fishingRod"), std::string::npos) << "not the back reference to the rod: " << fields;
    const std::string numbers = RodLine("spec numbers: ");
    EXPECT_NE(numbers.find("angleMax = 2.2689"), std::string::npos) << numbers;
    EXPECT_NE(numbers.find("rodBendFactor = "), std::string::npos) << numbers;
}

TEST_F(VirtualGamepadHandToolsFishingRodDiagnosticsTest, ARodSpecThatCannotBeReadInTheHandGivesAnUnknownLineNeverAnError) {
    ASSERT_NO_FATAL_FAILURE(StartWithTheRodInTheRightHand());
    s_capturedLogs.clear();
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.setRodState(rod, 'waiting'); StubHandTool.rodSpec(rod).state = nil", "=unreadable"), 0);
    FRAMES(1);
    EXPECT_EQ(EvalLua(L, "VRCompanion:isHandHoldingHandTool(1)"), "true") << "a failed read is no reshaped rod";
    EXPECT_EQ(CountLogLines("[Warning]"), 0) << Log();

    RunCommand();

    EXPECT_EQ(RodLine("state: "), "unknown") << Log();
    for (const auto& line : s_capturedLogs) {
        EXPECT_EQ(line.find("rror"), std::string::npos) << line;
        EXPECT_EQ(line.find("could not"), std::string::npos) << line;
    }

    ASSERT_EQ(RunLuauChunk(L, "rod['spec_pdlc_highlandsFishingPack.fishingRod'] = setmetatable({}, { __index = function() error('reshaped') end })",
                           "=unreadable"), 0);
    RunCommand();
    EXPECT_EQ(RodLine("state: "), "unknown") << "a spec that raises on every read: " << Log();
}

TEST_F(VirtualGamepadHandToolsFishingRodDiagnosticsTest, TheSecondaryEventIsTheGamesOwnAgainOnceTheRodLeavesTheHandOrHandToolsAreOff) {
    ASSERT_NO_FATAL_FAILURE(StartWithTheRodInTheRightHand());
    auto gamesOwn = [&]() {
        return EvalLua(L, "tostring(rod.actionEvents[2].callback == StubHandTool.fishingRodClass.onActivateSecondaryAction)");
    };
    ASSERT_EQ(gamesOwn(), "false") << "noted while the rod is in the hand";

    AdvanceGameTime(3100);
    FRAMES(1);
    ASSERT_EQ(EvalLua(L, "VRCompanion:isHandHoldingHandTool(1)"), "false");
    EXPECT_EQ(gamesOwn(), "true") << "set down";

    PICK_UP(kRight, 0.25f, -0.10f, -0.30f);
    FRAMES(1);
    ASSERT_EQ(gamesOwn(), "false") << "in the hand again";
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrHandTools', 'off')", "=off"), 0);
    EXPECT_EQ(gamesOwn(), "true") << "vrHandTools off, at once";
    FRAMES(2);
    EXPECT_EQ(gamesOwn(), "true") << "and it stays the game's";
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.pressSecondaryBinding(rod, 1); StubHandTool.pressSecondaryBinding(rod, 0)", "=secondaryOff"), 0);
    EXPECT_EQ(EvalLua(L, "useCalls('ACTIVATE_HANDTOOL_SECONDARY')"), "1,0") << "the game's binding still reaches the rod";

    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrHandTools', 'on')", "=on"), 0);
    FRAMES(1);
    ASSERT_EQ(gamesOwn(), "false") << "on again, in the hand";
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.drop(rod)", "=putAway"), 0);
    FRAMES(1);
    EXPECT_EQ(gamesOwn(), "true") << "put away";
}

static int FieldsOf(const std::string& answer) {
    int fields = 1;
    for (size_t at = answer.find(" | "); at != std::string::npos; at = answer.find(" | ", at + 3)) ++fields;
    return fields;
}

TEST_F(VirtualGamepadHandToolsFishingRodDiagnosticsTest, WithAnotherToolOrNothingHeldTheCommandLogsWhatItLoggedBefore) {
    ASSERT_NO_FATAL_FAILURE(Start());
    PICK_UP(kRight, 0.25f, -0.10f, -0.30f);
    FRAMES(2);

    std::string answer = RunCommand();
    EXPECT_NE(answer.find("held Hand Tool: none"), std::string::npos) << answer;
    EXPECT_TRUE(RodLines().empty()) << Log();
    EXPECT_EQ(static_cast<int>(s_capturedLogs.size()), FieldsOf(answer)) << "one log line per field of the answer: " << Log();

    ASSERT_NO_FATAL_FAILURE(HoldLance(L));
    PICK_UP(kRight, 0.25f, -0.10f, -0.30f);
    FRAMES(2);
    ASSERT_EQ(EvalLua(L, "VRCompanion:isHandHoldingHandTool(1)"), "true");
    answer = RunCommand();
    EXPECT_NE(answer.find("held Hand Tool: lance (supported)"), std::string::npos) << answer;
    EXPECT_TRUE(RodLines().empty()) << Log();
    EXPECT_EQ(static_cast<int>(s_capturedLogs.size()), FieldsOf(answer)) << Log();
}

TEST_F(VirtualGamepadHandToolsFishingRodDiagnosticsTest, TheRodLinesAreInTheLogOnlyWhileTheRodIsInTheToolHandAndNeverInTheOneLineAnswer) {
    ASSERT_NO_FATAL_FAILURE(StartWithTheRodInTheRightHand());
    std::string answer = RunCommand();
    EXPECT_FALSE(RodLines().empty()) << Log();
    EXPECT_EQ(answer.find("fishing rod"), std::string::npos) << "the one-line answer is as it was: " << answer;
    EXPECT_EQ(static_cast<int>(s_capturedLogs.size()), FieldsOf(answer) + static_cast<int>(RodLines().size())) << Log();

    AdvanceGameTime(3100);
    FRAMES(1);
    ASSERT_EQ(EvalLua(L, "VRCompanion:isHandHoldingHandTool(1)"), "false");
    answer = RunCommand();
    EXPECT_TRUE(RodLines().empty()) << Log();
    EXPECT_EQ(static_cast<int>(s_capturedLogs.size()), FieldsOf(answer)) << Log();
}

TEST_F(VirtualGamepadHandToolsFishingRodDiagnosticsTest, AfterACastTheCommandLogsTheRodsRayDirectionTheHeadsDirectionAndTheBobbersPosition) {
    ASSERT_NO_FATAL_FAILURE(StartWithTheRodInTheRightHand());
    RunCommand();
    EXPECT_EQ(RodLine("last cast: "), "none yet") << Log();

    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(20);
    headset.SetHandInputs(kRight, Trigger(0.0f));
    FRAMES(1);
    ASSERT_EQ(Number(L, "#StubHandTool.casts"), 1.0);
    const double rod[3] = { Number(L, "StubHandTool.casts[1].ray[4]"), Number(L, "StubHandTool.casts[1].ray[5]"), Number(L, "StubHandTool.casts[1].ray[6]") };
    const double head[3] = { Number(L, "headRay()[4]"), Number(L, "headRay()[5]"), Number(L, "headRay()[6]") };
    const double bobber[3] = { Number(L, "StubHandTool.casts[1].bobber[1]"), Number(L, "StubHandTool.casts[1].bobber[2]"), Number(L, "StubHandTool.casts[1].bobber[3]") };
    ASSERT_GT(std::abs(rod[0] - head[0]) + std::abs(rod[1] - head[1]) + std::abs(rod[2] - head[2]), 0.5) << "the rod points away from the view";

    headset.SetHandPose(kRight, HandAt(0.30f, 0.0f, -0.40f));
    headset.SetHandGripPose(kRight, HandAt(0.30f, 0.0f, -0.40f));
    FRAMES(2);
    RunCommand();

    const std::string line = RodLine("last cast: ");
    const Triple rodLogged = After(line, "rod direction");
    const Triple headLogged = After(line, "head direction");
    const Triple bobberLogged = After(line, "bobber at");
    ASSERT_TRUE(rodLogged.found && headLogged.found && bobberLogged.found) << line;
    EXPECT_NEAR(rodLogged.x, rod[0], 0.01) << line;
    EXPECT_NEAR(rodLogged.y, rod[1], 0.01) << line;
    EXPECT_NEAR(rodLogged.z, rod[2], 0.01) << line;
    EXPECT_NEAR(headLogged.x, head[0], 0.01) << line;
    EXPECT_NEAR(headLogged.y, head[1], 0.01) << line;
    EXPECT_NEAR(headLogged.z, head[2], 0.01) << line;
    EXPECT_NEAR(bobberLogged.x, bobber[0], 0.01) << line;
    EXPECT_NEAR(bobberLogged.y, bobber[1], 0.01) << line;
    EXPECT_NEAR(bobberLogged.z, bobber[2], 0.01) << line;
}

TEST_F(VirtualGamepadHandToolsFishingRodDiagnosticsTest, TheBobberIsLoggedWhereItLandedNotInFlightNorWhereItDriftedTo) {
    ASSERT_NO_FATAL_FAILURE(StartWithTheRodInTheRightHand());
    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(20);
    headset.SetHandInputs(kRight, Trigger(0.0f));
    FRAMES(1);
    ASSERT_EQ(EvalLua(L, "StubHandTool.rodState(rod)"), "waiting");

    // The flight: 0.3 m a frame (18 m/s), down to the water at (6.5, -0.5, -10).
    auto bobberAt = [&](double x, double y, double z) {
        ASSERT_EQ(RunLuauChunk(L, "setTranslation(StubHandTool.rodSpec(rod).bobber, " + std::to_string(x) + ", " + std::to_string(y) + ", " +
                                      std::to_string(z) + ")", "=bobberAt"), 0);
    };
    for (int step = 0; step <= 5; ++step) {
        bobberAt(5.0 + 0.3 * step, -0.5 + 0.1 * (5 - step), -10.0);
        FRAMES(1);
        if (step == 3) {
            RunCommand();
            const std::string line = RodLine("last cast: ");
            EXPECT_FALSE(After(line, "bobber at").found) << "in flight, the bobber has not landed: " << line;
            EXPECT_NE(line.find("not landed"), std::string::npos) << line;
        }
    }
    FRAMES(2);

    // The drift: 1 cm a frame (0.6 m/s), a metre in all.
    for (int step = 1; step <= 100; ++step) {
        bobberAt(6.5 + 0.01 * step, -0.5, -10.0);
        FRAMES(1);
    }
    RunCommand();
    const std::string line = RodLine("last cast: ");
    const Triple bobber = After(line, "bobber at");
    ASSERT_TRUE(bobber.found) << line;
    EXPECT_NEAR(bobber.x, 6.5, 0.01) << "where it landed: " << line;
    EXPECT_NEAR(bobber.y, -0.5, 0.01) << line;
    EXPECT_NEAR(bobber.z, -10.0, 0.01) << line;
}

TEST_F(VirtualGamepadHandToolsFishingRodDiagnosticsTest, AfterASecondaryThroughTheGamesBindingItLogsThatAsTheLastActionAndAfterATriggerPullThePrimary) {
    ASSERT_NO_FATAL_FAILURE(StartWithTheRodInTheRightHand());
    RunCommand();
    EXPECT_EQ(RodLine("last action: "), "none yet") << Log();

    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.pressSecondaryBinding(rod, 1)", "=secondaryDown"), 0);
    FRAMES(1);
    RunCommand();
    std::string line = RodLine("last action: ");
    EXPECT_EQ(line.rfind("secondary", 0), 0u) << Log();
    EXPECT_NE(line.find("(input 1)"), std::string::npos) << line;
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.pressSecondaryBinding(rod, 0)", "=secondaryUp"), 0);
    RunCommand();
    EXPECT_NE(RodLine("last action: ").find("(input 0)"), std::string::npos) << "the release too: " << Log();
    EXPECT_EQ(EvalLua(L, "useCalls('ACTIVATE_HANDTOOL_SECONDARY')"), "1,0") << "the rod still got both";

    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(1);
    RunCommand();
    line = RodLine("last action: ");
    EXPECT_EQ(line.rfind("primary", 0), 0u) << Log();
    EXPECT_NE(line.find("trigger"), std::string::npos) << line;
    EXPECT_NE(line.find("(input 1)"), std::string::npos) << line;
    headset.SetHandInputs(kRight, Trigger(0.0f));
    FRAMES(1);
    RunCommand();
    EXPECT_NE(RodLine("last action: ").find("(input 0)"), std::string::npos) << "the let-go: " << Log();

    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.pressSecondaryBinding(rod, 1)", "=secondaryAgain"), 0);
    RunCommand();
    EXPECT_EQ(RodLine("last action: ").rfind("secondary", 0), 0u) << "the secondary again: " << Log();
}
