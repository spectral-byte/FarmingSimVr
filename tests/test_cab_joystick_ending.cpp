#include "cab_joystick_test_support.h"
#include <functional>
#include <string>
#include <vector>

namespace {

using namespace cab_joystick_test;

constexpr int kArm = 1;
constexpr int kTool = 2;

std::string LoaderCabAndAnotherVehicle() {
    return LoaderCab() +
           "_G.otherVehicle = StubCyl.equip({ getActiveCamera = function() return cab.cam end }, { parent = cab.parent })\n";
}

void StartMod(lua_State* L, fs25vr::VRBridge& bridge, const std::string& scene = LoaderCabAndAnotherVehicle()) {
    ASSERT_NO_FATAL_FAILURE(StartCabControlsMod(L, bridge, scene));
}

void FreshState(lua_State*& L) {
    s_capturedLogs.clear();
    lua_close(L);
    L = luaL_newstate();
    luaL_openlibs(L);
    lua_pushcclosure(L, &MockPrint, "print", 0);
    lua_setglobal(L, "print");
}

struct Situation {
    const char* name;
    const char* beginCode;
    const char* endCode;
    const char* reason;
    bool neutralIsSent;
    bool handStaysTracked = true;
    bool trackingLoss = false;
};

std::vector<Situation> Situations() {
    return {
        { "the implement that owns the moving tool is detached",
          "StubCyl.detach(cab.vehicle, loader)",
          "table.insert(cab.vehicle.spec_attacherJoints.attachedImplements, { object = loader, jointDescIndex = 1 })",
          "the implement that owns the moving tool was detached", false },
        { "the control group is switched",
          "loader.spec_cylindered.movingTools[1].controlGroupIndex = 2",
          "loader.spec_cylindered.movingTools[1].controlGroupIndex = 0",
          "the control group was switched or Easy Arm Control was toggled", true },
        { "Easy Arm Control is toggled",
          "loader.spec_cylindered.movingTools[1].easyArmControlActive = false; g_gameSettings.values.easyArmControl = true",
          "loader.spec_cylindered.movingTools[1].easyArmControlActive = true; g_gameSettings.values.easyArmControl = false",
          "the control group was switched or Easy Arm Control was toggled", true },
        { "the moving tool goes inactive",
          "loader.spec_cylindered.movingTools[1].isActive = false",
          "loader.spec_cylindered.movingTools[1].isActive = true",
          "the moving tool can no longer be moved (the moving tool is not active)", true },
        { "the motor of a powered tool stops",
          "loader.stubPowered = false",
          "loader.stubPowered = true",
          "the moving tool can no longer be moved (the vehicle is not powered)", true },
        { "the controlled vehicle changes",
          "g_currentMission.controlledVehicle = otherVehicle",
          "g_currentMission.controlledVehicle = cab.vehicle",
          "the controlled vehicle changed", false },
        { "the player leaves the cab",
          "g_currentMission.controlledVehicle = nil",
          "g_currentMission.controlledVehicle = cab.vehicle",
          "the player left the vehicle", false },
        { "the hand loses tracking", "", "", "the hand lost tracking", true, false, true },
    };
}

void Begin(lua_State* L, FakeTrackedHeadset& headset, const Situation& situation) {
    if (situation.trackingLoss) {
        headset.SetHandTracked(kRight, false);
        return;
    }
    ASSERT_EQ(RunLuauChunk(L, situation.beginCode, "=begin"), 0) << situation.name;
}

void End(lua_State* L, FakeTrackedHeadset& headset, const Situation& situation) {
    if (situation.trackingLoss) {
        headset.SetHandTracked(kRight, true);
        return;
    }
    ASSERT_EQ(RunLuauChunk(L, situation.endCode, "=end"), 0) << situation.name;
}

std::string Reason(const Situation& situation) {
    return std::string("let go of the Cab Joystick: ") + situation.reason;
}

}

TEST_F(CompanionModTest, EveryConditionThatMakesAJoystickInoperableEndsTheHoldSendsNeutralOnlyWhereItCanReachAndLogsTheReason) {
    for (const Situation& situation : Situations()) {
        FreshState(L);
        FakeTrackedHeadset headset;
        fs25vr::VRBridge bridge(headset.manager, nullptr);
        ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
        SetGameTime(10000);

        CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
        CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 10.0));
        CAB_FRAMES(3);
        ASSERT_TRUE(Holds(L, kRight)) << situation.name << ": the joystick was held to begin with";
        ASSERT_NEAR(LastValueTo(L, "loader", kArm), 0.4444, 0.02) << situation.name;
        ASSERT_EQ(CountLogLines("let go of the Cab Joystick"), 0) << situation.name;

        const int callsBefore = CallCount(L);
        ASSERT_NO_FATAL_FAILURE(Begin(L, headset, situation));
        CAB_FRAMES(1);
        EXPECT_FALSE(Holds(L, kRight)) << situation.name << ": the hand still held the joystick";
        EXPECT_EQ(EvalLua(L, "tostring(VRCompanion:isCabJoystickHeld())"), "false") << situation.name;
        EXPECT_EQ(CallCount(L), callsBefore + (situation.neutralIsSent ? 1 : 0)) << situation.name;
        if (situation.neutralIsSent) {
            EXPECT_EQ(LastValueTo(L, "loader", kArm), 0.0) << situation.name << ": the one call was a neutral";
        }
        EXPECT_EQ(CountLogLines(Reason(situation)), 1) << situation.name << ": the reason is logged once";
        EXPECT_EQ(CountLogLines(situation.neutralIsSent ? "neutral sent" : "nothing sent"), 1) << situation.name;

        const std::string diagnostics = EvalLua(L, "VRCompanion:getCabControlsDiagnostics()");
        EXPECT_NE(diagnostics.find(std::string("last hold ended: ") + situation.reason), std::string::npos)
            << situation.name << ": " << diagnostics;

        headset.SetHandPose(kRight, HandAtWorld(SwungAboutX(L, "armStick", 20.0)), situation.handStaysTracked);
        CAB_FRAMES(30);
        EXPECT_EQ(CallCount(L), callsBefore + (situation.neutralIsSent ? 1 : 0)) << situation.name << ": input went on";
        EXPECT_EQ(CountLogLines("let go of the Cab Joystick"), 1) << situation.name << ": nothing more was logged";
    }
}

TEST_F(CompanionModTest, AGripStillSqueezedWhenTheJoystickIsOperableAgainIsNotAPressAndTheHandMustLetGoAndSqueezeAfresh) {
    for (const Situation& situation : Situations()) {
        FreshState(L);
        FakeTrackedHeadset headset;
        fs25vr::VRBridge bridge(headset.manager, nullptr);
        ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
        SetGameTime(10000);

        CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
        CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 5.0));
        ASSERT_TRUE(Holds(L, kRight)) << situation.name;
        ASSERT_NO_FATAL_FAILURE(Begin(L, headset, situation));
        CAB_FRAMES(3);
        ASSERT_FALSE(Holds(L, kRight)) << situation.name;
        ASSERT_NO_FATAL_FAILURE(End(L, headset, situation));
        CAB_FRAMES(3);

        CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 15.0));
        CAB_FRAMES(5);
        const int callsAfterwards = CallCount(L);
        EXPECT_FALSE(Holds(L, kRight)) << situation.name << ": a grip squeezed all along took hold again";
        CAB_FRAMES(5);
        EXPECT_EQ(CallCount(L), callsAfterwards) << situation.name << ": input began again with no new squeeze";

        headset.SetHandInputs(kRight, Grip(0.0f));
        CAB_FRAMES(3);
        headset.SetHandInputs(kRight, Grip(1.0f));
        CAB_FRAMES(1);
        EXPECT_TRUE(Holds(L, kRight)) << situation.name << ": a grip squeezed afresh did not take hold";
    }
}

TEST_F(CompanionModTest, AHandPulledFurtherThanThePullAwayDistanceFromWhereItTookHoldLetsGoWithOneNeutralAndSqueezesAfreshToGrab) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 10.0));
    CAB_FRAMES(3);
    ASSERT_TRUE(Holds(L, kRight));
    ASSERT_NEAR(LastValueTo(L, "loader", kArm), 0.4444, 0.02);

    const double pullAway = Number(L, "VRCompanion.CAB_CONTROLS_PULL_AWAY_DISTANCE");
    Point inside = PivotOf(L, "armStick");
    inside.y += kStickReach;
    inside.z += pullAway - 0.05;
    CAB_MOVE_HAND_TO(kRight, inside);
    CAB_FRAMES(3);
    EXPECT_TRUE(Holds(L, kRight)) << "a hand just inside the pull-away distance still holds";

    const int callsBefore = CallCount(L);
    Point away = PivotOf(L, "armStick");
    away.y += kStickReach + 0.5;
    CAB_MOVE_HAND_TO(kRight, away);
    EXPECT_FALSE(Holds(L, kRight)) << "the hand let go the moment it was pulled away";
    EXPECT_EQ(CallCount(L), callsBefore + 1) << "exactly one call, the neutral";
    EXPECT_EQ(LastValueTo(L, "loader", kArm), 0.0);
    EXPECT_EQ(CountLogLines("let go of the Cab Joystick: the hand was pulled more than"), 1);
    EXPECT_EQ(CountLogLines("neutral sent"), 1);

    CAB_FRAMES(30);
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 5.0));
    CAB_FRAMES(5);
    EXPECT_FALSE(Holds(L, kRight)) << "the squeezed grip back at the joystick is not a press";
    EXPECT_EQ(CallCount(L), callsBefore + 1);

    headset.SetHandInputs(kRight, Grip(0.0f));
    CAB_FRAMES(3);
    headset.SetHandInputs(kRight, Grip(1.0f));
    CAB_FRAMES(1);
    EXPECT_TRUE(Holds(L, kRight)) << "squeezed afresh it holds again";
}

TEST_F(CompanionModTest, SwingingTheHandPastTheEndOfTheJoysticksRangeIsNotPullingAway) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    for (int degrees = 10; degrees <= 80; degrees += 10) {
        CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", degrees));
        CAB_FRAMES(2);
    }
    EXPECT_TRUE(Holds(L, kRight));
    EXPECT_EQ(CountLogLines("let go of the Cab Joystick"), 0);
    EXPECT_NEAR(LastValueTo(L, "loader", kArm), 1.0, 0.01);
}

TEST_F(CompanionModTest, OnlyTheHandWhoseToolStoppedBeingOperableLetsGoAndItsNeutralGoesToItsOwnTool) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    CAB_GRAB(kLeft, SwungAboutX(L, "toolStick", 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 10.0));
    CAB_MOVE_HAND_TO(kLeft, SwungAboutX(L, "toolStick", -10.0));
    CAB_FRAMES(3);
    ASSERT_TRUE(Holds(L, kRight));
    ASSERT_TRUE(Holds(L, kLeft));

    ASSERT_EQ(RunLuauChunk(L, "loader.spec_cylindered.movingTools[2].isActive = false", "=toolInactive"), 0);
    const int armCallsBefore = CallsTo(L, "loader", kArm);
    const int toolCallsBefore = CallsTo(L, "loader", kTool);
    CAB_FRAMES(1);
    EXPECT_FALSE(Holds(L, kLeft)) << "the hand holding the inactive tool's joystick let go";
    EXPECT_TRUE(Holds(L, kRight)) << "the other hand still holds";
    EXPECT_EQ(CallsTo(L, "loader", kTool), toolCallsBefore + 1) << "one neutral to the tool that stopped";
    EXPECT_EQ(LastValueTo(L, "loader", kTool), 0.0);
    EXPECT_GT(CallsTo(L, "loader", kArm), armCallsBefore) << "the other hand went on sending";
    EXPECT_NEAR(LastValueTo(L, "loader", kArm), 0.4444, 0.02);

    CAB_FRAMES(10);
    EXPECT_EQ(CallsTo(L, "loader", kTool), toolCallsBefore + 1) << "and nothing more to the tool that stopped";
}

TEST_F(CompanionModTest, DetachingTheImplementWithTwoJoysticksHeldSendsNothingToItAndLetsGoOfBoth) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    CAB_GRAB(kLeft, SwungAboutX(L, "toolStick", 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 10.0));
    CAB_MOVE_HAND_TO(kLeft, SwungAboutX(L, "toolStick", 10.0));
    CAB_FRAMES(3);
    ASSERT_TRUE(Holds(L, kRight));
    ASSERT_TRUE(Holds(L, kLeft));

    const int callsBefore = CallCount(L);
    ASSERT_EQ(RunLuauChunk(L, "StubCyl.detach(cab.vehicle, loader)", "=detach"), 0);
    CAB_FRAMES(30);
    EXPECT_FALSE(Holds(L, kRight));
    EXPECT_FALSE(Holds(L, kLeft));
    EXPECT_EQ(CallCount(L), callsBefore) << "nothing at all reached the detached implement";
    EXPECT_EQ(CountLogLines("nothing sent (the implement is detached)"), 2);
}

TEST_F(CompanionModTest, ASqueezeNearAJoystickNeverStopsAHiredHelperOrStartsTheMotorAndSendsNothing) {
    for (const char* trouble : { "cab.vehicle.stubHelper = true", "loader.stubPowered = false" }) {
        FreshState(L);
        FakeTrackedHeadset headset;
        fs25vr::VRBridge bridge(headset.manager, nullptr);
        ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
        ASSERT_EQ(RunLuauChunk(L, R"luau(
            _G.vehicleCalls = 0
            for _, vehicle in ipairs({ cab.vehicle, loader }) do
                for _, name in ipairs({ "stopCurrentAIJob", "stopAIJob", "startMotor", "stopMotor", "setIsAIActive", "onEnterVehicle" }) do
                    vehicle[name] = function() _G.vehicleCalls = _G.vehicleCalls + 1 end
                end
            end
        )luau", "=spies"), 0);
        ASSERT_EQ(RunLuauChunk(L, trouble, "=trouble"), 0) << trouble;
        SetGameTime(10000);

        CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
        CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 15.0));
        CAB_FRAMES(10);
        CAB_LET_GO(kRight);
        CAB_GRAB(kLeft, SwungAboutX(L, "toolStick", 0.0));
        CAB_FRAMES(5);
        EXPECT_FALSE(Holds(L, kRight)) << trouble;
        EXPECT_FALSE(Holds(L, kLeft)) << trouble;
        EXPECT_EQ(CallCount(L), 0) << trouble << ": nothing was sent";
        EXPECT_EQ(Number(L, "_G.vehicleCalls"), 0.0) << trouble << ": the helper and the motor were left alone";
    }
}
