#include "cab_joystick_drive_support.h"
#include "cab_joystick_axes_support.h"
#include "cab_joystick_skid_steer_support.h"
#include <string>

namespace {

using namespace cab_joystick_test;

constexpr int kUpdates = 300;
constexpr double kSlackBytes = 512.0;

double HeapBytes(lua_State* L) {
    return static_cast<double>(lua_gc(L, LUA_GCCOUNT, 0)) * 1024.0 + static_cast<double>(lua_gc(L, LUA_GCCOUNTB, 0));
}

double BytesAllocatedPerUpdates(lua_State* L, const std::string& step) {
    EXPECT_EQ(RunLuauChunk(L, "_G.allocationStep = function() " + step + " end", "=allocationStep"), 0);
    const auto call = [L] {
        lua_getglobal(L, "allocationStep");
        EXPECT_EQ(lua_pcall(L, 0, 0, 0), LUA_OK);
    };
    for (int i = 0; i < 20; ++i) call();
    lua_gc(L, LUA_GCCOLLECT, 0);
    lua_gc(L, LUA_GCSTOP, 0);
    call();
    const double before = HeapBytes(L);
    for (int i = 0; i < kUpdates; ++i) call();
    const double after = HeapBytes(L);
    lua_gc(L, LUA_GCRESTART, 0);
    return after - before;
}

}
TEST_F(CompanionModTest, TheUpdateOfAHeldTwoAxisJoystickAllocatesNothingPerUpdate) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartAxesMod(L, bridge, "StubCyl.gimbalCab({})\n"));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAbout(L, "stick", 0.0, 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", 10.0, 10.0));
    CAB_FRAMES(3);
    ASSERT_TRUE(Holds(L, kRight));
    ASSERT_EQ(RunLuauChunk(L, "StubCyl.recording = false", "=stopRecording"), 0);

    EXPECT_LE(BytesAllocatedPerUpdates(L, "VRCompanion:updateCabControls(16.6)"), kSlackBytes)
        << "Cab Controls allocated while a hand held a joystick, over " << kUpdates << " updates";
    ASSERT_TRUE(Holds(L, kRight));
}

TEST_F(CompanionModTest, TheHandPoseOfAHeldJoystickAllocatesNothingPerCall) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartAxesMod(L, bridge, "StubCyl.gimbalCab({})\n"));
    SetGameTime(10000);

    CAB_GRAB(kRight, SwungAbout(L, "stick", 0.0, 0.0));
    CAB_MOVE_HAND_TO(kRight, SwungAbout(L, "stick", 10.0, 10.0));
    CAB_FRAMES(3);
    ASSERT_TRUE(Holds(L, kRight));

    EXPECT_LE(BytesAllocatedPerUpdates(L, "VRCompanion:getCabJoystickHandPose(1)"), kSlackBytes)
        << "the pinned hand pose allocated over " << kUpdates << " calls";
}

TEST_F(CompanionModTest, TheUpdateOfAJoystickAHandHoversOverAllocatesNothingPerUpdate) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartAxesMod(L, bridge, "StubCyl.gimbalCab({})\n"));
    SetGameTime(10000);

    CAB_BRING_HAND(kRight, SwungAbout(L, "stick", 0.0, 0.0));
    ASSERT_FALSE(Holds(L, kRight));

    EXPECT_LE(BytesAllocatedPerUpdates(L, "VRCompanion:updateCabControls(16.6)"), kSlackBytes)
        << "Cab Controls allocated while a hand hovered over a joystick, over " << kUpdates << " updates";
}

TEST_F(CompanionModTest, TheUpdateOfAJoystickWithAHandleAllocatesNothingPerUpdateWhetherAHandHoldsItOrHoversOverIt) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartSkidSteerMod(L, bridge));
    SetGameTime(10000);

    CAB_BRING_HAND(kRight, PivotOf(L, "handTarget"));
    ASSERT_FALSE(Holds(L, kRight));
    EXPECT_LE(BytesAllocatedPerUpdates(L, "VRCompanion:updateCabControls(16.6)"), kSlackBytes)
        << "Cab Controls allocated while a hand hovered over a joystick with a handle, over " << kUpdates << " updates";

    CAB_GRAB(kRight, PivotOf(L, "handTarget"));
    CAB_MOVE_HAND_TO(kRight, HandTargetSwungAboutX(L, 10.0));
    CAB_FRAMES(3);
    ASSERT_TRUE(Holds(L, kRight));
    ASSERT_EQ(RunLuauChunk(L, "StubCyl.recording = false", "=stopRecording"), 0);
    EXPECT_LE(BytesAllocatedPerUpdates(L, "VRCompanion:updateCabControls(16.6)"), kSlackBytes)
        << "Cab Controls allocated while a hand held a joystick with a handle, over " << kUpdates << " updates";
    ASSERT_TRUE(Holds(L, kRight));
}

TEST_F(CompanionModTest, TheUpdatesOfAVehicleWithADriveJoystickAllocateNothingPerUpdateInCabControlsOrWheelGrab) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
    SetGameTime(10000);
    CAB_FRAMES(3);
    ASSERT_NE(CabControlsDiagnostics(L).find("Drive Joystick"), std::string::npos);
    ASSERT_EQ(RunLuauChunk(L, "StubCyl.recording = false", "=stopRecording"), 0);

    EXPECT_LE(BytesAllocatedPerUpdates(L, "VRCompanion:updateCabControls(16.6)"), kSlackBytes)
        << "Cab Controls allocated on a vehicle with a Drive Joystick, over " << kUpdates << " updates";
    EXPECT_LE(BytesAllocatedPerUpdates(L, "VRCompanion:updateWheelGrab(16.6)"), kSlackBytes)
        << "Wheel Grab allocated on a vehicle with a Drive Joystick, over " << kUpdates << " updates";
}

TEST_F(CompanionModTest, TheUpdatesWhileADriveJoystickIsHeldAndSteeringAllocateNothingPerUpdate) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 11.0));
    CAB_FRAMES(3);
    ASSERT_TRUE(Holds(L, kLeft));
    ASSERT_EQ(RunLuauChunk(L, "StubCyl.recording = false\nStubSteer.recording = false", "=stopRecording"), 0);

    EXPECT_LE(BytesAllocatedPerUpdates(L, "VRCompanion:updateCabControls(16.6)"), kSlackBytes)
        << "Cab Controls allocated while a hand steered with the Drive Joystick, over " << kUpdates << " updates";
    EXPECT_LE(BytesAllocatedPerUpdates(L, "VRCompanion:updateWheelGrab(16.6)"), kSlackBytes)
        << "Wheel Grab allocated while a hand steered with the Drive Joystick, over " << kUpdates << " updates";
    EXPECT_LE(BytesAllocatedPerUpdates(L, "VRCompanion:getCabJoystickHandPose(0)"), kSlackBytes);
    ASSERT_TRUE(Holds(L, kLeft));
}

TEST_F(CompanionModTest, TheUpdatesWhileADriveJoystickIsHeldAndDrivingAllocateNothingPerUpdate) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 11.0, 11.0));
    CAB_FRAMES(3);
    ASSERT_TRUE(Holds(L, kLeft));
    ASSERT_EQ(RunLuauChunk(L, "StubCyl.recording = false\nStubSteer.recording = false", "=stopRecording"), 0);

    EXPECT_LE(BytesAllocatedPerUpdates(L, "VRCompanion:updateCabControls(16.6)"), kSlackBytes)
        << "Cab Controls allocated while a hand drove with the Drive Joystick, over " << kUpdates << " updates";
    EXPECT_LE(BytesAllocatedPerUpdates(L, "cab.vehicle:setAccelerationPedalInput(0.5)"), kSlackBytes)
        << "the pedal wrap allocated while the Drive Joystick was held";
    ASSERT_TRUE(Holds(L, kLeft));
}

TEST_F(CompanionModTest, TheUpdatesWhileADriveJoystickBrakesToAStopBeforeSelectingAnotherDirectionAllocateNothingPerUpdate) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "directionMode = 2, speed = 5"));
    SetGameTime(10000);

    CAB_GRAB(kLeft, DriveHandAt(L, 0.0));
    CAB_MOVE_HAND_TO(kLeft, DriveHandAt(L, 0.0, -11.0));
    CAB_FRAMES(3);
    ASSERT_TRUE(Holds(L, kLeft));
    ASSERT_EQ(RunLuauChunk(L, "StubCyl.recording = false\nStubSteer.recording = false", "=stopRecording"), 0);

    EXPECT_LE(BytesAllocatedPerUpdates(L, "VRCompanion:updateCabControls(16.6)"), kSlackBytes)
        << "Cab Controls allocated while braking before reverse, over " << kUpdates << " updates";
    ASSERT_TRUE(Holds(L, kLeft));
}
