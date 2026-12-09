#include "object_grab_test_support.h"
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace {

using namespace hand_tools_test;
using namespace object_grab_test;

constexpr float kHandX = 0.4f, kHandY = -0.2f, kHandZ = -0.3f;
constexpr const char* kBaleAhead = "_G.bale = StubHandTool.looseObject(-0.4, -0.2, 1.5, 0.05, { name = 'bale' })";

namespace aim {

constexpr float kReachBehind = 0.6f;

#define OBJECT_GRAB_START() \
    FakeTrackedHeadset headset; \
    headset.SetHeadPose(HandAt(0.0f, 0.0f, 0.0f)); \
    fs25vr::VRBridge bridge(headset.manager, nullptr); \
    ASSERT_NO_FATAL_FAILURE(StartObjectGrabMod(L, bridge, StartOptions())); \
    SetGameTime(10000)

TEST_F(CompanionModTest, WithEmptyHandsAndThePointerHandInUseTheTargeterCastsThePointerRaysRay) {
    OBJECT_GRAB_START();
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), headRay())"), "true") << "no hand is up: the head's ray";

    POINT_HAND(kRight, kHandX, kHandY, kHandZ);

    ASSERT_EQ(EvalLua(L, "tostring(pointerRay() ~= nil)"), "true") << "the Pointer Ray is placed: " << EvalLua(L, "VRCompanion:getPointerDiagnostics()");
    const std::string expected = "pulledBack(pointerRay(), " + std::to_string(kReachBehind) + ")";
    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), " + expected + ")"), "true")
        << "the targeter cast " << EvalLua(L, "rayText(targeterRay())") << ", the Pointer Ray is " << EvalLua(L, "rayText(pointerRay())");
    EXPECT_GT(Number(L, "apart(targeterRay(), headRay())"), 0.3) << "and not from the head: the hand is held away from it";

    headset.SetHandPointing(kRight, HandAt(-0.3f, 0.1f, -0.4f, 0.5f, 0.8f));
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), " + expected + ")"), "true")
        << "the targeter cast " << EvalLua(L, "rayText(targeterRay())") << ", the Pointer Ray is " << EvalLua(L, "rayText(pointerRay())");
}

TEST_F(CompanionModTest, OnFootWithEmptyHandsTheGameHoldsNoHandToolAndTheHandAimsThem) {
    OBJECT_GRAB_START();
    EXPECT_EQ(EvalLua(L, "tostring(foot.player:getHeldHandTool())"), "nil") << "the game: no Hand Tool is held";
    EXPECT_EQ(EvalLua(L, "tostring(foot.player.hands == hands and hands:getIsHeld())"), "true") << "the hands are Player.hands, and held";

    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), headRay())"), "false") << "the hand aims: " << EvalLua(L, "VRCompanion:getObjectGrabDiagnostics()");
    EXPECT_NE(EvalLua(L, "VRCompanion:getObjectGrabDiagnostics()").find("Object Grab: on (aiming)"), std::string::npos);
}

TEST_F(CompanionModTest, AHandToolInHandPutsTheEmptyHandsAwayAndObjectGrabStopsAimingUntilItIsPutAway) {
    OBJECT_GRAB_START();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(EvalLua(L, "sameRay(targeterRay(), headRay())"), "false") << "empty hands: the hand aims";

    ASSERT_NO_FATAL_FAILURE(HoldOtherModTool(L));
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "tostring(foot.player:getHeldHandTool() == otherTool)"), "true") << "the game: the Hand Tool is the held one";
    EXPECT_EQ(EvalLua(L, "tostring(hands:getIsHeld())"), "false") << "and the hands are put away";
    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), headRay())"), "true") << "the head's ray: " << EvalLua(L, "rayText(targeterRay())");
    EXPECT_NE(EvalLua(L, "VRCompanion:getObjectGrabDiagnostics()").find("Object Grab: off (a Hand Tool is in hand"), std::string::npos)
        << EvalLua(L, "VRCompanion:getObjectGrabDiagnostics()");

    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.drop(otherTool)", "=putTheToolAway"), 0);
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "tostring(foot.player:getHeldHandTool())"), "nil");
    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), headRay())"), "false") << "the hands are back: the hand aims again";
}

TEST_F(CompanionModTest, TheOtherHandAimsWhenItIsTheOnlyOneInUse) {
    OBJECT_GRAB_START();
    POINT_HAND(kLeft, -kHandX, kHandY, kHandZ);
    ASSERT_EQ(EvalLua(L, "tostring(pointerRay() ~= nil)"), "true");
    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), pulledBack(pointerRay(), " + std::to_string(kReachBehind) + "))"), "true")
        << "the targeter cast " << EvalLua(L, "rayText(targeterRay())");
    EXPECT_GT(Number(L, "pointerRay()[1]"), 0.0) << "it is the left hand's ray";
}

TEST_F(CompanionModTest, WithASupportedHandToolInTheToolHandTheTargeterStillCastsTheToolsRay) {
    FakeTrackedHeadset headset;
    headset.SetHeadPose(HandAt(0.0f, 0.0f, 0.0f));
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartObjectGrabMod(L, bridge, StartOptions(), "ok", false));
    SetGameTime(10000);
    ASSERT_NO_FATAL_FAILURE(HoldLance(L));
    PICK_UP(kRight, 0.25f, -0.10f, -0.30f);
    POINT_HAND(kLeft, -kHandX, kHandY, kHandZ);
    FRAMES(2);

    ASSERT_EQ(EvalLua(L, "VRCompanion:isHandHoldingHandTool(1)"), "true") << EvalLua(L, "VRCompanion:getHandToolsDiagnostics()");
    ASSERT_EQ(EvalLua(L, "tostring(pointerRay() ~= nil)"), "true") << "the other hand points";
    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), { StubHandTool.nozzleRay(lance) })"), "true")
        << "the targeter cast " << EvalLua(L, "rayText(targeterRay())");
}

TEST_F(CompanionModTest, WithAHandToolTheCompanionModDoesNotSupportInHandTheTargeterCastsTheHeadsRay) {
    FakeTrackedHeadset headset;
    headset.SetHeadPose(HandAt(0.0f, 0.0f, 0.0f));
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartObjectGrabMod(L, bridge, StartOptions(), "ok", false));
    SetGameTime(10000);
    ASSERT_NO_FATAL_FAILURE(HoldOtherModTool(L));
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), headRay())"), "true") << "the hands are not empty: " << EvalLua(L, "rayText(targeterRay())");
}

TEST_F(CompanionModTest, WithObjectGrabOffTheTargeterCastsTheHeadsRayAndItIsSaved) {
    FakeTrackedHeadset headset;
    headset.SetHeadPose(HandAt(0.0f, 0.0f, 0.0f));
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    StartOptions options;
    const std::string xmlStubs = StubChunk("xml_settings");
    options.extraStubs = xmlStubs.c_str();
    ASSERT_NO_FATAL_FAILURE(StartObjectGrabMod(L, bridge, options));
    SetGameTime(10000);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(EvalLua(L, "sameRay(targeterRay(), headRay())"), "false") << "on: the hand aims";

    EXPECT_EQ(EvalLua(L, "runCommand('vrObjectGrab', 'off')"), "Object Grab set to: off (Saved)");
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), headRay())"), "true") << "off: the head's ray, at once";

    EXPECT_EQ(EvalLua(L, "runCommand('vrObjectGrab', 'on')"), "Object Grab set to: on (Saved)");
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), headRay())"), "false") << "on again: the hand aims";
}

TEST_F(CompanionModTest, InAVehicleTheTargeterCastsTheHeadsRayEvenWithAHandPointing) {
    OBJECT_GRAB_START();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(EvalLua(L, "sameRay(targeterRay(), headRay())"), "false") << "on foot: the hand aims";

    ASSERT_EQ(RunLuauChunk(L, "g_currentMission.controlledVehicle = {}", "=enterVehicle"), 0);
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), headRay())"), "true") << "in a vehicle: the head's ray";

    ASSERT_EQ(RunLuauChunk(L, "g_currentMission.controlledVehicle = nil", "=leaveVehicle"), 0);
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), headRay())"), "false") << "on foot again: the hand aims";
}

TEST_F(CompanionModTest, ASetDownHandHandsTheRayBackToTheHeadAndAHandThatMovesAimsAgain) {
    OBJECT_GRAB_START();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(EvalLua(L, "sameRay(targeterRay(), headRay())"), "false");

    AdvanceGameTime(3100);
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), headRay())"), "true") << "set down: the head's ray";

    headset.SetHandPointing(kRight, HandAt(kHandX + 0.1f, kHandY, kHandZ));
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), headRay())"), "false") << "picked up again: the hand aims";

    headset.SetHandTracked(kRight, false);
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), headRay())"), "true") << "tracking lost: the head's ray";
}

TEST_F(CompanionModTest, InTheThirdPersonViewTheTargeterCastsTheHeadsRay) {
    OBJECT_GRAB_START();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(EvalLua(L, "sameRay(targeterRay(), headRay())"), "false");
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.thirdPerson(foot.player, true)", "=thirdPerson"), 0);
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), headRay())"), "true");
}

TEST_F(CompanionModTest, OnlyTheLocalPlayersLookRayIsTheHands) {
    OBJECT_GRAB_START();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        _G.other = setmetatable({ camera = foot.cam, isOwner = false, currentHandTool = hands }, { __index = Player })
        _G.otherRay = { Player.getLookRay(other) }
        _G.otherHead = { StubHandTool.originalGetLookRay(other) }
    )luau", "=anotherPlayer"), 0);
    EXPECT_EQ(EvalLua(L, "sameRay(otherRay, otherHead)"), "true") << "another player's look ray is the game's: " << EvalLua(L, "rayText(otherRay)");
}

TEST_F(CompanionModTest, TheGamesPickUpButtonPicksUpWhatThePointerRayIsOn) {
    OBJECT_GRAB_START();
    ASSERT_EQ(RunLuauChunk(L, kBaleAhead, "=bale"), 0);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.pressPickUp(hands)", "=pressPickUp"), 0);
    EXPECT_EQ(EvalLua(L, "#StubHandTool.pickUps"), "1");
    EXPECT_EQ(EvalLua(L, "tostring(StubHandTool.pickUps[1] and StubHandTool.pickUps[1].node == bale.node)"), "true");
    EXPECT_EQ(EvalLua(L, "tostring(hands.spec_hands.heldItemNode == bale.node)"), "true");
}

TEST_F(CompanionModTest, TheGamesPickUpButtonPicksUpWhatTheHeadLooksAtWhenNoHandAims) {
    OBJECT_GRAB_START();
    FRAMES(2);
    ASSERT_EQ(RunLuauChunk(L, "local r = headRay(); _G.bale = StubHandTool.looseObject(r[1] + r[4] * 1.5, r[2] + r[5] * 1.5, r[3] + r[6] * 1.5, 0.05, { name = 'bale' })", "=bale"), 0);
    FRAMES(2);
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.pressPickUp(hands)", "=pressPickUp"), 0);
    EXPECT_EQ(EvalLua(L, "tostring(hands.spec_hands.heldItemNode == bale.node)"), "true") << "as in the game";
}

TEST_F(CompanionModTest, ATouchingHandPicksUpWhatItTouchesAndAnObjectOutOfReachIsNotPickedUp) {
    OBJECT_GRAB_START();
    ASSERT_EQ(RunLuauChunk(L, "_G.touched = StubHandTool.looseObject(-0.4, -0.2, 0.5, 0.05, { name = 'touched', radius = 0.15 })", "=touched"), 0);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.pressPickUp(hands)", "=pressPickUp"), 0);
    EXPECT_EQ(EvalLua(L, "tostring(hands.spec_hands.heldItemNode == touched.node)"), "true") << "touching is a hit";

}

TEST_F(CompanionModTest, AnObjectFurtherThanThePickupDistanceIsNotTargeted) {
    OBJECT_GRAB_START();
    ASSERT_EQ(RunLuauChunk(L, "_G.far = StubHandTool.looseObject(-0.4, -0.2, 6.3, 0.05, { name = 'far' })", "=far"), 0);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.pressPickUp(hands)", "=pressPickUp"), 0);
    EXPECT_EQ(EvalLua(L, "#StubHandTool.pickUps"), "0");
}

TEST_F(CompanionModTest, TheEmptyHandsAreNotAnUnsupportedHandTool) {
    OBJECT_GRAB_START();
    FRAMES(2);
    const std::string diagnostics = EvalLua(L, "runCommand('vrHandToolsDiagnostics')");
    EXPECT_EQ(diagnostics.find("unsupported"), std::string::npos) << diagnostics;
    EXPECT_NE(diagnostics.find("held Hand Tool: none"), std::string::npos) << diagnostics;
    EXPECT_EQ(CountLogLines("Hand Tool probe"), 0) << "and the probe has nothing to describe";
}

TEST_F(CompanionModTest, MovingTheDeskMouseYieldsObjectGrabAimingDuringTheHandIdleWindow) {
    OBJECT_GRAB_START();
    ASSERT_EQ(RunLuauChunk(L, kBaleAhead, "=bale"), 0);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(EvalLua(L, "sameRay(targeterRay(), headRay())"), "false");
    ASSERT_EQ(EvalLua(L, "tostring(drawnRayEnd() ~= nil)"), "true");

    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:mouseEvent(0.4, 0.6, false, false, 0)", "=mouseMoves"), 0);
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "tostring(VRCompanion:getPointerHand())"), "1") << "still within the 3 s hand idle window";
    EXPECT_EQ(EvalLua(L, "VRCompanion:getPointerOwner()"), "mouse");
    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), headRay())"), "true") << "aiming yields to the head ray while Desk Mouse owns the pointer";
    EXPECT_EQ(EvalLua(L, "tostring(drawnRayEnd())"), "nil") << "Pointer Ray is hidden";
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.draw()", "=drawCrosshair"), 0);
    EXPECT_EQ(EvalLua(L, "StubHandTool.rendering(hands)"), "crosshair");
    EXPECT_NE(EvalLua(L, "VRCompanion:getObjectGrabDiagnostics()").find("the desk mouse controls the pointer"), std::string::npos);

    headset.SetHandPointing(kRight, HandAt(kHandX + 0.05f, kHandY, kHandZ));
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "VRCompanion:getPointerOwner()"), "ray");
    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), headRay())"), "false");
    EXPECT_EQ(EvalLua(L, "tostring(drawnRayEnd() ~= nil)"), "true");
}

TEST_F(CompanionModTest, AWallBehindTheFingertipDoesNotOccludeAnObjectInFrontOfItForThePointerHand) {
    OBJECT_GRAB_START();
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        _G.wallZ = 0.0
        _G.wallHalfZ = 0.05
        _G.wallNode = StubScene.newNode("wall", 0, -0.4, -0.2, wallZ)
        local function castWithWall(x, y, z, dx, dy, dz, minDist, maxDist)
            local length = math.sqrt(dx * dx + dy * dy + dz * dz)
            if length < 1e-9 then return nil end
            local ux, uy, uz = dx / length, dy / length, dz / length
            local bestDist, bestNode, bestHit = nil, nil, nil
            local ox, oy, oz = x - (-0.4), y - (-0.2), z - wallZ
            if math.abs(ox) <= 1.0 and math.abs(oy) <= 1.0 and math.abs(uz) > 1e-6 then
                local t1 = (-wallHalfZ - oz) / uz
                local t2 = (wallHalfZ - oz) / uz
                if t1 > t2 then t1, t2 = t2, t1 end
                if t2 >= 0 and t1 <= maxDist then
                    local t = math.max(0, t1)
                    if t <= maxDist then
                        bestDist, bestNode = t, wallNode
                    end
                end
            end
            local loose = StubHandTool.castAtLooseObjects({}, x, y, z, ux, uy, uz, 0, maxDist)
            if loose ~= nil and (bestDist == nil or loose.distance < bestDist) then
                bestDist, bestNode, bestHit = loose.distance, loose.node, loose
            end
            if bestNode == nil then return nil end
            if bestHit ~= nil and bestDist >= minDist then return bestHit end
            return { node = bestNode, x = x + ux * bestDist, y = y + uy * bestDist, z = z + uz * bestDist, distance = bestDist }
        end
        _G.raycastClosest = function(x, y, z, dx, dy, dz, maxDist, callbackName, target, mask)
            local hit = castWithWall(x, y, z, dx, dy, dz, 0, maxDist)
            if hit == nil then return 0 end
            target[callbackName](target, hit.node, hit.x, hit.y, hit.z, hit.distance, 0, 0, 1, 0, 0, true)
            return 1
        end
        local baseUpdate = PlayerTargeter.update
        function PlayerTargeter:update(dt)
            baseUpdate(self, dt)
            local mask = (self.targetedMasks or {})[HandToolHands]
            if mask == nil or self.lastRayX == nil then return end
            local hit = castWithWall(self.lastRayX, self.lastRayY, self.lastRayZ,
                self.lastRayDirectionX, self.lastRayDirectionY, self.lastRayDirectionZ, mask.minDistance, mask.maxDistance)
            if hit ~= nil and hit.node ~= wallNode and hit.distance >= mask.minDistance then
                self.closestTargetsByKey[HandToolHands] = hit
            else
                self.closestTargetsByKey[HandToolHands] = nil
            end
        end
    )luau", "=wallAndBlockingTargeter"), 0);
    ASSERT_EQ(RunLuauChunk(L, kBaleAhead, "=bale"), 0);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);

    EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), pointerRay())"), "true") << "origin advances to fingertip past the rear wall: " << EvalLua(L, "rayText(targeterRay())");
    EXPECT_EQ(EvalLua(L, "string.format('%.2f %.2f %.2f', drawnRayEnd())"), "-0.40 -0.20 1.35");
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.pressPickUp(hands)", "=pickUp"), 0);
    EXPECT_EQ(EvalLua(L, "#StubHandTool.pickUps"), "1");
    EXPECT_EQ(EvalLua(L, "tostring(hands.spec_hands.heldItemNode == bale.node)"), "true");

    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.drop(hands); hands.spec_hands.heldItemNode = nil; StubHandTool.hold(hands)", "=resetCarry"), 0);
    ASSERT_EQ(RunLuauChunk(L, "_G.wallZ = 0.8; setTranslation(wallNode, -0.4, -0.2, 0.8)", "=wallInFront"), 0);
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "tostring(drawnRayEnd())"), "nil") << "a wall in front of the fingertip still occludes";
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.pressPickUp(hands)", "=blockedPickUp"), 0);
    EXPECT_EQ(EvalLua(L, "#StubHandTool.pickUps"), "1");
}

}
#undef OBJECT_GRAB_START

namespace feedback {

constexpr const char* kObjectAhead = "StubHandTool.looseObject(-0.4, -0.2, 1.5, %s, { name = 'object' })";

std::string ObjectAhead(const char* mass) {
    char buffer[200];
    snprintf(buffer, sizeof(buffer), kObjectAhead, mass);
    return std::string("_G.object = ") + buffer;
}

int PulsesTo(const FakeTrackedHeadset& headset, int hand) {
    int count = 0;
    for (const auto& pulse : headset.HapticPulses()) {
        if (pulse.hand == hand) ++count;
    }
    return count;
}

float StrongestTo(const FakeTrackedHeadset& headset, int hand) {
    float strongest = 0.0f;
    for (const auto& pulse : headset.HapticPulses()) {
        if (pulse.hand == hand && pulse.amplitude > strongest) strongest = pulse.amplitude;
    }
    return strongest;
}

#define OBJECT_GRAB_START() \
    FakeTrackedHeadset headset; \
    headset.SetHeadPose(HandAt(0.0f, 0.0f, 0.0f)); \
    fs25vr::VRBridge bridge(headset.manager, nullptr); \
    ASSERT_NO_FATAL_FAILURE(StartObjectGrabMod(L, bridge, StartOptions())); \
    SetGameTime(10000)

TEST_F(CompanionModTest, ThePointerRayShowsOnAnObjectTheGameCanPickUpWhereTheTargeterHitIt) {
    OBJECT_GRAB_START();
    ASSERT_EQ(RunLuauChunk(L, ObjectAhead("0.05").c_str(), "=object"), 0);
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "tostring(drawnRayEnd())"), "nil") << "no hand is up: no Pointer Ray";

    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(EvalLua(L, "tostring(drawnRayEnd() ~= nil)"), "true") << "the Pointer Ray is drawn";
    EXPECT_EQ(EvalLua(L, "string.format('%.2f %.2f %.2f', drawnRayEnd())"), "-0.40 -0.20 1.35") << "to where it meets the object";
}

TEST_F(CompanionModTest, ThePointerRayDoesNotShowOnAnObjectThatIsTooHeavy) {
    OBJECT_GRAB_START();
    ASSERT_EQ(RunLuauChunk(L, ObjectAhead("0.5").c_str(), "=object"), 0);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(EvalLua(L, "tostring(drawnRayEnd())"), "nil");
}

TEST_F(CompanionModTest, ThePointerRayShowsOnAHeavyObjectWithSuperStrengthAndItsLongerReach) {
    OBJECT_GRAB_START();
    ASSERT_EQ(RunLuauChunk(L, "_G.pallet = StubHandTool.looseObject(-0.4, -0.2, 6.3, 0.5, { name = 'pallet' })", "=pallet"), 0);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(EvalLua(L, "tostring(drawnRayEnd())"), "nil") << "out of reach and too heavy";

    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.superStrength(hands, true)", "=superStrength"), 0);
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "tostring(drawnRayEnd() ~= nil)"), "true") << "with super strength the game's limits are longer and higher";

    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.superStrength(hands, false)", "=superStrengthOff"), 0);
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "tostring(drawnRayEnd())"), "nil") << "and back";
}

TEST_F(CompanionModTest, ThePointerRayDoesNotShowOnAnObjectThatRefusesThePickUpUnlessSuperStrengthSkipsTheQuestion) {
    OBJECT_GRAB_START();
    ASSERT_EQ(RunLuauChunk(L, ObjectAhead("0.05").c_str(), "=object"), 0);
    ASSERT_EQ(RunLuauChunk(L, "object.canBePickedUp = false", "=refuses"), 0);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(EvalLua(L, "tostring(drawnRayEnd())"), "nil") << "the object's own answer is the game's";

    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.superStrength(hands, true)", "=superStrength"), 0);
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "tostring(drawnRayEnd() ~= nil)"), "true") << "under super strength the game does not ask it";
}

TEST_F(CompanionModTest, ThePointerRayIsNotDrawnForAnObjectTheHeadLooksAtWhileTheHandPointsElsewhere) {
    OBJECT_GRAB_START();
    ASSERT_EQ(RunLuauChunk(L, ObjectAhead("0.05").c_str(), "=object"), 0);
    POINT_HAND(kRight, kHandX + 0.8f, kHandY, kHandZ);
    EXPECT_EQ(EvalLua(L, "tostring(drawnRayEnd())"), "nil");
}

TEST_F(CompanionModTest, ThePointerRayIsNotDrawnOnAnObjectWithObjectGrabOff) {
    OBJECT_GRAB_START();
    ASSERT_EQ(RunLuauChunk(L, ObjectAhead("0.05").c_str(), "=object"), 0);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(EvalLua(L, "tostring(drawnRayEnd() ~= nil)"), "true");
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrObjectGrab', 'off')", "=off"), 0);
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "tostring(drawnRayEnd())"), "nil");
}

TEST_F(CompanionModTest, OneLightPulseOnThePointerHandAsTheRayLandsOnAGrabbableObjectAndNoneWhileItStaysThere) {
    OBJECT_GRAB_START();
    ASSERT_EQ(RunLuauChunk(L, ObjectAhead("0.05").c_str(), "=object"), 0);
    POINT_HAND(kRight, kHandX + 0.8f, kHandY, kHandZ);
    ASSERT_EQ(PulsesTo(headset, kRight), 0) << "nothing under the ray: nothing felt";

    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(PulsesTo(headset, kRight), 1) << "one pulse as it lands";
    EXPECT_GT(StrongestTo(headset, kRight), 0.0f);
    EXPECT_LE(StrongestTo(headset, kRight), 0.3f) << "a light one";
    EXPECT_EQ(PulsesTo(headset, kLeft), 0) << "the other hand feels nothing";

    FRAMES(30);
    EXPECT_EQ(PulsesTo(headset, kRight), 1) << "and none while it stays";

    POINT_HAND(kRight, kHandX + 0.8f, kHandY, kHandZ);
    EXPECT_EQ(PulsesTo(headset, kRight), 1) << "none as it leaves";
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(PulsesTo(headset, kRight), 2) << "one more as it lands again";
}

TEST_F(CompanionModTest, NoPulseAsTheRayLandsOnAnObjectTheGameWillNotPickUp) {
    OBJECT_GRAB_START();
    ASSERT_EQ(RunLuauChunk(L, ObjectAhead("0.5").c_str(), "=heavy"), 0);
    POINT_HAND(kRight, kHandX + 0.8f, kHandY, kHandZ);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(PulsesTo(headset, kRight), 0);
}

TEST_F(CompanionModTest, TheHandsToolDrawsNoCrosshairOrGrabIconWhileTheHandAimsAndDrawsThemAsInTheGameOtherwise) {
    OBJECT_GRAB_START();
    FRAMES(2);
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.draw()", "=draw"), 0);
    EXPECT_EQ(EvalLua(L, "StubHandTool.rendering(hands)"), "crosshair") << "no hand aims: the game's crosshair";

    ASSERT_EQ(RunLuauChunk(L, "local r = headRay(); _G.bale = StubHandTool.looseObject(r[1] + r[4] * 1.5, r[2] + r[5] * 1.5, r[3] + r[6] * 1.5, 0.05)", "=bale"), 0);
    FRAMES(2);
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.draw()", "=draw"), 0);
    EXPECT_EQ(EvalLua(L, "StubHandTool.rendering(hands)"), "pickUpCrosshair") << "looking at something to pick up: the game's grab icon";

    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.draw()", "=draw"), 0);
    EXPECT_EQ(EvalLua(L, "StubHandTool.rendering(hands)"), "") << "the hand aims: nothing at the centre of the view";

    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrObjectGrab', 'off')", "=off"), 0);
    FRAMES(2);
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.draw()", "=draw"), 0);
    EXPECT_EQ(EvalLua(L, "StubHandTool.rendering(hands)"), "pickUpCrosshair") << "Object Grab off: the game's again";

    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrObjectGrab', 'on')", "=on"), 0);
    FRAMES(2);
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.draw()", "=draw"), 0);
    EXPECT_EQ(EvalLua(L, "StubHandTool.rendering(hands)"), "") << "on again: nothing";

    AdvanceGameTime(3100);
    FRAMES(2);
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.draw()", "=draw"), 0);
    EXPECT_EQ(EvalLua(L, "StubHandTool.rendering(hands)"), "pickUpCrosshair") << "set down: the head aims, and the game draws its own";
}

TEST_F(CompanionModTest, AnotherPlayersHandsToolIsDrawnTheGamesWayWhileTheLocalHandAims) {
    OBJECT_GRAB_START();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        _G.other = setmetatable({ camera = foot.cam, isOwner = true }, { __index = Player })
        other.targeter = PlayerTargeter.new(other)
        other.targeter.closestTargetsByKey = {}
        _G.othersHands = StubHandTool.hands(other)
        othersHands.isHeld, othersHands.carryingPlayer = true, other
        StubHandTool.draw()
    )luau", "=anotherPlayersHands"), 0);
    EXPECT_EQ(EvalLua(L, "StubHandTool.rendering(hands)"), "") << "the local player's: held back";
    EXPECT_EQ(EvalLua(L, "StubHandTool.rendering(othersHands)"), "crosshair") << "the other player's: the game's";
}

TEST_F(VirtualGamepadObjectGrabTest, ObjectGrabStillAimsAndPulsesWhenInteractiveControlClickPointsAreNearbyButOutsideTheRay) {
    const std::string icStubs = StubChunk("interactive_control") + "\nStubIC.install('ok')";
    StartOptions options;
    options.extraStubs = icStubs.c_str();
    ASSERT_NO_FATAL_FAILURE(Start(options));
    ASSERT_EQ(RunLuauChunk(L, "StubIC.addPoint('sideSwitch', -2.0, -0.2, 1.5)", "=addSideIc"), 0);
    ASSERT_EQ(RunLuauChunk(L, ObjectAhead("0.05").c_str(), "=object"), 0);

    for (int i = 0; i < 2; ++i) {
        ASSERT_EQ(RunLuauChunk(L, "StubIC.tick()", "=icTick"), 0);
        FRAMES(1);
    }
    headset.SetHandPointing(kRight, HandAt(kHandX - 0.1f, kHandY, kHandZ));
    ASSERT_EQ(RunLuauChunk(L, "StubIC.tick()", "=icTick"), 0);
    FRAMES(1);
    headset.SetHandPointing(kRight, HandAt(kHandX, kHandY, kHandZ));
    ASSERT_EQ(RunLuauChunk(L, "StubIC.tick()", "=icTick"), 0);
    FRAMES(2);

    EXPECT_EQ(EvalLua(L, "StubIC.selected()"), "nil");
    ASSERT_EQ(EvalLua(L, "tostring(drawnRayEnd() ~= nil)"), "true");
    EXPECT_EQ(EvalLua(L, "string.format('%.2f %.2f %.2f', drawnRayEnd())"), "-0.40 -0.20 1.35");
    EXPECT_EQ(PulsesTo(kRight), 1);

    Squeeze(kRight, 1.0f);
    ASSERT_EQ(RunLuauChunk(L, "StubIC.tick()", "=icTick"), 0);
    FRAMES(1);
    EXPECT_EQ(PickUps(), 1);
}

TEST_F(VirtualGamepadObjectGrabTest, WhenAClickPointSuppressesObjectGrabMovingBackOntoTheSameObjectPulsesHapticsAgain) {
    const std::string icStubs = StubChunk("interactive_control") + "\nStubIC.install('ok')";
    StartOptions options;
    options.extraStubs = icStubs.c_str();
    ASSERT_NO_FATAL_FAILURE(Start(options));
    ASSERT_EQ(RunLuauChunk(L, "StubIC.addPoint('switch', -0.4, -0.2, 1.0, { inRange = false })", "=addIc"), 0);
    ASSERT_EQ(RunLuauChunk(L, ObjectAhead("0.05").c_str(), "=object"), 0);

    headset.SetHandPointing(kRight, HandAt(kHandX - 0.1f, kHandY, kHandZ));
    ASSERT_EQ(RunLuauChunk(L, "StubIC.tick()", "=icTick"), 0);
    FRAMES(1);
    headset.SetHandPointing(kRight, HandAt(kHandX, kHandY, kHandZ));
    ASSERT_EQ(RunLuauChunk(L, "StubIC.tick()", "=icTick"), 0);
    FRAMES(2);
    ASSERT_EQ(EvalLua(L, "string.format('%.2f %.2f %.2f', drawnRayEnd())"), "-0.40 -0.20 1.35");
    ASSERT_EQ(PulsesTo(kRight), 1);

    ASSERT_EQ(RunLuauChunk(L, "StubIC.points[1].inRange = true", "=icInRange"), 0);
    for (int i = 0; i < 2; ++i) {
        ASSERT_EQ(RunLuauChunk(L, "StubIC.tick()", "=icTick"), 0);
        FRAMES(1);
    }
    ASSERT_EQ(EvalLua(L, "StubIC.selected()"), "switch");
    ASSERT_EQ(EvalLua(L, "string.format('%.2f %.2f %.2f', drawnRayEnd())"), "-0.40 -0.20 1.00");
    const int pulsesAfterIc = PulsesTo(kRight);

    ASSERT_EQ(RunLuauChunk(L, "StubIC.points[1].inRange = false", "=icOutOfRange"), 0);
    for (int i = 0; i < 2; ++i) {
        ASSERT_EQ(RunLuauChunk(L, "StubIC.tick()", "=icTick"), 0);
        FRAMES(1);
    }
    EXPECT_EQ(EvalLua(L, "StubIC.selected()"), "nil");
    EXPECT_EQ(EvalLua(L, "string.format('%.2f %.2f %.2f', drawnRayEnd())"), "-0.40 -0.20 1.35");
    EXPECT_EQ(PulsesTo(kRight), pulsesAfterIc + 1) << "landed-target state reset while suppressed, so re-landing pulses again";
}

}
#undef OBJECT_GRAB_START

namespace grip {

TEST_F(VirtualGamepadObjectGrabTest, SqueezingTheGripWhileThePointerRayIsOnAnObjectCallsThePickUpWithThatTargetAndPulsesTheHandOnce) {
    ASSERT_NO_FATAL_FAILURE(Start());
    ASSERT_EQ(RunLuauChunk(L, kBaleAhead, "=bale"), 0);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(PickUps(), 0) << "pointing alone picks nothing up";
    const int pulsesBefore = PulsesTo(kRight);

    Squeeze(kRight, 1.0f);
    FRAMES(1);

    ASSERT_EQ(PickUps(), 1) << "the squeeze calls the game's pickUpTarget";
    EXPECT_EQ(EvalLua(L, "tostring(StubHandTool.pickUps[1].node == bale.node)"), "true") << "with the object the ray is on";
    EXPECT_EQ(EvalLua(L, "string.format('%.2f %.2f %.2f', StubHandTool.pickUps[1].x, StubHandTool.pickUps[1].y, StubHandTool.pickUps[1].z)"),
              "-0.40 -0.20 1.35") << "as the targeter hit it";
    EXPECT_EQ(EvalLua(L, "tostring(hands.spec_hands.heldItemNode == bale.node)"), "true");
    EXPECT_EQ(PulsesTo(kRight), pulsesBefore + 1) << "the hand gets one pulse on the grab";
    EXPECT_EQ(PulsesTo(kLeft), 0);

    FRAMES(10);
    EXPECT_EQ(PickUps(), 1) << "one grab, however long it is held";
}

TEST_F(VirtualGamepadObjectGrabTest, TheGripReadsReleasedOnThePadWhileTheRayIsOnAGrabbableObjectAndWhileTheHandCarries) {
    ASSERT_NO_FATAL_FAILURE(Start());
    ASSERT_EQ(RunLuauChunk(L, kBaleAhead, "=bale"), 0);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    Squeeze(kRight, 1.0f);
    FRAMES(1);
    ASSERT_EQ(PickUps(), 1);
    EXPECT_FALSE(PadGrip(kRight)) << "the grip that grabbed is not also a binding";

    FRAMES(5);
    EXPECT_FALSE(PadGrip(kRight)) << "nor while the hand carries";
    POINT_HAND(kRight, kHandX + 0.3f, kHandY, kHandZ);
    EXPECT_FALSE(PadGrip(kRight));
}

TEST_F(VirtualGamepadObjectGrabTest, ASqueezeAtNothingGrabbableReachesThePadAsTheGripBindingAndGrabsNothing) {
    ASSERT_NO_FATAL_FAILURE(Start());
    ASSERT_EQ(RunLuauChunk(L, kBaleAhead, "=bale"), 0);
    POINT_HAND(kRight, kHandX + 0.8f, kHandY, kHandZ);

    Squeeze(kRight, 1.0f);
    FRAMES(1);
    EXPECT_TRUE(PadGrip(kRight)) << "nothing under the ray: RB reaches the game";
    EXPECT_EQ(PickUps(), 0);
    Squeeze(kRight, 0.0f);
    FRAMES(1);
    EXPECT_FALSE(PadGrip(kRight));

    Squeeze(kLeft, 1.0f);
    FRAMES(1);
    EXPECT_TRUE(PadGrip(kLeft));
    EXPECT_EQ(PickUps(), 0);
}

TEST_F(VirtualGamepadObjectGrabTest, ASqueezeAtAnObjectTheGameWillNotPickUpIsTheGripBindingAsWell) {
    ASSERT_NO_FATAL_FAILURE(Start());
    ASSERT_EQ(RunLuauChunk(L, "_G.pallet = StubHandTool.looseObject(-0.4, -0.2, 1.5, 0.5, { name = 'pallet' })", "=pallet"), 0);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);

    Squeeze(kRight, 1.0f);
    FRAMES(2);
    EXPECT_EQ(PickUps(), 0);
    EXPECT_TRUE(PadGrip(kRight)) << "the game said no: the grip is not taken";
}

TEST_F(VirtualGamepadObjectGrabTest, AGripAlreadyHeldWhenTheRayLandsOnAnObjectKeepsItsBindingAndGrabsNothingUntilLetGoAndSqueezedAgain) {
    ASSERT_NO_FATAL_FAILURE(Start());
    ASSERT_EQ(RunLuauChunk(L, kBaleAhead, "=bale"), 0);
    POINT_HAND(kRight, kHandX + 0.8f, kHandY, kHandZ);
    Squeeze(kRight, 1.0f);
    FRAMES(1);
    ASSERT_TRUE(PadGrip(kRight));

    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    FRAMES(3);
    EXPECT_EQ(PickUps(), 0) << "a grip held before the ray landed does not grab";
    EXPECT_TRUE(PadGrip(kRight)) << "it keeps its binding";

    Squeeze(kRight, 0.0f);
    FRAMES(2);
    EXPECT_FALSE(PadGrip(kRight));
    EXPECT_EQ(PickUps(), 0);
    Squeeze(kRight, 1.0f);
    FRAMES(1);
    EXPECT_EQ(PickUps(), 1) << "let go and squeezed afresh, it grabs";
    EXPECT_FALSE(PadGrip(kRight)) << "and is no binding";
}

TEST_F(VirtualGamepadObjectGrabTest, ASqueezeWithObjectGrabOffIsTheGripBindingAndTheGamesOwnPickUpIsLeftToTheGame) {
    ASSERT_NO_FATAL_FAILURE(Start());
    ASSERT_EQ(RunLuauChunk(L, kBaleAhead, "=bale"), 0);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrObjectGrab', 'off')", "=off"), 0);
    FRAMES(2);

    Squeeze(kRight, 1.0f);
    FRAMES(2);
    EXPECT_EQ(PickUps(), 0);
    EXPECT_TRUE(PadGrip(kRight));
}

}

namespace carry {

constexpr const char* kCarryHelpers = R"luau(
    local function qmul(ax, ay, az, aw, bx, by, bz, bw)
        return aw * bx + ax * bw + ay * bz - az * by,
               aw * by - ax * bz + ay * bw + az * bx,
               aw * bz + ax * by - ay * bx + az * bw,
               aw * bw - ax * bx - ay * by - az * bz
    end
    function _G.relativePose(node)   -- { x, y, z, qx, qy, qz, qw } of the node in the right Virtual Hand's frame
        local hx, hy, hz, hw = getWorldQuaternion(handHolder('right'))
        local nx, ny, nz, nw = getWorldQuaternion(node)
        local qx, qy, qz, qw = qmul(-hx, -hy, -hz, hw, nx, ny, nz, nw)
        local px, py, pz = offsetInHolder(node, 'right')
        return { px, py, pz, qx, qy, qz, qw }
    end
    function _G.samePose(a, b)
        for i = 1, 3 do
            if math.abs(a[i] - b[i]) > 2e-3 then return false end
        end
        return math.abs(a[4] * b[4] + a[5] * b[5] + a[6] * b[6] + a[7] * b[7]) > 1 - 1e-5
    end
    function _G.poseText(p) return string.format('(%.3f %.3f %.3f) q(%.3f %.3f %.3f %.3f)', table.unpack(p)) end
    function _G.rotationNode() return hands.spec_hands.kinematicRotationNode end
    function _G.kinematicNode() return hands.spec_hands.kinematicNode end
    function _G.up(node) return { StubScene.worldDirection(node, 0, 1, 0) } end
    function _G.worldPosition(node) return { getWorldTranslation(node) } end
    function _G.dist(a, b) return math.sqrt((a[1] - b[1]) ^ 2 + (a[2] - b[2]) ^ 2 + (a[3] - b[3]) ^ 2) end
)luau";

class VirtualGamepadObjectGrabCarryTest : public VirtualGamepadObjectGrabTest {
protected:
    void StartCarrying() {
        ASSERT_NO_FATAL_FAILURE(Start());
        ASSERT_EQ(RunLuauChunk(L, kCarryHelpers, "=carryHelpers"), 0);
        ASSERT_EQ(RunLuauChunk(L, kBaleAhead, "=bale"), 0);
        POINT_HAND(kRight, kHandX, kHandY, kHandZ);
        ASSERT_EQ(RunLuauChunk(L, "_G.restOffset = relativePose(bale.node)", "=restOffset"), 0);
        Squeeze(kRight, 1.0f);
        FRAMES(3);
        ASSERT_EQ(PickUps(), 1) << "the grab";
    }
    std::string Pose(const char* node) { return EvalLua(L, std::string("poseText(relativePose(") + node + "))"); }
    bool Same(const char* node, const char* expected) {
        return EvalLua(L, std::string("tostring(samePose(relativePose(") + node + "), " + expected + "))") == "true";
    }
};

TEST_F(VirtualGamepadObjectGrabCarryTest, TheRotationNodeKeepsTheObjectsPlaceInTheHandFromTheGrabThroughHandMovesAndWristTurns) {
    ASSERT_NO_FATAL_FAILURE(StartCarrying());
    EXPECT_TRUE(Same("rotationNode()", "restOffset")) << "no jump at the grab: " << Pose("rotationNode()") << " vs "
        << EvalLua(L, "poseText(restOffset)");

    const std::string before = EvalLua(L, "string.format('%.3f %.3f %.3f', getWorldTranslation(rotationNode()))");
    headset.SetHandPointing(kRight, HandAt(0.1f, 0.2f, -0.5f, 0.6f, 0.7f));
    FRAMES(3);
    EXPECT_NE(EvalLua(L, "string.format('%.3f %.3f %.3f', getWorldTranslation(rotationNode()))"), before) << "the node moved with the hand";
    EXPECT_TRUE(Same("rotationNode()", "restOffset")) << Pose("rotationNode()") << " vs " << EvalLua(L, "poseText(restOffset)");

    headset.SetHandPointing(kRight, HandAt(-0.2f, -0.3f, -0.1f, -0.9f, -1.2f));
    FRAMES(3);
    EXPECT_TRUE(Same("rotationNode()", "restOffset")) << Pose("rotationNode()") << " vs " << EvalLua(L, "poseText(restOffset)");
}

TEST_F(VirtualGamepadObjectGrabCarryTest, TheKinematicNodeStaysLevelWhileTheWristsTiltGoesIntoTheRotationNode) {
    ASSERT_NO_FATAL_FAILURE(StartCarrying());
    headset.SetHandPointing(kRight, HandAt(0.1f, 0.2f, -0.5f, 0.9f, 0.4f));
    FRAMES(3);
    EXPECT_GT(Number(L, "up(kinematicNode())[2]"), 0.9999) << "the kinematic node is level";
    EXPECT_LT(Number(L, "up(rotationNode())[2]"), 0.9) << "the tilt is the rotation node's: " << EvalLua(L, "tostring(up(rotationNode())[2])");
}

TEST_F(VirtualGamepadObjectGrabCarryTest, TheRotationNodeGoesToWhereTheHandHoldsTheObjectWhateverTheKinematicNodesOffset) {
    ASSERT_NO_FATAL_FAILURE(StartCarrying());
    ASSERT_EQ(RunLuauChunk(L, "setTranslation(rotationNode(), 0.3, -0.2, 0.5)", "=offsetTheRotationNode"), 0);
    headset.SetHandPointing(kRight, HandAt(0.2f, 0.1f, -0.4f, 0.5f, 0.9f));
    FRAMES(3);
    EXPECT_TRUE(Same("rotationNode()", "restOffset")) << Pose("rotationNode()") << " vs " << EvalLua(L, "poseText(restOffset)");
    EXPECT_GT(Number(L, "up(kinematicNode())[2]"), 0.9999);
    EXPECT_EQ(EvalLua(L, "string.format('%.3f %.3f %.3f', getTranslation(rotationNode()))"), "0.300 -0.200 0.500") << "the offset itself is the game's";
}

TEST_F(VirtualGamepadObjectGrabCarryTest, TheDirtyFlagIsRaisedEachUpdateAndTheJointFrameIsSetWhenTheGameHasAJointOnTheServer) {
    ASSERT_NO_FATAL_FAILURE(StartCarrying());
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.dirtyRaised = {}; StubHandTool.jointFrames = {}", "=forget"), 0);
    FRAMES(5);
    EXPECT_GE(Number(L, "#StubHandTool.dirtyRaised"), 5) << "raised every update, as the game's own is";
    EXPECT_EQ(Number(L, "StubHandTool.dirtyRaised[1].flag"), 1) << "the hands' dirty flag";
    EXPECT_EQ(Number(L, "#StubHandTool.jointFrames"), 0) << "there is no joint yet";

    ASSERT_EQ(RunLuauChunk(L, "hands.spec_hands.heldItemJointId = 7", "=joint"), 0);
    FRAMES(3);
    ASSERT_GE(Number(L, "#StubHandTool.jointFrames"), 3) << "the rotation node is applied to the joint, as the game's rotate action does";
    EXPECT_EQ(EvalLua(L, "tostring(StubHandTool.jointFrames[#StubHandTool.jointFrames].jointId)"), "7");
    EXPECT_EQ(EvalLua(L, "tostring(StubHandTool.jointFrames[#StubHandTool.jointFrames].node == rotationNode())"), "true");

    ASSERT_EQ(RunLuauChunk(L, "hands.isServer = false; StubHandTool.jointFrames = {}", "=client"), 0);
    FRAMES(3);
    EXPECT_EQ(Number(L, "#StubHandTool.jointFrames"), 0);
}

TEST_F(VirtualGamepadObjectGrabCarryTest, TheNodesFollowTheGamesPlacementUntilTheGamesJointHasMovedTheRotationNodeToTheObject) {
    ASSERT_NO_FATAL_FAILURE(Start());
    ASSERT_EQ(RunLuauChunk(L, kCarryHelpers, "=carryHelpers"), 0);
    ASSERT_EQ(RunLuauChunk(L, kBaleAhead, "=bale"), 0);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(RunLuauChunk(L, "hands.spec_hands.awaitingJoint = true", "=awaiting"), 0);
    Squeeze(kRight, 1.0f);
    FRAMES(2);
    ASSERT_EQ(PickUps(), 1);
    ASSERT_EQ(RunLuauChunk(L, "setTranslation(rotationNode(), 0, 0, 0); setWorldTranslation(kinematicNode(), 5, 5, 5)", "=staleNodes"), 0);
    FRAMES(2);
    EXPECT_NE(EvalLua(L, "string.format('%.1f %.1f %.1f', getWorldTranslation(kinematicNode()))"), "5.0 5.0 5.0") << "the game's own placement ran";

    ASSERT_EQ(RunLuauChunk(L, "hands.spec_hands.awaitingJoint = false; hands:orientRotationNodeToItem(bale.node)", "=jointMade"), 0);
    FRAMES(2);
    ASSERT_EQ(RunLuauChunk(L, "_G.held = relativePose(rotationNode())", "=held"), 0);
    headset.SetHandPointing(kRight, HandAt(0.1f, 0.2f, -0.5f, 0.6f, 0.7f));
    FRAMES(3);
    EXPECT_TRUE(Same("rotationNode()", "held")) << Pose("rotationNode()") << " vs " << EvalLua(L, "poseText(held)");
}

TEST_F(VirtualGamepadObjectGrabCarryTest, LettingGoOfTheGripWithAStillHandDropsTheObjectThroughTheGame) {
    ASSERT_NO_FATAL_FAILURE(StartCarrying());
    ASSERT_EQ(Drops(), 0);

    Squeeze(kRight, 0.0f);
    FRAMES(1);
    ASSERT_EQ(Drops(), 1) << "dropHeldItem";
    EXPECT_EQ(EvalLua(L, "tostring(StubHandTool.drops[1].held == bale.node)"), "true");
    EXPECT_EQ(EvalLua(L, "tostring(hands.spec_hands.heldItemNode)"), "nil");
    FRAMES(5);
    EXPECT_EQ(Drops(), 1);
    EXPECT_FALSE(PadGrip(kRight));

    Squeeze(kRight, 1.0f);
    FRAMES(1);
    EXPECT_EQ(PickUps(), 2);
}

TEST_F(VirtualGamepadObjectGrabCarryTest, TheGamesOwnDropEndsTheCarryCleanlyAndTheGripGoesBackToThePadOnceItIsLetGo) {
    ASSERT_NO_FATAL_FAILURE(StartCarrying());

    ASSERT_EQ(RunLuauChunk(L, "hands:dropHeldItem()", "=gameDrops"), 0);
    FRAMES(5);
    EXPECT_EQ(Drops(), 1) << "the game's drop, and not another";
    EXPECT_EQ(PickUps(), 1) << "a grip still held does not grab again, though the ray is on the bale";
    EXPECT_FALSE(PadGrip(kRight)) << "and what it took stays off the pad until it is let go";

    Squeeze(kRight, 0.0f);
    FRAMES(2);
    EXPECT_FALSE(PadGrip(kRight));
    EXPECT_EQ(Drops(), 1) << "letting go drops nothing";
    POINT_HAND(kRight, kHandX + 0.8f, kHandY, kHandZ);
    Squeeze(kRight, 1.0f);
    FRAMES(1);
    EXPECT_TRUE(PadGrip(kRight)) << "squeezed afresh at nothing, the grip reaches the pad again";
    EXPECT_EQ(PickUps(), 1);
}

TEST_F(VirtualGamepadObjectGrabCarryTest, SwitchingObjectGrabOffWhileCarryingDropsTheObjectThroughTheGameOnce) {
    ASSERT_NO_FATAL_FAILURE(StartCarrying());
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrObjectGrab', 'off')", "=off"), 0);
    FRAMES(1);
    EXPECT_EQ(Drops(), 1) << "dropHeldItem";
    EXPECT_EQ(EvalLua(L, "tostring(hands.spec_hands.heldItemNode)"), "nil") << "not left to the game's own carry along the head's ray";
    FRAMES(5);
    EXPECT_EQ(Drops(), 1);
}

TEST_F(VirtualGamepadObjectGrabCarryTest, TurningTheMotionControllersOffWhileCarryingDropsTheObjectThroughTheGame) {
    ASSERT_NO_FATAL_FAILURE(StartCarrying());
    ASSERT_EQ(RunLuauChunk(L, "VRCompanion.motionControllersEnabled = false", "=motionControllersOff"), 0);
    FRAMES(1);
    EXPECT_EQ(Drops(), 1);
    EXPECT_EQ(EvalLua(L, "tostring(hands.spec_hands.heldItemNode)"), "nil");
}

TEST_F(VirtualGamepadObjectGrabCarryTest, ObjectGrabGivingUpWhileCarryingDropsTheObjectThroughTheGame) {
    ASSERT_NO_FATAL_FAILURE(StartCarrying());
    ASSERT_EQ(RunLuauChunk(L, "HandToolHands.getCanPickUpNode = function() return false end; VRCompanion:runSubsystemMapLoad()", "=giveUp"), 0);
    ASSERT_EQ(CountLogLines("[Warning] Object Grab disabled"), 1);
    FRAMES(1);
    EXPECT_EQ(Drops(), 1);
    EXPECT_EQ(EvalLua(L, "tostring(hands.spec_hands.heldItemNode)"), "nil");
}

TEST_F(VirtualGamepadObjectGrabCarryTest, ACarryTheGameEndedItselfIsNotDroppedAgainWhenObjectGrabIsSwitchedOffAfterwards) {
    ASSERT_NO_FATAL_FAILURE(StartCarrying());
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.drop(hands); hands.spec_hands.heldItemNode = nil", "=gameEndsItWithTheHandsPutAway"), 0);
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrObjectGrab', 'off')", "=off"), 0);
    FRAMES(3);
    EXPECT_EQ(Drops(), 0) << "the hands are not held and hold nothing: there is nothing to drop";
}

TEST_F(VirtualGamepadObjectGrabCarryTest, TheCarrysPlacementLeavesTheNodesAloneForHandsThatAreNotHeldAsTheGamesOwnDoes) {
    ASSERT_NO_FATAL_FAILURE(StartCarrying());
    ASSERT_EQ(RunLuauChunk(L, "setWorldTranslation(kinematicNode(), 5, 5, 5); hands.isHeld = false; hands:updateKinematicNode()", "=notHeld"), 0);
    EXPECT_EQ(EvalLua(L, "string.format('%.1f %.1f %.1f', getWorldTranslation(kinematicNode()))"), "5.0 5.0 5.0");
}

TEST_F(VirtualGamepadObjectGrabCarryTest, TheCarrysPlacementLeavesTheNodesAloneWhenThePlayerIsNotTheOwnerAsTheGamesOwnDoes) {
    ASSERT_NO_FATAL_FAILURE(StartCarrying());
    ASSERT_EQ(RunLuauChunk(L, "setWorldTranslation(kinematicNode(), 5, 5, 5); foot.player.isOwner = false; hands:updateKinematicNode()", "=notOwner"), 0);
    EXPECT_EQ(EvalLua(L, "string.format('%.1f %.1f %.1f', getWorldTranslation(kinematicNode()))"), "5.0 5.0 5.0");
}

TEST_F(VirtualGamepadObjectGrabCarryTest, NoPulsesWhileCarryingOrLettingGo) {
    ASSERT_NO_FATAL_FAILURE(StartCarrying());
    const int pulses = PulsesTo(kRight);
    headset.SetHandPointing(kRight, HandAt(0.1f, 0.2f, -0.5f, 0.6f, 0.7f));
    FRAMES(30);
    EXPECT_EQ(PulsesTo(kRight), pulses) << "nothing is felt while it carries";
    Squeeze(kRight, 0.0f);
    FRAMES(3);
    EXPECT_EQ(PulsesTo(kRight), pulses) << "nor as it lets go";
    EXPECT_EQ(PulsesTo(kLeft), 0);
}

TEST_F(VirtualGamepadObjectGrabCarryTest, TheCarryingHandIsNeverThePointerHandAndStaysInUseHoweverStillItIsHeld) {
    ASSERT_NO_FATAL_FAILURE(StartCarrying());
    EXPECT_EQ(EvalLua(L, "tostring(VRCompanion:getPointerHand())"), "nil") << "no ray sticks out of the object";
    EXPECT_EQ(EvalLua(L, "tostring(VRCompanion:getPointerRay())"), "nil");

    AdvanceGameTime(5000);
    FRAMES(3);
    EXPECT_EQ(EvalLua(L, "tostring(VRCompanion:isHandInUse(1))"), "true");
    EXPECT_EQ(EvalLua(L, "tostring(shown('right'))"), "true") << "its Virtual Hand stays";

    POINT_HAND(kLeft, -kHandX, kHandY, kHandZ);
    EXPECT_EQ(EvalLua(L, "tostring(VRCompanion:getPointerHand())"), "0");
    EXPECT_EQ(Drops(), 0);

    Squeeze(kRight, 0.0f);
    FRAMES(1);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(Drops(), 1);
    EXPECT_EQ(EvalLua(L, "tostring(VRCompanion:isHandInUse(1))"), "true");
}

TEST_F(VirtualGamepadObjectGrabCarryTest, WithTrackingLostAndTheGripHeldTheNodesKeepTheirPlacementAndFollowTheHandAgainWhenItComesBack) {
    ASSERT_NO_FATAL_FAILURE(StartCarrying());
    headset.SetHandPointing(kRight, HandAt(0.1f, 0.2f, -0.5f, 0.6f, 0.7f));
    FRAMES(3);
    ASSERT_TRUE(Same("rotationNode()", "restOffset"));
    ASSERT_EQ(RunLuauChunk(L, "_G.lastKinematic = worldPosition(kinematicNode()); _G.lastRotation = worldPosition(rotationNode())", "=remember"), 0);

    headset.SetHandPose(kRight, HandAt(-0.6f, 0.5f, -0.2f, 0.1f, 0.2f), false);
    headset.SetHandGripPose(kRight, HandAt(-0.6f, 0.5f, -0.2f, 0.1f, 0.2f), false);
    FRAMES(10);
    EXPECT_LT(Number(L, "dist(worldPosition(kinematicNode()), lastKinematic)"), 1e-3) << "the kinematic node stays where it was";
    EXPECT_LT(Number(L, "dist(worldPosition(rotationNode()), lastRotation)"), 1e-3) << "and so does the rotation node";
    EXPECT_EQ(Drops(), 0) << "a hand that is not tracked has not let go";
    EXPECT_EQ(PickUps(), 1);

    headset.SetHandPointing(kRight, HandAt(0.3f, -0.1f, -0.2f, -0.4f, 1.1f));
    FRAMES(3);
    EXPECT_TRUE(Same("rotationNode()", "restOffset")) << Pose("rotationNode()") << " vs " << EvalLua(L, "poseText(restOffset)");
    EXPECT_EQ(Drops(), 0);
    EXPECT_FALSE(PadGrip(kRight)) << "and the grip is still the carry's";
}

TEST_F(VirtualGamepadObjectGrabCarryTest, AGripLetGoWhileTrackingWasLostDropsTheObjectWhenTheHandIsTrackedAgain) {
    ASSERT_NO_FATAL_FAILURE(StartCarrying());
    headset.SetHandPose(kRight, HandAt(-0.6f, 0.5f, -0.2f), false);
    headset.SetHandGripPose(kRight, HandAt(-0.6f, 0.5f, -0.2f), false);
    Squeeze(kRight, 0.0f);
    FRAMES(5);
    EXPECT_EQ(Drops(), 0) << "nothing is known of the hand until it is tracked";

    headset.SetHandPointing(kRight, HandAt(0.3f, -0.1f, -0.2f));
    FRAMES(2);
    EXPECT_EQ(Drops(), 1);
}

TEST_F(VirtualGamepadObjectGrabCarryTest, ThePickUpWithTheGamesOwnButtonIsCarriedTheGamesWayAndTheGripLeavesItAlone) {
    ASSERT_NO_FATAL_FAILURE(Start());
    ASSERT_EQ(RunLuauChunk(L, kCarryHelpers, "=carryHelpers"), 0);
    ASSERT_EQ(RunLuauChunk(L, kBaleAhead, "=bale"), 0);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);

    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.pressPickUp(hands)", "=gamesButton"), 0);
    ASSERT_EQ(PickUps(), 1);
    FRAMES(3);
    EXPECT_EQ(EvalLua(L, "string.format('%.2f %.2f %.2f', getWorldTranslation(kinematicNode()))"), "-0.40 -0.20 1.35")
        << "the kinematic node is along the look ray, which is the hand's";
    EXPECT_FALSE(PadGrip(kRight)) << "(no grip is held)";

    Squeeze(kRight, 1.0f);
    FRAMES(2);
    Squeeze(kRight, 0.0f);
    FRAMES(2);
    EXPECT_EQ(Drops(), 0) << "the grip did not grab it, so letting go does not drop it";
    EXPECT_EQ(EvalLua(L, "tostring(hands.spec_hands.heldItemNode == bale.node)"), "true");
}

TEST_F(VirtualGamepadObjectGrabCarryTest, UnloadingTheMapGivesTheHandsToolItsOwnPlacementBack) {
    ASSERT_NO_FATAL_FAILURE(StartCarrying());
    ASSERT_EQ(EvalLua(L, "tostring(hands.updateKinematicNode == StubHandTool.handsRegistered.updateKinematicNode)"), "false") << "wrapped";
    ASSERT_EQ(EvalLua(L, "tostring(HandToolHands.updateKinematicNode == StubHandTool.handsRegistered.updateKinematicNode)"), "false");

    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:deleteMap()", "=deleteMap"), 0);
    EXPECT_EQ(EvalLua(L, "tostring(hands.updateKinematicNode == StubHandTool.handsRegistered.updateKinematicNode)"), "true");
    EXPECT_EQ(EvalLua(L, "tostring(HandToolHands.updateKinematicNode == StubHandTool.handsRegistered.updateKinematicNode)"), "true");
}

TEST_F(VirtualGamepadObjectGrabCarryTest, ReleasingTheGripWhilePausedDoesNotDropOrThrowAndTheCarryingHandCanPointInMenus) {
    ASSERT_NO_FATAL_FAILURE(StartCarrying());
    ASSERT_EQ(EvalLua(L, "tostring(VRCompanion:getPointerHand())"), "nil");

    ASSERT_EQ(RunLuauChunk(L, "g_gui.visible = true", "=openMenu"), 0);
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "tostring(VRCompanion:getPointerHand())"), "1") << "the carrying hand can point in menus";

    Squeeze(kRight, 0.0f);
    FRAMES(5);
    EXPECT_EQ(Drops(), 0) << "releasing grip while paused does not drop the Held Object";
    EXPECT_EQ(Number(L, "#StubHandTool.throws"), 0);
    EXPECT_EQ(EvalLua(L, "tostring(hands.spec_hands.heldItemNode == bale.node)"), "true");

    ASSERT_EQ(RunLuauChunk(L, "g_gui.visible = false", "=closeMenu"), 0);
    FRAMES(2);
    EXPECT_EQ(Drops(), 1) << "once unpaused with grip released, it drops cleanly";
    EXPECT_EQ(Number(L, "#StubHandTool.throws"), 0);
}

TEST_F(VirtualGamepadObjectGrabCarryTest, ReSqueezingTheGripBeforeClosingTheMenuResumesCarryingWithoutDropping) {
    ASSERT_NO_FATAL_FAILURE(StartCarrying());
    ASSERT_EQ(RunLuauChunk(L, "g_gui.visible = true", "=openMenu"), 0);
    FRAMES(2);
    Squeeze(kRight, 0.0f);
    FRAMES(2);
    Squeeze(kRight, 1.0f);
    FRAMES(1);
    ASSERT_EQ(Drops(), 0);

    ASSERT_EQ(RunLuauChunk(L, "g_gui.visible = false", "=closeMenu"), 0);
    FRAMES(2);
    EXPECT_EQ(Drops(), 0);
    EXPECT_EQ(EvalLua(L, "tostring(hands.spec_hands.heldItemNode == bale.node)"), "true");
    EXPECT_EQ(EvalLua(L, "tostring(VRCompanion:getPointerHand())"), "nil");
}

TEST_F(VirtualGamepadObjectGrabCarryTest, DeletedCarryRotationNodeDoesNotAbortMotionControllerUpdate) {
    ASSERT_NO_FATAL_FAILURE(StartCarrying());
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        local rot = hands.spec_hands.kinematicRotationNode
        local realGetWorldQuaternion = _G.getWorldQuaternion
        _G.getWorldQuaternion = function(node)
            if node == rot then error("deleted rotation node") end
            return realGetWorldQuaternion(node)
        end
        hands:updateKinematicNode()
    )luau", "=deleteRotNode"), 0);
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "tostring(VRCompanion:isHandCarryingHeldObject(1))"), "true");
}

}

namespace snap {

class VirtualGamepadObjectGrabSnapTest : public VirtualGamepadObjectGrabTest {
protected:
    void StartCarrying(const StartOptions& startOptions = StartOptions()) {
        ASSERT_NO_FATAL_FAILURE(Start(startOptions));
        ASSERT_EQ(RunLuauChunk(L, kBaleAhead, "=bale"), 0);
        POINT_HAND(kRight, kHandX, kHandY, kHandZ);
        Squeeze(kRight, 1.0f);
        FRAMES(3);
        ASSERT_EQ(PickUps(), 1) << "the grab";
    }

    std::vector<FakeOpenXrControllers::HapticPulse> PulsesAfter(size_t from, uint32_t hand) const {
        std::vector<FakeOpenXrControllers::HapticPulse> result;
        const auto& all = headset.HapticPulses();
        for (size_t i = from; i < all.size(); ++i) {
            if (all[i].hand == static_cast<int>(hand)) result.push_back(all[i]);
        }
        return result;
    }
    size_t PulseCount() const { return headset.HapticPulses().size(); }
    int SharpPulsesAfter(size_t from) const {
        int count = 0;
        const auto& all = headset.HapticPulses();
        for (size_t i = from; i < all.size(); ++i) {
            if (all[i].amplitude >= 0.9f) ++count;
        }
        return count;
    }
};

TEST_F(VirtualGamepadObjectGrabSnapTest, ASnapWhenTheGameClockIsUnavailableStillPulsesAndTheDiagnosticsStillAnswer) {
    ASSERT_NO_FATAL_FAILURE(StartCarrying());
    ASSERT_EQ(RunLuauChunk(L, "VRCompanion.getCurrentTimeMs = function() return nil end", "=noClock"), 0);
    const size_t before = PulseCount();
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.breakJoint(hands)", "=snap"), 0);
    FRAMES(3);
    EXPECT_EQ(SharpPulsesAfter(before), 1) << "the pulse does not need the clock";
    EXPECT_EQ(RunLuauChunk(L, "VRCompanion:getObjectGrabDiagnostics()", "=diagnostics"), 0) << "no arithmetic on a missing time";
}

TEST_F(VirtualGamepadObjectGrabSnapTest, TheDiagnosticsStillAnswerAfterASnapWhenTheGameClockGoesAway) {
    ASSERT_NO_FATAL_FAILURE(StartCarrying());
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.breakJoint(hands)", "=snap"), 0);
    FRAMES(3);
    ASSERT_EQ(RunLuauChunk(L, "VRCompanion.getCurrentTimeMs = function() return nil end", "=noClock"), 0);
    EXPECT_EQ(RunLuauChunk(L, "_G.diag = VRCompanion:getObjectGrabDiagnostics()", "=diagnostics"), 0) << "no arithmetic on a missing time";
    EXPECT_EQ(EvalLua(L, "tostring(diag:find('last snap: none', 1, true))"), "nil") << "the snap happened, only its age is unknown";
}

TEST_F(VirtualGamepadObjectGrabSnapTest, AJointBreakWhileCarryingGivesTheCarryingHandOneSharpPulse) {
    ASSERT_NO_FATAL_FAILURE(StartCarrying());
    const size_t before = PulseCount();
    float grabStrength = 0.0f;
    for (const auto& pulse : headset.HapticPulses()) grabStrength = std::max(grabStrength, pulse.amplitude);

    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.breakJoint(hands)", "=snap"), 0);
    FRAMES(10);
    EXPECT_EQ(SharpPulsesAfter(before), 1) << "one sharp pulse, however many frames follow";
    for (const auto& pulse : PulsesAfter(before, kRight)) {
        if (pulse.amplitude >= 0.9f) {
            EXPECT_GT(pulse.amplitude, grabStrength) << "sharper than the one that told of the grab";
            EXPECT_GE(static_cast<double>(pulse.duration) / 1.0e6, 80.0) << "and long enough to feel";
        }
    }
    EXPECT_EQ(PulsesAfter(before, kLeft).size(), 0u) << "the other hand feels nothing";
    EXPECT_EQ(Drops(), 0) << "the game broke the hold; Object Grab drops nothing";
    EXPECT_EQ(EvalLua(L, "tostring(hands.spec_hands.heldItemNode)"), "nil");
    EXPECT_EQ(EvalLua(L, "tostring(#StubHandTool.breaks)"), "1") << "and the game's own report ran";
}

TEST_F(VirtualGamepadObjectGrabSnapTest, ASnapWithTheGripStillHeldDoesNotGrabAgainUntilItIsLetGoAndSqueezedAgain) {
    ASSERT_NO_FATAL_FAILURE(StartCarrying());
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.breakJoint(hands)", "=snap"), 0);
    FRAMES(10);
    EXPECT_EQ(PickUps(), 1) << "the grip is still held and the ray is still on the bale";
    EXPECT_FALSE(PadGrip(kRight)) << "and what the carry took stays off the pad until it is let go";

    Squeeze(kRight, 0.0f);
    FRAMES(3);
    EXPECT_EQ(PickUps(), 1);
    EXPECT_EQ(Drops(), 0);

    Squeeze(kRight, 1.0f);
    FRAMES(2);
    EXPECT_EQ(PickUps(), 2) << "squeezed again, it grabs";
}

TEST_F(VirtualGamepadObjectGrabSnapTest, ASnapOfTheGripLetGoInTheSameBreathStillGivesItsPulseOnce) {
    ASSERT_NO_FATAL_FAILURE(StartCarrying());
    const size_t before = PulseCount();
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.breakJoint(hands)", "=snap"), 0);
    Squeeze(kRight, 0.0f);
    FRAMES(5);
    EXPECT_EQ(SharpPulsesAfter(before), 1);
    EXPECT_EQ(Drops(), 0) << "the object is gone from the hands; there is nothing to drop";
}

TEST_F(VirtualGamepadObjectGrabSnapTest, TheGamesOwnDropAndThrowEndTheCarryWithoutAPulse) {
    ASSERT_NO_FATAL_FAILURE(StartCarrying());
    const size_t before = PulseCount();
    ASSERT_EQ(RunLuauChunk(L, "hands:dropHeldItem()", "=gameDrops"), 0);
    FRAMES(5);
    EXPECT_EQ(SharpPulsesAfter(before), 0) << "a drop is not a snap";

    Squeeze(kRight, 0.0f);
    FRAMES(2);
    Squeeze(kRight, 1.0f);
    FRAMES(2);
    ASSERT_EQ(PickUps(), 2);
    const size_t again = PulseCount();
    ASSERT_EQ(RunLuauChunk(L, "hands:throwHeldItemWithForceVector(0, 0.2, 1, 0.5)", "=gameThrows"), 0);
    FRAMES(5);
    EXPECT_EQ(SharpPulsesAfter(again), 0) << "nor is a throw by the game";
}

TEST_F(VirtualGamepadObjectGrabSnapTest, ABreakOfAnObjectTheGamesOwnButtonCarriesIsLeftToTheGame) {
    ASSERT_NO_FATAL_FAILURE(Start());
    ASSERT_EQ(RunLuauChunk(L, kBaleAhead, "=bale"), 0);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.pressPickUp(hands)", "=gamesButton"), 0);
    ASSERT_EQ(PickUps(), 1);
    FRAMES(2);
    const size_t before = PulseCount();
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.breakJoint(hands)", "=snap"), 0);
    FRAMES(5);
    EXPECT_EQ(SharpPulsesAfter(before), 0) << "the hand did not hold it";
    EXPECT_EQ(EvalLua(L, "tostring(#StubHandTool.breaks)"), "1");
}

TEST_F(VirtualGamepadObjectGrabSnapTest, WithSuperStrengthTheJointDoesNotBreakAndTheCarryGoesOnWhateverTheHandDoes) {
    ASSERT_NO_FATAL_FAILURE(Start());
    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.superStrength(hands, true)", "=superStrength"), 0);
    ASSERT_EQ(RunLuauChunk(L, "_G.pallet = StubHandTool.looseObject(-0.4, -0.2, 1.5, 0.8, { name = 'pallet' })", "=pallet"), 0);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    Squeeze(kRight, 1.0f);
    FRAMES(3);
    ASSERT_EQ(PickUps(), 1);
    const size_t before = PulseCount();

    for (int i = 0; i < 6; ++i) {
        headset.SetHandPointing(kRight, HandAt(i % 2 == 0 ? 0.9f : -0.7f, 0.5f, -0.6f, 0.8f, 1.4f));
        FRAMES(2);
    }
    EXPECT_EQ(SharpPulsesAfter(before), 0) << "the game makes the joint unbreakable: nothing is felt";
    EXPECT_EQ(Drops(), 0);
    EXPECT_EQ(EvalLua(L, "tostring(hands.spec_hands.heldItemNode == pallet.node)"), "true");
}

TEST_F(CompanionModTest, AJointBreakReportThatIsMissingOrReshapedTurnsObjectGrabOffWithOneWarningAndPickingUpIsTheGames) {
    for (const char* shape : { "HandToolHands.onHeldItemJointBroken = nil", "HandToolHands.onHeldItemJointBroken = function() end" }) {
        SCOPED_TRACE(shape);
        s_capturedLogs.clear();
        lua_close(L);
        L = luaL_newstate();
        luaL_openlibs(L);
        lua_pushcclosure(L, &MockPrint, "print", 0);
        lua_setglobal(L, "print");
        FakeTrackedHeadset headset;
        headset.SetHeadPose(HandAt(0.0f, 0.0f, 0.0f));
        fs25vr::VRBridge bridge(headset.manager, nullptr);
        StartOptions options;
        const std::string scene = std::string("_G.foot = StubHandTool.onFoot({}); ") + shape;
        options.scene = scene.c_str();
        ASSERT_NO_FATAL_FAILURE(StartObjectGrabMod(L, bridge, options));
        SetGameTime(10000);

        POINT_HAND(kRight, kHandX, kHandY, kHandZ);
        FRAMES(3);
        EXPECT_EQ(CountLogLines("[Warning] Object Grab disabled"), 1) << "once, however many frames";
        EXPECT_EQ(CountLogLines("[Warning] Hand Tools"), 0);
        EXPECT_EQ(EvalLua(L, "sameRay(targeterRay(), headRay())"), "true") << "the head's ray: the hand does not aim";
        EXPECT_NE(EvalLua(L, "VRCompanion:getObjectGrabDiagnostics()").find("gave up"), std::string::npos);
    }
}

TEST_F(VirtualGamepadObjectGrabSnapTest, UnloadingTheMapGivesTheGamesJointBreakReportBack) {
    ASSERT_NO_FATAL_FAILURE(StartCarrying());
    ASSERT_EQ(EvalLua(L, "tostring(hands.onHeldItemJointBroken == StubHandTool.handsRegistered.onHeldItemJointBroken)"), "false") << "wrapped";
    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:deleteMap()", "=deleteMap"), 0);
    EXPECT_EQ(EvalLua(L, "tostring(hands.onHeldItemJointBroken == StubHandTool.handsRegistered.onHeldItemJointBroken)"), "true");
    EXPECT_EQ(EvalLua(L, "tostring(HandToolHands.onHeldItemJointBroken == StubHandTool.handsRegistered.onHeldItemJointBroken)"), "true");
}

}

namespace throw_ {

constexpr double kFrameSeconds = 16.667 / 1000.0;

constexpr const char* kThrowHelpers = R"luau(
    function _G.handWorld() return { getWorldTranslation(handHolder('right')) } end
    function _G.travel(a, b)   -- the unit vector from a to b
        local x, y, z = b[1] - a[1], b[2] - a[2], b[3] - a[3]
        local length = math.sqrt(x * x + y * y + z * z)
        return { x / length, y / length, z / length }
    end
    function _G.cosine(a, b) return a[1] * b[1] + a[2] * b[2] + a[3] * b[3] end
    function _G.lastThrow() return StubHandTool.throws[#StubHandTool.throws] end
    function _G.throwDirection() local t = lastThrow(); return { t.dirX, t.dirY, t.dirZ } end
)luau";

constexpr const char* kKeepListenerStill = R"luau(
    local baseSetTranslation = setTranslation
    _G.setTranslation = function(node, ...)
        if node == VRCompanion.cyclopeanAudioListenerNode then return end
        return baseSetTranslation(node, ...)
    end
)luau";

class VirtualGamepadObjectGrabThrowTest: public VirtualGamepadObjectGrabTest {
protected:
    float x = kHandX, y = kHandY, z = kHandZ;

    void StartCarrying() {
        ASSERT_NO_FATAL_FAILURE(Start());
        ASSERT_EQ(RunLuauChunk(L, kThrowHelpers, "=throwHelpers"), 0);
        ASSERT_EQ(RunLuauChunk(L, kBaleAhead, "=bale"), 0);
        POINT_HAND(kRight, kHandX, kHandY, kHandZ);
        Squeeze(kRight, 1.0f);
        FRAMES(3);
        ASSERT_EQ(PickUps(), 1) << "the grab";
    }

    double Constant(const char* name) { return Number(L, std::string("VRCompanion.") + name); }
    double ThresholdSpeed() { return Constant("OBJECT_GRAB_THROW_MIN_SPEED"); }
    double FullSpeed() { return Constant("OBJECT_GRAB_THROW_FULL_SPEED"); }

    void Move(double speed, float dx, float dy, float dz, int frames, bool letGo = false) {
        const float step = static_cast<float>(speed * kFrameSeconds);
        for (int i = 0; i < frames; ++i) {
            x += dx * step; y += dy * step; z += dz * step;
            headset.SetHandPointing(kRight, HandAt(x, y, z));
            if (letGo && i == frames - 1) Squeeze(kRight, 0.0f);
            FRAMES(1);
        }
    }
    void SwingAndLetGo(double speed, float dx, float dy, float dz, int frames = 6) { Move(speed, dx, dy, dz, frames, true); }
    int Throws() { return static_cast<int>(Number(L, "#StubHandTool.throws")); }
};

TEST_F(VirtualGamepadObjectGrabThrowTest, LettingGoWhileSwingingThrowsTheHeldObjectAlongTheHandsTravelWithAForceBetweenZeroAndOne) {
    ASSERT_NO_FATAL_FAILURE(StartCarrying());
    ASSERT_EQ(RunLuauChunk(L, "_G.before = handWorld()", "=before"), 0);
    SwingAndLetGo((ThresholdSpeed() + FullSpeed()) / 2, 0.0f, 0.6f, -0.8f);
    ASSERT_EQ(RunLuauChunk(L, "_G.after = handWorld()", "=after"), 0);

    ASSERT_EQ(Throws(), 1) << "the throw";
    EXPECT_EQ(Drops(), 0) << "a throw is not also a drop";
    EXPECT_GT(Number(L, "cosine(throwDirection(), travel(before, after))"), 0.99)
        << "the direction of the hand's travel: " << EvalLua(L, "table.concat(throwDirection(), ' ')");
    EXPECT_GT(Number(L, "lastThrow().force"), 0.0);
    EXPECT_LT(Number(L, "lastThrow().force"), 1.0) << "a throw below the speed of a full throw is not a full throw";
    EXPECT_EQ(EvalLua(L, "tostring(lastThrow().node == bale.node)"), "true") << "the Held Object is what is thrown";
}

TEST_F(VirtualGamepadObjectGrabThrowTest, WithoutAGameClockTheHandHasNoSpeedSoTheLetGoIsADropAndNothingRaises) {
    ASSERT_NO_FATAL_FAILURE(StartCarrying());
    ASSERT_EQ(RunLuauChunk(L, "VRCompanion.getCurrentTimeMs = function() return nil end", "=noClock"), 0);
    SwingAndLetGo(FullSpeed() * 2, 0.0f, 0.6f, -0.8f);
    EXPECT_EQ(Drops(), 1);
    EXPECT_EQ(Throws(), 0);
}

TEST_F(VirtualGamepadObjectGrabThrowTest, ALetGoAtOrAboveTheSpeedOfAFullThrowGivesAForceOfExactlyOne) {
    ASSERT_NO_FATAL_FAILURE(StartCarrying());
    SwingAndLetGo(FullSpeed() * 1.05, 0.0f, 0.6f, -0.8f);
    ASSERT_EQ(Throws(), 1);
    EXPECT_EQ(Number(L, "lastThrow().force"), 1.0);
}

TEST_F(VirtualGamepadObjectGrabThrowTest, AFarFasterSwingIsNeverHarderThanTheGamesFullThrow) {
    ASSERT_NO_FATAL_FAILURE(StartCarrying());
    SwingAndLetGo(FullSpeed() * 10, 0.0f, 0.6f, -0.8f);
    ASSERT_EQ(Throws(), 1);
    EXPECT_EQ(Number(L, "lastThrow().force"), 1.0);
    EXPECT_LE(Number(L, "math.max(math.abs(lastThrow().dirX), math.abs(lastThrow().dirY), math.abs(lastThrow().dirZ))"), 1.0)
        << "the direction is a unit vector";
}

TEST_F(VirtualGamepadObjectGrabThrowTest, ALetGoBelowTheThresholdSpeedIsADropNotAThrow) {
    ASSERT_NO_FATAL_FAILURE(StartCarrying());
    SwingAndLetGo(ThresholdSpeed() / 2, 0.0f, 0.6f, -0.8f);
    EXPECT_EQ(Drops(), 1);
    EXPECT_EQ(Throws(), 0);
}

TEST_F(VirtualGamepadObjectGrabThrowTest, ALetGoOfAHandHeldStillIsADrop) {
    ASSERT_NO_FATAL_FAILURE(StartCarrying());
    SwingAndLetGo(0.0, 0.0f, 0.0f, 0.0f);
    EXPECT_EQ(Drops(), 1);
    EXPECT_EQ(Throws(), 0);
}

TEST_F(VirtualGamepadObjectGrabThrowTest, ASwingThatEndedBeforeTheLetGoIsADrop) {
    ASSERT_NO_FATAL_FAILURE(StartCarrying());
    Move(FullSpeed(), 0.0f, 0.6f, -0.8f, 6);
    SwingAndLetGo(0.0, 0.0f, 0.0f, 0.0f, 10);
    EXPECT_EQ(Drops(), 1);
    EXPECT_EQ(Throws(), 0);
}

TEST_F(VirtualGamepadObjectGrabThrowTest, ASnapTurnJustBeforeTheLetGoIsNotASwing) {
    ASSERT_NO_FATAL_FAILURE(StartCarrying());
    FRAMES(3);
    ASSERT_EQ(RunLuauChunk(L, "_G.before = handWorld(); assert(VRCompanion:snapTurnRight(nil, 20000) == true, 'snap turn happened')", "=snapTurn"), 0);
    FRAMES(1);
    ASSERT_EQ(RunLuauChunk(L, "_G.after = handWorld()", "=after"), 0);
    ASSERT_GT(Number(L, "math.sqrt((after[1]-before[1])^2 + (after[3]-before[3])^2)"), ThresholdSpeed() * 0.1)
        << "the turn moved the hand in the world (else this test proves nothing)";
    SwingAndLetGo(0.0, 0.0f, 0.0f, 0.0f, 2);
    EXPECT_EQ(Drops(), 1);
    EXPECT_EQ(Throws(), 0);
}

TEST_F(VirtualGamepadObjectGrabThrowTest, ASnapTurnInTheSameUpdateAsTheLetGoIsNotASwingEither) {
    ASSERT_NO_FATAL_FAILURE(StartCarrying());
    FRAMES(3);
    ASSERT_EQ(RunLuauChunk(L, "assert(VRCompanion:snapTurnLeft(nil, 20000) == true, 'snap turn happened')", "=snapTurn"), 0);
    Squeeze(kRight, 0.0f);
    FRAMES(1);
    EXPECT_EQ(Drops(), 1);
    EXPECT_EQ(Throws(), 0);
}

TEST_F(VirtualGamepadObjectGrabThrowTest, ARealSwingStillThrowsAfterASnapTurnHasPassedOutOfTheWindow) {
    ASSERT_NO_FATAL_FAILURE(StartCarrying());
    ASSERT_EQ(RunLuauChunk(L, "assert(VRCompanion:snapTurnRight(nil, 20000) == true, 'snap turn happened')", "=snapTurn"), 0);
    FRAMES(2);
    SwingAndLetGo(FullSpeed(), 0.0f, 0.6f, -0.8f);
    EXPECT_EQ(Throws(), 1);
    EXPECT_EQ(Drops(), 0);
}

TEST_F(VirtualGamepadObjectGrabThrowTest, TheThrowGoesTheWayTheHandMovedInTheWorldWhateverWayThePlayerFaces) {
    ASSERT_NO_FATAL_FAILURE(StartCarrying());
    ASSERT_EQ(RunLuauChunk(L, "assert(VRCompanion:snapTurnRight(nil, 20000) == true, 'snap turn happened')", "=snapTurn"), 0);
    FRAMES(2);
    ASSERT_EQ(RunLuauChunk(L, "_G.before = handWorld()", "=before"), 0);
    SwingAndLetGo(FullSpeed(), 0.0f, 0.0f, -1.0f);
    ASSERT_EQ(RunLuauChunk(L, "_G.after = handWorld()", "=after"), 0);
    ASSERT_EQ(Throws(), 1);
    EXPECT_GT(Number(L, "cosine(throwDirection(), travel(before, after))"), 0.99) << EvalLua(L, "table.concat(throwDirection(), ' ')");
}

TEST_F(VirtualGamepadObjectGrabThrowTest, AHandTheRecenterMovedInTrackingSpaceIsNotSwingingEither) {
    ASSERT_NO_FATAL_FAILURE(StartCarrying());
    FRAMES(3);
    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:onRecenterAction()", "=recenter"), 0);
    SwingAndLetGo(0.0, 0.0f, 0.0f, 0.0f, 2);
    EXPECT_EQ(Drops(), 1);
    EXPECT_EQ(Throws(), 0);
}

TEST_F(VirtualGamepadObjectGrabThrowTest, AJumpOfTheTrackingSpaceInTheWorldJustBeforeTheLetGoIsNotASwing) {
    ASSERT_NO_FATAL_FAILURE(StartCarrying());
    FRAMES(3);
    ASSERT_EQ(RunLuauChunk(L, kKeepListenerStill, "=keepListenerStill"), 0);
    ASSERT_EQ(RunLuauChunk(L, "_G.before = handWorld()", "=before"), 0);
    headset.SetHeadPose(HandAt(1.0f, 0.0f, 0.0f));
    FRAMES(1);
    ASSERT_EQ(RunLuauChunk(L, "_G.after = handWorld()", "=after"), 0);
    ASSERT_GT(Number(L, "math.sqrt((after[1]-before[1])^2 + (after[3]-before[3])^2)"), 0.5)
        << "the hand's place in the world jumped (else this test proves nothing)";
    SwingAndLetGo(0.0, 0.0f, 0.0f, 0.0f, 2);
    EXPECT_EQ(Drops(), 1);
    EXPECT_EQ(Throws(), 0) << "a jump of the rig is not a swing";
}

TEST_F(VirtualGamepadObjectGrabThrowTest, AfterAThrowGrabbingAgainNeedsAFreshSqueeze) {
    ASSERT_NO_FATAL_FAILURE(StartCarrying());
    SwingAndLetGo(FullSpeed(), 0.0f, 1.0f, 0.0f);
    ASSERT_EQ(Throws(), 1);

    ASSERT_EQ(RunLuauChunk(L, ("StubHandTool.looseObject(-0.4, " + std::to_string(y) + ", 1.5, 0.05, { name = 'second' })").c_str(), "=second"), 0);
    POINT_HAND(kRight, x, y, z);
    FRAMES(5);
    EXPECT_EQ(PickUps(), 1) << "the grip is up: the hand pointing at a bale grabs nothing";
    Squeeze(kRight, 1.0f);
    FRAMES(3);
    EXPECT_EQ(PickUps(), 2) << "a fresh squeeze grabs it";
}

TEST_F(VirtualGamepadObjectGrabThrowTest, TheLastReleaseIsKeptForTheDiagnostics) {
    ASSERT_NO_FATAL_FAILURE(StartCarrying());
    EXPECT_EQ(EvalLua(L, "tostring(VRCompanion:getObjectGrabLastRelease())"), "nil") << "nothing has been let go yet";
    SwingAndLetGo((ThresholdSpeed() + FullSpeed()) / 2, 0.0f, 0.6f, -0.8f);
    ASSERT_EQ(Throws(), 1);
    EXPECT_EQ(EvalLua(L, "(VRCompanion:getObjectGrabLastRelease())"), "throw");
    EXPECT_NEAR(Number(L, "select(2, VRCompanion:getObjectGrabLastRelease())"), (ThresholdSpeed() + FullSpeed()) / 2, 0.3) << "the hand's speed";
    EXPECT_NEAR(Number(L, "select(6, VRCompanion:getObjectGrabLastRelease())"), Number(L, "lastThrow().force"), 1e-9) << "the force scalar";
    EXPECT_NEAR(Number(L, "select(4, VRCompanion:getObjectGrabLastRelease())"), Number(L, "lastThrow().dirY"), 1e-9) << "the direction";
}

TEST_F(VirtualGamepadObjectGrabThrowTest, SwingingBeforeOpeningAMenuDoesNotThrowWithStaleVelocityOnPostPauseRelease) {
    ASSERT_NO_FATAL_FAILURE(StartCarrying());
    Move(FullSpeed(), 0.0f, 0.6f, -0.8f, 6);
    ASSERT_EQ(RunLuauChunk(L, "g_gui.visible = true", "=openMenu"), 0);
    FRAMES(2);
    EXPECT_EQ(Throws(), 0);
    EXPECT_EQ(Drops(), 0);

    ASSERT_EQ(RunLuauChunk(L, "g_gui.visible = false", "=closeMenu"), 0);
    Squeeze(kRight, 0.0f);
    FRAMES(1);
    EXPECT_EQ(Drops(), 1) << "post-pause release drops instead of launching with pre-menu swing velocity";
    EXPECT_EQ(Throws(), 0);
}

TEST_F(VirtualGamepadObjectGrabThrowTest, SwingingBefore2DFloatingWindowModeDoesNotThrowWithStaleVelocity) {
    ASSERT_NO_FATAL_FAILURE(StartCarrying());
    Move(FullSpeed(), 0.0f, 0.6f, -0.8f, 6);
    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:set2DViewActive(true)", "=enter2D"), 0);
    FRAMES(2);

    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:set2DViewActive(false)", "=exit2D"), 0);
    Squeeze(kRight, 0.0f);
    FRAMES(1);
    EXPECT_EQ(Drops(), 1);
    EXPECT_EQ(Throws(), 0);
}

TEST_F(VirtualGamepadObjectGrabThrowTest, SwingingBeforeTrackingLossDoesNotThrowWithStaleVelocityWhenTrackingReturns) {
    ASSERT_NO_FATAL_FAILURE(StartCarrying());
    Move(FullSpeed(), 0.0f, 0.6f, -0.8f, 6);
    headset.SetHandPose(kRight, HandAt(x, y, z), false);
    headset.SetHandGripPose(kRight, HandAt(x, y, z), false);
    FRAMES(2);

    headset.SetHandPointing(kRight, HandAt(x, y, z));
    Squeeze(kRight, 0.0f);
    FRAMES(1);
    EXPECT_EQ(Drops(), 1);
    EXPECT_EQ(Throws(), 0);
}

TEST_F(VirtualGamepadObjectGrabThrowTest, ReleasingAfterAThrowWindowGapWithNoFreshSamplesIsADropNotAThrow) {
    ASSERT_NO_FATAL_FAILURE(StartCarrying());
    Move(FullSpeed(), 0.0f, 0.6f, -0.8f, 6);
    ASSERT_EQ(RunLuauChunk(L, "VRCompanion.menuTakesInput = true", "=pauseInput"), 0);
    FRAMES(1);
    AdvanceGameTime(200);
    ASSERT_EQ(RunLuauChunk(L, "VRCompanion.menuTakesInput = false", "=resumeInput"), 0);
    Squeeze(kRight, 0.0f);
    FRAMES(1);
    EXPECT_EQ(Drops(), 1);
    EXPECT_EQ(Throws(), 0);
}

}

}
