#include "cab_joystick_skid_steer_support.h"
#include <string>

namespace {

using namespace cab_joystick_test;

const char* const kLoaderAtJoint1 = R"luau(
    loader = StubCyl.addImplement(cab.vehicle, { jointIndex = 1, tools = {
        { axis = "AXIS_FRONTLOADER_ARM" }, { axis = "AXIS_FRONTLOADER_TOOL" } } })
)luau";

const char* const kBucketAtJoint1 = R"luau(
    bucket = StubCyl.addImplement(cab.vehicle, { jointIndex = 1, tools = {} })
)luau";

double DrawnValue(lua_State* L, const std::string& owner, int tool, double smoothedMove, const std::string& dashboard = "armDashboard") {
    return Number(L, "(function() " + owner + ".spec_cylindered.movingTools[" + std::to_string(tool) + "].smoothedMove = " +
                         std::to_string(smoothedMove) + "; return (" + dashboard + ".valueType:getValue(" + dashboard + ")) end)()");
}

}

TEST_F(CompanionModTest, TheLoaderStickOfAVehicleWhoseJointHoldsNothingIsDrawnFromItsOwnMovingToolsInsteadOfStayingAtRest) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartSkidSteerMod(L, bridge, "hands = 'none'"));
    SetGameTime(10000);
    CAB_FRAMES(2);

    EXPECT_NEAR(DrawnValue(L, "cab.vehicle", 1, 0.5), 0.75, 1e-6) << "the arm stick follows the vehicle's own arm";
    EXPECT_NEAR(DrawnValue(L, "cab.vehicle", 1, -1.0), 0.0, 1e-6);
    EXPECT_NEAR(DrawnValue(L, "cab.vehicle", 2, 1.0, "toolDashboard"), 1.0, 1e-6) << "and the bucket axis follows the bucket tool";
}

TEST_F(CompanionModTest, WithCabControlsOffTheGameDrawsTheLoaderStickAtRestAsBeforeAndSwitchingThemOnDrawsItFromTheOwnTools) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartSkidSteerMod(L, bridge, "hands = 'none'"));
    SetGameTime(10000);
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrCabControls', 'off')", "=off"), 0);
    CAB_FRAMES(2);
    EXPECT_NEAR(DrawnValue(L, "cab.vehicle", 1, 0.5), 0.5, 1e-6);

    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrCabControls', 'on')", "=on"), 0);
    CAB_FRAMES(2);
    EXPECT_NEAR(DrawnValue(L, "cab.vehicle", 1, 0.5), 0.75, 1e-6);
}

TEST_F(CompanionModTest, AnImplementAtTheNamedJointThatHasTheAxisIsStillWhatTheStickShows) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartSkidSteerMod(L, bridge, "hands = 'none'"));
    ASSERT_EQ(RunLuauChunk(L, kLoaderAtJoint1, "=loader"), 0);
    SetGameTime(10000);
    CAB_FRAMES(2);

    ASSERT_EQ(RunLuauChunk(L, "cab.vehicle.spec_cylindered.movingTools[1].smoothedMove = -1", "=own"), 0);
    EXPECT_NEAR(DrawnValue(L, "loader", 1, 1.0), 1.0, 1e-6) << "the attached loader's arm, not the vehicle's";
}

TEST_F(CompanionModTest, AnImplementWithNoMovingToolAtTheNamedJointLeavesTheStickToTheVehiclesOwnTools) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartSkidSteerMod(L, bridge, "hands = 'none'"));
    ASSERT_EQ(RunLuauChunk(L, kBucketAtJoint1, "=bucket"), 0);
    SetGameTime(10000);
    CAB_FRAMES(2);

    EXPECT_NEAR(DrawnValue(L, "cab.vehicle", 1, 0.5), 0.75, 1e-6);
}

TEST_F(CompanionModTest, AToolOutsideTheSelectedControlGroupIsNotDrawnAndTheGameKeepsItsRestValue) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartSkidSteerMod(L, bridge, "hands = 'none'"));
    SetGameTime(10000);
    CAB_FRAMES(2);
    ASSERT_EQ(RunLuauChunk(L, "cab.vehicle.spec_cylindered.movingTools[1].controlGroupIndex = 2", "=group"), 0);

    EXPECT_NEAR(DrawnValue(L, "cab.vehicle", 1, 0.5), 0.5, 1e-6);
}

TEST_F(CompanionModTest, AVehicleLoadedAfterCabControlsGetsTheSameStickDrawingWithoutAnythingEnteringIt) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartSkidSteerMod(L, bridge, "hands = 'none'"));
    SetGameTime(10000);
    CAB_FRAMES(2);
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        other = StubCyl.equip({}, { parent = cab.parent })
        StubCyl.addTool(other, { axis = "AXIS_FRONTLOADER_ARM" })
        otherDashboard = StubCyl.addDashboard(other, { node = stick, axis = "AXIS_FRONTLOADER_ARM", rotAxis = 1,
            minRot = math.rad(-15), maxRot = math.rad(15), jointIndex = 1 })
    )luau", "=loadedLater"), 0);

    EXPECT_NEAR(DrawnValue(L, "other", 1, 0.5, "otherDashboard"), 0.75, 1e-6);
}

TEST_F(CompanionModTest, TheLoaderStickTheGameDrawsMovesWithTheHandOnTheVehiclesOwnArm) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartSkidSteerMod(L, bridge, "hands = 'none'"));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "stick", 0.0));
    ASSERT_TRUE(Holds(L, kRight));
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "stick", 12.0));
    CAB_FRAMES(40);
    EXPECT_GT(Number(L, "(armDashboard.valueType:getValue(armDashboard))"), 0.7) << "the stick the game draws leans toward the hand";
}
