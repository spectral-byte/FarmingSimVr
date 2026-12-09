#include "manual_attach_test_support.h"
#include <string>

namespace {

using namespace hand_tools_test;
using namespace manual_attach_test;

constexpr const char* kTractorHitchOffCentre = R"luau(
    _G.tractor = StubManualAttach.tractor({ rear = { -0.33, -0.2, 2.0 } })
    _G.plow = StubManualAttach.implement('plow')
    StubManualAttach.lineUp(plow, tractor, 1)
    StubManualAttach.detectAll()
)luau";

constexpr const char* kTractorOutOfReach = R"luau(
    _G.tractor = StubManualAttach.tractor({ rear = { -0.4, -0.2, 3.0 }, front = { 5, -0.2, 5 } })
    _G.plow = StubManualAttach.implement('plow')
    StubManualAttach.lineUp(plow, tractor, 1)
    StubManualAttach.detectAll()
)luau";

float StrongestTo(const FakeTrackedHeadset& headset, uint32_t hand) {
    float strongest = 0.0f;
    for (const auto& pulse : headset.HapticPulses()) {
        if (pulse.hand == static_cast<int>(hand) && pulse.amplitude > strongest) strongest = pulse.amplitude;
    }
    return strongest;
}

class VirtualGamepadManualAttachWrapsTest : public VirtualGamepadManualAttachTest {
protected:
    void ExpectTheSupportGivesUpWith(const char* variant, int frames = 3) {
        SCOPED_TRACE(variant);
        ASSERT_NO_FATAL_FAILURE(StartWithManualAttach(variant));
        Lua(kTractorAndImplement);
        NoteManualAttachFunctions();
        POINT_HAND(kRight, kHandX, kHandY, kHandZ);
        FRAMES(frames);
        EXPECT_EQ(Warnings(), 1) << "one warning, however many frames";
        EXPECT_EQ(DrawnEnd(), "none") << "nothing is selected";
        PullTrigger(kRight);
        EXPECT_EQ(Performs(), 0) << "and a pull works nothing";
        EXPECT_EQ(Pad().bRightTrigger, 255) << "the trigger is a binding's";
        EXPECT_TRUE(ManualAttachFunctionsAreAsFound()) << "Manual Attach is untouched";
        EXPECT_TRUE(CandidateUpdateIsAsFound()) << "its candidate update included: nothing is wrapped";
        EXPECT_NE(EvalLua(L, "VRCompanion:getManualAttachDiagnostics()").find("gave up"), std::string::npos);
        EXPECT_EQ(Warnings(), 1);
    }
};

class VirtualGamepadManualAttachPtoHosesWrapsTest : public VirtualGamepadManualAttachTest {
protected:
    void ExpectTheSupportGivesUpWith(const char* variant) {
        SCOPED_TRACE(variant);
        ASSERT_NO_FATAL_FAILURE(StartWithManualAttach(variant));
        Lua(kTractorWithAttachedImplement);
        NoteManualAttachFunctions();
        POINT_HAND(kRight, kHandX, kHandY, kHandZ);
        FRAMES(3);
        EXPECT_EQ(Warnings(), 1) << "one warning, however many frames";
        EXPECT_EQ(DrawnEnd(), "none") << "nothing is selected, not even the hitch";
        PullTrigger(kRight);
        EXPECT_EQ(Performs(), 0) << "and a pull works nothing";
        EXPECT_EQ(Pad().bRightTrigger, 255) << "the trigger is a binding's";
        EXPECT_TRUE(ManualAttachFunctionsAreAsFound()) << "Manual Attach is untouched";
        EXPECT_NE(EvalLua(L, "VRCompanion:getManualAttachDiagnostics()").find("gave up"), std::string::npos);
        EXPECT_EQ(Warnings(), 1);
        ReleaseTrigger(kRight);

        Lua("StubManualAttach.handler:executeAttachment(StubManualAttach.handler.vehicleJointAttachment)");
        EXPECT_EQ(Attached("plow"), "false") << "its detach, as without VR";
    }
};

class VirtualGamepadManualAttachPromptsTest : public VirtualGamepadManualAttachTest {
protected:
    std::string Prompt(const char* kind) {
        return EvalLua(L, std::string("(function() local p = StubManualAttach.prompts[") + "'" + kind +
                          "']; return p and p.visible and p.text or 'hidden' end)()");
    }
    std::string ContextBox() { return EvalLua(L, "tostring(StubManualAttach.contextBox or 'none')"); }
};

}

TEST_F(VirtualGamepadManualAttachTest, AHitchNearerTheRaysCentreThanAClickPointIsTheTargetAndTheClickPointSelectsNothing) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorAndImplement);
    Lua(StubChunk("interactive_control"));
    Lua("StubIC.install('ok'); StubIC.addPoint('lever', -0.37, -0.2, 1.0)");
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);

    EXPECT_EQ(DrawnEnd(), kRearHitch) << "the ray ends on the hitch, which is nearer its centre";
    EXPECT_EQ(EvalLua(L, "tostring(StubIC.selected())"), "nil") << "the Click Point is not clickable";

    PullTrigger(kRight);
    EXPECT_EQ(Performs("joint"), 1) << "the pull works the hitch";
    EXPECT_EQ(EvalLua(L, "#StubIC.executed"), "0") << "and clicks nothing";
}

TEST_F(VirtualGamepadManualAttachTest, AClickPointNearerTheRaysCentreThanAHitchIsTheTargetAndTheHitchWorksNothing) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorHitchOffCentre);
    Lua(StubChunk("interactive_control"));
    Lua("StubIC.install('ok'); StubIC.addPoint('lever', -0.4, -0.2, 1.0)");
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);

    EXPECT_EQ(EvalLua(L, "StubIC.selected()"), "lever");
    EXPECT_EQ(DrawnEnd(), "-0.40 -0.20 1.00") << "the ray ends on the Click Point, not on the hitch 2.4 degrees off its centre";

    PullTrigger(kRight);
    EXPECT_EQ(EvalLua(L, "StubIC.executed[1]"), "lever");
    EXPECT_EQ(Performs(), 0) << "the pull works only the Click Point";
}

TEST_F(VirtualGamepadManualAttachTest, MovingTheRayBetweenAClickPointAndAHitchHandsTheSelectionOverWithTheSelectPulseOfTheNewOne) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorHitchOffCentre);
    Lua(StubChunk("interactive_control"));
    Lua("StubIC.install('ok'); StubIC.addPoint('lever', -0.4, -0.2, 1.5)");
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(EvalLua(L, "StubIC.selected()"), "lever");
    ASSERT_EQ(PulsesTo(kRight), 1);

    POINT_HAND(kRight, kHandX - 0.06f, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), "-0.33 -0.20 2.00");
    EXPECT_EQ(EvalLua(L, "tostring(StubIC.selected())"), "nil");
    EXPECT_EQ(PulsesTo(kRight), 2) << "the select pulse of the hitch";

    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(EvalLua(L, "StubIC.selected()"), "lever");
    EXPECT_EQ(PulsesTo(kRight), 3) << "and of the Click Point again";
    FRAMES(10);
    EXPECT_EQ(PulsesTo(kRight), 3) << "none while the selection stays";
}

TEST_F(VirtualGamepadManualAttachTest, AClickPointToldToSelectNoneShowsNoHoverBlinkInInteractiveControl) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorAndImplement);
    Lua(StubChunk("interactive_control"));
    Lua("StubIC.install('ok'); StubIC.addPoint('lever', -0.37, -0.2, 1.0)");
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), kRearHitch);
    FRAMES(5);
    EXPECT_EQ(EvalLua(L, "tostring(StubIC.blinks.lever)"), "nil") << "Interactive Control's hover follows: the Click Point is not under the pointer";
}

TEST_F(VirtualGamepadManualAttachTest, WithOnlyAnAnalogClickPointInTheConeInteractiveControlActsEveryFrameTheTriggerIsHeldAsBefore) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorAndImplement);
    Lua(StubChunk("interactive_control"));
    Lua("StubIC.install('ok'); StubIC.addPoint('dial', -1.2, -0.2, 1.0, { analog = true })");
    POINT_HAND(kRight, kHandX + 0.8f, kHandY, kHandZ);
    ASSERT_EQ(EvalLua(L, "StubIC.selected()"), "dial");
    ASSERT_EQ(DrawnEnd(), "-1.20 -0.20 1.00");

    headset.SetHandInputs(kRight, Trigger(1.0f));
    FRAMES(6);
    EXPECT_EQ(EvalLua(L, "#StubIC.executed"), "6") << "once per frame while held";
    headset.SetHandInputs(kRight, Trigger(0.0f));
    FRAMES(3);
    EXPECT_EQ(EvalLua(L, "#StubIC.executed"), "6") << "and not after the trigger is let go";
    EXPECT_EQ(Performs(), 0);
}

TEST_F(VirtualGamepadManualAttachTest, WithOnlyAHitchInTheConeItWorksAsInTheFirstTicketWhileAClickPointOutsideItIsLeftAlone) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorAndImplement);
    Lua(StubChunk("interactive_control"));
    Lua("StubIC.install('ok'); StubIC.addPoint('farOff', 3.0, 1.5, 1.0)");
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), kRearHitch);
    PullTrigger(kRight);
    EXPECT_EQ(Performs("joint"), 1);
    EXPECT_EQ(EvalLua(L, "#StubIC.executed"), "0");
}

TEST_F(VirtualGamepadManualAttachTest, InTheCabNoHitchIsOfferedSoTheClickPointKeepsTheRayAndInteractiveControlSwitchesOn) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorAndImplement);
    Lua(StubChunk("interactive_control"));
    Lua("StubIC.install('ok'); StubIC.addPoint('lever', -0.37, -0.2, 1.0)");
    Lua("g_currentMission.controlledVehicle = { getActiveCamera = function() return { isInside = true } end }; StubIC.equip(g_currentMission.controlledVehicle, false)");
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);

    EXPECT_EQ(EvalLua(L, "tostring(#StubIC.stateWrites > 0 and StubIC.stateWrites[1].state)"), "true") << "Interactive Control's auto-on is as before";
    EXPECT_EQ(EvalLua(L, "StubIC.selected()"), "lever");
    EXPECT_EQ(DrawnEnd(), "-0.37 -0.20 1.00");
    PullTrigger(kRight);
    EXPECT_EQ(EvalLua(L, "StubIC.executed[1]"), "lever");
    EXPECT_EQ(Performs(), 0);
}

TEST_F(VirtualGamepadManualAttachTest, EitherOfThemSelectedWinsOverAnAnimatedObjectAndAnObjectObjectGrabCouldPickUp) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorHitchOffCentre);
    Lua(StubChunk("interactive_control"));
    Lua("StubIC.install('ok'); StubIC.addPoint('lever', -0.4, -0.2, 1.5)");
    Lua("_G.door = StubAnimatedObject.door({ name = 'door', x = -0.4, y = -0.2, z = 1.2 }); StubAnimatedObject.enterZone(door)");
    Lua("_G.bale = StubHandTool.looseObject(-0.4, -0.2, 1.3, 0.05, { name = 'bale' })");

    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), "-0.40 -0.20 1.50") << "the Click Point, not the bale or the door the ray meets first";
    PullTrigger(kRight);
    EXPECT_EQ(EvalLua(L, "StubIC.executed[1]"), "lever");
    EXPECT_EQ(Number(L, "#StubAnimatedObject.toggles"), 0);
    ReleaseTrigger(kRight);
    Squeeze(kRight, 1.0f);
    FRAMES(3);
    EXPECT_EQ(PickUps(), 0);
    Squeeze(kRight, 0.0f);
    FRAMES(2);

    POINT_HAND(kRight, kHandX - 0.06f, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), "-0.33 -0.20 2.00") << "the hitch, not the bale or the door";
    PullTrigger(kRight);
    EXPECT_EQ(Performs("joint"), 1);
    EXPECT_EQ(Number(L, "#StubAnimatedObject.toggles"), 0);
    ReleaseTrigger(kRight);
    Squeeze(kRight, 1.0f);
    FRAMES(3);
    EXPECT_EQ(PickUps(), 0);
}

TEST_F(VirtualGamepadManualAttachTest, PullingTheTriggerWithTheRayOnAHitchAttachesTheLinedUpImplementAndASecondPullDetachesIt) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorAndImplement);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), kRearHitch) << "the ray ends on the hitch";
    ASSERT_EQ(Performs(), 0);

    PullTrigger(kRight);
    EXPECT_EQ(Performs("joint"), 1) << "one pull runs Manual Attach's joint attachment once";
    EXPECT_EQ(Attached("plow"), "true") << "and attaches the lined-up Implement";
    ReleaseTrigger(kRight);

    PullTrigger(kRight);
    EXPECT_EQ(Performs("joint"), 2);
    EXPECT_EQ(Attached("plow"), "false") << "the second pull detaches it";
}

TEST_F(VirtualGamepadManualAttachTest, AHitchWithNothingLinedUpAndNothingOnItIsNotSelectedAndThePullIsTheTriggersOwn) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua("_G.tractor = StubManualAttach.tractor({}); _G.plow = StubManualAttach.implement('plow'); StubManualAttach.detectAll()");
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), "none") << "nothing to attach there: no ray";
    PullTrigger(kRight);
    EXPECT_EQ(Performs(), 0) << "and a pull does nothing";
    EXPECT_EQ(Pad().bRightTrigger, 255) << "it is a binding's trigger like any other";
}

TEST_F(VirtualGamepadManualAttachTest, AnImplementNotLinedUpWithTheHitchIsNotAttachable) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorAndImplement);
    Lua("StubManualAttach.misalign(plow)");
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), "none");
    PullTrigger(kRight);
    EXPECT_EQ(Performs(), 0);
}

TEST_F(VirtualGamepadManualAttachTest, AHitchOutsideManualAttachsReachIsNotSelected) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorOutOfReach);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), "none") << "the player still has to walk to the hitch";
    PullTrigger(kRight);
    EXPECT_EQ(Performs(), 0);
    EXPECT_EQ(Pad().bRightTrigger, 255);
}

TEST_F(VirtualGamepadManualAttachTest, TheReachIsManualAttachsOwnConstantNotACopyOfIt) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorOutOfReach);
    Lua("StubManualAttach.Handler.PLAYER_MIN_DISTANCE_SQ = 16");
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), "-0.40 -0.20 3.00");
}

TEST_F(VirtualGamepadManualAttachTest, AVehicleManualAttachsDetectionHasNotFoundOffersNoHitch) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorAndImplement);
    Lua("StubManualAttach.detect()");
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), "none");
    PullTrigger(kRight);
    EXPECT_EQ(Performs(), 0);
}

TEST_F(VirtualGamepadManualAttachTest, AnImplementOfAnotherFarmIsNeverAttachedByPointing) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorAndImplement);
    Lua("plow.farmId = 2");
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), "none") << "Manual Attach would show no prompt for it";
    PullTrigger(kRight);
    EXPECT_EQ(Performs(), 0);
    EXPECT_EQ(Attached("plow"), "false");
}

TEST_F(VirtualGamepadManualAttachTest, WithTwoHitchesInReachThePullWorksTheOneTheRayIsOnWhicheverIsNearer) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kFrontAndRear);
    FRAMES(1);
    ASSERT_EQ(EvalLua(L, "tostring(StubManualAttach.handler.attachable == frontLoader)"), "true") << "Manual Attach's own pick is the nearer, front hitch";

    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), kRearHitch);
    PullTrigger(kRight);
    ASSERT_EQ(Performs("joint"), 1);
    EXPECT_EQ(EvalLua(L, "tostring(StubManualAttach.performs[1].attachable == rearPlow and StubManualAttach.performs[1].jointIndex == 1)"), "true")
        << "the rear hitch, which is not the nearest";
    EXPECT_EQ(Attached("rearPlow"), "true");
    EXPECT_EQ(Attached("frontLoader"), "false");
    ReleaseTrigger(kRight);

    POINT_HAND(kRight, kHandX + 0.8f, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), "-1.20 -0.20 1.00");
    PullTrigger(kRight);
    ASSERT_EQ(Performs("joint"), 2);
    EXPECT_EQ(EvalLua(L, "tostring(StubManualAttach.performs[2].attachable == frontLoader and StubManualAttach.performs[2].jointIndex == 2)"), "true");
    EXPECT_EQ(Attached("frontLoader"), "true");
}

TEST_F(VirtualGamepadManualAttachTest, WithAnImplementOnOneHitchAndAnotherLinedUpAtTheOtherThePullWorksThePointedOne) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kFrontAndRear);
    Lua("StubManualAttach.attach(tractor, rearPlow, 1, 1)");
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    PullTrigger(kRight);
    EXPECT_EQ(EvalLua(L, "tostring(StubManualAttach.performs[1].attachedImplement == rearPlow)"), "true") << "the pointed hitch's Implement is detached";
    EXPECT_EQ(Attached("rearPlow"), "false");
    EXPECT_EQ(Attached("frontLoader"), "false") << "and the other hitch is left alone";
    EXPECT_EQ(Performs(), 1);
}

TEST_F(VirtualGamepadManualAttachTest, TheHitchesOfTwoVehiclesAreWorkedByPointingAtThem) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(R"luau(
        _G.tractor = StubManualAttach.tractor({ name = 'tractor', rear = { -0.4, -0.2, 2.0 }, front = { 5, -0.2, 9 } })
        _G.loader = StubManualAttach.tractor({ name = 'loader', rear = { -1.2, -0.2, 1.0 }, front = { 5, -0.2, 9 } })
        _G.rearPlow = StubManualAttach.implement('rearPlow')
        _G.other = StubManualAttach.implement('other')
        StubManualAttach.lineUp(rearPlow, tractor, 1)
        StubManualAttach.lineUp(other, loader, 1)
        StubManualAttach.detectAll()
    )luau");
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    PullTrigger(kRight);
    EXPECT_EQ(Attached("rearPlow"), "true");
    EXPECT_EQ(Attached("other"), "false") << "the nearer vehicle's hitch is not the one pointed at";
}

TEST_F(VirtualGamepadManualAttachTest, ATrailersOwnHitchWorksTheSameWay) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(R"luau(
        _G.tractor = StubManualAttach.tractor({ rear = { -0.4, -0.2, 6.0 }, front = { 5, -0.2, 9 } })
        _G.trailer = StubManualAttach.trailer('trailer', { -0.4, -0.2, 2.0 })
        _G.second = StubManualAttach.implement('second')
        StubManualAttach.attach(tractor, trailer, 1, 1)
        StubManualAttach.lineUp(second, trailer, 1)
        StubManualAttach.detectAll()
    )luau");
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), kRearHitch);
    PullTrigger(kRight);
    ASSERT_EQ(Performs("joint"), 1);
    EXPECT_EQ(EvalLua(L, "tostring(StubManualAttach.performs[1].attacherVehicle == trailer)"), "true");
    EXPECT_EQ(Attached("second"), "true") << "the trailer tows the next trailer";
}

TEST_F(VirtualGamepadManualAttachTest, ARefusedDetachStillTakesTheRayAndThePullShowsManualAttachsWarning) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorAndImplement);
    Lua("StubManualAttach.attach(tractor, plow, 1, 1); StubManualAttach.raise(plow)");
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), kRearHitch) << "the hitch is pointed at although Manual Attach will refuse";
    PullTrigger(kRight);
    EXPECT_EQ(Performs("joint"), 1);
    EXPECT_EQ(EvalLua(L, "StubManualAttach.warnings[1]"), "info_lower_warning") << "Manual Attach says why";
    EXPECT_EQ(Attached("plow"), "true") << "and detaches nothing";
}

TEST_F(VirtualGamepadManualAttachTest, ADetachRefusedForAConnectedPtoOrHosesShowsTheMatchingWarning) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorAndImplement);
    Lua("StubManualAttach.attach(tractor, plow, 1, 1); plow.ptoConnected = true");
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    PullTrigger(kRight);
    EXPECT_EQ(EvalLua(L, "StubManualAttach.warnings[1]"), "info_detach_pto_warning");
    ReleaseTrigger(kRight);

    Lua("plow.ptoConnected = false; plow.hosesConnected = true");
    PullTrigger(kRight);
    EXPECT_EQ(EvalLua(L, "StubManualAttach.warnings[2]"), "info_detach_hoses_warning");
    EXPECT_EQ(Attached("plow"), "true");
    ReleaseTrigger(kRight);

    Lua("plow.hosesConnected = false");
    PullTrigger(kRight);
    EXPECT_EQ(Attached("plow"), "false") << "with both off it detaches";
    EXPECT_EQ(BlinkingWarnings(), 2);
}

TEST_F(VirtualGamepadManualAttachTest, WhileTheRayIsOnAHitchThePointerHandsTriggerReadsReleasedOnThePadAndTheOtherHandsStillReachesIt) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorAndImplement);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);

    headset.SetHandInputs(kLeft, Trigger(0.5f));
    FRAMES(1);
    EXPECT_EQ(Pad().bLeftTrigger, 128) << "the hand that is not the Pointer Hand keeps its trigger";
    EXPECT_EQ(Performs(), 0) << "and works nothing";
    headset.SetHandInputs(kLeft, Trigger(0.0f));
    FRAMES(1);

    PullTrigger(kRight);
    EXPECT_EQ(Performs("joint"), 1);
    EXPECT_EQ(Pad().bRightTrigger, 0) << "the pull that works the hitch is not also a binding";
    FRAMES(3);
    EXPECT_EQ(Pad().bRightTrigger, 0) << "for as long as the trigger is held";
    EXPECT_EQ(Performs("joint"), 1) << "and it works the hitch once";
    ReleaseTrigger(kRight);
    EXPECT_EQ(Pad().bRightTrigger, 0);
}

TEST_F(VirtualGamepadManualAttachTest, ATriggerHeldWhenTheRayLandsOnAHitchKeepsItsBindingAndWorksNothing) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorAndImplement);
    POINT_HAND(kRight, kHandX, 1.0f, kHandZ);
    PullTrigger(kRight);
    ASSERT_EQ(Pad().bRightTrigger, 255);

    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), kRearHitch);
    FRAMES(3);
    EXPECT_EQ(Pad().bRightTrigger, 255) << "the trigger keeps its binding";
    EXPECT_EQ(Performs(), 0) << "and works nothing";

    ReleaseTrigger(kRight);
    EXPECT_EQ(Performs(), 0);
    PullTrigger(kRight);
    EXPECT_EQ(Performs("joint"), 1) << "pulled afresh it works the hitch";
    EXPECT_EQ(Pad().bRightTrigger, 0) << "and is not a binding";
}

TEST_F(VirtualGamepadManualAttachTest, ATriggerThatWorkedAHitchStaysOffThePadUntilLetGoEvenIfTheRayLeavesTheHitch) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorAndImplement);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    PullTrigger(kRight);
    ASSERT_EQ(Performs("joint"), 1);

    POINT_HAND(kRight, kHandX, 1.0f, kHandZ);
    EXPECT_EQ(Pad().bRightTrigger, 0) << "the pull that worked the hitch does not turn into a binding as the ray moves off";
    ReleaseTrigger(kRight);
    PullTrigger(kRight);
    EXPECT_EQ(Pad().bRightTrigger, 255) << "pulled afresh away from the hitch it is the pad's";
    EXPECT_EQ(Performs(), 1);
}

TEST_F(VirtualGamepadManualAttachTest, WhileTheDeskMouseHasControlTheRayIsNotDrawnOnAHitchAndNothingIsWorked) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorAndImplement);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), kRearHitch);

    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:notePointerMouseMoved()", "=mouseMoved"), 0);
    FRAMES(1);
    EXPECT_EQ(DrawnEnd(), "none") << "the mouse has the pointer: no ray on the hitch";
    PullTrigger(kRight);
    EXPECT_EQ(Performs(), 0);
    EXPECT_EQ(Pad().bRightTrigger, 255) << "and the trigger is a binding's";

    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), kRearHitch);
    FRAMES(2);
    EXPECT_EQ(Performs(), 0) << "a trigger pulled while the mouse had control works nothing once the hand moves";
    EXPECT_EQ(Pad().bRightTrigger, 255) << "it keeps its binding";

    ReleaseTrigger(kRight);
    PullTrigger(kRight);
    EXPECT_EQ(Performs("joint"), 1) << "only a new pull does";
}

TEST_F(VirtualGamepadManualAttachTest, InAMenuNothingIsSelectedAndNothingIsWorked) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorAndImplement);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), kRearHitch);

    ASSERT_EQ(RunLuauChunk(L, "g_gui.visible = true", "=menu"), 0);
    FRAMES(2);
    EXPECT_EQ(DrawnEnd(), "none");
    PullTrigger(kRight);
    EXPECT_EQ(Performs(), 0);
    ReleaseTrigger(kRight);

    ASSERT_EQ(RunLuauChunk(L, "g_gui.visible = false", "=closeMenu"), 0);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), kRearHitch) << "and the hitch works again once the menu closes";
    PullTrigger(kRight);
    EXPECT_EQ(Performs("joint"), 1);
}

TEST_F(VirtualGamepadManualAttachTest, WhileAStereoDialogShowsTheRayIsOnNoHitchAndThePullIsForTheDialog) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorAndImplement);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), kRearHitch);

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
    EXPECT_EQ(Performs(), 0) << "a pull for the dialog works no hitch";
    EXPECT_EQ(Pad().bRightTrigger, 255) << "it reaches the dialog through the pad";

    ReleaseTrigger(kRight);
    ASSERT_EQ(RunLuauChunk(L, "g_gui.visible = false; g_gui.currentDialogName = ''; g_gui.dialogs = {}", "=closeFishDialog"), 0);
    FRAMES(3);
    EXPECT_EQ(DrawnEnd(), kRearHitch) << "the ray works again once it closes";
    PullTrigger(kRight);
    EXPECT_EQ(Performs("joint"), 1);
}

TEST_F(VirtualGamepadManualAttachTest, In2DFloatingWindowModeNothingIsSelectedAndNothingIsWorked) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorAndImplement);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), kRearHitch);

    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:set2DViewActive(true)", "=2d"), 0);
    FRAMES(2);
    ASSERT_EQ(EvalLua(L, "VRCompanion:getIs2DViewActive()"), "true");
    EXPECT_EQ(DrawnEnd(), "none");
    PullTrigger(kRight);
    EXPECT_EQ(Performs(), 0);
    ReleaseTrigger(kRight);

    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:set2DViewActive(false)", "=vr"), 0);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), kRearHitch);
}

TEST_F(VirtualGamepadManualAttachTest, WithMotionControllersOffNothingIsSelectedOrWorkedAndOnAgainTheHitchWorks) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorAndImplement);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), kRearHitch);

    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrMotionControllers', 'off')", "=off"), 0);
    FRAMES(2);
    EXPECT_EQ(DrawnEnd(), "none");
    PullTrigger(kRight);
    FRAMES(2);
    EXPECT_EQ(Performs(), 0);
    ReleaseTrigger(kRight);

    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrMotionControllers', 'on')", "=on"), 0);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), kRearHitch);
    PullTrigger(kRight);
    EXPECT_EQ(Performs("joint"), 1);
}

TEST_F(VirtualGamepadManualAttachTest, InTheCabNoHitchIsOfferedAndManualAttachsOwnCandidatesAreLeftAlone) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorAndImplement);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), kRearHitch);

    Lua("g_currentMission.controlledVehicle = { getActiveCamera = function() return nil end }");
    FRAMES(2);
    EXPECT_EQ(DrawnEnd(), "none") << "Manual Attach's key and auto attach work from the cab, the ray stays with Click Points";
    PullTrigger(kRight);
    EXPECT_EQ(Performs(), 0);
    EXPECT_EQ(Pad().bRightTrigger, 255);
}

TEST_F(VirtualGamepadManualAttachTest, TheToolHandHoldingAHandToolNeverWorksAHitchAndNoHitchIsOfferedWhileItIsHeld) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorAndImplement);
    ASSERT_NO_FATAL_FAILURE(HoldLance(L));
    PICK_UP(kRight, 0.25f, -0.10f, -0.30f);
    FRAMES(1);
    ASSERT_EQ(EvalLua(L, "VRCompanion:isHandHoldingHandTool(1)"), "true") << EvalLua(L, "VRCompanion:getHandToolsDiagnostics()");

    headset.SetHandPointing(kRight, HandAt(kHandX, kHandY, kHandZ));
    FRAMES(2);
    EXPECT_EQ(DrawnEnd(), "none") << "the Tool Hand is no Pointer Hand";
    PullTrigger(kRight);
    EXPECT_EQ(Performs(), 0);
    ReleaseTrigger(kRight);

    POINT_HAND(kLeft, kHandX, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), "none");
    PullTrigger(kLeft);
    EXPECT_EQ(Performs(), 0);
    ReleaseTrigger(kLeft);

    Lua("StubHandTool.drop(lance)");
    POINT_HAND(kLeft, kHandX, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), kRearHitch) << "once the Hand Tool is put away the hitch is offered again";
    PullTrigger(kLeft);
    EXPECT_EQ(Performs("joint"), 1);
}

TEST_F(VirtualGamepadManualAttachTest, ACarriedHeldObjectMeansNoHitchIsOfferedToEitherHand) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorAndImplement);
    Lua("_G.bale = StubHandTool.looseObject(0.4, -0.2, 1.5, 0.05, { name = 'bale' })");
    POINT_HAND(kLeft, kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), kRearHitch);

    POINT_HAND(kRight, -kHandX, kHandY, kHandZ);
    Squeeze(kRight, 1.0f);
    FRAMES(3);
    ASSERT_EQ(PickUps(), 1) << "the right hand carries the bale";

    POINT_HAND(kLeft, kHandX, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), "none") << "Manual Attach lets nobody attach while the hands carry something";
    PullTrigger(kLeft);
    EXPECT_EQ(Performs(), 0);
}

TEST_F(VirtualGamepadManualAttachTest, EitherHandWorksAHitchAsThePointerHand) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorAndImplement);
    POINT_HAND(kLeft, kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), kRearHitch);
    PullTrigger(kLeft);
    EXPECT_EQ(Attached("plow"), "true");
    EXPECT_EQ(Pad().bLeftTrigger, 0);
    ReleaseTrigger(kLeft);

    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    PullTrigger(kRight);
    ReleaseTrigger(kRight);
    ASSERT_EQ(EvalLua(L, "tostring(VRCompanion:getPointerHand())"), "1");
    ASSERT_EQ(DrawnEnd(), kRearHitch);
    PullTrigger(kRight);
    EXPECT_EQ(Attached("plow"), "false");
    EXPECT_EQ(Pad().bRightTrigger, 0);
}

TEST_F(VirtualGamepadManualAttachTest, AClickPointWithinThePointerConeWinsOverAHitch) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorAndImplement);
    Lua(StubChunk("interactive_control"));
    Lua("StubIC.install('ok'); _G.point = StubIC.addPoint('lever', -0.4, -0.2, 1.0)");
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(EvalLua(L, "StubIC.selected()"), "lever");
    EXPECT_EQ(DrawnEnd(), "-0.40 -0.20 1.00") << "the ray ends on the Click Point, not on the hitch behind it";

    PullTrigger(kRight);
    EXPECT_EQ(EvalLua(L, "StubIC.executed[1]"), "lever");
    EXPECT_EQ(Performs(), 0) << "the pull clicks the Click Point and works no hitch";
    ReleaseTrigger(kRight);

    Lua("point.inRange = false");
    FRAMES(3);
    EXPECT_EQ(DrawnEnd(), kRearHitch) << "without the Click Point the hitch is the ray's";
    PullTrigger(kRight);
    EXPECT_EQ(Performs("joint"), 1);
}

TEST_F(VirtualGamepadManualAttachTest, ClickPointsOutsideTheConeDoNotHideAHitchFromTheRay) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorAndImplement);
    Lua(StubChunk("interactive_control"));
    Lua("StubIC.install('ok'); StubIC.addPoint('farOff', 3.0, 1.5, 1.0)");
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(EvalLua(L, "tostring(StubIC.selected())"), "nil");
    EXPECT_EQ(DrawnEnd(), kRearHitch) << "Click Points exist, none is selected: the ray is the hitch's";
    PullTrigger(kRight);
    EXPECT_EQ(Performs("joint"), 1);
    EXPECT_EQ(EvalLua(L, "#StubIC.executed"), "0");
}

TEST_F(VirtualGamepadManualAttachTest, AHitchTheRayIsOnWinsOverAnAnimatedObjectInFrontOfIt) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorAndImplement);
    Lua("_G.door = StubAnimatedObject.door({ name = 'door', x = -0.4, y = -0.2, z = 1.2 }); StubAnimatedObject.enterZone(door)");
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), kRearHitch) << "the hitch, not the door the ray meets first";
    PullTrigger(kRight);
    EXPECT_EQ(Performs("joint"), 1);
    EXPECT_EQ(Number(L, "#StubAnimatedObject.toggles"), 0) << "the pull toggles no door";
    ReleaseTrigger(kRight);

    POINT_HAND(kRight, kHandX, 1.0f, kHandZ);
    Lua("StubManualAttach.detect()");
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), "-0.40 -0.20 1.15") << "with no hitch in reach the door is the ray's";
}

TEST_F(VirtualGamepadManualAttachTest, AHitchTheRayIsOnWinsOverAnObjectObjectGrabCouldPickUp) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorAndImplement);
    Lua("_G.bale = StubHandTool.looseObject(-0.4, -0.2, 1.3, 0.05, { name = 'bale' })");
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), kRearHitch) << "the hitch, not the bale the ray meets first";
    PullTrigger(kRight);
    EXPECT_EQ(Performs("joint"), 1);
    ReleaseTrigger(kRight);

    Squeeze(kRight, 1.0f);
    FRAMES(3);
    EXPECT_EQ(PickUps(), 0) << "and the grip picks up nothing while the ray is on the hitch";
}

TEST_F(VirtualGamepadManualAttachTest, WithTheRayOnNoHitchManualAttachKeepsItsOwnNearestCandidate) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kFrontAndRear);
    POINT_HAND(kRight, kHandX, 1.0f, kHandZ);
    PullTrigger(kRight);
    FRAMES(2);
    EXPECT_EQ(EvalLua(L, "tostring(StubManualAttach.handler.attachable == frontLoader and StubManualAttach.handler.attacherVehicleJointDescIndex == 2)"),
              "true") << "Manual Attach's nearest hitch, untouched";
    EXPECT_EQ(Performs(), 0);

    Lua("StubManualAttach.handler:executeAttachment(StubManualAttach.handler.vehicleJointAttachment)");
    EXPECT_EQ(Attached("frontLoader"), "true");
    EXPECT_EQ(Attached("rearPlow"), "false");
}

TEST_F(VirtualGamepadManualAttachTest, PointingAndPullingLeavesManualAttachItselfAsFoundBesidesTheCandidateItWorks) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorAndImplement);
    NoteManualAttachFunctions();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    PullTrigger(kRight);
    ReleaseTrigger(kRight);
    PullTrigger(kRight);
    ASSERT_EQ(Performs("joint"), 2);
    EXPECT_TRUE(ManualAttachFunctionsAreAsFound()) << "nothing of Manual Attach but its candidate update is wrapped, replaced or added: its bindings and actions are as they were";
}

TEST_F(VirtualGamepadManualAttachTest, OneLightPulseOnThePointerHandAsTheRayLandsOnAHitchAndAFirmerOneForThePullThatWorkedIt) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kFrontAndRear);
    POINT_HAND(kRight, kHandX + 1.6f, kHandY, kHandZ);
    ASSERT_EQ(PulsesTo(kRight), 0) << "nothing under the ray: nothing felt";

    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), kRearHitch);
    EXPECT_EQ(PulsesTo(kRight), 1) << "one pulse as it lands";
    const float light = StrongestTo(headset, kRight);
    EXPECT_GT(light, 0.0f);
    EXPECT_LE(light, 0.3f) << "a light one";
    EXPECT_EQ(PulsesTo(kLeft), 0) << "the other hand feels nothing";
    FRAMES(30);
    EXPECT_EQ(PulsesTo(kRight), 1) << "and none while it stays";

    PullTrigger(kRight);
    ASSERT_EQ(Performs("joint"), 1);
    EXPECT_EQ(PulsesTo(kRight), 2) << "a pull that ran Manual Attach's path gives one more";
    EXPECT_GT(StrongestTo(headset, kRight), light) << "a firmer one";
    FRAMES(3);
    EXPECT_EQ(PulsesTo(kRight), 2) << "and attaching changes nothing about being on the hitch";
    ReleaseTrigger(kRight);

    POINT_HAND(kRight, kHandX + 1.6f, kHandY, kHandZ);
    EXPECT_EQ(PulsesTo(kRight), 2) << "none as it leaves";
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(PulsesTo(kRight), 3) << "one more as it lands again";
}

TEST_F(VirtualGamepadManualAttachTest, LandingOnAnotherHitchPulsesAgainAndARefusedPullStillGivesTheClickPulse) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kFrontAndRear);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(PulsesTo(kRight), 1);
    POINT_HAND(kRight, kHandX + 0.8f, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), "-1.20 -0.20 1.00");
    EXPECT_EQ(PulsesTo(kRight), 2) << "a different hitch";

    Lua("StubManualAttach.attach(tractor, frontLoader, 1, 2); StubManualAttach.raise(frontLoader)");
    PullTrigger(kRight);
    ASSERT_EQ(BlinkingWarnings(), 1) << "Manual Attach refused the detach";
    EXPECT_EQ(PulsesTo(kRight), 3) << "its path ran, so the pull is felt";
}

TEST_F(VirtualGamepadManualAttachTest, ClearingSelectedCandidateImmediatelyAfterActionPreventsOneFrameStaleOverwrite) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorAndImplement);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), kRearHitch);

    PullTrigger(kRight);
    ASSERT_EQ(Attached("plow"), "true");

    Lua("StubManualAttach.tick()");
    EXPECT_EQ(EvalLua(L, "tostring(StubManualAttach.handler.attachedImplement == plow)"), "true");
    EXPECT_EQ(EvalLua(L, "tostring(StubManualAttach.handler.attachable)"), "nil");
    ReleaseTrigger(kRight);

    FRAMES(1);
    PullTrigger(kRight);
    ASSERT_EQ(Attached("plow"), "false");

    Lua("StubManualAttach.tick()");
    EXPECT_EQ(EvalLua(L, "tostring(StubManualAttach.handler.attachedImplement)"), "nil");
    EXPECT_EQ(EvalLua(L, "tostring(StubManualAttach.handler.attachable == plow)"), "true");
}

TEST_F(VirtualGamepadManualAttachTest, DeletedCouplingOrJointNodeDoesNotAbortMotionControllerUpdate) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorAndImplement);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), kRearHitch);

    Lua(R"luau(
        local deadJoint = tractor.spec_attacherJoints.attacherJoints[1].jointTransform
        StubScene.nodes[deadJoint] = nil
        local realLocalToLocal = _G.localToLocal
        _G.localToLocal = function(from, to, x, y, z)
            if from == deadJoint then error("deleted joint node") end
            return realLocalToLocal(from, to, x, y, z)
        end
        local realGetWorldTranslation = _G.getWorldTranslation
        _G.getWorldTranslation = function(node)
            if node == deadJoint then error("deleted joint node") end
            return realGetWorldTranslation(node)
        end
        VRCompanion:updateMotionControllers(16.667)
    )luau");
    EXPECT_EQ(DrawnEnd(), "none");
}

TEST_F(VirtualGamepadManualAttachWrapsTest, ManualAttachNotBeingLoadedTurnsTheSupportOffWithOneWarning) { ExpectTheSupportGivesUpWith("notLoaded"); }
TEST_F(VirtualGamepadManualAttachWrapsTest, NoInstanceTurnsTheSupportOffWithOneWarning) { ExpectTheSupportGivesUpWith("instanceMissing", 900); }
TEST_F(VirtualGamepadManualAttachWrapsTest, NoAttachmentHandlerTurnsTheSupportOffWithOneWarning) { ExpectTheSupportGivesUpWith("handlerMissing", 900); }
TEST_F(VirtualGamepadManualAttachWrapsTest, NoHandlerClassTurnsTheSupportOffWithOneWarning) { ExpectTheSupportGivesUpWith("classMissing"); }
TEST_F(VirtualGamepadManualAttachWrapsTest, ARenamedRangeHelperTurnsTheSupportOffWithOneWarning) { ExpectTheSupportGivesUpWith("rangeHelperMissing"); }
TEST_F(VirtualGamepadManualAttachWrapsTest, AReshapedRangeHelperTurnsTheSupportOffWithOneWarning) { ExpectTheSupportGivesUpWith("rangeHelperReshaped"); }
TEST_F(VirtualGamepadManualAttachWrapsTest, ARenamedValidHelperTurnsTheSupportOffWithOneWarning) { ExpectTheSupportGivesUpWith("validHelperMissing"); }
TEST_F(VirtualGamepadManualAttachWrapsTest, AReshapedValidHelperTurnsTheSupportOffWithOneWarning) { ExpectTheSupportGivesUpWith("validHelperReshaped"); }
TEST_F(VirtualGamepadManualAttachWrapsTest, AMissingReachConstantTurnsTheSupportOffWithOneWarning) { ExpectTheSupportGivesUpWith("constantsMissing"); }
TEST_F(VirtualGamepadManualAttachWrapsTest, ARenamedActionInfoTurnsTheSupportOffWithOneWarning) { ExpectTheSupportGivesUpWith("actionInfoMissing"); }
TEST_F(VirtualGamepadManualAttachWrapsTest, AReshapedActionInfoTurnsTheSupportOffWithOneWarning) { ExpectTheSupportGivesUpWith("actionInfoReshaped"); }
TEST_F(VirtualGamepadManualAttachWrapsTest, ARenamedExecutePathTurnsTheSupportOffWithOneWarning) { ExpectTheSupportGivesUpWith("executeMissing"); }
TEST_F(VirtualGamepadManualAttachWrapsTest, AReshapedExecutePathTurnsTheSupportOffWithOneWarning) { ExpectTheSupportGivesUpWith("executeReshaped"); }
TEST_F(VirtualGamepadManualAttachWrapsTest, ARenamedPerformTurnsTheSupportOffWithOneWarning) { ExpectTheSupportGivesUpWith("performMissing"); }
TEST_F(VirtualGamepadManualAttachWrapsTest, NoListOfDetectedVehiclesTurnsTheSupportOffWithOneWarning) { ExpectTheSupportGivesUpWith("detectedMissing"); }
TEST_F(VirtualGamepadManualAttachWrapsTest, NoCanAttachByHandFlagTurnsTheSupportOffWithOneWarning) { ExpectTheSupportGivesUpWith("flagMissing"); }
TEST_F(VirtualGamepadManualAttachWrapsTest, NoCanAttachByHandFlagOnTheHandlerTurnsTheSupportOffWithOneWarning) { ExpectTheSupportGivesUpWith("handlerFlagMissing"); }
TEST_F(VirtualGamepadManualAttachWrapsTest, ARenamedCandidateUpdateTurnsTheSupportOffWithOneWarning) { ExpectTheSupportGivesUpWith("candidateUpdateMissing"); }
TEST_F(VirtualGamepadManualAttachWrapsTest, AReshapedCandidateUpdateTurnsTheSupportOffWithOneWarning) { ExpectTheSupportGivesUpWith("candidateUpdateReshaped"); }

TEST_F(VirtualGamepadManualAttachWrapsTest, AGameWithoutManualAttachAtAllWarnsOnceAndLeavesTheRestAlone) {
    ASSERT_NO_FATAL_FAILURE(StartWithoutManualAttach());
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    FRAMES(3);
    EXPECT_EQ(Warnings(), 1);
    EXPECT_NE(EvalLua(L, "VRCompanion:getManualAttachDiagnostics()").find("gave up"), std::string::npos);
    EXPECT_EQ(EvalLua(L, "VRCompanion:getPointerHand()"), "1") << "the Pointer Hand itself is unaffected";
}

TEST_F(VirtualGamepadManualAttachWrapsTest, ManualAttachsObjectsInTheGlobalTableAreFoundWhenTheModEnvironmentHasNone) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach("globalFallback"));
    Lua(kTractorAndImplement);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), kRearHitch);
    PullTrigger(kRight);
    EXPECT_EQ(Attached("plow"), "true");
    EXPECT_EQ(Warnings(), 0);
}

TEST_F(VirtualGamepadManualAttachWrapsTest, NoWarningWhileNoMotionControllerIsTrackedOrWhileMotionControllersAreOff) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach("notLoaded"));
    headset.SetHandTracked(kLeft, false);
    headset.SetHandTracked(kRight, false);
    FRAMES(5);
    EXPECT_EQ(Warnings(), 0) << "a player without Motion Controllers is never told about Manual Attach";

    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrMotionControllers', 'off')", "=off"), 0);
    headset.SetHandTracked(kRight, true);
    FRAMES(5);
    EXPECT_EQ(Warnings(), 0) << "with Motion Controllers off the support is never looked at";
}

TEST_F(VirtualGamepadManualAttachWrapsTest, ManualAttachsInstanceAppearingAfterTheFirstTrackedUpdateIsStillFound) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach("instanceMissing"));
    Lua(kTractorAndImplement);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    FRAMES(30);
    EXPECT_EQ(Warnings(), 0) << "half a second is not long enough to give up";
    EXPECT_NE(EvalLua(L, "VRCompanion:getManualAttachDiagnostics()").find("waiting for Manual Attach's objects"), std::string::npos)
        << EvalLua(L, "VRCompanion:getManualAttachDiagnostics()");

    Lua("FS25_manualAttach.g_manualAttach = StubManualAttach.instance");
    FRAMES(2);
    EXPECT_EQ(DrawnEnd(), kRearHitch);
    PullTrigger(kRight);
    EXPECT_EQ(Attached("plow"), "true");
    EXPECT_EQ(Warnings(), 0);
}

TEST_F(VirtualGamepadManualAttachWrapsTest, ManualAttachsHandlerAppearingAfterTheFirstTrackedUpdateIsStillFound) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach("handlerMissing"));
    Lua(kTractorAndImplement);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    FRAMES(30);
    EXPECT_EQ(Warnings(), 0);

    Lua("StubManualAttach.instance.vehicleAttachmentHandler = StubManualAttach.handler");
    FRAMES(2);
    EXPECT_EQ(DrawnEnd(), kRearHitch);
    PullTrigger(kRight);
    EXPECT_EQ(Attached("plow"), "true");
    EXPECT_EQ(Warnings(), 0);
}

TEST_F(VirtualGamepadManualAttachWrapsTest, AnErrorWhileLookingForHitchesIsLoggedOnceNotEveryFrameAndSelectsNothing) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorAndImplement);
    Lua("StubManualAttach.Handler.isVehicleValid = function(vehicle) error('boom') end");
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    FRAMES(5);
    EXPECT_EQ(CountLogLines("Manual Attach support error"), 1) << "logged, and once however many frames it fails";
    EXPECT_NE(CountLogLines("boom"), 0) << "with what went wrong";
    EXPECT_EQ(DrawnEnd(), "none");
    PullTrigger(kRight);
    EXPECT_EQ(Performs(), 0);
    EXPECT_EQ(Warnings(), 0) << "not a reason to give the support up";

    Lua("StubManualAttach.Handler.isVehicleValid = function(vehicle) return true end");
    FRAMES(2);
    EXPECT_EQ(DrawnEnd(), kRearHitch) << "and it works again once the game does";
}

TEST_F(VirtualGamepadManualAttachWrapsTest, UnloadingTheMapLeavesManualAttachExactlyAsFoundAndTheNextMapStartsAgain) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorAndImplement);
    NoteManualAttachFunctions();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    PullTrigger(kRight);
    ASSERT_EQ(Performs("joint"), 1);

    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:deleteMap()", "=deleteMap"), 0);
    EXPECT_TRUE(ManualAttachFunctionsAreAsFound());
    EXPECT_EQ(Warnings(), 0);
    EXPECT_NE(EvalLua(L, "VRCompanion:getManualAttachDiagnostics()").find("not installed yet"), std::string::npos)
        << "the support forgot Manual Attach with the map";
}

TEST_F(VirtualGamepadManualAttachWrapsTest, ThePointerDiagnosticsCarryOneLineForManualAttach) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kFrontAndRear);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_NE(EvalLua(L, "runCommand('vrPointerDiagnostics')").find("Manual Attach support: installed | hitches in reach: 2 | selected: hitch 1 of tractor"),
              std::string::npos) << EvalLua(L, "runCommand('vrPointerDiagnostics')");

    POINT_HAND(kRight, kHandX + 0.8f, kHandY, kHandZ);
    EXPECT_NE(EvalLua(L, "runCommand('vrPointerDiagnostics')").find("hitches in reach: 2 | selected: hitch 2 of tractor"), std::string::npos);

    POINT_HAND(kRight, kHandX, 1.0f, kHandZ);
    EXPECT_NE(EvalLua(L, "runCommand('vrPointerDiagnostics')").find("hitches in reach: 2 | selected: none"), std::string::npos);

    Lua("StubManualAttach.detect()");
    FRAMES(2);
    EXPECT_NE(EvalLua(L, "runCommand('vrPointerDiagnostics')").find("hitches in reach: 0 | selected: none"), std::string::npos);
}

TEST_F(VirtualGamepadManualAttachWrapsTest, ThePointerDiagnosticsSayTheSupportIsWaitingOrGaveUp) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach("constantsMissing"));
    EXPECT_NE(EvalLua(L, "runCommand('vrPointerDiagnostics')").find("Manual Attach support: not installed yet"), std::string::npos);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_NE(EvalLua(L, "runCommand('vrPointerDiagnostics')").find("Manual Attach support: gave up (VehicleAttachmentHandler.PLAYER_MIN_DISTANCE_SQ is missing)"), std::string::npos)
        << "the line says why, as the warning does: " << EvalLua(L, "runCommand('vrPointerDiagnostics')");
}

namespace {
int ExactLogLines(const std::string& line) {
    int count = 0;
    for (const auto& logged : s_capturedLogs) {
        if (logged == line) ++count;
    }
    return count;
}

std::string ManualAttachWarning(const std::string& problem) {
    return "[FS25_VR] [Warning] Manual Attach support disabled: " + problem
        + ". Motion Controllers cannot work Manual Attach's Coupling Points; Manual Attach is unchanged.";
}
}

TEST_F(VirtualGamepadManualAttachWrapsTest, TheWarningSaysHowAHelperOfTheClassIsReshaped) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach("rangeHelperReshaped"));
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    FRAMES(3);
    EXPECT_EQ(ExactLogLines(ManualAttachWarning("VehicleAttachmentHandler.getAttachableInJointRange takes 1 parameters, not "
                                                "(vehicleSystem, vehicle, attacherJoint, maxDistanceSq, maxAngle, isPlayerBased)")), 1);
}

TEST_F(VirtualGamepadManualAttachWrapsTest, TheWarningSaysTheCandidateUpdateIsMissing) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach("candidateUpdateMissing"));
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    FRAMES(3);
    EXPECT_EQ(ExactLogLines(ManualAttachWarning("VehicleAttachmentHandler.updateCandidates is missing")), 1);
}

TEST_F(VirtualGamepadManualAttachWrapsTest, TheWarningSaysHowTheHandlersExecutePathIsReshaped) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach("executeReshaped"));
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    FRAMES(3);
    EXPECT_EQ(ExactLogLines(ManualAttachWarning("the attachment handler.executeAttachment takes 1 parameters, not (handler, attachment)")), 1);
}

TEST_F(VirtualGamepadManualAttachWrapsTest, TheWarningSaysManualAttachIsNotLoaded) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach("notLoaded"));
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    FRAMES(3);
    EXPECT_EQ(ExactLogLines(ManualAttachWarning("the mod FS25_manualAttach is not loaded")), 1);
}

TEST_F(VirtualGamepadManualAttachTest, PullingTheTriggerWithTheRayOnThePtoStubConnectsThePtoAndASecondPullDisconnectsIt) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorWithAttachedImplement);
    POINT_HAND(kRight, kHandX, kPtoHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), kRearPtoStub) << "the ray ends on the vehicle's PTO stub";
    ASSERT_EQ(Performs(), 0);

    PullTrigger(kRight);
    EXPECT_EQ(Performs("pto"), 1) << "one pull runs Manual Attach's PTO attachment once";
    EXPECT_EQ(PtoConnected("plow"), "true");
    ReleaseTrigger(kRight);

    PullTrigger(kRight);
    EXPECT_EQ(Performs("pto"), 2);
    EXPECT_EQ(PtoConnected("plow"), "false") << "the second pull disconnects it";
}

TEST_F(VirtualGamepadManualAttachTest, PullingTheTriggerWithTheRayOnAHoseCouplerConnectsAllTheHosesAndASecondPullDisconnectsThem) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorWithAttachedImplement);
    POINT_HAND(kRight, kHoseHandX, kHoseHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), kRearHoseCoupler) << "the ray ends on the vehicle's hose coupler";

    PullTrigger(kRight);
    EXPECT_EQ(Performs("hoses"), 1) << "one pull runs Manual Attach's hoses attachment once";
    EXPECT_EQ(HosesConnected("plow"), "true");
    ReleaseTrigger(kRight);

    PullTrigger(kRight);
    EXPECT_EQ(Performs("hoses"), 2);
    EXPECT_EQ(HosesConnected("plow"), "false") << "the second pull disconnects them";
}

TEST_F(VirtualGamepadManualAttachTest, ThePtoStubIsOfferedOnlyWhileTheImplementOnTheHitchHasAPto) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorWithAttachedImplement);
    Lua("plow.hasPto = false");
    POINT_HAND(kRight, kHandX, kPtoHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), "none") << "an Implement with no PTO: no ray on the PTO stub";
    PullTrigger(kRight);
    EXPECT_EQ(Performs(), 0);
    EXPECT_EQ(Pad().bRightTrigger, 255) << "and the trigger is a binding's";
    ReleaseTrigger(kRight);

    Lua("plow.hasPto = true");
    POINT_HAND(kRight, kHandX, kPtoHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), kRearPtoStub);
}

TEST_F(VirtualGamepadManualAttachTest, TheHoseCouplersAreOfferedOnlyWhileTheImplementOnTheHitchHasHoses) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorWithAttachedImplement);
    Lua("plow.hasHoses = false");
    POINT_HAND(kRight, kHoseHandX, kHoseHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), "none") << "an Implement with no hoses: no ray on a hose coupler";
    POINT_HAND(kRight, kCustomHoseHandX, kHoseHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), "none") << "a custom hose target included";
    PullTrigger(kRight);
    EXPECT_EQ(Performs(), 0);
    ReleaseTrigger(kRight);

    POINT_HAND(kRight, kHandX, kPtoHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), kRearPtoStub) << "its PTO is still offered";

    Lua("plow.hasHoses = true");
    POINT_HAND(kRight, kHoseHandX, kHoseHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), kRearHoseCoupler);
}

TEST_F(VirtualGamepadManualAttachTest, WithNothingAttachedAtTheHitchNeitherThePtoStubNorTheHoseCouplersAreOffered) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorAndImplement);
    Lua("plow.hasPto, plow.hasHoses = true, true");
    POINT_HAND(kRight, kHandX, kPtoHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), "none");
    POINT_HAND(kRight, kHoseHandX, kHoseHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), "none");
    PullTrigger(kRight);
    EXPECT_EQ(Performs(), 0);
    ReleaseTrigger(kRight);

    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), kRearHitch) << "only the hitch, which attaches it";
    PullTrigger(kRight);
    ASSERT_EQ(Performs("joint"), 1);
    ReleaseTrigger(kRight);
    POINT_HAND(kRight, kHandX, kPtoHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), kRearPtoStub) << "and once it is on the hitch, its PTO stub too";
}

TEST_F(VirtualGamepadManualAttachTest, APassThroughPtoOutputWithNoNodeOfItsOwnGivesNoPtoCouplingPointAndManualAttachsKeyStillConnectsIt) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(R"luau(
        _G.trailer = StubManualAttach.trailer('trailer', { -0.4, -0.2, 2.0 }, { passThroughPto = true })
        _G.baler = StubManualAttach.implement('baler', { hasPto = true })
        StubManualAttach.lineUp(baler, trailer, 1)
        StubManualAttach.attach(trailer, baler, 1, 1)
        StubManualAttach.detect(trailer)
    )luau");
    POINT_HAND(kRight, kHandX, kPtoHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), "none") << "no PTO stub to point at";
    PullTrigger(kRight);
    EXPECT_EQ(Performs(), 0) << "a pull there works nothing";
    ReleaseTrigger(kRight);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), kRearHitch) << "the hitch is still a Coupling Point";

    Lua("StubManualAttach.handler:executeAttachment(StubManualAttach.handler.powerTakeOffAttachment)");
    EXPECT_EQ(PtoConnected("baler"), "true") << "Manual Attach's own key connects it";
}

TEST_F(VirtualGamepadManualAttachTest, WithTheHitchThePtoStubAndAHoseCouplerAllWithinTheConeTheOneNearestTheCentreOfTheRayIsSelectedAndWorked) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorWithAttachedImplement);
    Lua("VRCompanion.pointerConeDegrees = 25");

    POINT_HAND(kRight, kHandX, 0.1f, kHandZ);
    EXPECT_EQ(DrawnEnd(), kRearPtoStub);
    PullTrigger(kRight);
    EXPECT_EQ(Performs(), 1);
    EXPECT_EQ(Performs("pto"), 1) << "the PTO stub is worked, not the hitch or the hoses";
    ReleaseTrigger(kRight);

    POINT_HAND(kRight, 0.1f, -0.1f, kHandZ);
    EXPECT_EQ(DrawnEnd(), kRearHoseCoupler);
    PullTrigger(kRight);
    EXPECT_EQ(Performs(), 2);
    EXPECT_EQ(Performs("hoses"), 1) << "the hose coupler is worked";
    ReleaseTrigger(kRight);

    POINT_HAND(kRight, kHandX, -0.15f, kHandZ);
    EXPECT_EQ(DrawnEnd(), kRearHitch);
    PullTrigger(kRight);
    EXPECT_EQ(Performs(), 3);
    EXPECT_EQ(Performs("joint"), 1) << "the hitch is worked";
}

TEST_F(VirtualGamepadManualAttachTest, EachPullRunsExactlyOneOfManualAttachsPathsAndNeverAlsoTheOthers) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorWithAttachedImplement);
    Lua(R"luau(
        function _G.pathsRun()
            local kinds = {}
            for _, perform in ipairs(StubManualAttach.performs) do table.insert(kinds, perform.kind) end
            return table.concat(kinds, ",")
        end
    )luau");

    POINT_HAND(kRight, kHandX, kPtoHandY, kHandZ);
    PullTrigger(kRight);
    ASSERT_EQ(EvalLua(L, "pathsRun()"), "pto") << "the PTO stub touches neither the hoses nor the hitch";
    ReleaseTrigger(kRight);
    POINT_HAND(kRight, kHoseHandX, kHoseHandY, kHandZ);
    PullTrigger(kRight);
    EXPECT_EQ(EvalLua(L, "pathsRun()"), "pto,hoses") << "a hose coupler touches neither the PTO nor the hitch";
    ReleaseTrigger(kRight);
    POINT_HAND(kRight, kCustomHoseHandX, kHoseHandY, kHandZ);
    PullTrigger(kRight);
    EXPECT_EQ(EvalLua(L, "pathsRun()"), "pto,hoses,hoses");
    ReleaseTrigger(kRight);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    PullTrigger(kRight);
    EXPECT_EQ(EvalLua(L, "pathsRun()"), "pto,hoses,hoses,joint") << "the hitch touches neither the PTO nor the hoses";
    EXPECT_EQ(PtoConnected("plow"), "true") << "the PTO and the hoses stay as the earlier pulls left them";
    EXPECT_EQ(HosesConnected("plow"), "false");
    EXPECT_EQ(Attached("plow"), "true") << "and the detach was refused, with Manual Attach's own warning, as the PTO is on";
    EXPECT_EQ(BlinkingWarnings(), 1);
}

TEST_F(VirtualGamepadManualAttachPtoHosesWrapsTest, ARenamedPtoActionInfoTurnsTheSupportOffWithOneWarning) { ExpectTheSupportGivesUpWith("ptoActionInfoMissing"); }
TEST_F(VirtualGamepadManualAttachPtoHosesWrapsTest, AReshapedPtoActionInfoTurnsTheSupportOffWithOneWarning) { ExpectTheSupportGivesUpWith("ptoActionInfoReshaped"); }
TEST_F(VirtualGamepadManualAttachPtoHosesWrapsTest, ARenamedPtoPerformTurnsTheSupportOffWithOneWarning) { ExpectTheSupportGivesUpWith("ptoPerformMissing"); }
TEST_F(VirtualGamepadManualAttachPtoHosesWrapsTest, ARenamedHoseActionInfoTurnsTheSupportOffWithOneWarning) { ExpectTheSupportGivesUpWith("hoseActionInfoMissing"); }
TEST_F(VirtualGamepadManualAttachPtoHosesWrapsTest, AReshapedHoseActionInfoTurnsTheSupportOffWithOneWarning) { ExpectTheSupportGivesUpWith("hoseActionInfoReshaped"); }
TEST_F(VirtualGamepadManualAttachPtoHosesWrapsTest, ARenamedHosePerformTurnsTheSupportOffWithOneWarning) { ExpectTheSupportGivesUpWith("hosePerformMissing"); }
TEST_F(VirtualGamepadManualAttachPtoHosesWrapsTest, AGamePtoOutputLookupThatIsGoneTurnsTheSupportOffWithOneWarning) { ExpectTheSupportGivesUpWith("ptoLookupReshaped"); }
TEST_F(VirtualGamepadManualAttachPtoHosesWrapsTest, AGameHoseTargetListThatIsGoneTurnsTheSupportOffWithOneWarning) { ExpectTheSupportGivesUpWith("hoseTargetsReshaped"); }

TEST_F(VirtualGamepadManualAttachPtoHosesWrapsTest, AVehicleWithNoPtoOutputsOrHoseTargetsAtAllIsNoReleaseProblem) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(R"luau(
        _G.trailer = StubManualAttach.trailer('trailer', { -0.4, -0.2, 2.0 })
        _G.baler = StubManualAttach.implement('baler', { hasPto = true, hasHoses = true })
        StubManualAttach.lineUp(baler, trailer, 1)
        StubManualAttach.attach(trailer, baler, 1, 1)
        StubManualAttach.detect(trailer)
    )luau");
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    FRAMES(3);
    EXPECT_EQ(DrawnEnd(), kRearHitch) << "the hitch is a Coupling Point; its vehicle simply has no PTO stub or hose coupler";
    EXPECT_EQ(Warnings(), 0);
}

TEST_F(VirtualGamepadManualAttachTest, AClickPointAndThePtoStubBothInTheConeTheNearerTheRaysCentreWinsEitherWayRoundAndTheOtherSelectsNothing) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorWithAttachedImplement);
    Lua(StubChunk("interactive_control"));
    Lua("StubIC.install('ok'); StubIC.addPoint('lever', -0.37, 0.2, 1.0)");
    POINT_HAND(kRight, kHandX, kPtoHandY, kHandZ);

    EXPECT_EQ(DrawnEnd(), kRearPtoStub) << "the PTO stub is nearer the centre";
    EXPECT_EQ(EvalLua(L, "tostring(StubIC.selected())"), "nil") << "the Click Point is not clickable";
    PullTrigger(kRight);
    EXPECT_EQ(Performs("pto"), 1);
    EXPECT_EQ(EvalLua(L, "#StubIC.executed"), "0");
    ReleaseTrigger(kRight);

    POINT_HAND(kRight, kHandX - 0.06f, kPtoHandY, kHandZ);
    EXPECT_EQ(EvalLua(L, "StubIC.selected()"), "lever");
    EXPECT_EQ(DrawnEnd(), "-0.37 0.20 1.00");
    PullTrigger(kRight);
    EXPECT_EQ(EvalLua(L, "StubIC.executed[1]"), "lever");
    EXPECT_EQ(Performs("pto"), 1) << "the PTO stub works nothing then";
}

TEST_F(VirtualGamepadManualAttachTest, ThePointerDiagnosticsNameWhichOfTheThreeCouplingPointsIsSelected) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorWithAttachedImplement);
    auto diagnostics = [&]() { return EvalLua(L, "runCommand('vrPointerDiagnostics')"); };

    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_NE(diagnostics().find("hitches in reach: 1 | selected: hitch 1 of tractor"), std::string::npos) << diagnostics();
    EXPECT_EQ(diagnostics().find("selected: hitch 1 of tractor ("), std::string::npos) << "no second name for the hitch: " << diagnostics();
    POINT_HAND(kRight, kHandX, kPtoHandY, kHandZ);
    EXPECT_NE(diagnostics().find("selected: PTO stub of hitch 1 of tractor"), std::string::npos) << diagnostics();
    POINT_HAND(kRight, kHoseHandX, kHoseHandY, kHandZ);
    EXPECT_NE(diagnostics().find("selected: hose coupler of hitch 1 of tractor"), std::string::npos) << diagnostics();
    POINT_HAND(kRight, kHandX, 1.0f, kHandZ);
    EXPECT_NE(diagnostics().find("selected: none"), std::string::npos) << diagnostics();
}

TEST_F(VirtualGamepadManualAttachTest, MovingFromOneOfAHitchsCouplingPointsToAnotherPulsesAgainButMovingBetweenItsHoseCouplersDoesNot) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorWithAttachedImplement);
    POINT_HAND(kRight, kHandX, kPtoHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), kRearPtoStub);
    EXPECT_EQ(PulsesTo(kRight), 1) << "one light pulse as the ray lands on the PTO stub";
    FRAMES(10);
    EXPECT_EQ(PulsesTo(kRight), 1) << "and none while it stays";

    POINT_HAND(kRight, kHoseHandX, kHoseHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), kRearHoseCoupler);
    EXPECT_EQ(PulsesTo(kRight), 2) << "another as it moves onto the hose couplers of the same hitch";

    POINT_HAND(kRight, kCustomHoseHandX, kHoseHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), kRearCustomHoseCoupler);
    EXPECT_EQ(PulsesTo(kRight), 2) << "the hose couplers are one Coupling Point: none between them";

    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), kRearHitch);
    EXPECT_EQ(PulsesTo(kRight), 3) << "one more on the hitch";
}

TEST_F(VirtualGamepadManualAttachTest, ThePullThatRanManualAttachsPtoOrHosePathGivesTheFirmerPulse) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorWithAttachedImplement);
    POINT_HAND(kRight, kHandX, kPtoHandY, kHandZ);
    ASSERT_EQ(PulsesTo(kRight), 1);
    PullTrigger(kRight);
    ASSERT_EQ(Performs("pto"), 1);
    EXPECT_EQ(PulsesTo(kRight), 2) << "the pull that connected the PTO is felt";
    FRAMES(3);
    EXPECT_EQ(PulsesTo(kRight), 2) << "once";
    ReleaseTrigger(kRight);

    POINT_HAND(kRight, kHoseHandX, kHoseHandY, kHandZ);
    ASSERT_EQ(PulsesTo(kRight), 3);
    PullTrigger(kRight);
    ASSERT_EQ(Performs("hoses"), 1);
    EXPECT_EQ(PulsesTo(kRight), 4) << "and the one that connected the hoses";
    EXPECT_EQ(PulsesTo(kLeft), 0) << "the other hand feels nothing";
}

TEST_F(VirtualGamepadManualAttachTest, WhileTheRayIsOnThePtoStubOrAHoseCouplerThePointerHandsTriggerReadsReleasedOnThePad) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorWithAttachedImplement);
    POINT_HAND(kRight, kHandX, kPtoHandY, kHandZ);
    PullTrigger(kRight);
    ASSERT_EQ(Performs("pto"), 1);
    EXPECT_EQ(Pad().bRightTrigger, 0) << "the pull that works the PTO stub is not also a binding";
    FRAMES(3);
    EXPECT_EQ(Pad().bRightTrigger, 0);
    EXPECT_EQ(Performs(), 1) << "and it works it once";
    ReleaseTrigger(kRight);

    POINT_HAND(kRight, kHoseHandX, kHoseHandY, kHandZ);
    PullTrigger(kRight);
    ASSERT_EQ(Performs("hoses"), 1);
    EXPECT_EQ(Pad().bRightTrigger, 0) << "likewise for a hose coupler";
    POINT_HAND(kRight, kHandX, 1.0f, kHandZ);
    EXPECT_EQ(Pad().bRightTrigger, 0) << "and stays off the pad until let go, even if the ray leaves the coupler";
    ReleaseTrigger(kRight);
    PullTrigger(kRight);
    EXPECT_EQ(Pad().bRightTrigger, 255) << "pulled afresh away from every Coupling Point it is the pad's";
    EXPECT_EQ(Performs(), 2);
}

TEST_F(VirtualGamepadManualAttachTest, ATriggerHeldWhenTheRayLandsOnThePtoStubKeepsItsBindingAndWorksNothing) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorWithAttachedImplement);
    POINT_HAND(kRight, kHandX, 1.0f, kHandZ);
    PullTrigger(kRight);
    ASSERT_EQ(Pad().bRightTrigger, 255);

    POINT_HAND(kRight, kHandX, kPtoHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), kRearPtoStub);
    FRAMES(3);
    EXPECT_EQ(Pad().bRightTrigger, 255) << "the trigger keeps its binding";
    EXPECT_EQ(Performs(), 0) << "and works nothing";
    ReleaseTrigger(kRight);
    PullTrigger(kRight);
    EXPECT_EQ(Performs("pto"), 1) << "pulled afresh it works the PTO stub";
}

TEST_F(VirtualGamepadManualAttachTest, ThePtoStubAndTheHoseCouplersFollowTheDeskMouseAMenuAndTheMotionControllerSwitchLikeTheHitch) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorWithAttachedImplement);
    POINT_HAND(kRight, kHandX, kPtoHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), kRearPtoStub);

    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:notePointerMouseMoved()", "=mouseMoved"), 0);
    FRAMES(1);
    EXPECT_EQ(DrawnEnd(), "none") << "the Desk Mouse has the pointer";
    PullTrigger(kRight);
    EXPECT_EQ(Performs(), 0);
    POINT_HAND(kRight, kHandX, kPtoHandY, kHandZ);
    FRAMES(2);
    EXPECT_EQ(Performs(), 0) << "a pull that began under the mouse works nothing once the hand moves";
    ReleaseTrigger(kRight);

    ASSERT_EQ(RunLuauChunk(L, "g_gui.visible = true", "=menu"), 0);
    FRAMES(2);
    EXPECT_EQ(DrawnEnd(), "none");
    PullTrigger(kRight);
    EXPECT_EQ(Performs(), 0);
    ReleaseTrigger(kRight);
    ASSERT_EQ(RunLuauChunk(L, "g_gui.visible = false", "=closeMenu"), 0);

    POINT_HAND(kRight, kHoseHandX, kHoseHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), kRearHoseCoupler);
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrMotionControllers', 'off')", "=off"), 0);
    FRAMES(2);
    EXPECT_EQ(DrawnEnd(), "none");
    PullTrigger(kRight);
    EXPECT_EQ(Performs(), 0);
    ReleaseTrigger(kRight);
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrMotionControllers', 'on')", "=on"), 0);

    POINT_HAND(kRight, kHoseHandX, kHoseHandY, kHandZ);
    PullTrigger(kRight);
    EXPECT_EQ(Performs("hoses"), 1) << "back to normal, it works";
}

TEST_F(VirtualGamepadManualAttachTest, ACustomHoseTargetIsAHoseCouplerToo) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kTractorWithAttachedImplement);
    POINT_HAND(kRight, kCustomHoseHandX, kHoseHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), kRearCustomHoseCoupler);

    PullTrigger(kRight);
    EXPECT_EQ(Performs("hoses"), 1) << "the same path as any other coupler: all the hoses";
    EXPECT_EQ(HosesConnected("plow"), "true");
}

TEST_F(VirtualGamepadManualAttachPromptsTest, WithTwoHitchesInReachThePromptsAndContextBoxDescribeTheHitchTheRayIsOnNotTheNearestOne) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kFrontAndRear);
    Lua("StubManualAttach.attach(tractor, rearPlow, 1, 1)");
    FRAMES(1);
    ASSERT_EQ(Prompt("joint"), "Attach") << "with the ray on neither, Manual Attach's own nearest candidate, the front hitch";
    ASSERT_EQ(ContextBox(), "frontLoader");

    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), kRearHitch);
    FRAMES(1);
    EXPECT_EQ(Prompt("joint"), "Detach") << "the ray is on the rear hitch: its Implement is on it";
    EXPECT_EQ(ContextBox(), "rearPlow") << "and the context box names it";
}

TEST_F(VirtualGamepadManualAttachPromptsTest, MovingTheRayFromOneHitchToAnotherChangesThePromptsToTheNewHitchsAndBackToo) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kFrontAndRear);
    Lua("StubManualAttach.attach(tractor, rearPlow, 1, 1)");

    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    FRAMES(1);
    ASSERT_EQ(Prompt("joint"), "Detach");
    ASSERT_EQ(ContextBox(), "rearPlow");

    POINT_HAND(kRight, kHandX + 0.8f, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), "-1.20 -0.20 1.00");
    FRAMES(1);
    EXPECT_EQ(Prompt("joint"), "Attach") << "the front hitch has an Implement lined up";
    EXPECT_EQ(ContextBox(), "frontLoader");

    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    FRAMES(1);
    EXPECT_EQ(Prompt("joint"), "Detach");
    EXPECT_EQ(ContextBox(), "rearPlow");
}

TEST_F(VirtualGamepadManualAttachPromptsTest, ManualAttachsOwnKeysActOnTheImplementOfTheHitchTheRayIsOn) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kFrontAndRear);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), kRearHitch);
    FRAMES(1);

    Lua("StubManualAttach.pressKey('joint')");
    EXPECT_EQ(Attached("rearPlow"), "true") << "the attach key works the pointed hitch, not Manual Attach's nearest one";
    EXPECT_EQ(Attached("frontLoader"), "false");

    FRAMES(2);
    Lua("StubManualAttach.pressKey('pto')");
    Lua("StubManualAttach.pressKey('hoses')");
    EXPECT_EQ(Performs("pto"), 1);
    EXPECT_EQ(Performs("hoses"), 1);
    EXPECT_EQ(EvalLua(L, "tostring(StubManualAttach.performs[#StubManualAttach.performs].attachedImplement == rearPlow"
                         " and StubManualAttach.performs[#StubManualAttach.performs - 1].attachedImplement == rearPlow)"), "true");
}

TEST_F(VirtualGamepadManualAttachPromptsTest, WithTheRayOnNoHitchManualAttachsPromptsAndKeysAreItsOwnNearestCandidates) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kFrontAndRear);
    Lua("StubManualAttach.attach(tractor, rearPlow, 1, 1)");
    POINT_HAND(kRight, kHandX, 1.0f, kHandZ);
    ASSERT_EQ(DrawnEnd(), "none");
    FRAMES(2);
    EXPECT_EQ(Prompt("joint"), "Attach");
    EXPECT_EQ(ContextBox(), "frontLoader") << "the nearest, front hitch";
    Lua("StubManualAttach.pressKey('joint')");
    EXPECT_EQ(Attached("frontLoader"), "true");
}

TEST_F(VirtualGamepadManualAttachPromptsTest, WhileTheDeskMouseHasControlOrAMenuIsOpenThePromptsAreManualAttachsOwnNearestCandidatesAgain) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kFrontAndRear);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    FRAMES(1);
    ASSERT_EQ(ContextBox(), "rearPlow");

    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:notePointerMouseMoved()", "=mouseMoved"), 0);
    FRAMES(2);
    EXPECT_EQ(ContextBox(), "frontLoader") << "the mouse has the pointer: Manual Attach's nearest";

    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    FRAMES(1);
    ASSERT_EQ(ContextBox(), "rearPlow");
    ASSERT_EQ(RunLuauChunk(L, "g_gui.visible = true", "=menu"), 0);
    FRAMES(2);
    EXPECT_EQ(ContextBox(), "frontLoader") << "in a menu";
}

TEST_F(VirtualGamepadManualAttachPromptsTest, WithMotionControllersOffThePromptsAreManualAttachsOwnNearestCandidates) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kFrontAndRear);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    FRAMES(1);
    ASSERT_EQ(ContextBox(), "rearPlow");

    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrMotionControllers', 'off')", "=off"), 0);
    FRAMES(2);
    EXPECT_EQ(ContextBox(), "frontLoader");
}

TEST_F(VirtualGamepadManualAttachPromptsTest, UnloadingTheMapHandsTheCandidateUpdateBackAsFound) {
    ASSERT_NO_FATAL_FAILURE(StartWithManualAttach());
    Lua(kFrontAndRear);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    FRAMES(1);
    ASSERT_FALSE(CandidateUpdateIsAsFound()) << "while the support is in use the candidate update is wrapped";

    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:deleteMap()", "=deleteMap"), 0);
    EXPECT_TRUE(CandidateUpdateIsAsFound());
    FRAMES(2);
    EXPECT_EQ(ContextBox(), "frontLoader") << "and Manual Attach picks its nearest again";
}

