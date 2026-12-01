#include "cab_joystick_test_support.h"
#include <string>

namespace {

using namespace cab_joystick_test;

constexpr int kArm = 1;

void StartMod(lua_State* L, fs25vr::VRBridge& bridge, const std::string& scene = LoaderCab()) {
    ASSERT_NO_FATAL_FAILURE(StartCabControlsMod(L, bridge, scene));
}

}

TEST_F(CompanionModTest, AGameUpdateThatRenamesOrReshapesTheMovingToolInputTurnsCabControlsOffWithOneWarningAndLeavesTheRestAlone) {
    for (const char* variant : { "missing", "reshaped" }) {
        s_capturedLogs.clear();
        lua_close(L);
        L = luaL_newstate();
        luaL_openlibs(L);
        lua_pushcclosure(L, &MockPrint, "print", 0);
        lua_setglobal(L, "print");
        FakeTrackedHeadset headset;
        fs25vr::VRBridge bridge(headset.manager, nullptr);
        ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge, LoaderCab(std::string("variant = '") + variant + "'")));
        SetGameTime(10000);

        CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
        CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 10.0));
        CAB_FRAMES(5);
        EXPECT_FALSE(Holds(L, kRight)) << variant;
        EXPECT_EQ(CallCount(L), 0) << variant;
        EXPECT_EQ(CountLogLines("[Warning] Cab Controls disabled: "), 1) << variant << ": exactly one warning";
        EXPECT_NE(EvalLua(L, "select(2, VRCompanion:isCabControlsAvailable())").find("moving tool input is not supported"),
                  std::string::npos) << variant;
    }
}

TEST_F(CompanionModTest, TheMovingToolInputRaisingThreeTimesInARowGivesUpWhileASingleOrDoubleFailureIsRetried) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 10.0));
    ASSERT_EQ(RunLuauChunk(L, "StubCyl.failNextCalls(2)", "=fail"), 0);
    CAB_FRAMES(5);
    EXPECT_TRUE(Holds(L, kRight)) << "two failures in a row are retried";
    EXPECT_EQ(CountLogLines("Cab Controls disabled"), 0);
    EXPECT_GT(CallsTo(L, "loader", kArm), 0);

    ASSERT_EQ(RunLuauChunk(L, "StubCyl.failNextCalls(3)", "=failThree"), 0);
    CAB_FRAMES(5);
    EXPECT_FALSE(Holds(L, kRight));
    EXPECT_EQ(CountLogLines("[Warning] Cab Controls disabled: Cylindered.actionEventInput raised"), 1);
    const int calls = CallCount(L);
    CAB_LET_GO(kRight);
    headset.SetHandInputs(kRight, Grip(1.0f));
    CAB_FRAMES(5);
    EXPECT_FALSE(Holds(L, kRight));
    EXPECT_EQ(CallCount(L), calls) << "nothing is sent after giving up";
}

TEST_F(CompanionModTest, UnloadingTheMapWhileAJoystickIsHeldSendsNeutralAndAFreshMapStartsFree) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAboutX(L, "armStick", 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAboutX(L, "armStick", 10.0));
    ASSERT_TRUE(Holds(L, kRight));
    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:deleteMap()", "=unload"), 0);
    EXPECT_FALSE(Holds(L, kRight));
    EXPECT_EQ(LastValueTo(L, "loader", kArm), 0.0);
}
