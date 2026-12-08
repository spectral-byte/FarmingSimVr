#include "cab_joystick_test_support.h"
#include <string>

namespace {

using namespace cab_joystick_test;

constexpr int kArm = 1;
constexpr int kBucket = 2;

void StartMod(lua_State* L, fs25vr::VRBridge& bridge, const std::string& scene = LoaderCab()) {
    ASSERT_NO_FATAL_FAILURE(StartCabControlsMod(L, bridge, scene));
}

}

#define EXPECT_THE_ARM_FOLLOWS_THE_HAND(label) \
    do { \
        CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0)); \
        CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 10.0)); \
        EXPECT_NEAR(LastValueTo(L, "loader", kArm), 0.5, 0.02) << label; \
        CAB_LET_GO(kRight); \
    } while (0)

TEST_F(CompanionModTest, ACabJoystickIsFoundFromADashboardInAnyOfTheListsTheGameKeepsThemIn) {
    for (const char* list : { "critical", "tick", "byType", "group" }) {
        s_capturedLogs.clear();
        lua_close(L);
        L = luaL_newstate();
        luaL_openlibs(L);
        lua_pushcclosure(L, &MockPrint, "print", 0);
        lua_setglobal(L, "print");
        FakeTrackedHeadset headset;
        fs25vr::VRBridge bridge(headset.manager, nullptr);
        ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, LoaderCab(std::string("list = '") + list + "'")));
        SetGameTime(10000);
        EXPECT_THE_ARM_FOLLOWS_THE_HAND(list);
    }
}

TEST_F(CompanionModTest, ADashboardNamingItsAttacherJointByNodeFindsTheImplementThatOwnsTheTool) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, LoaderCab("byNode = true")));
    SetGameTime(10000);
    EXPECT_THE_ARM_FOLLOWS_THE_HAND("by node");
    EXPECT_GT(CallsTo(L, "loader", kArm), 0);
}

TEST_F(CompanionModTest, ADashboardWithNoAttacherJointBelongsToTheControlledVehicleItself) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, LoaderCab("noLoader = true, noDashboards = true")));
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        StubCyl.addTool(cab.vehicle, { axis = "AXIS_CRANE_ARM" })
        StubCyl.addDashboard(cab.vehicle, { node = armStick, axis = "AXIS_CRANE_ARM", rotAxis = 1, minRot = -0.35, maxRot = 0.35 })
    )luau", "=craneOnTheVehicle"), 0);
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 10.0));
    EXPECT_NEAR(LastValueTo(L, "cab.vehicle", 1), 0.5, 0.02);
    EXPECT_EQ(EvalLua(L, "StubCyl.callsTo(cab.vehicle, 1)[1].action"), "AXIS_CRANE_ARM");
}

TEST_F(CompanionModTest, DashboardsOfAnyOtherValueTypeAreNotCabJoysticks) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        armDashboard.valueType.fullName = "motorized.rpm"
        toolDashboard.valueType.fullName = "cylindered.something"
    )luau", "=otherValueTypes"), 0);
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 10.0));
    EXPECT_FALSE(Holds(L, kRight));
    EXPECT_EQ(CallCount(L), 0);
    EXPECT_EQ(EvalLua(L, "select(2, VRCompanion:isCabControlsAvailable())"), "the vehicle has no Cab Joysticks");
}

TEST_F(CompanionModTest, ANodeWithTwoDashboardsIsOneJoystickAndForwardAndBackDrivesTheDashboardTiltingAboutX) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        StubCyl.addDashboard(cab.vehicle, { node = armStick, axis = "AXIS_FRONTLOADER_TOOL", rotAxis = 3,
            minRot = -0.35, maxRot = 0.35, jointIndex = 1 })
    )luau", "=sideToSideDashboard"), 0);
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 10.0));
    EXPECT_NEAR(LastValueTo(L, "loader", kArm), 0.5, 0.02);
    EXPECT_EQ(CallsTo(L, "loader", kBucket), 0) << "the side-to-side axis is another ticket's";
}

TEST_F(CompanionModTest, OfSeveralDashboardsOnTheSameNodeAndAxisTheOneWhoseAttacherJointHoldsAnImplementIsTheOneThatCounts) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        local decoy = { valueType = { fullName = "cylindered.movingTool" }, axis = "AXIS_FRONTLOADER_ARM", node = armStick,
            rotAxis = 1, minRot = -0.35, maxRot = 0.35, attacherJointIndices = { 2 }, groups = {} }
        table.insert(cab.vehicle.spec_dashboard.criticalDashboards, 1, decoy)
    )luau", "=decoyBeforeTheRealOne"), 0);
    SetGameTime(10000);
    EXPECT_THE_ARM_FOLLOWS_THE_HAND("the dashboard with an implement");
}

TEST_F(CompanionModTest, ADashboardWhoseAttacherJointHoldsNoImplementIsNoJoystickToGrab) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, LoaderCab("noLoader = true")));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    EXPECT_FALSE(Holds(L, kRight));
    EXPECT_EQ(CallCount(L), 0);
}

TEST_F(CompanionModTest, DetachingTheImplementWhileTheJoystickIsHeldEndsTheHoldAndSendsNothingToTheToolThatLeft) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 10.0));
    ASSERT_GT(LastValueTo(L, "loader", kArm), 0.4);
    const int callsWhileHeld = CallCount(L);

    ASSERT_EQ(RunLuauChunk(L, "StubCyl.detach(cab.vehicle, loader)", "=detach"), 0);
    CAB_FRAMES(1);
    EXPECT_FALSE(Holds(L, kRight));
    EXPECT_EQ(CallCount(L), callsWhileHeld);
    const int calls = CallCount(L);
    CAB_FRAMES(10);
    EXPECT_EQ(CallCount(L), calls) << "nothing is sent to the implement that left";
}

TEST_F(CompanionModTest, AToolOutsideTheCurrentControlGroupCannotBeGrabbedAndSwitchingGroupWhileHeldLetsGo) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    ASSERT_EQ(RunLuauChunk(L, "loader.spec_cylindered.movingTools[1].controlGroupIndex = 2", "=otherGroup"), 0);
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    EXPECT_FALSE(Holds(L, kRight)) << "the arm is in control group 2, the current one is 1";
    CAB_LET_GO(kRight);

    ASSERT_EQ(RunLuauChunk(L, "cab.vehicle.spec_cylindered.currentControlGroupIndex = 2; loader.spec_cylindered.currentControlGroupIndex = 2", "=switch"), 0);
    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    ASSERT_TRUE(Holds(L, kRight));
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 10.0));

    ASSERT_EQ(RunLuauChunk(L, "loader.spec_cylindered.currentControlGroupIndex = 1", "=switchBack"), 0);
    CAB_FRAMES(1);
    EXPECT_FALSE(Holds(L, kRight));
    EXPECT_EQ(LastValueTo(L, "loader", kArm), 0.0);
}

TEST_F(CompanionModTest, AToolThatOnlyMovesThroughEasyArmControlRespondsOnlyWhileTheSettingIsOn) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    ASSERT_EQ(RunLuauChunk(L, "loader.spec_cylindered.movingTools[1].isEasyControlTarget = true", "=easyTarget"), 0);
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    EXPECT_FALSE(Holds(L, kRight)) << "without Easy Arm Control the tool does not move by itself";
    CAB_LET_GO(kRight);

    ASSERT_EQ(RunLuauChunk(L, "g_gameSettings.values.easyArmControl = true", "=easyArmOn"), 0);
    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    EXPECT_TRUE(Holds(L, kRight));
    CAB_LET_GO(kRight);

    ASSERT_EQ(RunLuauChunk(L, "loader.spec_cylindered.movingTools[1].easyArmControlActive = false", "=dependantOff"), 0);
    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    EXPECT_FALSE(Holds(L, kRight)) << "Easy Arm Control left this tool out";
}

TEST_F(CompanionModTest, APoweredToolOfAVehicleThatIsNotRunningIsNotGrabbedAndAnUnpoweredOneIs) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    ASSERT_EQ(RunLuauChunk(L, "loader.stubPowered = false", "=motorOff"), 0);
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    EXPECT_FALSE(Holds(L, kRight));
    CAB_LET_GO(kRight);

    ASSERT_EQ(RunLuauChunk(L, "loader.spec_cylindered.movingTools[1].requiresPower = false", "=noPowerNeeded"), 0);
    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    EXPECT_TRUE(Holds(L, kRight));
}

TEST_F(CompanionModTest, AToolTheGameHasSwitchedOffCannotBeGrabbed) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    ASSERT_EQ(RunLuauChunk(L, "loader.spec_cylindered.movingTools[1].isActive = false", "=toolInactive"), 0);
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    EXPECT_FALSE(Holds(L, kRight));
}
