#define HAND_TOOLS_PRE_FRAME_EXTRA_LUA "if StubIC and StubIC.tick then StubIC.tick() end"

#include "animated_object_test_support.h"
#include <string>

namespace {

using namespace hand_tools_test;
using namespace animated_object_test;

}

TEST_F(VirtualGamepadAnimatedObjectsTest, InTheZoneThePointerRayOnAMovingPartSelectsItAndTheRayEndsWhereItHitsTheLeaf) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor());
    EnterZone();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), "-0.40 -0.20 1.95") << "the door's near face, 1.65 m along the finger";

    ASSERT_EQ(RunLuauChunk(L, "setTranslation(door.animation.parts[1].node, -0.4, -0.2, 2.5)", "=moveLeaf"), 0);
    FRAMES(2);
    EXPECT_EQ(DrawnEnd(), "-0.40 -0.20 2.45") << "the leaf moves as the door opens, and the ray follows it";
}

TEST_F(VirtualGamepadAnimatedObjectsTest, TouchingThePartFromUpCloseSelectsItToo) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor("ok", false));
    // The fingertip (z 0.3) is 4 cm inside the leaf, which is 8 cm thick.
    ASSERT_EQ(RunLuauChunk(L, "_G.door = StubAnimatedObject.door({ x = -0.4, y = -0.2, z = 0.3, hz = 0.04 })", "=doorAtTheFinger"), 0);
    EnterZone();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), "-0.40 -0.20 0.26") << "the ray ends on the leaf's face the finger went through";
}

TEST_F(VirtualGamepadAnimatedObjectsTest, ACollisionShapeBelowAPartIsThePartAndAWallInFrontOfTheDoorHidesIt) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor("ok", false));
    ASSERT_EQ(RunLuauChunk(L, "_G.door = StubAnimatedObject.door({ x = -0.4, y = -0.2, z = 2.0, collisionChild = true })", "=doorWithAShape"), 0);
    EnterZone();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), "-0.40 -0.20 1.95") << "the ray hits the shape under the part's node";

    ASSERT_EQ(RunLuauChunk(L, "StubAnimatedObject.wall('wall', -0.4, -0.2, 1.0, 1.0, 1.0, 0.05)", "=wall"), 0);
    FRAMES(2);
    EXPECT_EQ(DrawnEnd(), "none") << "the ray ends on the wall in front, which is no part of the door";
    PullTrigger(kRight);
    EXPECT_EQ(Toggles(), 0);
}

TEST_F(VirtualGamepadAnimatedObjectsTest, ABarrierPlacedOnTheMapIsWorkedLikeABuildingsDoor) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor("ok", false));
    ASSERT_EQ(RunLuauChunk(L, "_G.door = StubAnimatedObject.door({ x = -0.4, y = -0.2, z = 2.0, map = true })", "=barrier"), 0);
    EnterZone();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), "-0.40 -0.20 1.95");
    PullTrigger(kRight);
    EXPECT_EQ(Toggles("door"), 1);
}

TEST_F(VirtualGamepadAnimatedObjectsTest, OnePullRunsTheToggleOnceASecondPullTurnsItBackAndAPullWhileItMovesTurnsItBack) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor());
    EnterZone();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);

    PullTrigger(kRight);
    EXPECT_EQ(Toggles("door"), 1) << "one pull, one toggle";
    EXPECT_EQ(EvalLua(L, "door.animation.direction"), "1") << "it opens";
    FRAMES(5);
    EXPECT_EQ(Toggles("door"), 1) << "holding the trigger toggles nothing more";
    ReleaseTrigger(kRight);
    EXPECT_EQ(Toggles("door"), 1) << "nor does letting go";

    ASSERT_EQ(RunLuauChunk(L, "StubAnimatedObject.advance(door, 1)", "=opened"), 0);
    PullTrigger(kRight);
    EXPECT_EQ(Toggles("door"), 2);
    EXPECT_EQ(EvalLua(L, "door.animation.direction"), "-1") << "a second pull closes it again";
    ReleaseTrigger(kRight);

    ASSERT_EQ(RunLuauChunk(L, "StubAnimatedObject.advance(door, 0.3)", "=closing"), 0);
    PullTrigger(kRight);
    EXPECT_EQ(Toggles("door"), 3);
    EXPECT_EQ(EvalLua(L, "door.animation.direction"), "1") << "a pull while it moves turns it back";
}

TEST_F(VirtualGamepadAnimatedObjectsTest, OutsideItsZoneNothingIsSelectedAndAPullTogglesNothing) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor());
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), "none") << "the player never entered the zone";
    PullTrigger(kRight);
    EXPECT_EQ(Toggles(), 0);
    EXPECT_EQ(Number(L, "#animatedCasts()"), 0) << "nothing in a zone, nothing to look for";
    ReleaseTrigger(kRight);

    EnterZone();
    FRAMES(2);
    EXPECT_EQ(DrawnEnd(), "-0.40 -0.20 1.95");
    LeaveZone();
    FRAMES(2);
    EXPECT_EQ(DrawnEnd(), "none") << "and it is gone again once the player leaves";
    PullTrigger(kRight);
    EXPECT_EQ(Toggles(), 0);
}

TEST_F(VirtualGamepadAnimatedObjectsTest, AnotherNodeInTheZoneAndAnObjectDeletedWithNoLeaveEventAreNotTheLocalPlayersZone) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor());
    ASSERT_EQ(RunLuauChunk(L, "StubAnimatedObject.otherEnters(door)", "=someoneElse"), 0);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), "none") << "the callback's own conditions: only the local player's root node counts";

    EnterZone();
    FRAMES(2);
    ASSERT_EQ(DrawnEnd(), "-0.40 -0.20 1.95");
    ASSERT_EQ(RunLuauChunk(L, "StubAnimatedObject.delete(door)", "=delete"), 0);
    FRAMES(2);
    EXPECT_EQ(DrawnEnd(), "none") << "a deleted object is gone even though no leave event came";
}

TEST_F(VirtualGamepadAnimatedObjectsTest, InTheZonesOfTwoTheOneTheRayIsOnIsTheOneToggledWhicheverIsNearer) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor());
    ASSERT_EQ(RunLuauChunk(L, "_G.nearDoor = StubAnimatedObject.door({ name = 'nearDoor', x = 0.4, y = -0.2, z = 1.0, hx = 0.3 })", "=nearDoor"), 0);
    EnterZone("door");
    EnterZone("nearDoor");

    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), "-0.40 -0.20 1.95");
    PullTrigger(kRight);
    EXPECT_EQ(Toggles("door"), 1) << "the farther one, which the ray is on";
    EXPECT_EQ(Toggles("nearDoor"), 0) << "not the nearer one";
    ReleaseTrigger(kRight);

    POINT_HAND(kRight, -kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), "0.40 -0.20 0.95");
    PullTrigger(kRight);
    EXPECT_EQ(Toggles("nearDoor"), 1) << "turned to the nearer one it is that one";
    EXPECT_EQ(Toggles("door"), 1);
}

TEST_F(VirtualGamepadAnimatedObjectsTest, ADoorBeyondTheRaysLengthIsNotSelected) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor("ok", false));
    // The ray is 3 m long from the fingertip (z 0.3): this leaf's near face is 3.2 m along it.
    ASSERT_EQ(RunLuauChunk(L, "_G.door = StubAnimatedObject.door({ x = -0.4, y = -0.2, z = 3.55 })", "=farDoor"), 0);
    EnterZone();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), "none");
    PullTrigger(kRight);
    EXPECT_EQ(Toggles(), 0);

    ASSERT_EQ(RunLuauChunk(L, "setTranslation(door.animation.parts[1].node, -0.4, -0.2, 3.25)", "=nearerDoor"), 0);
    FRAMES(2);
    EXPECT_EQ(DrawnEnd(), "-0.40 -0.20 3.20") << "within the length it is the door the ray is on";
}

TEST_F(VirtualGamepadAnimatedObjectsTest, AnObjectWhoseCanBeTriggeredCheckAnswersFalseIsNotSelectedUntilTheCheckAnswersTrue) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor());
    ASSERT_EQ(RunLuauChunk(L, "door.canBeTriggered = false", "=shut"), 0);
    EnterZone();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), "none") << "no ray on it";
    PullTrigger(kRight);
    EXPECT_EQ(Toggles(), 0) << "and no toggle";
    ReleaseTrigger(kRight);

    ASSERT_EQ(RunLuauChunk(L, "door.canBeTriggered = true", "=open"), 0);
    FRAMES(2);
    EXPECT_EQ(DrawnEnd(), "-0.40 -0.20 1.95");
    PullTrigger(kRight);
    EXPECT_EQ(Toggles(), 1);
}

TEST_F(VirtualGamepadAnimatedObjectsTest, TheCheckIsAskedOfTheObjectItselfSoAnOwnCheckLikeAPlaceablesFarmCheckCounts) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor("ok", false));
    ASSERT_EQ(RunLuauChunk(L, "_G.door = StubAnimatedObject.door({ x = -0.4, y = -0.2, z = 2.0, farmCheck = true }); door.farmAllowed = false", "=otherFarm"), 0);
    EnterZone();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), "none") << "a door of another farm is not one the player could work";
    PullTrigger(kRight);
    EXPECT_EQ(Toggles(), 0);
}

TEST_F(VirtualGamepadAnimatedObjectsTest, AnObjectMovedByHoldingAButtonOrWithNoActionIsNeverSelected) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor("ok", false));
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        _G.control = StubAnimatedObject.door({ name = 'control', x = -1.2, y = -0.2, z = 2.0, hx = 0.3 })
        _G.negative = StubAnimatedObject.door({ name = 'negative', x = -0.4, y = -0.2, z = 2.0, hx = 0.3, negAction = 'ACTIVATE_HANDTOOL_2' })
        _G.same = StubAnimatedObject.door({ name = 'same', x = 0.4, y = -0.2, z = 2.0, hx = 0.3, sameAction = true })
        _G.noAction = StubAnimatedObject.door({ name = 'noAction', x = 1.2, y = -0.2, z = 2.0, hx = 0.3, noAction = true })
        for _, object in ipairs({ control, negative, same, noAction }) do StubAnimatedObject.enterZone(object) end
    )luau", "=doors"), 0);

    POINT_HAND(kRight, 1.2f, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), "-1.20 -0.20 1.95") << "the control is selected";
    PullTrigger(kRight);
    EXPECT_EQ(Toggles("control"), 1);
    ReleaseTrigger(kRight);

    for (const char* object : { "negative", "same", "noAction" }) {
        SCOPED_TRACE(object);
        const float x = std::string(object) == "negative" ? kHandX : (std::string(object) == "same" ? -kHandX : -1.2f);
        POINT_HAND(kRight, x, kHandY, kHandZ);
        EXPECT_EQ(DrawnEnd(), "none") << "the ray is on it and shows nothing";
        PullTrigger(kRight);
        EXPECT_EQ(Toggles(object), 0);
        ReleaseTrigger(kRight);
    }
}
TEST_F(VirtualGamepadAnimatedObjectsTest, TheRayCastLeavesOutTheZonesTriggerShapesAndThePlayer) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor());
    EnterZone();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_GT(Number(L, "#animatedCasts()"), 0);
    EXPECT_EQ(EvalLua(L, "tostring(bit32.band(animatedCasts()[1].mask, CollisionFlag.TRIGGER + CollisionFlag.PLAYER) == 0)"), "true")
        << "the zone is made of trigger shapes and the player's own capsule is around the head";
    EXPECT_EQ(EvalLua(L, "string.format('%.3f', animatedCasts()[1].dz)"), "1.000") << "along the finger";
}

TEST_F(VirtualGamepadAnimatedObjectsTest, TheGamesPromptAndItsBoundButtonKeepWorkingAndAPullNeedsNeitherToBeShown) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor());
    EnterZone();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(RunLuauChunk(L, "assert(StubAnimatedObject.inZone(door), 'the original callback ran: the prompt can show the door')", "=prompt"), 0);

    PullTrigger(kRight);
    EXPECT_EQ(Toggles(), 1) << "the prompt is not the one shown, and the pull works";
    EXPECT_EQ(Number(L, "#StubAnimatedObject.textCalls"), 0) << "no prompt text is set for a prompt that is not registered";
    ReleaseTrigger(kRight);

    ASSERT_EQ(RunLuauChunk(L, "StubAnimatedObject.showPrompt(door); StubAnimatedObject.pressButton(door)", "=button"), 0);
    EXPECT_EQ(Toggles(), 2) << "the bound button runs the same toggle";
    EXPECT_EQ(Number(L, "#StubAnimatedObject.textCalls"), 1) << "and the shown prompt's texts are refreshed";

    PullTrigger(kRight);
    EXPECT_EQ(Toggles(), 3) << "a pull with the prompt shown toggles too";
    EXPECT_EQ(Number(L, "#StubAnimatedObject.textCalls"), 2) << "and refreshes the prompt's texts";
}

TEST_F(VirtualGamepadAnimatedObjectsTest, TheRayCastMaskClearsIgnoredFlagsBitwiseWithoutCorruptingUnsetBits) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor());
    ASSERT_EQ(RunLuauChunk(L, "CollisionMask.ALL = CollisionFlag.STATIC_OBJECT + CollisionFlag.DYNAMIC_OBJECT + CollisionFlag.TRIGGER + CollisionFlag.PLAYER", "=subsetMask"), 0);
    EnterZone();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_GT(Number(L, "#animatedCasts()"), 0);
    EXPECT_EQ(EvalLua(L, "tostring(animatedCasts()[1].mask == CollisionFlag.STATIC_OBJECT + CollisionFlag.DYNAMIC_OBJECT)"), "true");
}

TEST_F(VirtualGamepadAnimatedObjectsTest, NestedTriggerZonesReferenceCountEnterAndLeaveEventsPerObject) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor());
    EnterZone();
    EnterZone();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), "-0.40 -0.20 1.95");

    LeaveZone();
    FRAMES(2);
    EXPECT_EQ(DrawnEnd(), "-0.40 -0.20 1.95");
    PullTrigger(kRight);
    EXPECT_EQ(Toggles(), 1);
    ReleaseTrigger(kRight);

    LeaveZone();
    FRAMES(2);
    EXPECT_EQ(DrawnEnd(), "none");
}

TEST_F(VirtualGamepadAnimatedObjectsTest, AWallBehindTheFingertipDoesNotOccludeADoorInFrontOfIt) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor());
    EnterZone();
    ASSERT_EQ(RunLuauChunk(L, "_G.wall = StubAnimatedObject.wall('rearWall', -0.4, -0.2, 0.0, 1.0, 1.0, 0.05)", "=rearWall"), 0);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), "-0.40 -0.20 1.95");
    PullTrigger(kRight);
    EXPECT_EQ(Toggles(), 1);
    ReleaseTrigger(kRight);

    ASSERT_EQ(RunLuauChunk(L, "setTranslation(wall, -0.4, -0.2, 0.24)", "=wristWall"), 0);
    FRAMES(2);
    EXPECT_EQ(DrawnEnd(), "-0.40 -0.20 1.95");

    ASSERT_EQ(RunLuauChunk(L, "setTranslation(wall, -0.4, -0.2, 0.8)", "=frontWall"), 0);
    FRAMES(2);
    EXPECT_EQ(DrawnEnd(), "none");
    PullTrigger(kRight);
    EXPECT_EQ(Toggles(), 1);
}

namespace {

}

TEST_F(VirtualGamepadAnimatedObjectsTest, WhileTheRayIsOnADoorThePointerHandsTriggerReadsReleasedOnThePadAndTheOtherHandsStillReachesIt) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor());
    EnterZone();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);

    headset.SetHandInputs(kLeft, Trigger(0.5f));
    FRAMES(1);
    EXPECT_EQ(Pad().bLeftTrigger, 128) << "the hand that is not the Pointer Hand keeps its trigger";
    EXPECT_EQ(Toggles(), 0) << "and toggles nothing";
    headset.SetHandInputs(kLeft, Trigger(0.0f));
    FRAMES(1);

    PullTrigger(kRight);
    EXPECT_EQ(Toggles(), 1);
    EXPECT_EQ(Pad().bRightTrigger, 0) << "the pull that toggles the door is not also a binding";
    FRAMES(3);
    EXPECT_EQ(Pad().bRightTrigger, 0) << "for as long as the trigger is held";
    ReleaseTrigger(kRight);
    EXPECT_EQ(Pad().bRightTrigger, 0);
}

TEST_F(VirtualGamepadAnimatedObjectsTest, WithNoDoorUnderTheRayTheTriggerReachesThePad) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor());
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    PullTrigger(kRight);
    EXPECT_EQ(Pad().bRightTrigger, 255) << "outside the door's zone the trigger is a binding's like any other";
    ReleaseTrigger(kRight);

    EnterZone();
    POINT_HAND(kRight, kHandX, 1.0f, kHandZ);
    PullTrigger(kRight);
    EXPECT_EQ(Pad().bRightTrigger, 255) << "so is it in the zone when the ray is not on the door";
    EXPECT_EQ(Toggles(), 0);
}

TEST_F(VirtualGamepadAnimatedObjectsTest, ATriggerHeldWhenTheRayLandsOnADoorKeepsItsBindingAndTogglesNothing) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor());
    EnterZone();
    POINT_HAND(kRight, kHandX, 1.0f, kHandZ);
    PullTrigger(kRight);
    ASSERT_EQ(Pad().bRightTrigger, 255);

    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), "-0.40 -0.20 1.95");
    FRAMES(3);
    EXPECT_EQ(Pad().bRightTrigger, 255) << "the trigger keeps its binding";
    EXPECT_EQ(Toggles(), 0) << "and is not a toggle";

    ReleaseTrigger(kRight);
    EXPECT_EQ(Toggles(), 0);
    PullTrigger(kRight);
    EXPECT_EQ(Toggles(), 1) << "pulled afresh it is a toggle";
    EXPECT_EQ(Pad().bRightTrigger, 0) << "and not a binding";
}

TEST_F(VirtualGamepadAnimatedObjectsTest, ATriggerThatToggledStaysOffThePadUntilLetGoEvenIfTheRayLeavesTheDoor) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor());
    EnterZone();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    PullTrigger(kRight);
    ASSERT_EQ(Toggles(), 1);

    POINT_HAND(kRight, kHandX, 1.0f, kHandZ);
    EXPECT_EQ(Pad().bRightTrigger, 0) << "the pull that toggled does not turn into a binding as the ray moves off";
    ReleaseTrigger(kRight);
    PullTrigger(kRight);
    EXPECT_EQ(Pad().bRightTrigger, 255) << "pulled afresh away from the door it is the pad's";
    EXPECT_EQ(Toggles(), 1);
}

TEST_F(VirtualGamepadAnimatedObjectsTest, WhileTheDeskMouseHasControlTheRayIsNotDrawnOnADoorAndAPullTogglesNothing) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor());
    EnterZone();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), "-0.40 -0.20 1.95");

    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:notePointerMouseMoved()", "=mouseMoved"), 0);
    FRAMES(1);
    EXPECT_EQ(DrawnEnd(), "none") << "the mouse has the pointer: no ray on the door";
    PullTrigger(kRight);
    EXPECT_EQ(Toggles(), 0);
    EXPECT_EQ(Pad().bRightTrigger, 255) << "and the trigger is a binding's";

    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), "-0.40 -0.20 1.95");
    FRAMES(2);
    EXPECT_EQ(Toggles(), 0) << "a trigger pulled while the mouse had control toggles nothing once the hand moves";
    EXPECT_EQ(Pad().bRightTrigger, 255) << "it keeps its binding";

    ReleaseTrigger(kRight);
    PullTrigger(kRight);
    EXPECT_EQ(Toggles(), 1) << "only a new pull does";
}

TEST_F(VirtualGamepadAnimatedObjectsTest, InAMenuNothingIsSelectedAndNothingIsToggled) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor());
    EnterZone();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), "-0.40 -0.20 1.95");

    ASSERT_EQ(RunLuauChunk(L, "g_gui.visible = true", "=menu"), 0);
    FRAMES(2);
    EXPECT_EQ(DrawnEnd(), "none");
    PullTrigger(kRight);
    EXPECT_EQ(Toggles(), 0);
    ReleaseTrigger(kRight);

    ASSERT_EQ(RunLuauChunk(L, "g_gui.visible = false", "=closeMenu"), 0);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), "-0.40 -0.20 1.95") << "and the door works again once the menu closes";
    PullTrigger(kRight);
    EXPECT_EQ(Toggles(), 1);
}

TEST_F(VirtualGamepadAnimatedObjectsTest, WhileAStereoDialogShowsTheRayIsOnNoDoorAndThePullIsForTheDialog) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor());
    EnterZone();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), "-0.40 -0.20 1.95");

    ASSERT_EQ(RunLuauChunk(L, R"luau(
        g_gui.visible = true
        g_gui.currentDialogName = "FishDialog"
        g_gui.dialogs = { { name = "FishDialog", target = {} } }
    )luau", "=openFishDialog"), 0);
    FRAMES(3);
    ASSERT_EQ(EvalLua(L, "VRCompanion:isStereoDialogShowing()"), "true");
    EXPECT_EQ(DrawnEnd(), "none");

    PullTrigger(kRight);
    FRAMES(1);
    EXPECT_EQ(Toggles(), 0) << "a pull for the dialog is not also a toggle";
    EXPECT_EQ(Pad().bRightTrigger, 255) << "it reaches the dialog through the pad";

    ReleaseTrigger(kRight);
    ASSERT_EQ(RunLuauChunk(L, "g_gui.visible = false; g_gui.currentDialogName = ''; g_gui.dialogs = {}", "=closeFishDialog"), 0);
    FRAMES(3);
    EXPECT_EQ(DrawnEnd(), "-0.40 -0.20 1.95") << "the ray works again once it closes";
    PullTrigger(kRight);
    EXPECT_EQ(Toggles(), 1);
}

TEST_F(VirtualGamepadAnimatedObjectsTest, In2DFloatingWindowModeNothingIsSelectedAndNothingIsToggled) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor());
    EnterZone();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), "-0.40 -0.20 1.95");

    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:set2DViewActive(true)", "=2d"), 0);
    FRAMES(2);
    ASSERT_EQ(EvalLua(L, "VRCompanion:getIs2DViewActive()"), "true");
    EXPECT_EQ(DrawnEnd(), "none");
    PullTrigger(kRight);
    EXPECT_EQ(Toggles(), 0);
    ReleaseTrigger(kRight);

    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:set2DViewActive(false)", "=vr"), 0);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), "-0.40 -0.20 1.95");
}

TEST_F(VirtualGamepadAnimatedObjectsTest, WithMotionControllersOffNothingIsSelectedOrToggledAndOnAgainTheDoorWorks) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor());
    EnterZone();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), "-0.40 -0.20 1.95");

    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrMotionControllers', 'off')", "=off"), 0);
    FRAMES(2);
    EXPECT_EQ(DrawnEnd(), "none");
    PullTrigger(kRight);
    FRAMES(2);
    EXPECT_EQ(Toggles(), 0);
    ReleaseTrigger(kRight);

    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrMotionControllers', 'on')", "=on"), 0);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), "-0.40 -0.20 1.95");
    PullTrigger(kRight);
    EXPECT_EQ(Toggles(), 1);
}

TEST_F(VirtualGamepadAnimatedObjectsTest, InAVehicleADoorIsNotWorked) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor());
    EnterZone();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), "-0.40 -0.20 1.95");

    ASSERT_EQ(RunLuauChunk(L, "g_currentMission.controlledVehicle = { getActiveCamera = function() return nil end }", "=getIn"), 0);
    FRAMES(2);
    EXPECT_EQ(DrawnEnd(), "none") << "out of scope from the cab: the ray is not drawn on the door";
    PullTrigger(kRight);
    EXPECT_EQ(Toggles(), 0);
}

TEST_F(VirtualGamepadAnimatedObjectsTest, TheToolHandHoldingAHandToolNeverTogglesADoorWhileTheOtherHandCan) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor());
    ASSERT_EQ(RunLuauChunk(L, kDoorOnTheLeft, "=leftDoor"), 0);
    EnterZone("door");
    EnterZone("leftDoor");
    ASSERT_NO_FATAL_FAILURE(HoldLance(L));
    PICK_UP(kRight, 0.25f, -0.10f, -0.30f);
    FRAMES(1);
    ASSERT_EQ(EvalLua(L, "VRCompanion:isHandHoldingHandTool(1)"), "true") << EvalLua(L, "VRCompanion:getHandToolsDiagnostics()");

    headset.SetHandPointing(kRight, HandAt(kHandX, kHandY, kHandZ));
    FRAMES(2);
    EXPECT_EQ(DrawnEnd(), "none") << "the Tool Hand is no Pointer Hand";
    PullTrigger(kRight);
    EXPECT_EQ(Toggles(), 0);
    ReleaseTrigger(kRight);

    POINT_HAND(kLeft, -kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), "0.40 -0.20 1.95");
    PullTrigger(kLeft);
    EXPECT_EQ(Toggles("leftDoor"), 1) << "the other hand can work a door";
    ReleaseTrigger(kLeft);

    PullTrigger(kRight);
    EXPECT_EQ(Toggles(), 1) << "and the Tool Hand's pull still toggles nothing";
}

TEST_F(VirtualGamepadAnimatedObjectsTest, AHandCarryingAHeldObjectNeverTogglesADoorWhileTheOtherHandCan) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor("ok", false));
    ASSERT_EQ(RunLuauChunk(L, kDoorOnTheLeft, "=leftDoor"), 0);
    ASSERT_EQ(RunLuauChunk(L, "_G.bale = StubHandTool.looseObject(-0.4, -0.2, 1.5, 0.05, { name = 'bale' })", "=bale"), 0);
    EnterZone("leftDoor");
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    Squeeze(kRight, 1.0f);
    FRAMES(3);
    ASSERT_EQ(PickUps(), 1) << "the right hand carries the bale";

    ASSERT_EQ(EvalLua(L, "tostring(VRCompanion:getPointerHand())"), "nil") << "a hand carrying a Held Object is no Pointer Hand";
    headset.SetHandInputs(kRight, hand_tools_test::Squeeze(1.0f, 1.0f));
    FRAMES(2);
    EXPECT_EQ(Toggles(), 0);
    ASSERT_EQ(Drops(), 0) << "still carrying";
    headset.SetHandInputs(kRight, hand_tools_test::Squeeze(0.0f, 1.0f));
    FRAMES(1);

    POINT_HAND(kLeft, -kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), "0.40 -0.20 1.95");
    PullTrigger(kLeft);
    EXPECT_EQ(Toggles("leftDoor"), 1) << "the other hand can work a door";
}

TEST_F(VirtualGamepadAnimatedObjectsTest, AClickPointWithinThePointerConeWinsOverADoorBehindIt) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor());
    ASSERT_EQ(RunLuauChunk(L, StubChunk("interactive_control"), "=interactiveControl"), 0);
    ASSERT_EQ(RunLuauChunk(L, "StubIC.install('ok'); _G.point = StubIC.addPoint('lever', -0.4, -0.2, 1.0)", "=clickPoint"), 0);
    EnterZone();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(EvalLua(L, "StubIC.selected()"), "lever");
    EXPECT_EQ(DrawnEnd(), "-0.40 -0.20 1.00") << "the ray ends on the Click Point, not on the door behind it";

    PullTrigger(kRight);
    EXPECT_EQ(EvalLua(L, "StubIC.executed[1]"), "lever");
    EXPECT_EQ(Toggles(), 0) << "the pull clicks the Click Point and toggles no door";
    ReleaseTrigger(kRight);

    ASSERT_EQ(RunLuauChunk(L, "point.inRange = false", "=pointGone"), 0);
    FRAMES(3);
    EXPECT_EQ(DrawnEnd(), "-0.40 -0.20 1.95") << "without the Click Point the door is the ray's";
    PullTrigger(kRight);
    EXPECT_EQ(Toggles(), 1);
}

TEST_F(VirtualGamepadAnimatedObjectsTest, ClickPointsOutsideTheConeDoNotHideADoorFromTheRay) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor());
    ASSERT_EQ(RunLuauChunk(L, StubChunk("interactive_control"), "=interactiveControl"), 0);
    ASSERT_EQ(RunLuauChunk(L, "StubIC.install('ok'); StubIC.addPoint('farOff', 3.0, 1.5, 1.0)", "=clickPoint"), 0);
    EnterZone();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(EvalLua(L, "tostring(StubIC.selected())"), "nil");
    EXPECT_EQ(DrawnEnd(), "-0.40 -0.20 1.95") << "Click Points exist, none is selected: the ray is the door's";
    PullTrigger(kRight);
    EXPECT_EQ(Toggles(), 1);
    EXPECT_EQ(EvalLua(L, "#StubIC.executed"), "0");
}

namespace {

std::string ObjectAt(const char* z) {
    return std::string("_G.object = StubHandTool.looseObject(-0.4, -0.2, ") + z + ", 0.05, { name = 'object' })";
}

}

class VirtualGamepadAnimatedObjectsNearerTest : public VirtualGamepadAnimatedObjectsTest {
protected:
    void StartWithDoorAndObject(const char* z) {
        ASSERT_NO_FATAL_FAILURE(StartWithDoor());
        ASSERT_EQ(RunLuauChunk(L, ObjectAt(z).c_str(), "=object"), 0);
        EnterZone();
    }
};

TEST_F(VirtualGamepadAnimatedObjectsNearerTest, WithALooseObjectInFrontOfADoorTheRayEndsOnTheObjectAndAPullTogglesNothing) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoorAndObject("1.5"));
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), "-0.40 -0.20 1.35") << "the ray ends on the object, not on the door behind it";

    PullTrigger(kRight);
    FRAMES(2);
    EXPECT_EQ(Toggles(), 0) << "a pull toggles nothing: the door is not what the player aims at";
    EXPECT_EQ(Pad().bRightTrigger, 255) << "the trigger is a binding's, as it is when the ray is on any object";
    ReleaseTrigger(kRight);
}

TEST_F(VirtualGamepadAnimatedObjectsNearerTest, TheGripGrabsTheObjectInFrontOfTheDoorAsObjectGrabAlwaysDid) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoorAndObject("1.5"));
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(PulsesTo(kRight), 1) << "one light pulse as the ray lands on the object (and none for the door behind it)";

    Squeeze(kRight, 1.0f);
    FRAMES(3);
    EXPECT_EQ(PickUps(), 1);
    EXPECT_EQ(Toggles(), 0);
}

TEST_F(VirtualGamepadAnimatedObjectsNearerTest, TheObjectIsTheTargetFromTheMomentItIsNearerAndTheDoorIsAgainOnceItIsGone) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoorAndObject("1.5"));
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), "-0.40 -0.20 1.35");

    ASSERT_EQ(RunLuauChunk(L, "table.remove(StubHandTool.looseObjectList, 1)", "=takeTheObjectAway"), 0) << "the object is gone from the world";
    FRAMES(3);
    EXPECT_EQ(DrawnEnd(), "-0.40 -0.20 1.95") << "without it the door is the ray's";
    PullTrigger(kRight);
    EXPECT_EQ(Toggles(), 1);
}

TEST_F(VirtualGamepadAnimatedObjectsNearerTest, TheObjectInFrontStillWinsWhenTheEnginesCastDoesNotSeeIt) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoorAndObject("1.5"));
    ASSERT_EQ(RunLuauChunk(L, "StubAnimatedObject.castSeesLooseObjects = false", "=castBlind"), 0);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    FRAMES(2);
    EXPECT_EQ(DrawnEnd(), "-0.40 -0.20 1.35");
    PullTrigger(kRight);
    EXPECT_EQ(Toggles(), 0);
    EXPECT_EQ(Pad().bRightTrigger, 255);
}

TEST_F(VirtualGamepadAnimatedObjectsNearerTest, WithADoorInFrontOfALooseObjectTheRayEndsOnTheDoorAndAPullTogglesIt) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoorAndObject("2.5"));
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), "-0.40 -0.20 1.95") << "the ray ends on the door, not on the object behind it";

    PullTrigger(kRight);
    EXPECT_EQ(Toggles(), 1);
    EXPECT_EQ(Pad().bRightTrigger, 0) << "the pull that toggles the door is not also a binding";
    ReleaseTrigger(kRight);
    PullTrigger(kRight);
    EXPECT_EQ(Toggles(), 2) << "a second pull toggles it back";
}

TEST_F(VirtualGamepadAnimatedObjectsNearerTest, TheObjectBehindTheDoorIsNeitherLandedOnNorGrabbed) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoorAndObject("2.5"));
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), "-0.40 -0.20 1.95");

    Squeeze(kRight, 1.0f);
    FRAMES(3);
    EXPECT_EQ(PickUps(), 0) << "the ray is on the door: a squeeze does not reach through it for the object behind";
    Squeeze(kRight, 0.0f);
    FRAMES(1);

    const int pulsesBefore = PulsesTo(kRight);
    LeaveZone();
    FRAMES(3);
    EXPECT_EQ(DrawnEnd(), "-0.40 -0.20 2.35");
    EXPECT_EQ(PulsesTo(kRight), pulsesBefore + 1) << "one light pulse as the ray lands on the object";
}

TEST_F(VirtualGamepadAnimatedObjectsNearerTest, AClickPointWithinTheConeWinsOverBothTheObjectAndTheDoor) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoorAndObject("1.5"));
    ASSERT_EQ(RunLuauChunk(L, StubChunk("interactive_control"), "=interactiveControl"), 0);
    ASSERT_EQ(RunLuauChunk(L, "StubIC.install('ok'); _G.point = StubIC.addPoint('lever', -0.4, -0.2, 1.0)", "=clickPoint"), 0);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(EvalLua(L, "StubIC.selected()"), "lever");
    EXPECT_EQ(DrawnEnd(), "-0.40 -0.20 1.00") << "the ray ends on the Click Point, in front of the object and the door";
    const int pulses = PulsesTo(kRight);

    PullTrigger(kRight);
    EXPECT_EQ(EvalLua(L, "StubIC.executed[1]"), "lever");
    EXPECT_EQ(Toggles(), 0);
    ReleaseTrigger(kRight);

    Squeeze(kRight, 1.0f);
    FRAMES(3);
    EXPECT_EQ(PickUps(), 0) << "and a squeeze grabs no object while the Click Point has the ray";
    EXPECT_GE(PulsesTo(kRight), pulses);
}

TEST_F(VirtualGamepadAnimatedObjectsNearerTest, WithOnlyAnObjectOnTheRayObjectGrabIsAsItWas) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor("ok", false));
    ASSERT_EQ(RunLuauChunk(L, ObjectAt("1.5").c_str(), "=object"), 0);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), "-0.40 -0.20 1.35");
    EXPECT_EQ(PulsesTo(kRight), 1);
    PullTrigger(kRight);
    EXPECT_EQ(Pad().bRightTrigger, 255);
    ReleaseTrigger(kRight);
    Squeeze(kRight, 1.0f);
    FRAMES(3);
    EXPECT_EQ(PickUps(), 1);
}

TEST_F(VirtualGamepadAnimatedObjectsNearerTest, ADoorOutOfTheZoneDoesNotHideAnObjectInFrontOfOrBehindIt) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor());
    ASSERT_EQ(RunLuauChunk(L, ObjectAt("2.5").c_str(), "=object"), 0);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), "-0.40 -0.20 2.35");
    PullTrigger(kRight);
    EXPECT_EQ(Toggles(), 0);
}

TEST_F(VirtualGamepadAnimatedObjectsNearerTest, ObjectGrabsReportOfItsTargetCarriesTheHitsDistanceAlongTheRayFromTheFingertip) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoorAndObject("1.5"));
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        local has, x, y, z, distance = VRCompanion:peekObjectGrabRayTarget()
        _G.report = string.format("%s %.2f %.2f %.2f %.2f", tostring(has), x, y, z, distance)
    )luau", "=report"), 0);
    EXPECT_EQ(EvalLua(L, "report"), "true -0.40 -0.20 1.35 1.05") << "the fingertip is at z = 0.3, the object's near surface at z = 1.35";
}

namespace {

constexpr const char* kDoorBeside = "_G.besideDoor = StubAnimatedObject.door({ name = 'besideDoor', x = -1.2, y = -0.2, z = 2.0 })";
constexpr const char* kGateOfTwoLeaves =
    "_G.door = StubAnimatedObject.door({ name = 'gate', parts = { { x = -0.4, y = -0.2, z = 2.0 }, { x = -1.6, y = -0.2, z = 2.0 } } })";

float StrongestTo(const FakeTrackedHeadset& headset, uint32_t hand) {
    float strongest = 0.0f;
    for (const auto& pulse : headset.HapticPulses()) {
        if (pulse.hand == static_cast<int>(hand) && pulse.amplitude > strongest) strongest = pulse.amplitude;
    }
    return strongest;
}

}

TEST_F(VirtualGamepadAnimatedObjectsTest, OneLightPulseOnThePointerHandAsTheRayLandsOnADoorAndNoneWhileItStaysThere) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor());
    EnterZone();
    POINT_HAND(kRight, kHandX + 0.8f, kHandY, kHandZ);
    ASSERT_EQ(PulsesTo(kRight), 0) << "nothing under the ray: nothing felt";

    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), "-0.40 -0.20 1.95");
    EXPECT_EQ(PulsesTo(kRight), 1) << "one pulse as it lands";
    EXPECT_GT(StrongestTo(headset, kRight), 0.0f);
    EXPECT_LE(StrongestTo(headset, kRight), 0.3f) << "a light one";
    EXPECT_EQ(PulsesTo(kLeft), 0) << "the other hand feels nothing";

    FRAMES(30);
    EXPECT_EQ(PulsesTo(kRight), 1) << "and none while it stays";

    POINT_HAND(kRight, kHandX + 0.8f, kHandY, kHandZ);
    EXPECT_EQ(PulsesTo(kRight), 1) << "none as it leaves";
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(PulsesTo(kRight), 2) << "one more as it lands again";
}

TEST_F(VirtualGamepadAnimatedObjectsTest, MovingTheRayFromOneMovingPartToAnotherOfTheSameDoorGivesNoNewPulse) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor("ok", false));
    ASSERT_EQ(RunLuauChunk(L, kGateOfTwoLeaves, "=gate"), 0);
    EnterZone();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), "-0.40 -0.20 1.95");
    ASSERT_EQ(PulsesTo(kRight), 1);

    POINT_HAND(kRight, kHandX + 1.2f, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), "-1.60 -0.20 1.95");
    EXPECT_EQ(PulsesTo(kRight), 1) << "the same Animated Object: no new pulse";
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(PulsesTo(kRight), 1) << "and back";

    POINT_HAND(kRight, kHandX + 0.6f, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), "none");
    POINT_HAND(kRight, kHandX + 1.2f, kHandY, kHandZ);
    EXPECT_EQ(PulsesTo(kRight), 2) << "the ray left the gate and landed on it again";
}

TEST_F(VirtualGamepadAnimatedObjectsTest, LandingOnADifferentDoorPulsesAgainEvenWithoutLeavingAllDoors) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor());
    ASSERT_EQ(RunLuauChunk(L, kDoorBeside, "=besideDoor"), 0);
    EnterZone("door");
    EnterZone("besideDoor");
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), "-0.40 -0.20 1.95");
    ASSERT_EQ(PulsesTo(kRight), 1);

    POINT_HAND(kRight, kHandX + 0.8f, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), "-1.20 -0.20 1.95");
    EXPECT_EQ(PulsesTo(kRight), 2) << "a different Animated Object";
    EXPECT_EQ(PulsesTo(kLeft), 0);
}

TEST_F(VirtualGamepadAnimatedObjectsTest, ADoorOfTheLeftHandPulsesTheLeftHandNeverTheRightOne) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor("ok", false));
    ASSERT_EQ(RunLuauChunk(L, kDoorOnTheLeft, "=leftDoor"), 0);
    EnterZone("leftDoor");
    headset.SetHandPointing(kRight, HandAt(kHandX, kHandY, kHandZ));

    POINT_HAND(kLeft, -kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), "0.40 -0.20 1.95");
    ASSERT_EQ(EvalLua(L, "VRCompanion:getPointerHand()"), "0");
    PullTrigger(kLeft);
    ASSERT_EQ(Toggles("leftDoor"), 1);

    EXPECT_EQ(PulsesTo(kLeft), 2) << "one landing, one click";
    EXPECT_EQ(PulsesTo(kRight), 0);
}

TEST_F(VirtualGamepadAnimatedObjectsTest, ThePullThatTogglesADoorPulsesOnceFirmerThanTheLandingAndHoldingTheTriggerPulsesNoMore) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor());
    EnterZone();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(PulsesTo(kRight), 1) << "the landing";
    const float landing = StrongestTo(headset, kRight);

    PullTrigger(kRight);
    ASSERT_EQ(Toggles(), 1);
    EXPECT_EQ(PulsesTo(kRight), 2) << "the click";
    EXPECT_GT(StrongestTo(headset, kRight), landing) << "a click is felt more than a landing";

    FRAMES(10);
    EXPECT_EQ(PulsesTo(kRight), 2) << "the trigger is held: nothing more";

    ReleaseTrigger(kRight);
    EXPECT_EQ(PulsesTo(kRight), 2) << "letting go is silent";
    PullTrigger(kRight);
    ASSERT_EQ(Toggles(), 2);
    EXPECT_EQ(PulsesTo(kRight), 3) << "the second pull is the second click";
    EXPECT_EQ(PulsesTo(kLeft), 0);
}

TEST_F(VirtualGamepadAnimatedObjectsTest, APullThatTogglesNothingPulsesNoClick) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor());
    EnterZone();
    POINT_HAND(kRight, kHandX, 1.0f, kHandZ);
    ASSERT_EQ(DrawnEnd(), "none");
    PullTrigger(kRight);
    EXPECT_EQ(Toggles(), 0);
    EXPECT_EQ(PulsesTo(kRight), 0) << "a pull with the ray on no door is no click";
}

TEST_F(VirtualGamepadAnimatedObjectsTest, ADoorThatCannotBeTriggeredPulsesNothingOnLandingOrOnThePull) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor("ok", false));
    ASSERT_EQ(RunLuauChunk(L, "_G.door = StubAnimatedObject.door({ x = -0.4, y = -0.2, z = 2.0, canBeTriggered = false })", "=lockedDoor"), 0);
    EnterZone();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), "none");
    PullTrigger(kRight);
    EXPECT_EQ(Toggles(), 0);
    EXPECT_EQ(PulsesTo(kRight), 0);
    EXPECT_EQ(PulsesTo(kLeft), 0);
}

TEST_F(VirtualGamepadAnimatedObjectsTest, ADoorThatBecomesLockedStopsPulsingAndPulsesAgainWhenItIsUnlocked) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor());
    EnterZone();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(PulsesTo(kRight), 1);

    ASSERT_EQ(RunLuauChunk(L, "door.canBeTriggered = false", "=lock"), 0);
    FRAMES(2);
    PullTrigger(kRight);
    EXPECT_EQ(Toggles(), 0);
    EXPECT_EQ(PulsesTo(kRight), 1) << "locked: no click, and losing it is silent";
    ReleaseTrigger(kRight);

    ASSERT_EQ(RunLuauChunk(L, "door.canBeTriggered = true", "=unlock"), 0);
    FRAMES(2);
    EXPECT_EQ(PulsesTo(kRight), 2) << "the ray is on a door it can work again: it lands again";
}

TEST_F(VirtualGamepadAnimatedObjectsTest, ADoorOutsideTheZonePulsesNothing) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor());
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), "none");
    PullTrigger(kRight);
    EXPECT_EQ(Toggles(), 0);
    EXPECT_EQ(PulsesTo(kRight), 0);
    ReleaseTrigger(kRight);

    EnterZone();
    FRAMES(2);
    EXPECT_EQ(PulsesTo(kRight), 1) << "in the zone the same ray lands on the door";
    LeaveZone();
    FRAMES(2);
    PullTrigger(kRight);
    EXPECT_EQ(PulsesTo(kRight), 1) << "out of it again: nothing more";
}

TEST_F(VirtualGamepadAnimatedObjectsTest, ATriggerHeldOverFromAPadBindingPulsesNoClickAndAFreshPullDoes) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor());
    EnterZone();
    POINT_HAND(kRight, kHandX, 1.0f, kHandZ);
    PullTrigger(kRight);
    ASSERT_EQ(Pad().bRightTrigger, 255);

    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), "-0.40 -0.20 1.95");
    FRAMES(3);
    ASSERT_EQ(Toggles(), 0);
    EXPECT_EQ(PulsesTo(kRight), 1) << "the landing is felt, the held trigger toggles nothing and so is no click";

    ReleaseTrigger(kRight);
    PullTrigger(kRight);
    ASSERT_EQ(Toggles(), 1);
    EXPECT_EQ(PulsesTo(kRight), 2) << "pulled afresh it is a click";
}

TEST_F(VirtualGamepadAnimatedObjectsTest, NothingPulsesWhileMotionControllersAreOffAndOnAgainTheDoorPulsesAgain) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor());
    EnterZone();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(PulsesTo(kRight), 1);

    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrMotionControllers', 'off')", "=off"), 0);
    FRAMES(2);
    PullTrigger(kRight);
    FRAMES(2);
    ReleaseTrigger(kRight);
    POINT_HAND(kRight, kHandX + 0.8f, kHandY, kHandZ);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    PullTrigger(kRight);
    EXPECT_EQ(Toggles(), 0);
    EXPECT_EQ(PulsesTo(kRight), 1) << "no landing and no click pulses while off";
    ReleaseTrigger(kRight);

    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrMotionControllers', 'on')", "=on"), 0);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(PulsesTo(kRight), 2) << "turned back on, the ray lands on the door again";
    PullTrigger(kRight);
    EXPECT_EQ(Toggles(), 1);
    EXPECT_EQ(PulsesTo(kRight), 3);
}

namespace {

class VirtualGamepadAnimatedObjectsWrapsTest : public VirtualGamepadAnimatedObjectsTest {
protected:
    void ExpectTheSupportGivesUpWith(const char* variant) {
        SCOPED_TRACE(variant);
        ASSERT_NO_FATAL_FAILURE(StartWithDoor(variant));
        EnterZone();
        POINT_HAND(kRight, kHandX, kHandY, kHandZ);
        FRAMES(3);
        EXPECT_EQ(Warnings(), 1) << "one warning, however many frames";
        EXPECT_EQ(DrawnEnd(), "none") << "nothing is selected";
        PullTrigger(kRight);
        EXPECT_EQ(Toggles(), 0) << "and a pull toggles nothing";
        EXPECT_EQ(Pad().bRightTrigger, 255) << "the trigger is a binding's";
        EXPECT_EQ(EvalLua(L, "tostring(StubAnimatedObject.inZone(door))"), "true") << "the game's callback works: the prompt can show the door";
        ASSERT_EQ(RunLuauChunk(L, "StubAnimatedObject.showPrompt(door); StubAnimatedObject.pressButton(door)", "=button"), 0);
        EXPECT_EQ(Toggles(), 1) << "and the bound button toggles";
        EXPECT_EQ(EvalLua(L, "tostring(AnimatedObject.triggerCallback == StubAnimatedObject.originalTriggerCallback)"), "true")
            << "the game's functions are as the game has them";
        EXPECT_NE(EvalLua(L, "VRCompanion:getAnimatedObjectsDiagnostics()").find("gave up"), std::string::npos);
        EXPECT_EQ(Warnings(), 1);
    }
};

}

TEST_F(VirtualGamepadAnimatedObjectsWrapsTest, ATriggerCallbackThatIsMissingTurnsTheSupportOffWithOneWarning) {
    ExpectTheSupportGivesUpWith("triggerCallbackMissing");
}

TEST_F(VirtualGamepadAnimatedObjectsWrapsTest, ATriggerCallbackThatIsReshapedTurnsTheSupportOffWithOneWarning) {
    ExpectTheSupportGivesUpWith("triggerCallbackReshaped");
}

TEST_F(VirtualGamepadAnimatedObjectsWrapsTest, AToggleHandlerThatIsMissingTurnsTheSupportOffWithOneWarning) {
    ExpectTheSupportGivesUpWith("toggleMissing");
}

TEST_F(VirtualGamepadAnimatedObjectsWrapsTest, AToggleHandlerThatIsReshapedTurnsTheSupportOffWithOneWarning) {
    ExpectTheSupportGivesUpWith("toggleReshaped");
}

TEST_F(VirtualGamepadAnimatedObjectsWrapsTest, ACanBeTriggeredCheckThatIsMissingTurnsTheSupportOffWithOneWarning) {
    ExpectTheSupportGivesUpWith("canBeTriggeredMissing");
}

TEST_F(VirtualGamepadAnimatedObjectsWrapsTest, ACanBeTriggeredCheckThatIsReshapedTurnsTheSupportOffWithOneWarning) {
    ExpectTheSupportGivesUpWith("canBeTriggeredReshaped");
}

TEST_F(VirtualGamepadAnimatedObjectsWrapsTest, AGameWithoutAnimatedObjectsAtAllWarnsOnceAndLeavesTheRestAlone) {
    ASSERT_NO_FATAL_FAILURE(Start());
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    FRAMES(3);
    EXPECT_EQ(Warnings(), 1);
    EXPECT_NE(EvalLua(L, "VRCompanion:getAnimatedObjectsDiagnostics()").find("gave up"), std::string::npos);
    EXPECT_EQ(EvalLua(L, "VRCompanion:getPointerHand()"), "1") << "the Pointer Hand itself is unaffected";
}

TEST_F(VirtualGamepadAnimatedObjectsWrapsTest, NoWarningWhileNoMotionControllerIsTrackedOrWhileMotionControllersAreOff) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor("triggerCallbackMissing"));
    headset.SetHandTracked(kLeft, false);
    headset.SetHandTracked(kRight, false);
    FRAMES(5);
    EXPECT_EQ(Warnings(), 0) << "a player without Motion Controllers is never told about Animated Objects";

    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrMotionControllers', 'off')", "=off"), 0);
    headset.SetHandTracked(kRight, true);
    FRAMES(5);
    EXPECT_EQ(Warnings(), 0) << "with Motion Controllers off the support is never looked at";
}

TEST_F(VirtualGamepadAnimatedObjectsWrapsTest, UnloadingTheMapHandsTheGamesClassBackExactlyAsFound) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor());
    ASSERT_EQ(EvalLua(L, "tostring(AnimatedObject.triggerCallback == StubAnimatedObject.originalTriggerCallback)"), "false")
        << "wrapped while the map is loaded";
    ASSERT_EQ(EvalLua(L, "tostring(rawget(AnimatedMapObject, 'triggerCallback'))"), "nil") << "the subclass is reached through the class";
    ASSERT_EQ(RunLuauChunk(L, "_G.canBeTriggered = AnimatedObject.getCanBeTriggered; _G.toggle = AnimatedObjectActivatable.onAnimationInputToggle", "=others"), 0);

    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:deleteMap()", "=deleteMap"), 0);
    EXPECT_EQ(EvalLua(L, "tostring(AnimatedObject.triggerCallback == StubAnimatedObject.originalTriggerCallback)"), "true");
    EXPECT_EQ(EvalLua(L, "tostring(rawget(AnimatedMapObject, 'triggerCallback'))"), "nil");
    EXPECT_EQ(EvalLua(L, "tostring(AnimatedObject.getCanBeTriggered == canBeTriggered and AnimatedObjectActivatable.onAnimationInputToggle == toggle)"),
              "true") << "the other functions were never touched";
    EXPECT_EQ(Warnings(), 0);

    EnterZone();
    EXPECT_EQ(EvalLua(L, "tostring(StubAnimatedObject.inZone(door))"), "true");
}

TEST_F(VirtualGamepadAnimatedObjectsWrapsTest, AWrapSomethingElseAddedOnTopIsLeftInPlaceWhenTheMapUnloads) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor());
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        local wrapped = AnimatedObject.triggerCallback
        _G.theirs = function(...) return wrapped(...) end
        AnimatedObject.triggerCallback = theirs
    )luau", "=anotherMod"), 0);
    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:deleteMap()", "=deleteMap"), 0);
    EXPECT_EQ(EvalLua(L, "tostring(AnimatedObject.triggerCallback == theirs)"), "true") << "another mod's wrap is not undone under it";
}

TEST_F(VirtualGamepadAnimatedObjectsWrapsTest, ThePointerDiagnosticsCarryOneLineForAnimatedObjects) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor());
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_NE(EvalLua(L, "runCommand('vrPointerDiagnostics')").find("Animated Objects support: installed | in zone: 0 | selected: none"), std::string::npos)
        << EvalLua(L, "runCommand('vrPointerDiagnostics')");

    EnterZone();
    FRAMES(2);
    EXPECT_NE(EvalLua(L, "runCommand('vrPointerDiagnostics')").find("Animated Objects support: installed | in zone: 1 | selected: door"), std::string::npos)
        << EvalLua(L, "runCommand('vrPointerDiagnostics')");

    POINT_HAND(kRight, kHandX, 1.0f, kHandZ);
    EXPECT_NE(EvalLua(L, "runCommand('vrPointerDiagnostics')").find("in zone: 1 | selected: none"), std::string::npos);

    LeaveZone();
    EXPECT_NE(EvalLua(L, "runCommand('vrPointerDiagnostics')").find("in zone: 0 | selected: none"), std::string::npos);
}

TEST_F(VirtualGamepadAnimatedObjectsWrapsTest, TheDiagnosticsNameTheSelectedObjectByItsPartWhenItHasNoSaveId) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor("ok", false));
    ASSERT_EQ(RunLuauChunk(L, "_G.door = StubAnimatedObject.door({ name = 'barnDoor', x = -0.4, y = -0.2, z = 2.0, noSaveId = true })", "=buildingDoor"), 0);
    EnterZone();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    const std::string text = EvalLua(L, "runCommand('vrPointerDiagnostics')");
    EXPECT_NE(text.find("in zone: 1 | selected: barnDoorPart"), std::string::npos) << text;

    POINT_HAND(kRight, kHandX, 1.0f, kHandZ);
    EXPECT_NE(EvalLua(L, "runCommand('vrPointerDiagnostics')").find("in zone: 1 | selected: none"), std::string::npos);
}

TEST_F(VirtualGamepadAnimatedObjectsWrapsTest, ThePointerDiagnosticsSayTheSupportGaveUp) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor("toggleMissing"));
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_NE(EvalLua(L, "runCommand('vrPointerDiagnostics')").find("Animated Objects support: gave up (see the warning in the log)"), std::string::npos);
}

namespace {
int ExactLogLines(const std::string& line) {
    int count = 0;
    for (const auto& logged : s_capturedLogs) {
        if (logged == line) ++count;
    }
    return count;
}

std::string AnimatedObjectsWarning(const std::string& problem) {
    return "[FS25_VR] [Warning] Animated Objects support disabled: " + problem
        + ". Motion Controllers cannot work doors and gates; the game's prompts are unchanged.";
}
}

TEST_F(VirtualGamepadAnimatedObjectsWrapsTest, TheWarningSaysWhichFunctionIsMissing) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor("triggerCallbackMissing"));
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    FRAMES(3);
    EXPECT_EQ(ExactLogLines(AnimatedObjectsWarning("AnimatedObject.triggerCallback is missing")), 1);
}

TEST_F(VirtualGamepadAnimatedObjectsWrapsTest, TheWarningSaysHowTheTriggerCallbackIsReshaped) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor("triggerCallbackReshaped"));
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    FRAMES(3);
    EXPECT_EQ(ExactLogLines(AnimatedObjectsWarning(
                  "AnimatedObject.triggerCallback takes 1 parameters, not (object, triggerId, otherId, onEnter, onLeave, onStay)")), 1);
}

TEST_F(VirtualGamepadAnimatedObjectsWrapsTest, TheWarningSaysHowTheCanBeTriggeredCheckIsReshaped) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor("canBeTriggeredReshaped"));
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    FRAMES(3);
    EXPECT_EQ(ExactLogLines(AnimatedObjectsWarning("AnimatedObject.getCanBeTriggered takes 0 parameters, not (object)")), 1);
}

TEST_F(VirtualGamepadAnimatedObjectsWrapsTest, TheWarningSaysTheToggleHandlerIsMissing) {
    ASSERT_NO_FATAL_FAILURE(StartWithDoor("toggleMissing"));
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    FRAMES(3);
    EXPECT_EQ(ExactLogLines(AnimatedObjectsWarning("AnimatedObjectActivatable.onAnimationInputToggle is missing")), 1);
}

TEST_F(VirtualGamepadAnimatedObjectsWrapsTest, TheWarningOfAGameWithoutAnimatedObjectsSaysTheClassWasNotFound) {
    ASSERT_NO_FATAL_FAILURE(Start());
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    FRAMES(3);
    EXPECT_EQ(ExactLogLines(AnimatedObjectsWarning("the game's AnimatedObject class was not found")), 1);
}
