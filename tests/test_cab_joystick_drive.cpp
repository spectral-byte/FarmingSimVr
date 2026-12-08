#include "cab_joystick_drive_support.h"
#include <string>

namespace {

using namespace cab_joystick_test;

constexpr const char* kStepAside = "the vehicle steers with a Drive Joystick";
constexpr const char* kStepAsideLog = "Wheel Grab: unavailable (the vehicle steers with a Drive Joystick)";

bool Contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

}

TEST_F(CompanionModTest, ASkidSteersLeftStickIsListedAsADriveJoystickWithSteeringAndDriveAxesAndItsGrabPointAtTheHand) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
    SetGameTime(10000);
    CAB_FRAMES(2);

    const std::string reply = CabControlsDiagnostics(L);
    EXPECT_TRUE(Contains(reply, "Drive Joystick: joystickLeft (node ")) << reply;
    EXPECT_TRUE(Contains(reply, "axes: steering, drive, grab point player_leftHand, 0.43 m from the pivot")) << reply;
}

TEST_F(CompanionModTest, AStickThatOnlySteersIsListedWithItsSteeringAxisAloneWhenNoSpeedDashboardTiltsIt) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "noSpeedDir = true"));
    SetGameTime(10000);
    CAB_FRAMES(2);

    const std::string reply = CabControlsDiagnostics(L);
    EXPECT_TRUE(Contains(reply, "Drive Joystick: joystickLeft (node ")) << reply;
    EXPECT_TRUE(Contains(reply, "axes: steering, grab point player_leftHand, 0.43 m from the pivot")) << reply;
}

TEST_F(CompanionModTest, ADriveJoysticksGrabPointIsItsSteeringNodeWhenTheGameNamesNoHandTargetForIt) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "noHandTarget = true"));
    SetGameTime(10000);
    CAB_FRAMES(2);

    EXPECT_TRUE(Contains(CabControlsDiagnostics(L), "axes: steering, drive, grab point joystickLeft, 0.00 m from the pivot"));
}

TEST_F(CompanionModTest, ADriveJoysticksSteeringRotationOfEitherSignCountsAsSmall) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "noSpeedDir = true, degrees = -14"));
    SetGameTime(10000);
    CAB_FRAMES(2);

    EXPECT_TRUE(Contains(CabControlsDiagnostics(L), "Drive Joystick: joystickLeft (node "));
}

#define CHECK_WHEEL_GRAB_STEPS_ASIDE(options) \
    do { \
        FakeTrackedHeadset headset; \
        fs25vr::VRBridge bridge(headset.manager, nullptr); \
        ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, (options))); \
        SetGameTime(10000); \
        s_capturedLogs.clear(); \
        CAB_FRAMES(5); \
        const std::string reply = WheelGrabDiagnostics(L); \
        EXPECT_TRUE(Contains(reply, std::string("available: no (") + kStepAside + ")")) << reply; \
        EXPECT_TRUE(Contains(reply, "Steering Wheel: none")) << reply; \
        EXPECT_EQ(CountLogLines(kStepAsideLog), 1) << "said once, not every frame"; \
        EXPECT_FALSE(RimWasMeasured(L)) << "a rim was measured on the Drive Joystick"; \
        EXPECT_EQ(EvalLua(L, "tostring(VRCompanion:isWheelGrabAvailable())"), "false"); \
    } while (0)

TEST_F(CompanionModTest, WheelGrabStepsAsideOnASkidSteersDriveJoystickAndSaysWhyOnceWithoutMeasuringARim) {
    CHECK_WHEEL_GRAB_STEPS_ASIDE("bounds = 'normal'");
}

TEST_F(CompanionModTest, WheelGrabStepsAsideOnASteerOnlyDriveJoystickAndSaysWhyOnceWithoutMeasuringARim) {
    CHECK_WHEEL_GRAB_STEPS_ASIDE("noSpeedDir = true, bounds = 'normal'");
}

TEST_F(CompanionModTest, WheelGrabStepsAsideOnADriveJoystickWhileCabControlsAreOff) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrCabControls', 'off')", "=cabControlsOff"), 0);
    SetGameTime(10000);
    CAB_FRAMES(3);

    EXPECT_TRUE(Contains(WheelGrabDiagnostics(L), std::string("available: no (") + kStepAside + ")"));
}

TEST_F(CompanionModTest, ASteeringNodeThatTurnsAboutAVerticalAxisIsNoDriveJoystickAndWheelGrabKeepsMeasuringItsRim) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "verticalAxis = true, degrees = 20, bounds = 'normal'"));
    SetGameTime(10000);
    s_capturedLogs.clear();
    CAB_FRAMES(5);

    EXPECT_FALSE(Contains(CabControlsDiagnostics(L), "Drive Joystick")) << CabControlsDiagnostics(L);
    const std::string reply = WheelGrabDiagnostics(L);
    EXPECT_TRUE(Contains(reply, "available: yes")) << reply;
    EXPECT_TRUE(Contains(reply, "Steering Wheel: found")) << reply;
    EXPECT_TRUE(RimWasMeasured(L)) << "Wheel Grab behaves as before on a handlebar";
    EXPECT_EQ(CountLogLines(kStepAside), 0);
}

TEST_F(CompanionModTest, AVehicleWithANormalSteeringWheelHasNoDriveJoystickAndStaysWithWheelGrab) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "normalWheel = true, bounds = 'normal'"));
    SetGameTime(10000);
    s_capturedLogs.clear();
    CAB_FRAMES(5);

    EXPECT_FALSE(Contains(CabControlsDiagnostics(L), "Drive Joystick")) << CabControlsDiagnostics(L);
    const std::string reply = WheelGrabDiagnostics(L);
    EXPECT_TRUE(Contains(reply, "available: yes")) << reply;
    EXPECT_TRUE(RimWasMeasured(L));
    EXPECT_EQ(CountLogLines(kStepAside), 0);
}

TEST_F(CompanionModTest, ADriveJoystickAloneMakesCabControlsAvailableWithNothingToGrabYet) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "noLoaderStick = true"));
    SetGameTime(10000);
    CAB_FRAMES(3);

    const std::string reply = CabControlsDiagnostics(L);
    EXPECT_TRUE(Contains(reply, "available: yes")) << reply;
    EXPECT_TRUE(Contains(reply, "Cab Joysticks: 0 found")) << reply;
    EXPECT_TRUE(Contains(reply, "Drive Joystick: joystickLeft")) << reply;
    EXPECT_EQ(CountLogLines("the vehicle has no Cab Joysticks"), 0);
}

TEST_F(CompanionModTest, ANormalWheelVehicleWithNoCabJoysticksStillReportsThatItHasNone) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "normalWheel = true, noLoaderStick = true"));
    SetGameTime(10000);
    CAB_FRAMES(3);

    EXPECT_TRUE(Contains(CabControlsDiagnostics(L), "available: no (the vehicle has no Cab Joysticks)"));
}

TEST_F(CompanionModTest, AVehicleWhoseGeometryCannotBeReadYetIsLookedAtAgainAndBecomesADriveJoystickOnceItCan) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge, "noRootNode = true"));
    SetGameTime(10000);
    CAB_FRAMES(5);
    EXPECT_FALSE(Contains(CabControlsDiagnostics(L), "Drive Joystick:")) << CabControlsDiagnostics(L);

    ASSERT_EQ(RunLuauChunk(L, "cab.vehicle.rootNode = cab.parent", "=rootNodeReady"), 0);
    CAB_FRAMES(3);
    const std::string reply = CabControlsDiagnostics(L);
    EXPECT_TRUE(Contains(reply, "Drive Joystick: joystickLeft (node ")) << reply;
    EXPECT_TRUE(Contains(WheelGrabDiagnostics(L), std::string("available: no (") + kStepAside + ")"));
}

TEST_F(CompanionModTest, TheDriveJoysticksNodeGeometryIsReadOnceForAControlledVehicleAndNeverPerUpdate) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartDriveJoystickMod(L, bridge));
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        driveGeometryReads = 0
        local original = localToLocal
        localToLocal = function(node, ...)
            if node == driveStick then driveGeometryReads = driveGeometryReads + 1 end
            return original(node, ...)
        end
    )luau", "=countGeometry"), 0);
    SetGameTime(10000);
    CAB_FRAMES(3);
    const double afterFirstUpdates = Number(L, "driveGeometryReads");
    EXPECT_GT(afterFirstUpdates, 0.0) << "the geometry was read at all";

    CAB_FRAMES(50);
    EXPECT_EQ(Number(L, "driveGeometryReads"), afterFirstUpdates) << "the geometry was read again";
}
