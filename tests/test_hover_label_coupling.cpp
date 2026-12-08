#include "manual_attach_test_support.h"
#include <string>

namespace {

using namespace hand_tools_test;
using namespace manual_attach_test;

class HoverLabelCouplingTest : public VirtualGamepadManualAttachTest {
protected:
    void StartWithLabelStubs(const char* scenario) {
        ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
        ASSERT_EQ(RunLuauChunk(L, StubInstalled("text_draw", "StubText.install()").c_str(), "=textDraw"), 0);
        ASSERT_EQ(RunLuauChunk(L, "VRCompanion.pointerLabelsEnabled = true", "=labelsOn"), 0);
        Lua(StubChunk(scenario));
    }

    int Calls() { return static_cast<int>(Number(L, "#StubText.drawPass()")); }
    std::string Texts() { return EvalLua(L, "(function() StubText.drawPass(); return StubText.texts() end)()"); }
};

}

TEST_F(HoverLabelCouplingTest, TheRayOnTheHitchThePtoStubAndTheHoseCouplerEachDrawsManualAttachsOwnTextAndTheImplementsName) {
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs("manual_attach_tractor_with_attached_implement"));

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
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs("manual_attach_tractor_and_implement"));
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), kRearHitch);
    EXPECT_EQ(Texts(), "Attach: plow|Attach: plow");
}

TEST_F(HoverLabelCouplingTest, TheTextFollowsTheStateAfterAnAttachAConnectAndADisconnect) {
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs("manual_attach_tractor_with_attached_implement"));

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
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs("manual_attach_tractor_with_attached_implement"));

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
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs("manual_attach_tractor_with_attached_implement"));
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
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs("manual_attach_tractor_with_attached_implement"));
    Lua("plow.name = 'A very long implement name that goes on'");
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), kRearHitch);
    const std::string label = "Detach: A very long im";
    EXPECT_EQ(Texts(), label + "|" + label);
    EXPECT_EQ(Number(L, "VRCompanion.POINTER_LABEL_NAME_MAX_LENGTH"), 14.0);
}

TEST_F(HoverLabelCouplingTest, TheGermanHoseTextOfThirtyOneCharactersKeepsEveryWordAndTheStartOfTheImplementsName) {
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs("manual_attach_tractor_with_attached_implement"));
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
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs("manual_attach_tractor_with_attached_implement"));
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(Calls(), 2);
    Lua("VRCompanion.pointerLabelsEnabled = false");
    FRAMES(2);
    EXPECT_EQ(DrawnEnd(), kRearHitch);
    EXPECT_EQ(Calls(), 0);
}
