#include "wheel_grab_test_support.h"
#include <cmath>
#include <string>

namespace {

using namespace wheel_grab_test;

constexpr const char* kVirtualHandStubs = R"luau(
    function _G.handPosition(which)
        local node = StubModel.hands()[which]
        if node == nil then return nil end
        return StubScene.worldPosition(node)
    end
)luau";

void StartMod(lua_State* L, fs25vr::VRBridge& bridge, const std::string& gain, const std::string& scene = SteerableCab()) {
    StartOptions options;
    options.modelLoading = true;
    options.extraStubs = kVirtualHandStubs;
    ASSERT_NO_FATAL_FAILURE(StartWheelGrabMod(L, bridge, scene, options));
    ASSERT_EQ(RunLuauChunk(L, "VRCompanion.wheelGrabGain = " + gain, "=setGain"), 0);
}

Point HandDrawnAt(lua_State* L) {
    return { Number(L, "select(1, handPosition('right'))"), Number(L, "select(2, handPosition('right'))"),
             Number(L, "select(3, handPosition('right'))") };
}

double Distance(const Point& a, const Point& b) {
    return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z));
}

bool Holding(lua_State* L) { return EvalLua(L, "tostring(VRCompanion:isHandHoldingSteeringWheel(1))") == "true"; }

double PullAway(lua_State* L) { return Number(L, "VRCompanion.WHEEL_GRAB_PULL_AWAY_DISTANCE"); }

}

#define START(gain) \
    FakeTrackedHeadset headset; \
    fs25vr::VRBridge bridge(headset.manager, nullptr); \
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, (gain))); \
    SetGameTime(10000)

#define TURN_ALONG_THE_RIM(from, to) \
    do { \
        const double sign_ = ((to) >= (from)) ? 1.0 : -1.0; \
        for (double angle_ = (from); sign_ * ((to) - angle_) > 1e-9; ) { \
            angle_ += sign_ * 0.1; \
            TURN_HAND_TO(kRight, angle_); \
        } \
        FRAMES(40); \
    } while (0)

#define TURNED_FAR_ALONG_THE_RIM(handTurn) \
    do { \
        GRAB(kRight, RimPoint(L, kRimRadius, 0.5)); \
        ASSERT_TRUE(Holding(L)); \
        TURN_ALONG_THE_RIM(0.5, 0.5 + (handTurn)); \
        ASSERT_GT(Distance(HandDrawnAt(L), RimPoint(L, kRimRadius, 0.5 + (handTurn))), PullAway(L)) \
            << "the pin is further than the pull-away distance from the real hand"; \
    } while (0)

TEST_F(CompanionModTest, AtGainTwoAHandTurnedFarAlongTheRimKeepsHoldingAndSteeringKeepsArriving) {
    START("2.0");

    TURNED_FAR_ALONG_THE_RIM(2.5);

    EXPECT_TRUE(Holding(L)) << "the scaled lead is not a pull-away";
    EXPECT_NEAR(WheelAngle(L), 5.0, 0.05) << "the Steering Wheel turned twice as far as the hand, all of the way";
    const double callsBefore = Number(L, "#StubSteer.calls");
    TURN_ALONG_THE_RIM(3.0, 3.3);
    EXPECT_GT(Number(L, "#StubSteer.calls"), callsBefore);
    EXPECT_NEAR(WheelAngle(L), 5.6, 0.05) << "and the hand still steers";
}

TEST_F(CompanionModTest, AtGainHalfAHandTurnedFarAlongTheRimKeepsHoldingAndSteeringKeepsArriving) {
    START("0.5");

    TURNED_FAR_ALONG_THE_RIM(5.0);

    EXPECT_TRUE(Holding(L)) << "the lag behind the hand is not a pull-away";
    EXPECT_NEAR(WheelAngle(L), 2.5, 0.05);
    const double callsBefore = Number(L, "#StubSteer.calls");
    TURN_ALONG_THE_RIM(5.5, 5.9);
    EXPECT_GT(Number(L, "#StubSteer.calls"), callsBefore);
    EXPECT_NEAR(WheelAngle(L), 2.7, 0.05);
}

TEST_F(CompanionModTest, AtGainTwoAHandPulledAThirdOfAMetreOffTheRimAfterTurningLetsGoRadially) {
    START("2.0");
    TURNED_FAR_ALONG_THE_RIM(2.5);

    headset.SetHandPose(kRight, HandAtWorld(RimPoint(L, kRimRadius + 1.1 * PullAway(L), 3.0)));
    FRAMES(2);
    EXPECT_FALSE(Holding(L));
    const double calls = Number(L, "#StubSteer.calls");
    FRAMES(5);
    EXPECT_EQ(Number(L, "#StubSteer.calls"), calls) << "nothing steers the vehicle any more";
}

TEST_F(CompanionModTest, AtGainTwoAHandPulledAThirdOfAMetreOffTheRimPlaneAfterTurningLetsGo) {
    START("2.0");
    TURNED_FAR_ALONG_THE_RIM(2.5);

    headset.SetHandPose(kRight, HandAtWorld(RimPoint(L, kRimRadius, 3.0, 1.1 * PullAway(L))));
    FRAMES(2);
    EXPECT_FALSE(Holding(L));
}

TEST_F(CompanionModTest, AtGainTwoAHandNotQuiteThirtyCentimetresOffTheRimAfterTurningStillHolds) {
    START("2.0");
    TURNED_FAR_ALONG_THE_RIM(2.5);

    headset.SetHandPose(kRight, HandAtWorld(RimPoint(L, kRimRadius + 0.8 * PullAway(L), 3.0)));
    FRAMES(3);
    EXPECT_TRUE(Holding(L));
    headset.SetHandPose(kRight, HandAtWorld(RimPoint(L, kRimRadius, 3.0, 0.8 * PullAway(L))));
    FRAMES(3);
    EXPECT_TRUE(Holding(L));
}

TEST_F(CompanionModTest, AtGainHalfAHandPulledAThirdOfAMetreOffTheRimAfterTurningLetsGoRadiallyOrAcrossThePlane) {
    START("0.5");
    TURNED_FAR_ALONG_THE_RIM(5.0);

    headset.SetHandPose(kRight, HandAtWorld(RimPoint(L, kRimRadius, 5.5, 1.1 * PullAway(L))));
    FRAMES(2);
    EXPECT_FALSE(Holding(L)) << "across the plane";

    headset.SetHandInputs(kRight, Grip(0.0f));
    FRAMES(2);
    GRAB(kRight, RimPoint(L, kRimRadius, 5.5));
    ASSERT_TRUE(Holding(L));
    headset.SetHandPose(kRight, HandAtWorld(RimPoint(L, kRimRadius + 1.1 * PullAway(L), 5.5)));
    FRAMES(2);
    EXPECT_FALSE(Holding(L)) << "radially";
}

TEST_F(CompanionModTest, AtGainTwoTheVirtualHandIsDrawnAtItsPinCarriedThroughTheSteeringWheelsActualRotationWhileTurning) {
    START("2.0");

    GRAB(kRight, RimPoint(L, kRimRadius, 0.5));
    for (int step = 1; step <= 10; ++step) {
        TURN_HAND_TO(kRight, 0.5 + 0.1 * step);
        EXPECT_LT(Distance(HandDrawnAt(L), RimPoint(L, kRimRadius, 0.5 + WheelAngle(L))), 1e-3)
            << "on the rim where it grabbed, turned by what the Steering Wheel has turned so far (step " << step << ")";
    }
    FRAMES(30);
    EXPECT_NEAR(WheelAngle(L), 2.0, 0.03);
    EXPECT_LT(Distance(HandDrawnAt(L), RimPoint(L, kRimRadius, 0.5 + 2.0)), 1e-3);
    EXPECT_GT(Distance(HandDrawnAt(L), RimPoint(L, kRimRadius, 1.5)), 0.05) << "ahead of the real hand";
}

TEST_F(CompanionModTest, AtGainTwoPullAwayUsesTheMeasuredRimOfALargeSteeringWheelNotTheDefaultRing) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, "2.0", SteerableCab("bounds = 'large'")));
    SetGameTime(10000);

    GRAB(kRight, RimPoint(L, 0.30, 0.5));
    ASSERT_TRUE(Holding(L));
    TURN_ALONG_THE_RIM(0.5, 1.0);
    headset.SetHandPose(kRight, HandAtWorld(RimPoint(L, 0.33 + 0.8 * PullAway(L), 1.0)));
    FRAMES(3);
    EXPECT_TRUE(Holding(L)) << "80% of the pull-away distance outside the measured rim, which is far outside the default ring";

    headset.SetHandPose(kRight, HandAtWorld(RimPoint(L, 0.33 + 1.1 * PullAway(L), 1.0)));
    FRAMES(2);
    EXPECT_FALSE(Holding(L));
}

TEST_F(CompanionModTest, AtGainTwoPullAwayUsesTheDefaultRingWhenTheSteeringWheelIsNotMeasured) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, "2.0", SteerableCab("bounds = 'missing'")));
    SetGameTime(10000);

    GRAB(kRight, RimPoint(L, 0.20, 0.5));
    ASSERT_TRUE(Holding(L));
    headset.SetHandPose(kRight, HandAtWorld(RimPoint(L, 0.175 + 0.8 * PullAway(L), 0.5)));
    FRAMES(3);
    EXPECT_TRUE(Holding(L));
    headset.SetHandPose(kRight, HandAtWorld(RimPoint(L, 0.175 + 1.1 * PullAway(L), 0.5)));
    FRAMES(2);
    EXPECT_FALSE(Holding(L));
}

TEST_F(CompanionModTest, AtGainTwoTheDiagnosticsReportHowFarTheHoldingHandIsFromTheRim) {
    START("2.0");

    GRAB(kRight, RimPoint(L, kRimRadius, 0.5));
    headset.SetHandPose(kRight, HandAtWorld(RimPoint(L, kRimRadius + 0.12, 0.5)));
    FRAMES(2);

    const std::string report = EvalLua(L, "runCommand('vrWheelGrabDiagnostics')");
    EXPECT_NE(report.find("0.12 m from the rim"), std::string::npos) << report;
    EXPECT_EQ(report.find("from its pinned point"), std::string::npos) << report;
    EXPECT_GE(CountLogLines("0.12 m from the rim"), 1) << "also in the game log";
}
