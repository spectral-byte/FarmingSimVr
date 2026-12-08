#define HAND_TOOLS_PRE_FRAME_EXTRA_LUA "if StubIC and StubIC.tick then StubIC.tick() end"

#include "animated_object_test_support.h"
#include <string>

namespace {

using namespace hand_tools_test;
using namespace animated_object_test;

}

class HoverLabelTest : public VirtualGamepadAnimatedObjectsTest {
protected:
    void StartWithLabelStubs(bool withDoor = true) {
        ASSERT_NO_FATAL_FAILURE(StartWithDoor("ok", withDoor));
        ASSERT_EQ(RunLuauChunk(L, StubInstalled("text_draw", "StubText.install()").c_str(), "=textDraw"), 0);
        ASSERT_EQ(RunLuauChunk(L, "VRCompanion.pointerLabelsEnabled = true", "=labelsOn"), 0);
    }

    int Calls() { return static_cast<int>(Number(L, "#StubText.drawPass()")); }
    std::string Texts() { return EvalLua(L, "(function() StubText.drawPass(); return StubText.texts() end)()"); }
    double Field(const char* field) { return Number(L, std::string("StubText.last().") + field); }
};

TEST_F(HoverLabelTest, AimingAtADoorInItsZoneDrawsTheDoorsActionTextAboveTheRayEndOnceWithAShadowBehindIt) {
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs());
    EnterZone();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), "-0.40 -0.20 1.95");

    EXPECT_EQ(Texts(), "Open|Open") << "the shadow, then the text, both the door's own text";
    EXPECT_NEAR(Field("x"), -0.40, 0.01);
    EXPECT_NEAR(Field("z"), 1.95, 0.01);
    EXPECT_GT(Field("y"), -0.20) << "above the end point";
    EXPECT_LT(Field("y"), 0.0);
    EXPECT_GT(Field("size"), 0.0);
    EXPECT_EQ(Field("a"), 1.0);
}

TEST_F(HoverLabelTest, TheTextIsTheOneAPullWouldActOnAndFollowsTheObjectAsItMoves) {
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs());
    EnterZone();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), "-0.40 -0.20 1.95");
    EXPECT_EQ(Texts(), "Open|Open") << "closed: a pull opens it";

    PullTrigger(kRight);
    ASSERT_EQ(EvalLua(L, "door.animation.direction"), "1");
    ReleaseTrigger(kRight);
    FRAMES(1);
    EXPECT_EQ(Texts(), "Close|Close") << "while it opens a pull turns it back";

    ASSERT_EQ(RunLuauChunk(L, "StubAnimatedObject.advance(door, 1)", "=opened"), 0);
    FRAMES(1);
    EXPECT_EQ(Texts(), "Close|Close") << "open";

    PullTrigger(kRight);
    ASSERT_EQ(EvalLua(L, "door.animation.direction"), "-1");
    ReleaseTrigger(kRight);
    FRAMES(1);
    EXPECT_EQ(Texts(), "Open|Open") << "while it closes a pull opens it again";

    ASSERT_EQ(RunLuauChunk(L, "StubAnimatedObject.advance(door, 1)", "=closed"), 0);
    FRAMES(1);
    EXPECT_EQ(Texts(), "Open|Open") << "closed again";
}

TEST_F(HoverLabelTest, TheShadowIsDrawnFirstAndDarkerAndTheTextIsWhiteCentredAndTheEnginesTextStateIsPutBack) {
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs());
    EnterZone();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(Calls(), 2);

    EXPECT_EQ(Number(L, "StubText.calls[1].r"), 0.0) << "the shadow";
    EXPECT_LT(Number(L, "StubText.calls[1].y"), Number(L, "StubText.calls[2].y")) << "a little below the text";
    EXPECT_EQ(Number(L, "StubText.calls[2].r"), 1.0) << "the text";
    EXPECT_EQ(Number(L, "StubText.calls[2].alignment"), 1.0) << "centred on the end point";
    EXPECT_EQ(EvalLua(L, "tostring(StubText.calls[2].depthTest)"), "false") << "drawn through the surface it hangs from";
    EXPECT_EQ(EvalLua(L, "tostring(StubText.isRestored())"), "true") << "alignment, colour, bold and depth test are the game's again";
}

TEST_F(HoverLabelTest, TheTextIsClampedToALengthAndItsSizeAndLiftAreNamedConstants) {
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs());
    ASSERT_EQ(RunLuauChunk(L, "door.controls.posActionText = string.rep('x', 60)", "=longText"), 0);
    EnterZone();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_NE(DrawnEnd(), "none");

    EXPECT_EQ(Texts(), std::string(32, 'x') + "|" + std::string(32, 'x'));
    EXPECT_EQ(Number(L, "VRCompanion.POINTER_LABEL_MAX_LENGTH"), 32.0);
    const double size = Field("size");
    EXPECT_GE(size, Number(L, "VRCompanion.POINTER_LABEL_MIN_SIZE"));
    EXPECT_LE(size, Number(L, "VRCompanion.POINTER_LABEL_MAX_SIZE"));
    EXPECT_NEAR(Field("y"), -0.20 + size * Number(L, "VRCompanion.POINTER_LABEL_LIFT_IN_SIZES"), 0.01);
}

TEST_F(HoverLabelTest, ADoorWithNoTextDrawsTheRayAndNoLabel) {
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs());
    ASSERT_EQ(RunLuauChunk(L, "door.controls.posActionText = nil", "=noText"), 0);
    EnterZone();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), "-0.40 -0.20 1.95");
    EXPECT_EQ(Calls(), 0);
}

TEST_F(HoverLabelTest, WithoutRenderText3DOrTheTextStateNativesNothingBreaksAndNothingIsDrawn) {
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs());
    EnterZone();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(RunLuauChunk(L, "StubText.install({ missing = true })", "=noRenderText3D"), 0);
    FRAMES(2);
    EXPECT_EQ(DrawnEnd(), "-0.40 -0.20 1.95") << "the ray is drawn all the same";

    ASSERT_EQ(RunLuauChunk(L, "StubText.install({ noState = true })", "=noTextState"), 0);
    FRAMES(2);
    EXPECT_EQ(Texts(), "Open|Open") << "the text is drawn with what the engine has";
}

TEST_F(HoverLabelTest, ARaisingRenderText3DLeavesTheEnginesTextStateAsItWasAndDoesNotStopTheRayOrTheCameraPath) {
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs());
    EnterZone();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(Calls(), 2);

    ASSERT_EQ(RunLuauChunk(L, "_G.renderText3D = function() error('boom') end", "=raisingRenderText3D"), 0);
    ASSERT_EQ(RunLuauChunk(L, "StubText.drawPass()", "=drawWithRaisingRenderText3D"), 0) << "the error does not reach the camera path";
    FRAMES(2);
    EXPECT_EQ(DrawnEnd(), "-0.40 -0.20 1.95") << "the ray is drawn all the same";
    EXPECT_EQ(EvalLua(L, "tostring(StubText.isRestored())"), "true") << "bold, depth test, alignment and colour are the game's again";

    ASSERT_EQ(RunLuauChunk(L, "StubText.install()", "=reinstall"), 0);
    FRAMES(1);
    EXPECT_EQ(Texts(), "Open|Open") << "the label draws again once the call works";
}

TEST_F(HoverLabelTest, NoLabelIsDrawnWhileTheHandHoldsAHandToolAndItReturnsWhenTheToolIsPutAway) {
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs());
    EnterZone();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(Calls(), 2);

    ASSERT_EQ(RunLuauChunk(L, kHoldLance, "=holdLance"), 0);
    FRAMES(3);
    EXPECT_EQ(DrawnEnd(), "none") << "the Pointer Hand holds a Hand Tool, so there is no ray";
    EXPECT_EQ(Calls(), 0);

    ASSERT_EQ(RunLuauChunk(L, "StubHandTool.drop(lance)", "=putAway"), 0);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(Calls(), 2);
}

TEST_F(HoverLabelTest, NoLabelIsDrawnWhereverThePointerRayIsNotDrawnAndItReturnsWithTheRay) {
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs());
    EnterZone();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(Calls(), 2);

    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:notePointerMouseMoved()", "=mouseMoved"), 0);
    FRAMES(1);
    EXPECT_EQ(DrawnEnd(), "none");
    EXPECT_EQ(Calls(), 0) << "the Desk Mouse has the pointer";
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(Calls(), 2) << "the hand has it back";

    ASSERT_EQ(RunLuauChunk(L, "g_gui.visible = true", "=menu"), 0);
    FRAMES(2);
    EXPECT_EQ(Calls(), 0) << "a menu takes the input";
    ASSERT_EQ(RunLuauChunk(L, "g_gui.visible = false", "=closeMenu"), 0);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(Calls(), 2);

    ASSERT_EQ(RunLuauChunk(L, R"luau(
        g_gui.visible = true
        g_gui.currentDialogName = "FishDialog"
        g_gui.dialogs = { { name = "FishDialog", target = {} } }
    )luau", "=openFishDialog"), 0);
    FRAMES(3);
    EXPECT_EQ(Calls(), 0) << "a Stereo Dialog takes the input";
    ASSERT_EQ(RunLuauChunk(L, "g_gui.visible = false; g_gui.currentDialogName = ''; g_gui.dialogs = {}", "=closeFishDialog"), 0);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(Calls(), 2);

    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:set2DViewActive(true)", "=2d"), 0);
    FRAMES(2);
    EXPECT_EQ(Calls(), 0) << "2D Floating Window Mode";
    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:set2DViewActive(false)", "=vr"), 0);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(Calls(), 2);

    POINT_HAND(kRight, kHandX, 1.0f, kHandZ);
    EXPECT_EQ(Calls(), 0) << "the ray left the door";
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(Calls(), 2);

    AdvanceGameTime(3100);
    FRAMES(2);
    EXPECT_EQ(DrawnEnd(), "none");
    EXPECT_EQ(Calls(), 0) << "the Pointer Hand was set down";
}

TEST_F(HoverLabelTest, NoLabelIsDrawnWhenTheEndPointIsBehindTheHeadThoughTheRayIs) {
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs(false));
    ASSERT_EQ(RunLuauChunk(L, "_G.door = StubAnimatedObject.door({ name = 'back', x = 0.0, y = -0.2, z = -2.0 })", "=doorBehind"), 0);
    EnterZone();
    headset.SetHandPointing(kRight, HandAt(0.0f, -0.2f, 0.5f, 0.0f, 3.14159265f));
    FRAMES(1);
    headset.SetHandPointing(kRight, HandAt(0.05f, -0.2f, 0.5f, 0.0f, 3.14159265f));
    FRAMES(2);
    EXPECT_EQ(DrawnEnd(), "-0.05 -0.20 -1.95") << "the ray is on the door behind the player";
    EXPECT_EQ(Calls(), 0);
}

TEST_F(HoverLabelTest, ATargetWhoseSourceGivesNothingDrawsTheRayAsTodayWithNoText) {
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs());
    ASSERT_EQ(RunLuauChunk(L, "VRCompanion.pointerLabelSources.objectGrab = function() return nil end", "=noObjectGrabText"), 0);
    ASSERT_EQ(RunLuauChunk(L, "_G.object = StubHandTool.looseObject(-0.4, -0.2, 1.5, 0.05, { name = 'object' })", "=object"), 0);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), "-0.40 -0.20 1.35") << "the ray ends on the object Object Grab can pick up";
    EXPECT_EQ(Calls(), 0);
}

TEST_F(HoverLabelTest, ALabelIsAKindOfTargetsOwnSourceAndTheSettingGateDropsItWhileTheRayStays) {
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs());
    EnterZone();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(Calls(), 2);

    ASSERT_EQ(RunLuauChunk(L, "VRCompanion.pointerLabelsEnabled = false", "=gateOff"), 0);
    FRAMES(2);
    EXPECT_EQ(DrawnEnd(), "-0.40 -0.20 1.95");
    EXPECT_EQ(Calls(), 0);
    ASSERT_EQ(RunLuauChunk(L, "VRCompanion.pointerLabelsEnabled = true", "=gateOn"), 0);
    FRAMES(2);
    EXPECT_EQ(Calls(), 2);

    ASSERT_EQ(RunLuauChunk(L, "VRCompanion.pointerLabelSources.animatedObject = function() return 'Other' end", "=otherSource"), 0);
    FRAMES(2);
    EXPECT_EQ(Texts(), "Other|Other");
}

TEST_F(HoverLabelTest, TheLabelIsAtTheSamePlaceInBothEyesUnderAlternateFrameRendering) {
    headset.manager->SetIpd(0.064f);
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs());
    RegisterTestSetFrameParity(bridge);
    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:setRenderingMode('AFR'); VRBridge.latchPendingRenderingMode()", "=afr"), 0);
    EnterZone();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);

    ASSERT_EQ(RunLuauChunk(L, "VRBridge.setFrameParity(0)", "=leftEye"), 0);
    FRAMES(2);
    ASSERT_EQ(Calls(), 2);
    ASSERT_EQ(RunLuauChunk(L, "_G.leftLabel = StubText.last(); _G.leftCameraX = StubScene.worldPosition(getCamera())", "=left"), 0);
    ASSERT_EQ(RunLuauChunk(L, "VRBridge.setFrameParity(1)", "=rightEye"), 0);
    FRAMES(2);
    ASSERT_EQ(Calls(), 2);
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        local right = StubText.last()
        assert(math.abs(StubScene.worldPosition(getCamera()) - leftCameraX) > 0.03, "the camera is at the other eye")
        for _, key in ipairs({ "x", "y", "z", "ry", "size" }) do
            assert(math.abs(leftLabel[key] - right[key]) < 1e-6, key .. " differs between the eyes")
        end
    )luau", "=sameInBothEyes"), 0);
}
