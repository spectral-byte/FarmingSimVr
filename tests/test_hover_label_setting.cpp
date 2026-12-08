#define HAND_TOOLS_PRE_FRAME_EXTRA_LUA "if StubIC and StubIC.tick then StubIC.tick() end"

#include "animated_object_test_support.h"
#include <string>

namespace {

using namespace hand_tools_test;
using namespace animated_object_test;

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
