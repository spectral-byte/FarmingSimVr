#define CAB_JOYSTICK_PRE_FRAME_EXTRA_LUA "if StubSteer then StubSteer.tick(16.667) end if StubDrive and StubDrive.tick then StubDrive.tick() end"

#include "cab_joystick_test_support.h"
#include "wrist_watch_test_support.h"
#include <string>

namespace {

using namespace wheel_grab_test;

constexpr const char* kGuiStubs = R"luau(
    _G.Input = { MOUSE_BUTTON_NONE = 0, MOUSE_BUTTON_LEFT = 1, isMouseButtonPressed = function() return false end }
    _G.InputAction = { MENU_BACK = "MENU_BACK" }
    _G.g_gui = {
        currentGuiName = "",
        currentDialogName = "",
        dialogs = {},
        getIsGuiVisible = function(self) return self.currentGuiName ~= "" or #self.dialogs > 0 end,
        mouseEvent = function() end,
        onMenuInput = function() end,
    }
    _G.showDialog = function(name)
        local target = {
            yesButton = { inputActionName = "MENU_ACCEPT" },
            noButton = { inputActionName = "MENU_BACK" },
            onYes = function() end, onNo = function() end,
        }
        local root = { name = name, target = target }
        target.dialogElement = root
        table.insert(g_gui.dialogs, root)
        g_gui.currentDialogName = name
        return root
    end
    _G.closeDialog = function()
        table.remove(g_gui.dialogs)
        g_gui.currentDialogName = #g_gui.dialogs > 0 and g_gui.dialogs[#g_gui.dialogs].name or ""
    end
)luau";

std::string StubsFor(const char* more) { return wrist_watch_test::WatchStubs() + more; }

double WatchOffsetFromHolder(lua_State* L, int component) {
    return Number(L, "watchInHolderFrame('left')[" + std::to_string(component) + "]");
}

void ExpectWatchPlacementIs(lua_State* L, const double (&expected)[6], const char* when) {
    for (int component = 1; component <= 6; ++component) {
        EXPECT_NEAR(WatchOffsetFromHolder(L, component), expected[component - 1], 1e-6) << "component " << component << " " << when;
    }
}

void Remember(lua_State* L, double (&placement)[6]) {
    for (int component = 1; component <= 6; ++component) placement[component - 1] = WatchOffsetFromHolder(L, component);
}

}

TEST_F(CompanionModTest, TheWristWatchStaysOnTheWristWhileItsHandHoldsTheSteeringWheelRimAndTurnsWithTheWheel) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    const std::string stubs = StubsFor("");
    StartOptions options;
    options.modelLoading = true;
    options.noPullAway = true;
    options.extraStubs = stubs.c_str();
    ASSERT_NO_FATAL_FAILURE(StartWheelGrabMod(L, bridge, SteerableCab(), options));
    SetGameTime(10000);

    BRING_HAND(kLeft, RimPoint(L, kRimRadius, 0.0));
    ASSERT_EQ(EvalLua(L, "tostring(watchIsShown())"), "true");
    double free[6];
    Remember(L, free);
    ASSERT_NE(free[3] * free[3] + free[4] * free[4] + free[5] * free[5], 0.0);

    headset.SetHandInputs(kLeft, Grip(1.0f));
    FRAMES(1);
    ASSERT_EQ(EvalLua(L, "tostring(VRCompanion:isHandHoldingSteeringWheel(0))"), "true") << "the watch hand holds the rim";
    EXPECT_EQ(EvalLua(L, "tostring(watchIsShown()) .. tostring(watchParent() == handNode('left'))"), "truetrue");
    ExpectWatchPlacementIs(L, free, "on the rim");

    TURN_HAND_TO(kLeft, 0.4);
    TURN_HAND_TO(kLeft, 0.8);
    EXPECT_EQ(EvalLua(L, "tostring(watchIsShown()) .. tostring(watchParent() == handNode('left'))"), "truetrue");
    ExpectWatchPlacementIs(L, free, "while the wheel turns");
    EXPECT_EQ(EvalLua(L, "StubWatchText.shown(1)"), "14:35");
}

TEST_F(CompanionModTest, TheWristWatchStaysWhileAStereoDialogShowsAndGoesWithTheHandsInAnyOtherDialog) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    const std::string stubs = StubsFor(kGuiStubs);
    StartOptions options;
    options.modelLoading = true;
    options.noPullAway = true;
    options.extraStubs = stubs.c_str();
    headset.SetHeadPose(HandAt(0.0f, 1.6f, 0.0f));
    headset.manager->PollHeadPose();
    SetGameTime(10000);
    ASSERT_NO_FATAL_FAILURE(StartWheelGrabMod(L, bridge, SteerableCab(), options));
    BRING_HAND(kRight, (Point{ 0.4, 1.2, 0.4 }));
    BRING_HAND(kLeft, (Point{ -0.4, 1.2, 0.4 }));
    FRAMES(3);
    ASSERT_EQ(EvalLua(L, "tostring(watchIsShown())"), "true");

    ASSERT_EQ(RunLuauChunk(L, "showDialog('FishDialog')", "=openFishDialog"), 0);
    FRAMES(3);
    EXPECT_EQ(EvalLua(L, "tostring(watchIsShown())"), "true") << "the Virtual Hands stay while the fish dialog shows, and the watch with them";
    ASSERT_EQ(RunLuauChunk(L, "closeDialog()", "=closeFishDialog"), 0);
    FRAMES(3);

    ASSERT_EQ(RunLuauChunk(L, "showDialog('YesNoDialog')", "=openAnotherDialog"), 0);
    FRAMES(3);
    EXPECT_EQ(EvalLua(L, "tostring(watchIsShown())"), "false") << "any other dialog hides the hands, and the watch";
    ASSERT_EQ(RunLuauChunk(L, "closeDialog()", "=closeAnotherDialog"), 0);
    FRAMES(3);
    EXPECT_EQ(EvalLua(L, "tostring(watchIsShown())"), "true");
}

TEST_F(CompanionModTest, TheWristWatchStaysOnTheWristWhileItsHandHoldsACabJoystick) {
    using namespace cab_joystick_test;
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    const std::string stubs = StubsFor("");
    cab_joystick_test::StartOptions options;
    options.modelLoading = true;
    options.extraStubs = stubs.c_str();
    ASSERT_NO_FATAL_FAILURE(StartCabControlsMod(L, bridge, LoaderCab(), options));
    SetGameTime(10000);

    CAB_BRING_HAND(kLeft, SwungAboutX(L, "armStick", 0.0));
    ASSERT_EQ(EvalLua(L, "tostring(watchIsShown())"), "true");
    double free[6];
    Remember(L, free);

    headset.SetHandInputs(kLeft, Grip(1.0f));
    CAB_FRAMES(1);
    ASSERT_TRUE(Holds(L, kLeft)) << "the watch hand holds the joystick";
    EXPECT_EQ(EvalLua(L, "tostring(watchIsShown()) .. tostring(watchParent() == handNode('left'))"), "truetrue");
    ExpectWatchPlacementIs(L, free, "on the joystick");

    CAB_MOVE_HAND_TO(kLeft, SwungAboutX(L, "armStick", 15.0));
    CAB_FRAMES(5);
    EXPECT_EQ(EvalLua(L, "tostring(watchIsShown()) .. tostring(watchParent() == handNode('left'))"), "truetrue");
    ExpectWatchPlacementIs(L, free, "while the joystick tilts");
}

TEST_F(CompanionModTest, TheWristWatchStaysOnTheWristWhileItsHandHoldsTheDriveJoystick) {
    using namespace cab_joystick_test;
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    const std::string stubs = StubChunk("steering_vehicle") + "\n" + StubChunk("cylindered_skid_steer") + "\n" +
                              StubChunk("drive_joystick_vehicle") + "\n" + wrist_watch_test::WatchStubs();
    cab_joystick_test::StartOptions options;
    options.modelLoading = true;
    options.extraStubs = stubs.c_str();
    ASSERT_NO_FATAL_FAILURE(StartCabControlsMod(L, bridge, "StubDrive.cab({})\n", options));
    SetGameTime(10000);
    const auto driveHandAt = [&](double degrees) {
        const std::string call = "StubDrive.handAt(" + std::to_string(degrees) + ", 0)";
        return Point{ Number(L, "select(1, " + call + ")"), Number(L, "select(2, " + call + ")"), Number(L, "select(3, " + call + ")") };
    };

    CAB_BRING_HAND(kLeft, driveHandAt(0.0));
    ASSERT_EQ(EvalLua(L, "tostring(watchIsShown())"), "true");
    double free[6];
    Remember(L, free);

    headset.SetHandInputs(kLeft, Grip(1.0f));
    CAB_FRAMES(1);
    ASSERT_TRUE(Holds(L, kLeft)) << "the watch hand holds the Drive Joystick";
    EXPECT_EQ(EvalLua(L, "tostring(watchIsShown()) .. tostring(watchParent() == handNode('left'))"), "truetrue");
    ExpectWatchPlacementIs(L, free, "on the Drive Joystick");

    CAB_MOVE_HAND_TO(kLeft, driveHandAt(20.0));
    CAB_FRAMES(10);
    ASSERT_TRUE(Holds(L, kLeft));
    EXPECT_EQ(EvalLua(L, "tostring(watchIsShown()) .. tostring(watchParent() == handNode('left'))"), "truetrue");
    ExpectWatchPlacementIs(L, free, "while the Drive Joystick tilts");
    EXPECT_EQ(EvalLua(L, "StubWatchText.shown(1)"), "14:35");
}
