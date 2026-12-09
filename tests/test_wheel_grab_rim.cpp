#include "wheel_grab_test_support.h"
#include <string>

namespace {

using namespace wheel_grab_test;

void StartMod(lua_State* L, fs25vr::VRBridge& bridge, const std::string& scene = SteerableCab()) {
    StartOptions options;
    options.consoleStubs = false;
    options.noPullAway = true;
    ASSERT_NO_FATAL_FAILURE(StartWheelGrabMod(L, bridge, scene, options));
}

std::string CabWith(const std::string& options) { return SteerableCab(options); }

std::string Diagnostics(lua_State* L) { return EvalLua(L, "VRCompanion:getWheelGrabDiagnostics()"); }

}

#define HOLDS_AT(radius, lift) \
    [&]() { \
        GRAB(kRight, RimPoint(L, (radius), 0.5, (lift))); \
        const bool held_ = EvalLua(L, "tostring(VRCompanion:isHandHoldingSteeringWheel(1))") == "true"; \
        headset.SetHandInputs(kRight, Grip(0.0f)); \
        FRAMES(2); \
        return held_; \
    }()

#define START_CAB(options) \
    FakeTrackedHeadset headset; \
    fs25vr::VRBridge bridge(headset.manager, nullptr); \
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, CabWith(options))); \
    SetGameTime(10000)

#define EXPECT_THE_DEFAULT_RING(reasonText) \
    do { \
        EXPECT_TRUE(HOLDS_AT(0.24, 0.0)) << "a hand at the default ring's outer edge takes hold"; \
        EXPECT_TRUE(HOLDS_AT(0.18, 0.14)) << "and one at its edge in the plane"; \
        EXPECT_FALSE(HOLDS_AT(0.40, 0.0)) << "a hand beyond the default ring does not"; \
        EXPECT_FALSE(HOLDS_AT(0.04, 0.0)) << "a hand on the hub does not"; \
        const std::string report_ = Diagnostics(L); \
        EXPECT_NE(report_.find("default ring"), std::string::npos) << report_; \
        EXPECT_NE(report_.find(reasonText), std::string::npos) << report_; \
    } while (0)

TEST_F(CompanionModTest, OnASmallSteeringWheelAHandOnItsVisibleRimTakesHoldButOneWhereTheFixedRingEndedDoesNot) {
    START_CAB("bounds = 'small'");

    EXPECT_TRUE(HOLDS_AT(0.09, 0.0)) << "a hand on the small rim";
    EXPECT_FALSE(HOLDS_AT(0.24, 0.0)) << "a hand where the fixed ring's outer edge was, well outside the small rim";
    EXPECT_FALSE(HOLDS_AT(kRimRadius, 0.0)) << "a hand where a normal rim would be";
}

TEST_F(CompanionModTest, OnALargeSteeringWheelAHandOnItsRimBeyondTwentyFiveCentimetresTakesHold) {
    START_CAB("bounds = 'large'");

    EXPECT_TRUE(HOLDS_AT(0.30, 0.0)) << "a hand on the large rim";
    EXPECT_TRUE(HOLDS_AT(0.36, 0.0)) << "and one a little outside it, as an imprecise hand is";
    EXPECT_FALSE(HOLDS_AT(0.55, 0.0)) << "but not one well beyond it";
}

#define HUB_TEST(Name, size) \
    TEST_F(CompanionModTest, Name) { \
        START_CAB("bounds = '" size "'"); \
        EXPECT_FALSE(HOLDS_AT(0.04, 0.0)) << "a hand on the hub"; \
        EXPECT_FALSE(HOLDS_AT(0.0, 0.0)) << "a hand on the axis"; \
    }

HUB_TEST(ARestingHandOnTheHubOfASmallSteeringWheelNeverTakesHold, "small")
HUB_TEST(ARestingHandOnTheHubOfANormalSteeringWheelNeverTakesHold, "normal")
HUB_TEST(ARestingHandOnTheHubOfALargeSteeringWheelNeverTakesHold, "large")

TEST_F(CompanionModTest, TheAxialBandIsCentredOnTheMeasuredRimPlaneNotOnTheNodesOwnPlane) {
    START_CAB("bounds = { size = 'normal', plane = 0.12 }");

    EXPECT_TRUE(HOLDS_AT(0.18, 0.12)) << "a hand on the rim plane, 12 cm from the node's origin plane";
    EXPECT_FALSE(HOLDS_AT(0.18, -0.12)) << "a hand the same distance from the node's plane on the other side";
    EXPECT_TRUE(HOLDS_AT(0.18, 0.24)) << "within the band's thickness of the rim plane";
}

TEST_F(CompanionModTest, TheRimIsMeasuredFromAChildShapeWhenTheNodeItselfIsNoShape) {
    START_CAB("bounds = { size = 'large', plane = 0.12, onChild = true }");

    EXPECT_TRUE(HOLDS_AT(0.30, 0.12)) << "a hand on the large rim plane";
    EXPECT_FALSE(HOLDS_AT(0.30, -0.12)) << "and not the other side of the node's origin";
}

TEST_F(CompanionModTest, AMissingBoundingSphereMeasuringFunctionLeavesTheDefaultRing) {
    START_CAB("");
    EXPECT_THE_DEFAULT_RING("the engine offers no measuring function");
}

TEST_F(CompanionModTest, ASteeringWheelWithoutAnyShapeFallsBackToTheDefaultRing) {
    START_CAB("bounds = 'missing'");
    EXPECT_THE_DEFAULT_RING("no shape");
}

TEST_F(CompanionModTest, DegenerateBoundsFallBackToTheDefaultRing) {
    START_CAB("bounds = 'degenerate'");
    EXPECT_THE_DEFAULT_RING("degenerate");
}

TEST_F(CompanionModTest, AMeasuringFunctionThatRaisesFallsBackToTheDefaultRing) {
    START_CAB("bounds = { size = 'normal', raises = true }");
    EXPECT_THE_DEFAULT_RING("raised");
}

TEST_F(CompanionModTest, ARimRadiusBeyondTheSaneLimitsFallsBackToTheDefaultRing) {
    START_CAB("bounds = { radius = 0.60 }");
    EXPECT_THE_DEFAULT_RING("outside the limits");
}

TEST_F(CompanionModTest, ARimRadiusBelowTheSaneLimitsFallsBackToTheDefaultRing) {
    START_CAB("bounds = { radius = 0.04 }");
    EXPECT_THE_DEFAULT_RING("outside the limits");
}

TEST_F(CompanionModTest, ARimPlaneFarFromTheNodeFallsBackToTheDefaultRing) {
    START_CAB("bounds = { size = 'normal', plane = 0.50 }");
    EXPECT_THE_DEFAULT_RING("outside the limits");
}

TEST_F(CompanionModTest, ASphereCentreFarOffTheAxisFallsBackToTheDefaultRing) {
    START_CAB("bounds = { size = 'normal', centreX = 0.15 }");
    EXPECT_THE_DEFAULT_RING("off the axis");
}

TEST_F(CompanionModTest, ASphereCentreFarOffTheAxisOfAChildShapeFallsBackToTheDefaultRing) {
    START_CAB("bounds = { size = 'normal', centreX = 0.15, onChild = true }");
    EXPECT_THE_DEFAULT_RING("off the axis");
}

TEST_F(CompanionModTest, ASphereCentreSlightlyOffTheAxisIsStillMeasured) {
    START_CAB("bounds = { size = 'normal', centreX = 0.05 }");

    const std::string report = Diagnostics(L);

    EXPECT_NE(report.find("rim measured"), std::string::npos) << report;
    EXPECT_NE(report.find("radius 0.20 m"), std::string::npos) << report;
}

TEST_F(CompanionModTest, ASteeringWheelNodeTheEngineNoLongerKnowsIsReportedAsTheSteeringWheel) {
    START_CAB("bounds = 'normal'");
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        local wheelNode = StubSteer.wheelNode(cab.vehicle)
        _G.entityExists = function(node) return node ~= wheelNode end
    )luau", "=forgetWheelNode"), 0);
    FRAMES(2);

    const std::string report = Diagnostics(L);

    EXPECT_NE(report.find("default ring (the Steering Wheel node does not exist)"), std::string::npos) << report;
    EXPECT_EQ(report.find("the wheel node"), std::string::npos) << report;
}

TEST_F(CompanionModTest, ASteeringWheelNodeIsMeasuredOnceHoweverOftenItIsGrabbed) {
    START_CAB("bounds = 'normal'");

    for (int grab = 0; grab < 3; ++grab) {
        EXPECT_TRUE(HOLDS_AT(kRimRadius, 0.0));
        FRAMES(10);
    }
    Diagnostics(L);
    Diagnostics(L);

    EXPECT_EQ(Number(L, "StubSteer.sphereQueries[StubSteer.wheelNode(cab.vehicle)]"), 1.0) << "the node's sphere was asked for once";
}

TEST_F(CompanionModTest, ATurnedSeatsOwnSteeringWheelIsMeasuredOnItsOwn) {
    START_CAB("turnedSeat = true, turnedSeatWheel = true, bounds = 'small', turnedSeatBounds = 'large'");

    EXPECT_TRUE(HOLDS_AT(0.30, 0.0)) << "the turned seat's large Steering Wheel is the one measured";
    EXPECT_FALSE(HOLDS_AT(0.09, 0.0)) << "not the small one of the seat facing forward";
    ASSERT_EQ(RunLuauChunk(L, "cab.vehicle.spec_reverseDriving.isReverseDriving = false", "=turnTheSeat"), 0);
    FRAMES(3);
    EXPECT_TRUE(HOLDS_AT(0.09, 0.0)) << "facing forward, the small Steering Wheel is measured when it becomes the active one";
    EXPECT_FALSE(HOLDS_AT(0.30, 0.0));
    EXPECT_EQ(Number(L, "(function() local n = 0; for _, count in pairs(StubSteer.sphereQueries) do n = n + count end; return n end)()"),
              2.0) << "one query for each Steering Wheel";
}

TEST_F(CompanionModTest, TheMeasurementIsForgottenWhenTheMapUnloadsSoTheNextMapMeasuresAgain) {
    START_CAB("bounds = 'normal'");
    EXPECT_TRUE(HOLDS_AT(kRimRadius, 0.0));
    EXPECT_EQ(Number(L, "StubSteer.sphereQueries[StubSteer.wheelNode(cab.vehicle)]"), 1.0);

    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:deleteMap(); VRCompanion:loadMap('y')", "=reloadMap"), 0);
    FRAMES(3);
    EXPECT_TRUE(HOLDS_AT(kRimRadius, 0.0));

    EXPECT_EQ(Number(L, "StubSteer.sphereQueries[StubSteer.wheelNode(cab.vehicle)]"), 2.0) << "the node was measured again";
}

TEST_F(CompanionModTest, VrWheelGrabDiagnosticsReportsTheMeasuredRimRadiusAndAxialOffset) {
    START_CAB("bounds = { size = 'normal', plane = 0.12 }");
    FRAMES(2);

    const std::string report = Diagnostics(L);

    EXPECT_NE(report.find("rim measured"), std::string::npos) << report;
    EXPECT_NE(report.find("radius 0.20 m"), std::string::npos) << report;
    EXPECT_NE(report.find("axial offset 0.12 m"), std::string::npos) << report;
}

TEST_F(CompanionModTest, EverySqueezeIsLoggedAgainstTheActiveRingNotTheDefaultOne) {
    START_CAB("bounds = 'small'");

    GRAB(kRight, RimPoint(L, 0.24, 0.5));
    headset.SetHandInputs(kRight, Grip(0.0f));
    FRAMES(2);
    EXPECT_EQ(CountLogLines("Steering Wheel not taken: 0.09 m from the ring"), 1) << "the miss is measured from the small ring's outer edge";

    GRAB(kRight, RimPoint(L, 0.09, 0.5));
    EXPECT_EQ(CountLogLines("Wheel Grab: right grip squeezed, Steering Wheel taken"), 1);
}

TEST_F(CompanionModTest, TheGrabDistanceCabControlsComparesAgainstIsMeasuredFromTheActiveRing) {
    START_CAB("bounds = 'large'");

    BRING_HAND(kRight, RimPoint(L, 0.30, 0.5));

    EXPECT_NE(EvalLua(L, "tostring((VRCompanion:getSteeringWheelGrabDistance(1)))"), "nil") << "a hand on the large rim is in range";
}
