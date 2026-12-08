#include "manual_attach_test_support.h"
#include <string>

namespace {

using namespace hand_tools_test;
using namespace manual_attach_test;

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
    Lua(StubChunk("manual_attach_tractor_and_implement"));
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
