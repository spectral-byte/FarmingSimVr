#include "manual_attach_test_support.h"
#include <string>

namespace {

using namespace hand_tools_test;
using namespace manual_attach_test;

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


class HoverLabelSettingTest : public VirtualGamepadAnimatedObjectsTest {
protected:
    void StartAimingAtTheDoor() {
        ASSERT_NO_FATAL_FAILURE(StartWithDoor("ok", true));
        ASSERT_EQ(RunLuauChunk(L, StubInstalled("text_draw", "StubText.install()").c_str(), "=textDraw"), 0);
        EnterZone();
        POINT_HAND(kRight, kHandX, kHandY, kHandZ);
        ASSERT_EQ(DrawnEnd(), "-0.40 -0.20 1.95");
    }

    void StartAimingAtTheDoorWithLabelsOn() {
        ASSERT_NO_FATAL_FAILURE(StartAimingAtTheDoor());
        ASSERT_EQ(Command(", 'on'"), "Hover Labels set to: on (Saved)");
        FRAMES(1);
    }

    int Calls() { return static_cast<int>(Number(L, "#StubText.drawPass()")); }
    std::string Command(const std::string& args) { return EvalLua(L, "runCommand('vrPointerLabels'" + args + ")"); }
};

TEST_F(HoverLabelSettingTest, ANewInstallDrawsNoHoverLabelUntilVrPointerLabelsOn) {
    ASSERT_NO_FATAL_FAILURE(StartAimingAtTheDoor());
    EXPECT_EQ(EvalLua(L, "tostring(VRCompanion.pointerLabelsEnabled)"), "false");
    EXPECT_EQ(Calls(), 0) << "off by default";
    EXPECT_EQ(EvalLua(L, "tostring(VRCompanion:getPointerRay().visible)"), "true") << "the bare beam is drawn";

    EXPECT_EQ(Command(", 'on'"), "Hover Labels set to: on (Saved)");
    FRAMES(1);
    EXPECT_EQ(Calls(), 2);
}

TEST_F(HoverLabelSettingTest, VrPointerLabelsOffDrawsNoTextOnTheNextFrameWhileTheRayIsDrawnAsBeforeAndOnBringsTheLabelBack) {
    ASSERT_NO_FATAL_FAILURE(StartAimingAtTheDoorWithLabelsOn());
    ASSERT_EQ(Calls(), 2);

    EXPECT_EQ(Command(", 'off'"), "Hover Labels set to: off (Saved)");
    EXPECT_EQ(Calls(), 0) << "at once, with no update in between";
    FRAMES(3);
    EXPECT_EQ(Calls(), 0);
    EXPECT_EQ(DrawnEnd(), "-0.40 -0.20 1.95") << "the ray is the same";
    EXPECT_EQ(EvalLua(L, "tostring(VRCompanion:getPointerRay().visible)"), "true");
    EXPECT_EQ(EvalLua(L, "tostring(VRCompanion:getPointerRay().targetKind)"), "animatedObject");

    EXPECT_EQ(Command(", 'on'"), "Hover Labels set to: on (Saved)");
    FRAMES(1);
    EXPECT_EQ(Calls(), 2);
}

TEST_F(HoverLabelSettingTest, WithoutAnArgumentOrWithStatusTheCommandReportsTheSettingAndAnInvalidArgumentChangesNothing) {
    ASSERT_NO_FATAL_FAILURE(StartAimingAtTheDoorWithLabelsOn());

    EXPECT_EQ(Command(""),"Hover Labels are on. Usage: vrPointerLabels <on|off> (saved)");
    EXPECT_EQ(Command(", 'maybe'"), "Usage: vrPointerLabels <on|off>");
    EXPECT_EQ(Command(", '2'"), "Usage: vrPointerLabels <on|off>");
    EXPECT_EQ(EvalLua(L, "tostring(VRCompanion.pointerLabelsEnabled)"), "true");
    EXPECT_EQ(Calls(), 2);

    EXPECT_EQ(Command(", 'false'"), "Hover Labels set to: off (Saved)");
    EXPECT_EQ(Command(", 'status'"), "Hover Labels are off. Usage: vrPointerLabels <on|off> (saved)");
    EXPECT_EQ(Command(", 'maybe'"), "Usage: vrPointerLabels <on|off>");
    EXPECT_EQ(EvalLua(L, "tostring(VRCompanion.pointerLabelsEnabled)"), "false");
    EXPECT_EQ(Calls(), 0);
}

TEST_F(HoverLabelSettingTest, ThePointerRayDiagnosticsShowWhetherPointerLabelsAreOnOrOff) {
    ASSERT_NO_FATAL_FAILURE(StartAimingAtTheDoorWithLabelsOn());

    std::string report = EvalLua(L, "runCommand('vrPointerDiagnostics')");
    EXPECT_NE(report.find("Hover Labels: on"), std::string::npos) << report;

    ASSERT_EQ(Command(", 'off'"), "Hover Labels set to: off (Saved)");
    report = EvalLua(L, "runCommand('vrPointerDiagnostics')");
    EXPECT_NE(report.find("Hover Labels: off"), std::string::npos) << report;
    EXPECT_EQ(report.find("Hover Labels: on"), std::string::npos) << report;
    EXPECT_NE(report.find("Pointer Ray:"), std::string::npos) << "the existing report is still there: " << report;
}

namespace {

constexpr const char* kObjectAhead = "_G.object = StubHandTool.looseObject(-0.4, -0.2, 1.5, 0.05, { name = 'object', gameObject = %s })";

std::string ObjectAhead(const char* gameObject = "nil") {
    char buffer[300];
    snprintf(buffer, sizeof(buffer), kObjectAhead, gameObject);
    return buffer;
}

}

class HoverLabelObjectGrabTest : public VirtualGamepadAnimatedObjectsTest {
protected:
    void StartWithLabelStubs(bool withDoor = false) {
        ASSERT_NO_FATAL_FAILURE(StartWithDoor("ok", withDoor));
        ASSERT_EQ(RunLuauChunk(L, StubInstalled("text_draw", "StubText.install()").c_str(), "=textDraw"), 0);
        ASSERT_EQ(RunLuauChunk(L, "VRCompanion.pointerLabelsEnabled = true", "=labelsOn"), 0);
    }

    void PutObjectAhead(const char* gameObject = "nil") { ASSERT_EQ(RunLuauChunk(L, ObjectAhead(gameObject).c_str(), "=object"), 0); }

    int Calls() { return static_cast<int>(Number(L, "#StubText.drawPass()")); }
    std::string Texts() { return EvalLua(L, "(function() StubText.drawPass(); return StubText.texts() end)()"); }
    double Field(const char* field) { return Number(L, std::string("StubText.last().") + field); }
};

TEST_F(HoverLabelObjectGrabTest, AimingAtAnObjectWithNoNameDrawsTheGamesPickUpPromptAboveTheRayEndOnceWithAShadowBehindIt) {
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs());
    PutObjectAhead();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), "-0.40 -0.20 1.35");

    EXPECT_EQ(Texts(), "Pick up|Pick up") << "the shadow, then the text, both the game's own pick-up prompt";
    EXPECT_NEAR(Field("x"), -0.40, 0.01);
    EXPECT_NEAR(Field("z"), 1.35, 0.01);
    EXPECT_GT(Field("y"), -0.20) << "above the end point";
}

TEST_F(HoverLabelObjectGrabTest, AnObjectTheGameNamesIsLabelledWithItsName) {
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs());
    PutObjectAhead("{ getName = function() return 'Seed pallet' end }");
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), "-0.40 -0.20 1.35");

    EXPECT_EQ(Texts(), "Seed pallet|Seed pallet");
}

TEST_F(HoverLabelObjectGrabTest, ABaleIsLabelledWithTheTitleOfItsFillType) {
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs());
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        _G.g_fillTypeManager = { getFillTypeByIndex = function(_, index) return index == 7 and { title = "Straw" } or nil end }
    )luau", "=fillTypes"), 0);
    PutObjectAhead("{ getFillType = function() return 7 end }");
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), "-0.40 -0.20 1.35");

    EXPECT_EQ(Texts(), "Straw|Straw");
}

TEST_F(HoverLabelObjectGrabTest, AnObjectWhoseNameTheGameCannotGiveFallsBackToThePickUpPrompt) {
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs());
    PutObjectAhead("{ getName = function() error('no name') end }");
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), "-0.40 -0.20 1.35");

    EXPECT_EQ(Texts(), "Pick up|Pick up");
}

TEST_F(HoverLabelObjectGrabTest, TheLabelFollowsTheRayFromOneObjectToTheNextAndGoesWhenTheRayLeaves) {
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs());
    PutObjectAhead("{ getName = function() return 'Seed pallet' end }");
    ASSERT_EQ(RunLuauChunk(L, "_G.other = StubHandTool.looseObject(-0.4, 1.0, 1.5, 0.05, { name = 'other', gameObject = { getName = function() return 'Log' end } })", "=other"), 0);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(Texts(), "Seed pallet|Seed pallet");

    POINT_HAND(kRight, kHandX, 1.0f, kHandZ);
    FRAMES(2);
    EXPECT_EQ(Texts(), "Log|Log");

    POINT_HAND(kRight, kHandX, 3.0f, kHandZ);
    EXPECT_EQ(Calls(), 0) << "the ray is on nothing";

    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(Texts(), "Seed pallet|Seed pallet");
}

TEST_F(HoverLabelObjectGrabTest, NoLabelOnAnObjectTheHandsCannotPickUp) {
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs());
    ASSERT_EQ(RunLuauChunk(L, "_G.object = StubHandTool.looseObject(-0.4, -0.2, 1.5, 0.5, { name = 'heavy' })", "=heavy"), 0);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), "none");
    EXPECT_EQ(Calls(), 0);

    ASSERT_EQ(RunLuauChunk(L, "_G.object = StubHandTool.looseObject(-0.4, -0.2, 0.9, 0.05, { name = 'refuses' }); object.canBePickedUp = false", "=refuses"), 0);
    FRAMES(2);
    EXPECT_EQ(Calls(), 0) << "an object that refuses the pick-up";
}

TEST_F(HoverLabelObjectGrabTest, NoLabelWhileCarryingAHeldObject) {
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs());
    PutObjectAhead();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(Calls(), 2);

    Squeeze(kRight, 1.0f);
    FRAMES(3);
    ASSERT_EQ(PickUps(), 1);
    FRAMES(2);
    EXPECT_EQ(Calls(), 0) << "the hand carries the object: no ray, no label";
}

TEST_F(HoverLabelObjectGrabTest, TheSettingGateDropsTheLabelWhileTheRayStays) {
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs());
    PutObjectAhead();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(Calls(), 2);

    ASSERT_EQ(RunLuauChunk(L, "VRCompanion.pointerLabelsEnabled = false", "=gateOff"), 0);
    FRAMES(2);
    EXPECT_EQ(DrawnEnd(), "-0.40 -0.20 1.35");
    EXPECT_EQ(Calls(), 0);
}

TEST_F(HoverLabelObjectGrabTest, AnAnimatedObjectNearerAlongTheRayTakesTheLabelAsItTakesTheRay) {
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs(true));
    ASSERT_EQ(RunLuauChunk(L, "_G.object = StubHandTool.looseObject(-0.4, -0.2, 2.6, 0.05, { name = 'object' })", "=objectBehindTheDoor"), 0);
    EnterZone();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), "-0.40 -0.20 1.95") << "the ray ends on the door, not on the object behind it";
    EXPECT_EQ(Texts(), "Open|Open");

    ASSERT_EQ(RunLuauChunk(L, "table.remove(StubHandTool.looseObjectList, 1); _G.object = StubHandTool.looseObject(-0.4, -0.2, 1.5, 0.05, { name = 'near' })", "=objectInFrontOfTheDoor"), 0);
    FRAMES(3);
    ASSERT_EQ(DrawnEnd(), "-0.40 -0.20 1.35") << "the object is nearer: the ray is its";
    EXPECT_EQ(Texts(), "Pick up|Pick up");
}

class HoverLabelCouplingTest : public VirtualGamepadManualAttachTest {
protected:
    void StartWithLabelStubs(const char* scenario) {
        ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
        ASSERT_EQ(RunLuauChunk(L, StubInstalled("text_draw", "StubText.install()").c_str(), "=textDraw"), 0);
        ASSERT_EQ(RunLuauChunk(L, "VRCompanion.pointerLabelsEnabled = true", "=labelsOn"), 0);
        Lua(scenario);
    }

    int Calls() { return static_cast<int>(Number(L, "#StubText.drawPass()")); }
    std::string Texts() { return EvalLua(L, "(function() StubText.drawPass(); return StubText.texts() end)()"); }
};

TEST_F(HoverLabelCouplingTest, TheRayOnTheHitchThePtoStubAndTheHoseCouplerEachDrawsManualAttachsOwnTextAndTheImplementsName) {
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs(kTractorWithAttachedImplement));

    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), kRearHitch);
    EXPECT_EQ(Texts(), "Detach: plow|Detach: plow") << "the shadow, then the text";

    POINT_HAND(kRight, kHandX, kPtoHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), kRearPtoStub);
    EXPECT_EQ(Texts(), "Connect: plow|Connect: plow");

    POINT_HAND(kRight, kHoseHandX, kHoseHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), kRearHoseCoupler);
    EXPECT_EQ(Texts(), "Connect: plow|Connect: plow");
}

TEST_F(HoverLabelCouplingTest, AHitchWithAnImplementInRangeNamesTheImplementItWouldAttach) {
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs(kTractorAndImplement));
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), kRearHitch);
    EXPECT_EQ(Texts(), "Attach: plow|Attach: plow");
}

TEST_F(HoverLabelCouplingTest, TheTextFollowsTheStateAfterAnAttachAConnectAndADisconnect) {
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs(kTractorWithAttachedImplement));

    POINT_HAND(kRight, kHandX, kPtoHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), kRearPtoStub);
    PullTrigger(kRight);
    ASSERT_EQ(PtoConnected("plow"), "true");
    ReleaseTrigger(kRight);
    FRAMES(1);
    EXPECT_EQ(Texts(), "Disconnect: plow|Disconnect: plow") << "the next pull disconnects";

    PullTrigger(kRight);
    ASSERT_EQ(PtoConnected("plow"), "false");
    ReleaseTrigger(kRight);
    FRAMES(1);
    EXPECT_EQ(Texts(), "Connect: plow|Connect: plow");

    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), kRearHitch);
    PullTrigger(kRight);
    ASSERT_EQ(Attached("plow"), "false");
    ReleaseTrigger(kRight);
    FRAMES(1);
    EXPECT_EQ(Texts(), "Attach: plow|Attach: plow") << "detached, the next pull attaches it again";
}

TEST_F(HoverLabelCouplingTest, MovingTheRayFromOneCouplingPointToAnotherChangesTheLabelInTheSameUpdateAndMovingItOffClearsIt) {
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs(kTractorWithAttachedImplement));

    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(Texts(), "Detach: plow|Detach: plow");
    POINT_HAND(kRight, kHandX, kPtoHandY, kHandZ);
    EXPECT_EQ(Texts(), "Connect: plow|Connect: plow");
    POINT_HAND(kRight, kHandX, 1.0f, kHandZ);
    EXPECT_EQ(DrawnEnd(), "none");
    EXPECT_EQ(Calls(), 0);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(Texts(), "Detach: plow|Detach: plow");
}

TEST_F(HoverLabelCouplingTest, WithoutManualAttachTextInTheInfoTheRayWorksAndNoLabelIsDrawn) {
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs(kTractorWithAttachedImplement));
    Lua(R"luau(
        local joint = StubManualAttach.handler.vehicleJointAttachment
        local original = joint.getActionEventInfo
        joint.getActionEventInfo = function(self, a, b, c, d, e)
            local info = original(self, a, b, c, d, e)
            info.text = nil
            return info
        end
    )luau");
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), kRearHitch) << "the ray is on the hitch all the same";
    EXPECT_EQ(Calls(), 0);

    PullTrigger(kRight);
    EXPECT_EQ(Performs("joint"), 1) << "and a pull still works it";
}

TEST_F(HoverLabelCouplingTest, ALongImplementNameIsCutAtItsOwnLimitAndTheActionTextStaysWhole) {
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs(kTractorWithAttachedImplement));
    Lua("plow.name = 'A very long implement name that goes on'");
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), kRearHitch);
    const std::string label = "Detach: A very long im";
    EXPECT_EQ(Texts(), label + "|" + label);
    EXPECT_EQ(Number(L, "VRCompanion.POINTER_LABEL_NAME_MAX_LENGTH"), 14.0);
}

TEST_F(HoverLabelCouplingTest, TheGermanHoseTextOfThirtyOneCharactersKeepsEveryWordAndTheStartOfTheImplementsName) {
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs(kTractorWithAttachedImplement));
    Lua(R"luau(
        plow.name = 'Lemken Juwel 8 plough'
        local hoses = StubManualAttach.handler.connectionHosesAttachment
        local original = hoses.getActionEventInfo
        hoses.getActionEventInfo = function(self, a, b, c, d, e)
            local info = original(self, a, b, c, d, e)
            if info.text ~= nil then info.text = "Halten um Schl\u{E4}uche anzukuppeln" end
            return info
        end
    )luau");
    ASSERT_EQ(EvalLua(L, "utf8.len('Halten um Schl\\u{E4}uche anzukuppeln')"), "31");
    POINT_HAND(kRight, kHoseHandX, kHoseHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), kRearHoseCoupler);
    const std::string label = "Halten um Schl\xC3\xA4uche anzukuppeln: Lemken Juwel 8";
    EXPECT_EQ(Texts(), label + "|" + label);
}

TEST_F(HoverLabelCouplingTest, ACouplingPointLabelIsNotDrawnWhereTheSettingGateIsOff) {
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs(kTractorWithAttachedImplement));
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(Calls(), 2);
    Lua("VRCompanion.pointerLabelsEnabled = false");
    FRAMES(2);
    EXPECT_EQ(DrawnEnd(), kRearHitch);
    EXPECT_EQ(Calls(), 0);
}


class HoverLabelClickPointTest : public VirtualGamepadManualAttachTest {
protected:
    void StartWithLabelStubs() {
        ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
        Lua(StubChunk("interactive_control"));
        Lua("StubIC.install('ok')");
        Lua(StubInstalled("text_draw", "StubText.install()"));
        Lua("VRCompanion.pointerLabelsEnabled = true");
    }

    int Calls() { return static_cast<int>(Number(L, "#StubText.drawPass()")); }
    std::string Texts() { return EvalLua(L, "(function() StubText.drawPass(); return StubText.texts() end)()"); }
};

TEST_F(HoverLabelClickPointTest, AimingAtAClickPointOnAVehiclesExteriorDrawsInteractiveControlsActionTextAboveTheRayEnd) {
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs());
    Lua("StubIC.addPoint('beacons', -0.4, -0.2, 1.0, { outdoor = true, posText = 'Stop beacons', negText = 'Start beacons' })");
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    FRAMES(12);

    ASSERT_EQ(EvalLua(L, "StubIC.selected()"), "beacons");
    EXPECT_EQ(DrawnEnd(), "-0.40 -0.20 1.00");
    EXPECT_EQ(Texts(), "Start beacons|Start beacons") << "the shadow, then the text";
    EXPECT_NEAR(Number(L, "StubText.last().x"), -0.40, 0.01);
    EXPECT_NEAR(Number(L, "StubText.last().z"), 1.00, 0.01);
    EXPECT_GT(Number(L, "StubText.last().y"), -0.20) << "above the end point";
}

TEST_F(HoverLabelClickPointTest, TheTextFollowsTheClickPointsStateWhereInteractiveControlsTextDoes) {
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs());
    Lua("StubIC.addPoint('beacons', -0.4, -0.2, 1.0, { posText = 'Stop beacons', negText = 'Start beacons' })");
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(EvalLua(L, "StubIC.selected()"), "beacons");
    EXPECT_EQ(Texts(), "Start beacons|Start beacons") << "off: a pull starts them";

    PullTrigger(kRight);
    ReleaseTrigger(kRight);
    FRAMES(2);
    ASSERT_EQ(EvalLua(L, "#StubIC.executed"), "1");
    EXPECT_EQ(Texts(), "Stop beacons|Stop beacons") << "on: a pull stops them";

    Lua("StubIC.points[1].interactiveController.stateValue = 0");
    FRAMES(1);
    EXPECT_EQ(Texts(), "Start beacons|Start beacons") << "changed by the game, not by a pull";
}

TEST_F(HoverLabelClickPointTest, TheTextIsNotAskedForEveryUpdateWhileNothingAboutTheClickPointChanges) {
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs());
    Lua("StubIC.addPoint('beacons', -0.4, -0.2, 1.0, { posText = 'Stop beacons', negText = 'Start beacons' })");
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    FRAMES(12);
    ASSERT_EQ(EvalLua(L, "StubIC.selected()"), "beacons");
    Lua(R"luau(
        _G.textAsked = 0
        local controller = StubIC.points[1].interactiveController
        local original = controller.getActionText
        controller.getActionText = function(self, getForced)
            textAsked = textAsked + 1
            return original(self, getForced)
        end
    )luau");
    FRAMES(60);
    EXPECT_EQ(Texts(), "Start beacons|Start beacons");
    EXPECT_LE(Number(L, "textAsked"), 8.0) << "60 updates ask for the text only now and then";

    Lua("textAsked = 0");
    Lua("StubIC.points[1].interactiveController.stateValue = 1");
    FRAMES(1);
    EXPECT_EQ(Texts(), "Stop beacons|Stop beacons") << "a change of the controller's state is read at once";
    EXPECT_GE(Number(L, "textAsked"), 1.0);
}

TEST_F(HoverLabelClickPointTest, ATextAnActorForcesAndChangesWithoutTheControllersStateChangingIsReadAgainWithinASecond) {
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs());
    Lua("StubIC.addPoint('window', -0.4, -0.2, 1.0, { posText = 'Close window', negText = 'Open window', forcedText = 'Window: 40 percent' })");
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    FRAMES(12);
    ASSERT_EQ(Texts(), "Window: 40 percent|Window: 40 percent");

    Lua("StubIC.points[1].interactiveController.forcedText = 'Window: 80 percent'");
    FRAMES(60);
    EXPECT_EQ(Texts(), "Window: 80 percent|Window: 80 percent");
}

TEST_F(HoverLabelClickPointTest, TheTextIsTheOneInteractiveControlForcesWhereAnActorForcesOneAndTheSelectedClickPointsOwnOtherwise) {
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs());
    Lua(R"luau(
        StubIC.addPoint('window', -0.4, -0.2, 1.0, { posText = 'Close window', negText = 'Open window', forcedText = 'Window: 40 percent' })
        StubIC.addPoint('door', -0.4 + 0.2, -0.2, 1.0, { posText = 'Close door', negText = 'Open door' })
    )luau");
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(EvalLua(L, "StubIC.selected()"), "window");
    EXPECT_EQ(Texts(), "Window: 40 percent|Window: 40 percent");

    POINT_HAND(kRight, kHandX - 0.2f, kHandY, kHandZ);
    ASSERT_EQ(EvalLua(L, "StubIC.selected()"), "door");
    EXPECT_EQ(Texts(), "Open door|Open door") << "another Click Point, its own text";
}

TEST_F(HoverLabelClickPointTest, NoLabelIsDrawnWhenNoClickPointIsSelectedThoughTheIdleRayIs) {
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs());
    Lua("StubIC.addPoint('beacons', -0.4, -0.2, 1.0, { posText = 'Stop beacons', negText = 'Start beacons' })");
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(Calls(), 2);

    POINT_HAND(kRight, kHandX, kHandY + 0.6f, kHandZ);
    ASSERT_EQ(EvalLua(L, "tostring(StubIC.selected())"), "nil");
    EXPECT_NE(DrawnEnd(), "none") << "the idle ray is still drawn while a Click Point is active";
    EXPECT_EQ(Calls(), 0);

    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(Calls(), 2) << "back on the Click Point";
}

TEST_F(HoverLabelClickPointTest, ACouplingPointThatWinsTheConeTakesTheRayWithNoClickPointLabel) {
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs());
    Lua(kTractorAndImplement);
    Lua("StubIC.addPoint('lever', -0.37, -0.2, 1.0, { posText = 'Raise lift', negText = 'Lower lift' })");
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);

    ASSERT_EQ(DrawnEnd(), kRearHitch) << "the hitch is nearer the ray's centre";
    ASSERT_EQ(EvalLua(L, "tostring(StubIC.selected())"), "nil");
    const std::string texts = Texts();
    EXPECT_EQ(texts.find("lift"), std::string::npos) << "no Click Point text on the Coupling Point: " << texts;
    EXPECT_NE(texts.find("Attach"), std::string::npos) << "the Coupling Point's own label: " << texts;
}

TEST_F(HoverLabelClickPointTest, AClickPointWithoutActionTextDrawsNoLabelAndStaysClickable) {
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs());
    Lua("StubIC.addPoint('plain', -0.4, -0.2, 1.0)");
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);

    EXPECT_EQ(DrawnEnd(), "-0.40 -0.20 1.00");
    EXPECT_EQ(Calls(), 0);
    PullTrigger(kRight);
    EXPECT_EQ(EvalLua(L, "StubIC.executed[1]"), "plain");
}

TEST_F(HoverLabelClickPointTest, AClickPointWhoseControllerHasNoActionTextFunctionOrAnEmptyTextOrARaisingOneDrawsNoLabel) {
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs());
    Lua("StubIC.addPoint('odd', -0.4, -0.2, 1.0, { posText = 'On', negText = 'Off' })");
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(Calls(), 2);

    Lua("StubIC.points[1].interactiveController.getActionText = nil");
    FRAMES(1);
    EXPECT_EQ(DrawnEnd(), "-0.40 -0.20 1.00");
    EXPECT_EQ(Calls(), 0);

    Lua("StubIC.points[1].interactiveController.getActionText = function() return '' end");
    FRAMES(60);
    EXPECT_EQ(Calls(), 0);

    Lua("StubIC.points[1].interactiveController.getActionText = function() error('boom') end");
    FRAMES(60);
    EXPECT_EQ(DrawnEnd(), "-0.40 -0.20 1.00");
    EXPECT_EQ(Calls(), 0);
}

TEST_F(HoverLabelClickPointTest, ACabClickPointShowsItsTextWhileTheHudIsHiddenAndTheCompanionModUpdatesIt) {
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs());
    Lua(R"luau(
        StubIC.noVehicleDraw = true
        StubIC.cabUpdates = 0
        local vehicle = { getActiveCamera = function() return { isInside = true } end }
        _G.g_currentMission.controlledVehicle = vehicle
        StubIC.equip(vehicle, true)
        function vehicle:isIndoorActive() return true end
        function vehicle:getIsActiveForInput(ignoreSelection) return ignoreSelection == true end
        function vehicle:updateInteractiveController(isIndoor, isOutdoor, hasInput)
            StubIC.cabUpdates = StubIC.cabUpdates + 1
            for _, point in ipairs(StubIC.points) do
                if not point.outdoor then point:update(isIndoor, isOutdoor, hasInput) end
            end
        end
        StubIC.addPoint('ignition', -0.4, -0.2, 1.0, { posText = 'Stop engine', negText = 'Start engine' })
    )luau");
    ASSERT_EQ(EvalLua(L, "VRCompanion:getHudState() == VRCompanion.HUD_STATE_HIDDEN"), "true");
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    FRAMES(3);

    ASSERT_NE(EvalLua(L, "StubIC.cabUpdates"), "0") << "the Companion Mod runs the cab's update";
    ASSERT_EQ(EvalLua(L, "StubIC.selected()"), "ignition");
    EXPECT_EQ(Texts(), "Start engine|Start engine");
}
