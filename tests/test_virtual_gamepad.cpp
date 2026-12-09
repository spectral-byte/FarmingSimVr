#include "companion_mod_fixture.h"
#include "companion_mod_stubs.h"
#include "input/virtual_gamepad.h"
#include <memory>
#include <string>


namespace {

using fs25vr::FakeOpenXrControllers;
using fs25vr::FakeTrackedHeadset;
using fs25vr::FakeTrackedHeadsetOptions;
using fs25vr::HeadPose;
using fs25vr::Vector3;

constexpr uint32_t kLeft = 0;
constexpr uint32_t kRight = 1;

constexpr const char* kConsoleStubs = R"luau(
    _G.registeredCommands = {}
    _G.addConsoleCommand = function(name, desc, method, target)
        _G.registeredCommands[name] = { desc = desc, method = method, target = target }
    end
    _G.removeConsoleCommand = function(name) _G.registeredCommands[name] = nil end
    _G.runCommand = function(name, ...)
        local command = _G.registeredCommands[name]
        assert(command ~= nil, name .. " is not registered")
        return command.target[command.method](command.target, ...)
    end
)luau";

constexpr const char* kXmlStubs = R"luau(
    _G.savedXml = _G.savedXml or {}
    _G.getUserProfileAppPath = function() return "C:/mockAppPath/" end
    _G.createFolder = function() return true end
    _G.createXMLFile = function() return 1 end
    _G.setXMLFloat = function(file, key, value) _G.savedXml[key] = value end
    _G.setXMLBool = function(file, key, value) _G.savedXml[key] = value end
    _G.setXMLString = function(file, key, value) _G.savedXml[key] = value end
    _G.saveXMLFile = function() return true end
    _G.delete = function() end
    _G.loadXMLFile = function() return 2 end
    _G.getXMLFloat = function(file, key) local v = _G.savedXml[key]; return type(v) == "number" and v or nil end
    _G.getXMLBool = function(file, key) local v = _G.savedXml[key]; if type(v) == "boolean" then return v end return nil end
    _G.getXMLString = function(file, key) local v = _G.savedXml[key]; return type(v) == "string" and v or nil end
)luau";

class VirtualGamepadTest : public CompanionModTest {
protected:
    FakeTrackedHeadset headset;
    std::unique_ptr<fs25vr::VRBridge> bridgeOwner = std::make_unique<fs25vr::VRBridge>(headset.manager, nullptr);
    fs25vr::VRBridge& Bridge() { return *bridgeOwner; }

    void StartMod(const std::string& settingsFile = "") {
        ASSERT_TRUE(Bridge().Inject(L));
        Pad().SetClockForTesting([this] { return GameTime(); });
        ASSERT_EQ(LoadCompanionModChecked(L), 0);
        ASSERT_EQ(RunLuauChunk(L, kConsoleStubs, "=consoleStubs"), 0);
        ASSERT_EQ(RunLuauChunk(L, kXmlStubs, "=xmlStubs"), 0);
        ASSERT_EQ(RunLuauChunk(L, settingsFile, "=settingsFile"), 0);
        ASSERT_EQ(RunLuauChunk(L, "VRCompanion:loadMap('x')", "=loadMap"), 0);
        SetGameTime(10000);
        NextFrame(&headset);
    }

    void RestartGameSession() {
        const std::string saved = EvalLua(L, "savedXml['vrSettings.virtualGamepad']");
        const std::string seed = saved == "nil" ? "_G.savedXml = {}" : "_G.savedXml = { ['vrSettings.virtualGamepad'] = " + saved + " }";
        lua_close(L);
        L = luaL_newstate();
        luaL_openlibs(L);
        lua_pushcclosure(L, &MockPrint, "print", 0);
        lua_setglobal(L, "print");
        s_capturedLogs.clear();
        bridgeOwner = std::make_unique<fs25vr::VRBridge>(headset.manager, nullptr);
        StartMod(seed);
    }

    std::string Command(const std::string& line) {
        return EvalLua(L, "runCommand(" + line + ")");
    }

    void TurnOn() {
        Command("'vrVirtualGamepad', 'on'");
        NextFrame(&headset);
    }

    void Hold(uint32_t hand, const FakeOpenXrControllers::Inputs& inputs) {
        headset.SetHandInputs(hand, inputs);
        NextFrame(&headset);
    }

    fs25vr::VirtualGamepad& Pad() { return Bridge().GetVirtualGamepad(); }

    XINPUT_STATE Read(DWORD slot = 3) {
        XINPUT_STATE state{};
        state.Gamepad.wButtons = 0xFFFF;  // proves a call that reports a pad wrote the state
        EXPECT_EQ(Pad().GetState(slot, &state), static_cast<DWORD>(ERROR_SUCCESS));
        return state;
    }
};

FakeOpenXrControllers::Inputs Trigger(float value) {
    FakeOpenXrControllers::Inputs inputs;
    inputs.trigger = value;
    return inputs;
}

}

TEST_F(VirtualGamepadTest, TurnedOnItIsAnXboxPadInTheHighestFreeSlotAndTheTriggersAreLTAndRT) {
    ASSERT_NO_FATAL_FAILURE(StartMod());
    TurnOn();

    headset.SetHandInputs(kLeft, Trigger(0.5f));
    headset.SetHandInputs(kRight, Trigger(1.0f));
    NextFrame(&headset);

    const XINPUT_STATE state = Read(3);
    EXPECT_EQ(state.Gamepad.bLeftTrigger, 128) << "half way, analog";
    EXPECT_EQ(state.Gamepad.bRightTrigger, 255);

    XINPUT_STATE other{};
    for (DWORD slot = 0; slot < 3; ++slot) {
        EXPECT_EQ(Pad().GetState(slot, &other), static_cast<DWORD>(ERROR_DEVICE_NOT_CONNECTED)) << "slot " << slot;
    }
}

TEST_F(VirtualGamepadTest, EachControlOnEachHandIsItsOwnPadInput) {
    ASSERT_NO_FATAL_FAILURE(StartMod());
    TurnOn();

    FakeOpenXrControllers::Inputs left;
    left.grip = 1.0f;
    left.thumbX = 0.5f;
    left.thumbY = -1.0f;
    left.thumbClick = true;
    left.buttonLower = true;
    left.menu = true;
    headset.SetHandInputs(kLeft, left);
    NextFrame(&headset);

    XINPUT_STATE state = Read();
    EXPECT_EQ(state.Gamepad.wButtons,
              XINPUT_GAMEPAD_LEFT_SHOULDER | XINPUT_GAMEPAD_LEFT_THUMB | XINPUT_GAMEPAD_X | XINPUT_GAMEPAD_START)
        << "left grip, stick click, lower face button and menu button; nothing of the right hand";
    EXPECT_EQ(state.Gamepad.sThumbLX, 16384) << "analog, +1 is right";
    EXPECT_EQ(state.Gamepad.sThumbLY, -32767) << "analog, -1 is down";
    EXPECT_EQ(state.Gamepad.sThumbRX, 0);
    EXPECT_EQ(state.Gamepad.sThumbRY, 0);

    left = {};
    left.buttonUpper = true;
    headset.SetHandInputs(kLeft, left);
    NextFrame(&headset);
    EXPECT_EQ(Read().Gamepad.wButtons, XINPUT_GAMEPAD_Y) << "left upper face button";

    headset.SetHandInputs(kLeft, {});
    FakeOpenXrControllers::Inputs right;
    right.grip = 1.0f;
    right.thumbX = -1.0f;
    right.thumbY = 0.25f;
    right.buttonLower = true;
    right.menu = true;
    headset.SetHandInputs(kRight, right);
    NextFrame(&headset);

    state = Read();
    EXPECT_EQ(state.Gamepad.wButtons, XINPUT_GAMEPAD_RIGHT_SHOULDER | XINPUT_GAMEPAD_A)
        << "right grip and lower face button; the right menu button feeds nothing (the right stick click is the D-pad chord)";
    EXPECT_EQ(state.Gamepad.sThumbRX, -32767);
    EXPECT_EQ(state.Gamepad.sThumbRY, 8192);
    EXPECT_EQ(state.Gamepad.sThumbLX, 0);

    right = {};
    right.buttonUpper = true;
    headset.SetHandInputs(kRight, right);
    NextFrame(&headset);
    EXPECT_EQ(Read().Gamepad.wButtons, XINPUT_GAMEPAD_B) << "right upper face button";
}

TEST_F(VirtualGamepadTest, BackIsNeverFedAndTheDPadOnlyByTheRightStickChord) {
    ASSERT_NO_FATAL_FAILURE(StartMod());
    TurnOn();

    FakeOpenXrControllers::Inputs everything;
    everything.trigger = 1.0f;
    everything.grip = 1.0f;
    everything.thumbX = 1.0f;
    everything.thumbY = 1.0f;
    everything.thumbClick = true;
    everything.buttonLower = true;
    everything.buttonUpper = true;
    everything.menu = true;
    headset.SetHandInputs(kLeft, everything);
    everything.thumbClick = false;
    headset.SetHandInputs(kRight, everything);
    NextFrame(&headset);

    const WORD fed = Read().Gamepad.wButtons;
    EXPECT_EQ(fed & (XINPUT_GAMEPAD_BACK | XINPUT_GAMEPAD_DPAD_UP | XINPUT_GAMEPAD_DPAD_DOWN |
                     XINPUT_GAMEPAD_DPAD_LEFT | XINPUT_GAMEPAD_DPAD_RIGHT), 0);
    EXPECT_EQ(fed, XINPUT_GAMEPAD_LEFT_SHOULDER | XINPUT_GAMEPAD_RIGHT_SHOULDER | XINPUT_GAMEPAD_LEFT_THUMB |
                       XINPUT_GAMEPAD_A | XINPUT_GAMEPAD_B | XINPUT_GAMEPAD_X |
                       XINPUT_GAMEPAD_Y | XINPUT_GAMEPAD_START);
}

namespace {
constexpr WORD kDPad = XINPUT_GAMEPAD_DPAD_UP | XINPUT_GAMEPAD_DPAD_DOWN | XINPUT_GAMEPAD_DPAD_LEFT | XINPUT_GAMEPAD_DPAD_RIGHT;

FakeOpenXrControllers::Inputs Stick(float x, float y, bool click) {
    FakeOpenXrControllers::Inputs inputs;
    inputs.thumbX = x;
    inputs.thumbY = y;
    inputs.thumbClick = click;
    return inputs;
}
}

TEST_F(VirtualGamepadTest, WithTheRightStickClickHeldPushingTheStickIsTheDPadInThatDirectionAndTheStickReadsCentred) {
    ASSERT_NO_FATAL_FAILURE(StartMod());
    TurnOn();

    struct Case { float x, y; WORD dpad; const char* name; };
    const Case cases[] = {
        { 0.0f, 1.0f, XINPUT_GAMEPAD_DPAD_UP, "up" },
        { 0.0f, -1.0f, XINPUT_GAMEPAD_DPAD_DOWN, "down" },
        { -1.0f, 0.0f, XINPUT_GAMEPAD_DPAD_LEFT, "left" },
        { 1.0f, 0.0f, XINPUT_GAMEPAD_DPAD_RIGHT, "right" },
        { 0.9f, 0.5f, XINPUT_GAMEPAD_DPAD_RIGHT, "right when the push leans up but x dominates" },
        { 0.5f, -0.9f, XINPUT_GAMEPAD_DPAD_DOWN, "down when the push leans right but y dominates" },
    };
    for (const Case& c : cases) {
        Hold(kRight, Stick(0.0f, 0.0f, true));
        Hold(kRight, Stick(c.x, c.y, true));
        const XINPUT_GAMEPAD pad = Read().Gamepad;
        EXPECT_EQ(pad.wButtons & kDPad, c.dpad) << c.name;
        EXPECT_EQ(pad.sThumbRX, 0) << c.name << ": the right stick reads centred";
        EXPECT_EQ(pad.sThumbRY, 0) << c.name << ": the right stick reads centred";
        Hold(kRight, {});
    }
}

TEST_F(VirtualGamepadTest, AGripAndTheRightStickClickPushGiveTheBumperTogetherWithTheDPad) {
    ASSERT_NO_FATAL_FAILURE(StartMod());
    TurnOn();

    FakeOpenXrControllers::Inputs left;
    left.grip = 1.0f;
    headset.SetHandInputs(kLeft, left);
    Hold(kRight, Stick(0.0f, 0.0f, true));
    Hold(kRight, Stick(0.0f, 1.0f, true));
    EXPECT_EQ(Read().Gamepad.wButtons, XINPUT_GAMEPAD_LEFT_SHOULDER | XINPUT_GAMEPAD_DPAD_UP) << "LB + D-pad up";

    headset.SetHandInputs(kLeft, {});
    FakeOpenXrControllers::Inputs right = Stick(-1.0f, 0.0f, true);
    right.grip = 1.0f;
    Hold(kRight, right);
    EXPECT_EQ(Read().Gamepad.wButtons, XINPUT_GAMEPAD_RIGHT_SHOULDER | XINPUT_GAMEPAD_DPAD_LEFT) << "RB + D-pad left";
}

TEST_F(VirtualGamepadTest, AWobbleBetweenTheEngageAndReleaseThresholdsNeitherDropsNorFlipsTheDirection) {
    ASSERT_NO_FATAL_FAILURE(StartMod());
    TurnOn();

    const auto dpad = [&](float x, float y) {
        Hold(kRight, Stick(x, y, true));
        return static_cast<WORD>(Read().Gamepad.wButtons & kDPad);
    };
    Hold(kRight, Stick(0.0f, 0.0f, true));
    EXPECT_EQ(dpad(0.65f, 0.0f), 0) << "short of the engage threshold is no push";
    EXPECT_EQ(dpad(0.8f, 0.0f), XINPUT_GAMEPAD_DPAD_RIGHT);
    EXPECT_EQ(dpad(0.5f, 0.0f), XINPUT_GAMEPAD_DPAD_RIGHT) << "between the thresholds: held";
    EXPECT_EQ(dpad(0.5f, 0.6f), XINPUT_GAMEPAD_DPAD_RIGHT) << "a wobble toward up that does not engage up does not flip it";
    EXPECT_EQ(dpad(0.45f, -0.6f), XINPUT_GAMEPAD_DPAD_RIGHT);
    EXPECT_EQ(dpad(0.3f, 0.0f), 0) << "below the release threshold: let go";
    EXPECT_EQ(dpad(0.5f, 0.0f), 0) << "and back between the thresholds is still not a push";
    EXPECT_EQ(dpad(-0.8f, 0.0f), XINPUT_GAMEPAD_DPAD_LEFT);
    EXPECT_EQ(dpad(0.1f, 0.8f), XINPUT_GAMEPAD_DPAD_UP) << "a hard push the other way engages that direction at once";
}

TEST_F(VirtualGamepadTest, AClickLetGoWithoutAPushIsRSPressedOnceOnReleaseForAShortTime) {
    ASSERT_NO_FATAL_FAILURE(StartMod());
    TurnOn();

    Hold(kRight, Stick(0.0f, 0.0f, true));
    EXPECT_EQ(Read().Gamepad.wButtons & XINPUT_GAMEPAD_RIGHT_THUMB, 0) << "RS is held back while the click is down";
    NextFrame(&headset);
    EXPECT_EQ(Read().Gamepad.wButtons & XINPUT_GAMEPAD_RIGHT_THUMB, 0);

    Hold(kRight, {});
    EXPECT_EQ(Read().Gamepad.wButtons, XINPUT_GAMEPAD_RIGHT_THUMB) << "RS arrives on release";
    NextFrame(&headset);
    EXPECT_EQ(Read().Gamepad.wButtons, XINPUT_GAMEPAD_RIGHT_THUMB) << "and stays long enough to be seen";

    AdvanceGameTime(300);
    NextFrame(&headset);
    EXPECT_EQ(Read().Gamepad.wButtons, 0) << "then it is gone: one press, not a held button";
    NextFrame(&headset);
    EXPECT_EQ(Read().Gamepad.wButtons, 0);
}

TEST_F(VirtualGamepadTest, AClickThatPushedNeverReportsRSNeitherWhileHeldNorOnRelease) {
    ASSERT_NO_FATAL_FAILURE(StartMod());
    TurnOn();

    Hold(kRight, Stick(0.0f, 0.0f, true));
    Hold(kRight, Stick(1.0f, 0.0f, true));
    EXPECT_EQ(Read().Gamepad.wButtons, XINPUT_GAMEPAD_DPAD_RIGHT);

    Hold(kRight, Stick(0.0f, 0.0f, true));
    EXPECT_EQ(Read().Gamepad.wButtons, 0) << "stick back to centre with the click still down: nothing";

    Hold(kRight, {});
    EXPECT_EQ(Read().Gamepad.wButtons, 0) << "released after a push: no RS";
    NextFrame(&headset);
    EXPECT_EQ(Read().Gamepad.wButtons, 0);

    Hold(kRight, Stick(0.0f, 0.0f, true));
    Read();
    Hold(kRight, {});
    EXPECT_EQ(Read().Gamepad.wButtons, XINPUT_GAMEPAD_RIGHT_THUMB) << "a fresh click without a push is RS again";
}

TEST_F(VirtualGamepadTest, TheLeftStickAndItsClickAreUnaffectedByTheChord) {
    ASSERT_NO_FATAL_FAILURE(StartMod());
    TurnOn();

    Hold(kLeft, Stick(1.0f, 0.0f, true));
    XINPUT_GAMEPAD pad = Read().Gamepad;
    EXPECT_EQ(pad.wButtons, XINPUT_GAMEPAD_LEFT_THUMB) << "LS is pressed at once and no D-pad";
    EXPECT_EQ(pad.sThumbLX, 32767) << "the left stick stays analog under its click";

    Hold(kRight, Stick(0.0f, 0.0f, true));
    Hold(kRight, Stick(0.0f, 1.0f, true));
    pad = Read().Gamepad;
    EXPECT_EQ(pad.wButtons, XINPUT_GAMEPAD_LEFT_THUMB | XINPUT_GAMEPAD_DPAD_UP);
    EXPECT_EQ(pad.sThumbLX, 32767);

    Hold(kRight, Stick(0.0f, 1.0f, false));
    pad = Read().Gamepad;
    EXPECT_EQ(pad.wButtons & kDPad, 0);
    EXPECT_EQ(pad.sThumbRY, 32767);
}

TEST_F(VirtualGamepadTest, AGripIsPressedAboveSixtyPercentAndReleasedBelowFortyWithNoFlickerBetween) {
    ASSERT_NO_FATAL_FAILURE(StartMod());
    TurnOn();

    const auto leftBumper = [&](float grip) {
        FakeOpenXrControllers::Inputs inputs;
        inputs.grip = grip;
        headset.SetHandInputs(kLeft, inputs);
        NextFrame(&headset);
        return (Read().Gamepad.wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER) != 0;
    };
    EXPECT_FALSE(leftBumper(0.5f)) << "half way from rest is not a press";
    EXPECT_TRUE(leftBumper(0.7f));
    EXPECT_TRUE(leftBumper(0.5f)) << "still held between the two thresholds";
    EXPECT_FALSE(leftBumper(0.3f));
    EXPECT_FALSE(leftBumper(0.5f)) << "still released between the two thresholds";
    EXPECT_TRUE(leftBumper(1.0f));
}

TEST_F(VirtualGamepadTest, ThePacketNumberAdvancesWhenTheStateChangesAndOnlyThen) {
    ASSERT_NO_FATAL_FAILURE(StartMod());
    TurnOn();

    const DWORD rest = Read().dwPacketNumber;
    NextFrame(&headset);
    EXPECT_EQ(Read().dwPacketNumber, rest) << "nothing moved";

    Hold(kRight, Trigger(0.5f));
    const DWORD pulled = Read().dwPacketNumber;
    EXPECT_NE(pulled, rest) << "the trigger moved";
    NextFrame(&headset);
    EXPECT_EQ(Read().dwPacketNumber, pulled) << "and then nothing moved again";

    headset.SetHandPose(kRight, fs25vr::HeadPose(fs25vr::Vector3(0.3f, 1.0f, -0.4f), fs25vr::Quaternion(0, 0, 0, 1)));
    NextFrame(&headset);
    EXPECT_EQ(Read().dwPacketNumber, pulled);

    Hold(kRight, Trigger(0.0f));
    EXPECT_NE(Read().dwPacketNumber, pulled) << "letting go is a change too";
}

TEST_F(VirtualGamepadTest, ItReportsAnOrdinaryGamepadWithFullRangeInputsAndOnlyInItsOwnSlot) {
    ASSERT_NO_FATAL_FAILURE(StartMod());
    TurnOn();

    XINPUT_CAPABILITIES caps{};
    ASSERT_EQ(Pad().GetCapabilities(3, 0, &caps), static_cast<DWORD>(ERROR_SUCCESS));
    EXPECT_EQ(caps.Type, XINPUT_DEVTYPE_GAMEPAD);
    EXPECT_EQ(caps.SubType, XINPUT_DEVSUBTYPE_GAMEPAD);
    EXPECT_EQ(caps.Gamepad.bLeftTrigger, 255);
    EXPECT_EQ(caps.Gamepad.bRightTrigger, 255);
    EXPECT_NE(caps.Gamepad.sThumbLX, 0) << "a stick that reports a range";

    for (DWORD slot = 0; slot < 3; ++slot) {
        EXPECT_EQ(Pad().GetCapabilities(slot, 0, &caps), static_cast<DWORD>(ERROR_DEVICE_NOT_CONNECTED)) << "slot " << slot;
    }
}

TEST_F(VirtualGamepadTest, ItIsOnByDefaultAndTheGameSeesThePadWithoutThePlayerTurningItOn) {
    ASSERT_NO_FATAL_FAILURE(StartMod());
    Hold(kRight, Trigger(1.0f));

    EXPECT_EQ(Read().Gamepad.bRightTrigger, 255);
    EXPECT_EQ(EvalLua(L, "select(1, VRBridge.getVirtualGamepad())"), "true");
    bool appeared = false;
    for (const std::string& line : s_capturedLogs) {
        if (line.find("Virtual Gamepad: present in XInput slot 3") != std::string::npos) appeared = true;
    }
    EXPECT_TRUE(appeared) << "the game log says it appeared and where";
}

TEST_F(VirtualGamepadTest, TurningItOffRemovesThePadFromTheGameAgain) {
    ASSERT_NO_FATAL_FAILURE(StartMod());
    TurnOn();
    ASSERT_EQ(Read().dwPacketNumber, 0u);

    EXPECT_NE(Command("'vrVirtualGamepad', 'off'").find("off"), std::string::npos);
    NextFrame(&headset);
    XINPUT_STATE state{};
    EXPECT_EQ(Pad().GetState(3, &state), static_cast<DWORD>(ERROR_DEVICE_NOT_CONNECTED));
    XINPUT_CAPABILITIES caps{};
    EXPECT_EQ(Pad().GetCapabilities(3, 0, &caps), static_cast<DWORD>(ERROR_DEVICE_NOT_CONNECTED));
}

TEST_F(VirtualGamepadTest, TheSettingIsSavedAndTheNextGameSessionStartsWithThePadOrWithout) {
    ASSERT_NO_FATAL_FAILURE(StartMod());
    TurnOn();
    ASSERT_NO_FATAL_FAILURE(RestartGameSession());
    EXPECT_EQ(Read().Gamepad.bLeftTrigger, 0) << "the pad is there again without anyone turning it on";

    Command("'vrVirtualGamepad', 'off'");
    ASSERT_NO_FATAL_FAILURE(RestartGameSession());
    XINPUT_STATE state{};
    EXPECT_EQ(Pad().GetState(3, &state), static_cast<DWORD>(ERROR_DEVICE_NOT_CONNECTED)) << "off stays off";
}

TEST_F(VirtualGamepadTest, AnUntrackedHandReadsNeutralWhileTheOtherHandStillPlays) {
    ASSERT_NO_FATAL_FAILURE(StartMod());
    TurnOn();

    FakeOpenXrControllers::Inputs squeezed;
    squeezed.trigger = 1.0f;
    squeezed.grip = 1.0f;
    squeezed.thumbX = 1.0f;
    squeezed.buttonLower = true;
    headset.SetHandInputs(kLeft, squeezed);
    headset.SetHandInputs(kRight, squeezed);
    NextFrame(&headset);
    ASSERT_EQ(Read().Gamepad.bLeftTrigger, 255);

    headset.SetHandTracked(kLeft, false);
    NextFrame(&headset);
    const XINPUT_GAMEPAD pad = Read().Gamepad;
    EXPECT_EQ(pad.bLeftTrigger, 0);
    EXPECT_EQ(pad.sThumbLX, 0);
    EXPECT_EQ(pad.wButtons & (XINPUT_GAMEPAD_LEFT_SHOULDER | XINPUT_GAMEPAD_X), 0) << "nothing of the left hand";
    EXPECT_EQ(pad.bRightTrigger, 255);
    EXPECT_EQ(pad.sThumbRX, 32767);
    EXPECT_EQ(pad.wButtons, XINPUT_GAMEPAD_RIGHT_SHOULDER | XINPUT_GAMEPAD_A);
}

TEST_F(VirtualGamepadTest, WithMotionControllersOffThePadStaysInTheGameButReadsNeutral) {
    ASSERT_NO_FATAL_FAILURE(StartMod());
    TurnOn();
    FakeOpenXrControllers::Inputs squeezed;
    squeezed.trigger = 1.0f;
    squeezed.buttonLower = true;
    headset.SetHandInputs(kRight, squeezed);
    NextFrame(&headset);
    ASSERT_EQ(Read().Gamepad.bRightTrigger, 255);

    EXPECT_NE(Command("'vrMotionControllers', 'off'").find("off"), std::string::npos);
    NextFrame(&headset);
    const XINPUT_STATE off = Read();
    EXPECT_EQ(off.Gamepad.bRightTrigger, 0);
    EXPECT_EQ(off.Gamepad.wButtons, 0);
    EXPECT_NE(EvalLua(L, "VRCompanion:getMotionControllerStatus()").find("present in XInput slot 3"), std::string::npos)
        << "so the game's device list does not flicker";

    EXPECT_NE(Command("'vrMotionControllers', 'on'").find("on"), std::string::npos);
    NextFrame(&headset);
    EXPECT_EQ(Read().Gamepad.bRightTrigger, 255);
}

TEST_F(VirtualGamepadTest, ThereIsNoPadWithoutAnOpenXrSessionAndNoPadWhenTheRuntimeRefusedTheActionSet) {
    fs25vr::VRBridge withoutRuntime(nullptr, nullptr);
    fs25vr::VRBridge passThrough(std::make_shared<fs25vr::OpenXrManager>(std::make_shared<fs25vr::FakeOpenXrRuntime>()), nullptr);
    for (fs25vr::VRBridge* bridgeUnderTest : { &withoutRuntime, &passThrough }) {
        bridgeUnderTest->GetVirtualGamepad().Configure(true, true);
        const auto status = bridgeUnderTest->GetVirtualGamepad().GetStatus();
        EXPECT_FALSE(status.present);
        EXPECT_STREQ(status.reason, "no OpenXR session");
        XINPUT_STATE state{};
        for (DWORD slot = 0; slot < 4; ++slot) {
            EXPECT_EQ(bridgeUnderTest->GetVirtualGamepad().GetState(slot, &state), static_cast<DWORD>(ERROR_DEVICE_NOT_CONNECTED));
        }
    }

    FakeTrackedHeadset refused(FakeTrackedHeadsetOptions{ .refuseActionSet = true });
    fs25vr::VRBridge refusedBridge(refused.manager, nullptr);
    refusedBridge.GetVirtualGamepad().Configure(true, true);
    const auto status = refusedBridge.GetVirtualGamepad().GetStatus();
    EXPECT_FALSE(status.present);
    EXPECT_NE(std::string(status.reason).find("refused"), std::string::npos) << status.reason;
}

TEST_F(VirtualGamepadTest, ThePadTakesTheHighestSlotNoRealPadOccupiesSoARealPadKeepsTheFirstOne) {
    Pad().SetRealPadProbeForTesting([](DWORD slot) { return slot == 0 || slot == 3; });
    ASSERT_NO_FATAL_FAILURE(StartMod());

    EXPECT_EQ(EvalLua(L, "select(2, VRBridge.getVirtualGamepad())"), "2");
    EXPECT_EQ(Read(2).dwPacketNumber, 0u);
    XINPUT_STATE state{};
    EXPECT_EQ(Pad().GetState(3, &state), static_cast<DWORD>(ERROR_DEVICE_NOT_CONNECTED)) << "a real pad's slot passes through";
    EXPECT_EQ(Pad().GetState(0, &state), static_cast<DWORD>(ERROR_DEVICE_NOT_CONNECTED));
}

TEST_F(VirtualGamepadTest, WithAllFourSlotsTakenByRealPadsThereIsNoPadAndTheLogSaysSoOnce) {
    Pad().SetRealPadProbeForTesting([](DWORD) { return true; });
    ASSERT_NO_FATAL_FAILURE(StartMod());
    for (int i = 0; i < 5; ++i) NextFrame(&headset);

    XINPUT_STATE state{};
    for (DWORD slot = 0; slot < 4; ++slot) {
        EXPECT_EQ(Pad().GetState(slot, &state), static_cast<DWORD>(ERROR_DEVICE_NOT_CONNECTED));
    }
    EXPECT_NE(EvalLua(L, "VRCompanion:getMotionControllerStatus()").find("not present (all four XInput slots hold real pads)"),
              std::string::npos);
    int lines = 0;
    for (const std::string& line : s_capturedLogs) {
        if (line.find("all four XInput slots hold real pads") != std::string::npos) ++lines;
    }
    EXPECT_EQ(lines, 1);

    Pad().SetRealPadProbeForTesting([](DWORD slot) { return slot != 1; });
    AdvanceGameTime(2000);
    NextFrame(&headset);
    EXPECT_EQ(EvalLua(L, "select(2, VRBridge.getVirtualGamepad())"), "1");
}

TEST_F(VirtualGamepadTest, TheGameLogAndTheStatusCommandSayWhetherThePadIsThereAndInWhichSlot) {
    ASSERT_NO_FATAL_FAILURE(StartMod());
    bool appeared = false;
    for (const std::string& line : s_capturedLogs) {
        if (line.find("Virtual Gamepad: present in XInput slot 3") != std::string::npos) appeared = true;
    }
    EXPECT_TRUE(appeared) << "the game log names the slot the pad took";
    EXPECT_NE(Command("'vrMotionControllerStatus'").find("Virtual Gamepad: present in XInput slot 3"), std::string::npos);
    EXPECT_NE(Command("'vrVirtualGamepad'").find("present in XInput slot 3"), std::string::npos);

    Command("'vrVirtualGamepad', 'off'");
    NextFrame(&headset);
    EXPECT_NE(Command("'vrMotionControllerStatus'").find("Virtual Gamepad: not present (off)"), std::string::npos);
}

TEST_F(VirtualGamepadTest, TheGameReadsTheSnapshotOfTheLastFrameAndAReadNeverSyncsOpenXr) {
    ASSERT_NO_FATAL_FAILURE(StartMod());
    TurnOn();
    Hold(kRight, Trigger(1.0f));
    ASSERT_EQ(Read().Gamepad.bRightTrigger, 255);

    headset.manager->EndFrame();
    headset.SetHandInputs(kRight, {});
    EXPECT_EQ(Read().Gamepad.bRightTrigger, 255) << "still the last frame's snapshot";
    EXPECT_EQ(Read().Gamepad.bRightTrigger, 255);

    NextFrame(&headset);
    EXPECT_EQ(Read().Gamepad.bRightTrigger, 0) << "the next frame publishes the new one";
}

TEST_F(VirtualGamepadTest, AGripAsThePadReadsItIsExposedThroughTheBridgeSoTheCompanionModKeepsNoThresholdsOfItsOwn) {
    ASSERT_NO_FATAL_FAILURE(StartMod());
    TurnOn();

    const auto gripHeld = [&](uint32_t hand, float grip) {
        FakeOpenXrControllers::Inputs inputs;
        inputs.grip = grip;
        Hold(hand, inputs);
        return EvalLua(L, "select(" + std::string(hand == kLeft ? "4" : "5") + ", VRBridge.getVirtualGamepad())");
    };
    EXPECT_EQ(gripHeld(kLeft, 0.5f), "false") << "half way from rest is not held";
    EXPECT_EQ(gripHeld(kLeft, 0.7f), "true");
    EXPECT_EQ(gripHeld(kLeft, 0.5f), "true") << "the pad's own hysteresis";
    EXPECT_EQ(gripHeld(kLeft, 0.3f), "false");
    EXPECT_EQ(gripHeld(kRight, 1.0f), "true");
    EXPECT_EQ(EvalLua(L, "select(4, VRBridge.getVirtualGamepad())"), "false") << "the left hand is its own";
}

TEST_F(VirtualGamepadTest, ARealPadPluggedIntoThePadsSlotMakesItGiveTheSlotUpAndTakeTheHighestFreeOne) {
    bool realPadInSlot3 = false;
    Pad().SetRealPadProbeForTesting([&](DWORD slot) { return slot == 3 && realPadInSlot3; });
    ASSERT_NO_FATAL_FAILURE(StartMod());
    ASSERT_EQ(EvalLua(L, "select(2, VRBridge.getVirtualGamepad())"), "3");

    realPadInSlot3 = true;
    AdvanceGameTime(2000);
    NextFrame(&headset);

    EXPECT_EQ(EvalLua(L, "select(2, VRBridge.getVirtualGamepad())"), "2") << "the real pad keeps the slot it plugged into";
    Hold(kRight, Trigger(1.0f));
    EXPECT_EQ(Read(2).Gamepad.bRightTrigger, 255);
    XINPUT_STATE state{};
    EXPECT_EQ(Pad().GetState(3, &state), static_cast<DWORD>(ERROR_DEVICE_NOT_CONNECTED)) << "slot 3 is the real pad's now";
}

TEST_F(VirtualGamepadTest, FullSlotXInputPollingIsThrottledAndProbesRunOutsideTheMutex) {
    int probeCalls = 0;
    Pad().SetRealPadProbeForTesting([&](DWORD) {
        ++probeCalls;
        Pad().SetInputsInUse(kLeft, 0);
        return true;
    });
    ASSERT_NO_FATAL_FAILURE(StartMod());

    probeCalls = 0;
    AdvanceGameTime(2000);
    NextFrame(&headset);
    EXPECT_EQ(probeCalls, 4);

    for (int i = 0; i < 10; ++i) {
        NextFrame(&headset);
        XINPUT_STATE state{};
        EXPECT_EQ(Pad().GetState(0, &state), static_cast<DWORD>(ERROR_DEVICE_NOT_CONNECTED));
        EXPECT_EQ(EvalLua(L, "select(1, VRBridge.getVirtualGamepad())"), "false");
    }
    EXPECT_EQ(probeCalls, 4);

    AdvanceGameTime(1000);
    NextFrame(&headset);
    EXPECT_EQ(probeCalls, 8);
}

TEST_F(VirtualGamepadTest, SuppressedRightStickClickSuppressesPendingAndTriggeredReleasePulses) {
    ASSERT_NO_FATAL_FAILURE(StartMod());
    TurnOn();

    Hold(kRight, Stick(0.0f, 0.0f, true));
    ASSERT_EQ(Read().Gamepad.wButtons & XINPUT_GAMEPAD_RIGHT_THUMB, 0);

    Pad().SetInputsInUse(kRight, fs25vr::VirtualGamepad::kInputStickClick);
    EXPECT_EQ(Read().Gamepad.wButtons & XINPUT_GAMEPAD_RIGHT_THUMB, 0);

    Hold(kRight, {});
    Pad().SetInputsInUse(kRight, 0);
    EXPECT_EQ(Read().Gamepad.wButtons & XINPUT_GAMEPAD_RIGHT_THUMB, 0);

    Hold(kRight, Stick(0.0f, 0.0f, true));
    ASSERT_EQ(Read().Gamepad.wButtons & XINPUT_GAMEPAD_RIGHT_THUMB, 0);
    Hold(kRight, {});
    ASSERT_EQ(Read().Gamepad.wButtons & XINPUT_GAMEPAD_RIGHT_THUMB, XINPUT_GAMEPAD_RIGHT_THUMB);

    Pad().SetInputsInUse(kRight, fs25vr::VirtualGamepad::kInputStickClick);
    EXPECT_EQ(Read().Gamepad.wButtons & XINPUT_GAMEPAD_RIGHT_THUMB, 0);
    Pad().SetInputsInUse(kRight, 0);
    EXPECT_EQ(Read().Gamepad.wButtons & XINPUT_GAMEPAD_RIGHT_THUMB, 0);
}

class VirtualGamepadChordTest : public VirtualGamepadTest {
protected:
    void SetChord(const char* where) {
        ASSERT_EQ(RunLuauChunk(L, std::string("VRBridge.setVirtualGamepadOptions(0.5, '") + where + "')", "=setChord"), 0);
        NextFrame(&headset);
    }
};

TEST_F(VirtualGamepadChordTest, WithTheChordOnTheLeftStickHoldingItsClickMakesAPushTheDPadAndTheLeftStickReadsCentred) {
    ASSERT_NO_FATAL_FAILURE(StartMod());
    TurnOn();
    SetChord("left");

    struct Case { float x, y; WORD dpad; const char* name; };
    const Case cases[] = {
        { 0.0f, 1.0f, XINPUT_GAMEPAD_DPAD_UP, "up" },
        { 0.0f, -1.0f, XINPUT_GAMEPAD_DPAD_DOWN, "down" },
        { -1.0f, 0.0f, XINPUT_GAMEPAD_DPAD_LEFT, "left" },
        { 1.0f, 0.0f, XINPUT_GAMEPAD_DPAD_RIGHT, "right" },
    };
    for (const Case& c : cases) {
        Hold(kLeft, Stick(0.0f, 0.0f, true));
        Hold(kLeft, Stick(c.x, c.y, true));
        const XINPUT_GAMEPAD pad = Read().Gamepad;
        EXPECT_EQ(pad.wButtons, c.dpad) << c.name << ": no LS while the click is down";
        EXPECT_EQ(pad.sThumbLX, 0) << c.name;
        EXPECT_EQ(pad.sThumbLY, 0) << c.name;
        Hold(kLeft, {});
    }
}

TEST_F(VirtualGamepadChordTest, WithTheChordOnTheLeftStickAClickLetGoWithoutAPushIsLSPressedOnceOnRelease) {
    ASSERT_NO_FATAL_FAILURE(StartMod());
    TurnOn();
    SetChord("left");

    Hold(kLeft, Stick(0.0f, 0.0f, true));
    EXPECT_EQ(Read().Gamepad.wButtons, 0) << "LS is held back while the click is down";

    Hold(kLeft, {});
    EXPECT_EQ(Read().Gamepad.wButtons, XINPUT_GAMEPAD_LEFT_THUMB) << "LS arrives on release";

    AdvanceGameTime(300);
    NextFrame(&headset);
    EXPECT_EQ(Read().Gamepad.wButtons, 0) << "then it is gone";

    Hold(kLeft, Stick(0.0f, 0.0f, true));
    Hold(kLeft, Stick(1.0f, 0.0f, true));
    Hold(kLeft, {});
    EXPECT_EQ(Read().Gamepad.wButtons, 0) << "a click that pushed never reports LS";
}

TEST_F(VirtualGamepadChordTest, WithTheChordOnTheLeftStickTheRightStickAndItsClickAreOrdinary) {
    ASSERT_NO_FATAL_FAILURE(StartMod());
    TurnOn();
    SetChord("left");

    Hold(kRight, Stick(0.0f, 1.0f, true));
    const XINPUT_GAMEPAD pad = Read().Gamepad;
    EXPECT_EQ(pad.wButtons, XINPUT_GAMEPAD_RIGHT_THUMB) << "RS at once, no D-pad";
    EXPECT_EQ(pad.sThumbRY, 32767) << "the right stick stays analog under its click";
}

TEST_F(VirtualGamepadChordTest, WithTheChordOffNeitherStickMakesADPadAndBothClicksPassThrough) {
    ASSERT_NO_FATAL_FAILURE(StartMod());
    TurnOn();
    SetChord("off");

    Hold(kLeft, Stick(1.0f, 0.0f, true));
    Hold(kRight, Stick(0.0f, 1.0f, true));
    const XINPUT_GAMEPAD pad = Read().Gamepad;
    EXPECT_EQ(pad.wButtons, XINPUT_GAMEPAD_LEFT_THUMB | XINPUT_GAMEPAD_RIGHT_THUMB);
    EXPECT_EQ(pad.sThumbLX, 32767);
    EXPECT_EQ(pad.sThumbRY, 32767);
}

TEST_F(VirtualGamepadChordTest, ABridgeCallWithoutAChordArgumentOrWithAnUnknownOneLeavesTheRightStickChord) {
    ASSERT_NO_FATAL_FAILURE(StartMod());
    TurnOn();

    for (const char* call : { "VRBridge.setVirtualGamepadOptions(0.5)", "VRBridge.setVirtualGamepadOptions(0.5, 'sideways')",
                              "VRBridge.setVirtualGamepadOptions(0.5, 3)" }) {
        SetChord("off");
        ASSERT_EQ(RunLuauChunk(L, call, "=call"), 0);
        NextFrame(&headset);
        Hold(kRight, Stick(0.0f, 0.0f, true));
        Hold(kRight, Stick(0.0f, 1.0f, true));
        EXPECT_EQ(Read().Gamepad.wButtons, XINPUT_GAMEPAD_DPAD_UP) << call;
        Hold(kRight, {});
    }
}

TEST_F(VirtualGamepadChordTest, WithTheChordOnTheLeftStickTheCompanionModUsingTheLeftStickClickSuppressesItsReleasePulse) {
    ASSERT_NO_FATAL_FAILURE(StartMod());
    TurnOn();
    SetChord("left");

    Hold(kLeft, Stick(0.0f, 0.0f, true));
    ASSERT_EQ(Read().Gamepad.wButtons & XINPUT_GAMEPAD_LEFT_THUMB, 0);
    Pad().SetInputsInUse(kLeft, fs25vr::VirtualGamepad::kInputStickClick);
    ASSERT_EQ(Read().Gamepad.wButtons & XINPUT_GAMEPAD_LEFT_THUMB, 0);
    Hold(kLeft, {});
    Pad().SetInputsInUse(kLeft, 0);
    EXPECT_EQ(Read().Gamepad.wButtons & XINPUT_GAMEPAD_LEFT_THUMB, 0);

    Hold(kLeft, Stick(0.0f, 0.0f, true));
    Read();
    Hold(kLeft, {});
    ASSERT_EQ(Read().Gamepad.wButtons & XINPUT_GAMEPAD_LEFT_THUMB, XINPUT_GAMEPAD_LEFT_THUMB);
    Pad().SetInputsInUse(kLeft, fs25vr::VirtualGamepad::kInputStickClick);
    EXPECT_EQ(Read().Gamepad.wButtons & XINPUT_GAMEPAD_LEFT_THUMB, 0);
}

TEST_F(VirtualGamepadChordTest, TheDpadCommandWithoutAnArgumentPrintsTheStickAndChangesNothing) {
    ASSERT_NO_FATAL_FAILURE(StartMod());
    const std::string fresh = Command("'vrVirtualGamepadDpad'");
    EXPECT_NE(fresh.find("Virtual Gamepad D-pad chord is right"), std::string::npos) << fresh;
    EXPECT_NE(fresh.find("Usage: vrVirtualGamepadDpad [right|left|off] (saved, right by default)"), std::string::npos) << fresh;
    EXPECT_EQ(EvalLua(L, "tostring(savedXml['vrSettings.virtualGamepadDpad'])"), "nil");
}

TEST_F(VirtualGamepadChordTest, TheDpadCommandMovesTheChordAtOnceAndSavesIt) {
    ASSERT_NO_FATAL_FAILURE(StartMod());
    TurnOn();

    const std::string reply = Command("'vrVirtualGamepadDpad', 'left'");
    EXPECT_NE(reply.find("Virtual Gamepad D-pad chord set to: left (Saved)"), std::string::npos) << reply;
    EXPECT_EQ(EvalLua(L, "tostring(savedXml['vrSettings.virtualGamepadDpad'])"), "left");
    NextFrame(&headset);
    Hold(kLeft, Stick(0.0f, 0.0f, true));
    Hold(kLeft, Stick(0.0f, 1.0f, true));
    EXPECT_EQ(Read().Gamepad.wButtons, XINPUT_GAMEPAD_DPAD_UP) << "the next frame has the left stick chord";
    Hold(kLeft, {});

    Command("'vrVirtualGamepadDpad', 'OFF'");
    EXPECT_EQ(EvalLua(L, "tostring(savedXml['vrSettings.virtualGamepadDpad'])"), "off");
    NextFrame(&headset);
    Hold(kRight, Stick(0.0f, 1.0f, true));
    EXPECT_EQ(Read().Gamepad.wButtons, XINPUT_GAMEPAD_RIGHT_THUMB) << "off: the click passes through";
    Hold(kRight, {});

    Command("'vrVirtualGamepadDpad', 'right'");
    NextFrame(&headset);
    Hold(kRight, Stick(0.0f, 0.0f, true));
    Hold(kRight, Stick(0.0f, 1.0f, true));
    EXPECT_EQ(Read().Gamepad.wButtons, XINPUT_GAMEPAD_DPAD_UP);
}

TEST_F(VirtualGamepadChordTest, TheDpadCommandRefusesAnythingButRightLeftOrOff) {
    ASSERT_NO_FATAL_FAILURE(StartMod());
    Command("'vrVirtualGamepadDpad', 'left'");
    for (const char* bad : { "up", "both", "1", "true", "lefty" }) {
        const std::string reply = Command(std::string("'vrVirtualGamepadDpad', '") + bad + "'");
        EXPECT_NE(reply.find("Usage: vrVirtualGamepadDpad [right|left|off]"), std::string::npos) << bad << ": " << reply;
        EXPECT_EQ(EvalLua(L, "tostring(savedXml['vrSettings.virtualGamepadDpad'])"), "left") << bad;
    }
}

TEST_F(VirtualGamepadChordTest, TheSavedChordStickSurvivesARestartAndReachesTheInjectorOnTheNextMap) {
    ASSERT_NO_FATAL_FAILURE(StartMod());
    Command("'vrVirtualGamepadDpad', 'left'");
    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:deleteMap(); VRCompanion = nil; VRBridge.setVirtualGamepadOptions()", "=endSession"), 0);
    ASSERT_EQ(RunLuauChunk(L, kConsoleStubs, "=consoleStubs"), 0);
    ASSERT_EQ(LoadCompanionModChecked(L), 0);
    EXPECT_EQ(EvalLua(L, "VRCompanion.virtualGamepadDpad"), "right") << "a fresh Companion Mod starts from the default";
    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:loadMap('again')", "=loadMap"), 0);
    NextFrame(&headset);

    EXPECT_EQ(EvalLua(L, "VRCompanion.virtualGamepadDpad"), "left");
    Hold(kLeft, Stick(0.0f, 0.0f, true));
    Hold(kLeft, Stick(1.0f, 0.0f, true));
    EXPECT_EQ(Read().Gamepad.wButtons, XINPUT_GAMEPAD_DPAD_RIGHT);
}

TEST_F(VirtualGamepadChordTest, AMapUnloadSendsTheChordStickAgainOnTheNextMap) {
    ASSERT_NO_FATAL_FAILURE(StartMod());
    TurnOn();
    Command("'vrVirtualGamepadDpad', 'left'");
    NextFrame(&headset);

    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:deleteMap(); VRBridge.setVirtualGamepadOptions()", "=unload"), 0);
    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:loadMap('again')", "=loadMap"), 0);
    NextFrame(&headset);

    Hold(kLeft, Stick(0.0f, 0.0f, true));
    Hold(kLeft, Stick(0.0f, -1.0f, true));
    EXPECT_EQ(Read().Gamepad.wButtons, XINPUT_GAMEPAD_DPAD_DOWN);
}


namespace {

constexpr const char* kKeyLoggingXmlStubs = R"luau(
    _G.savedXml = _G.savedXml or {}
    _G.readKeys = {}
    _G.writtenKeys = {}
    _G.getUserProfileAppPath = function() return "C:/mockAppPath/" end
    _G.createFolder = function() return true end
    _G.createXMLFile = function() return 1 end
    _G.setXMLFloat = function(file, key, value) _G.writtenKeys[#_G.writtenKeys + 1] = key; _G.savedXml[key] = value end
    _G.setXMLBool = function(file, key, value) _G.writtenKeys[#_G.writtenKeys + 1] = key; _G.savedXml[key] = value end
    _G.setXMLString = function(file, key, value) _G.writtenKeys[#_G.writtenKeys + 1] = key; _G.savedXml[key] = value end
    _G.saveXMLFile = function() return true end
    _G.delete = function() end
    _G.loadXMLFile = function() return 2 end
    _G.getXMLFloat = function(file, key) _G.readKeys[#_G.readKeys + 1] = key; local v = _G.savedXml[key]; return type(v) == "number" and v or nil end
    _G.getXMLBool = function(file, key) _G.readKeys[#_G.readKeys + 1] = key; local v = _G.savedXml[key]; if type(v) == "boolean" then return v end return nil end
    _G.getXMLString = function(file, key) _G.readKeys[#_G.readKeys + 1] = key; local v = _G.savedXml[key]; return type(v) == "string" and v or nil end
)luau";

constexpr const char* kCabAndRecenterCounter = R"luau(
    _G.cam = { isInside = true, cameraNode = 101, origRotY = 0.0, rotY = 0.0 }
    _G.g_currentMission = { controlledVehicle = { getActiveCamera = function() return _G.cam end } }
    _G.recenterCalls = 0
    local realRecenter = VRBridge.recenter
    VRBridge.recenter = function(...)
        _G.recenterCalls = _G.recenterCalls + 1
        return realRecenter(...)
    end
)luau";

constexpr double kQuarterTurn = 3.14159265 / 2.0;

class VirtualGamepadButtonsTest : public CompanionModTest {
protected:
    FakeTrackedHeadset headset;
    std::unique_ptr<fs25vr::VRBridge> bridgeOwner = std::make_unique<fs25vr::VRBridge>(headset.manager, nullptr);
    fs25vr::VRBridge& Bridge() { return *bridgeOwner; }
    fs25vr::VirtualGamepad& Pad() { return Bridge().GetVirtualGamepad(); }

    void StartMod(const std::string& settingsFile = "") {
        ASSERT_TRUE(Bridge().Inject(L));
        Pad().SetClockForTesting([this] { return GameTime(); });
        ASSERT_EQ(LoadCompanionModChecked(L), 0);
        ASSERT_EQ(RunLuauChunk(L, kConsoleStubs, "=consoleStubs"), 0);
        ASSERT_EQ(RunLuauChunk(L, kKeyLoggingXmlStubs, "=xmlStubs"), 0);
        ASSERT_EQ(RunLuauChunk(L, settingsFile, "=settingsFile"), 0);
        ASSERT_EQ(RunLuauChunk(L, kCabAndRecenterCounter, "=cab"), 0);
        ASSERT_EQ(RunLuauChunk(L, "VRCompanion:loadMap('x')", "=loadMap"), 0);
        SetGameTime(10000);
        NextFrame(&headset);
    }

    void TurnPadOff() {
        EXPECT_NE(EvalLua(L, "runCommand('vrVirtualGamepad', 'off')").find("off"), std::string::npos);
        NextFrame(&headset);
    }

    void Hold(uint32_t hand, const FakeOpenXrControllers::Inputs& inputs) {
        headset.SetHandInputs(hand, inputs);
        NextFrame(&headset);
    }
    void Release(uint32_t hand) { Hold(hand, FakeOpenXrControllers::Inputs{}); }

    void Tap(uint32_t hand, const FakeOpenXrControllers::Inputs& inputs) {
        Hold(hand, inputs);
        Release(hand);
    }

    double CabYaw() { return std::stod(EvalLua(L, "_G.cam.rotY")); }
    int RecenterCalls() { return std::stoi(EvalLua(L, "_G.recenterCalls")); }
    int HudState() { return std::stoi(EvalLua(L, "VRCompanion:getHudState()")); }

    XINPUT_STATE Read(DWORD slot = 3) {
        XINPUT_STATE state{};
        state.Gamepad.wButtons = 0xFFFF;
        EXPECT_EQ(Pad().GetState(slot, &state), static_cast<DWORD>(ERROR_SUCCESS));
        return state;
    }

    void ExpectNoCompanionModActionFromAnyHand() {
        const int hudBefore = HudState();
        for (uint32_t hand : { kLeft, kRight }) {
            Tap(hand, Thumb(1.0f));
            EXPECT_NEAR(CabYaw(), 0.0, 1e-6) << "no Snap Turn to the right, hand " << hand;
            AdvanceGameTime(300);
            Tap(hand, Thumb(-1.0f));
            EXPECT_NEAR(CabYaw(), 0.0, 1e-6) << "no Snap Turn to the left, hand " << hand;
            AdvanceGameTime(300);
            Tap(hand, Pressed(&FakeOpenXrControllers::Inputs::thumbClick));
            Tap(hand, Pressed(&FakeOpenXrControllers::Inputs::menu));
            AdvanceGameTime(400);
        }
        EXPECT_EQ(RecenterCalls(), 0) << "no Recenter Action";
        EXPECT_EQ(HudState(), hudBefore) << "no HUD Toggle Action";
    }

    void UseIndexControllers() {
        headset.runtime->controllers.BindProfile(0, "/interaction_profiles/valve/index_controller");
        headset.runtime->controllers.BindProfile(1, "/interaction_profiles/valve/index_controller");
    }
    static FakeOpenXrControllers::Inputs TrackpadPress(float force = 1.0f) {
        FakeOpenXrControllers::Inputs inputs;
        inputs.trackpadTouch = true;
        inputs.trackpadForce = force;
        return inputs;
    }
    void RestartSession(const std::string& settingsFile) {
        lua_close(L);
        L = luaL_newstate();
        luaL_openlibs(L);
        lua_pushcclosure(L, &MockPrint, "print", 0);
        lua_setglobal(L, "print");
        bridgeOwner = std::make_unique<fs25vr::VRBridge>(headset.manager, nullptr);
        StartMod(settingsFile);
    }

    static FakeOpenXrControllers::Inputs Thumb(float x, float y = 0.0f) {
        FakeOpenXrControllers::Inputs inputs;
        inputs.thumbX = x;
        inputs.thumbY = y;
        return inputs;
    }
    static FakeOpenXrControllers::Inputs Pressed(bool FakeOpenXrControllers::Inputs::*button) {
        FakeOpenXrControllers::Inputs inputs;
        inputs.*button = true;
        return inputs;
    }
};

}

TEST_F(VirtualGamepadButtonsTest, AFreshInstallHasTheVirtualGamepadOn) {
    ASSERT_NO_FATAL_FAILURE(StartMod());

    EXPECT_EQ(EvalLua(L, "VRCompanion.virtualGamepadEnabled"), "true");
    EXPECT_NE(EvalLua(L, "runCommand('vrVirtualGamepad')").find("present in XInput slot 3"), std::string::npos)
        << "the game sees the pad without anyone turning it on";
    headset.SetHandInputs(kRight, Pressed(&FakeOpenXrControllers::Inputs::buttonLower));
    NextFrame(&headset);
    EXPECT_EQ(Read(3).Gamepad.wButtons, XINPUT_GAMEPAD_A) << "and it carries the Motion Controllers' buttons";
}

TEST_F(VirtualGamepadButtonsTest, WithThePadOffAThumbstickPushFiresNoSnapTurnOnEitherHand) {
    ASSERT_NO_FATAL_FAILURE(StartMod());
    TurnPadOff();

    for (uint32_t hand : { kLeft, kRight }) {
        Tap(hand, Thumb(1.0f));
        EXPECT_NEAR(CabYaw(), 0.0, 1e-6) << "a push to the right, hand " << hand;
        AdvanceGameTime(300);
        Tap(hand, Thumb(-1.0f));
        EXPECT_NEAR(CabYaw(), 0.0, 1e-6) << "a push to the left, hand " << hand;
        AdvanceGameTime(300);
    }
}

TEST_F(VirtualGamepadButtonsTest, WithThePadOffAStickClickFiresNoRecenterActionOnEitherHand) {
    ASSERT_NO_FATAL_FAILURE(StartMod());
    TurnPadOff();

    Tap(kRight, Pressed(&FakeOpenXrControllers::Inputs::thumbClick));
    Tap(kLeft, Pressed(&FakeOpenXrControllers::Inputs::thumbClick));
    EXPECT_EQ(RecenterCalls(), 0);
}

TEST_F(VirtualGamepadButtonsTest, WithThePadOffTheMenuButtonFiresNoHudToggleActionOnEitherHand) {
    ASSERT_NO_FATAL_FAILURE(StartMod());
    TurnPadOff();
    const int hudBefore = HudState();

    Tap(kLeft, Pressed(&FakeOpenXrControllers::Inputs::menu));
    AdvanceGameTime(400);
    Tap(kRight, Pressed(&FakeOpenXrControllers::Inputs::menu));
    EXPECT_EQ(HudState(), hudBefore);
}

TEST_F(VirtualGamepadButtonsTest, WithThePadOffEveryInputTheOldMappingReadStillFiresNothingOnItsOwn) {
    ASSERT_NO_FATAL_FAILURE(StartMod());
    TurnPadOff();
    ExpectNoCompanionModActionFromAnyHand();
}

TEST_F(VirtualGamepadButtonsTest, WithThePadOnTheSameInputsReachTheGameAsPadInputsAndTheCompanionModFiresNothingItself) {
    ASSERT_NO_FATAL_FAILURE(StartMod());
    ExpectNoCompanionModActionFromAnyHand();

    Hold(kRight, Thumb(1.0f));
    EXPECT_EQ(Read().Gamepad.sThumbRX, 32767) << "the right stick push is the right stick";
    EXPECT_EQ(Read().Gamepad.sThumbLX, 0);
    Release(kRight);

    Hold(kLeft, Thumb(-1.0f));
    EXPECT_EQ(Read().Gamepad.sThumbLX, -32767) << "the left stick push is the left stick";
    Release(kLeft);

    Hold(kLeft, Pressed(&FakeOpenXrControllers::Inputs::thumbClick));
    EXPECT_EQ(Read().Gamepad.wButtons, XINPUT_GAMEPAD_LEFT_THUMB) << "a left stick click is LS";
    Release(kLeft);

    Hold(kLeft, Pressed(&FakeOpenXrControllers::Inputs::menu));
    EXPECT_EQ(Read().Gamepad.wButtons, XINPUT_GAMEPAD_START) << "the left menu button is Start";
    Release(kLeft);

    Hold(kRight, Pressed(&FakeOpenXrControllers::Inputs::thumbClick));
    Read();
    Release(kRight);
    EXPECT_EQ(Read().Gamepad.wButtons, XINPUT_GAMEPAD_RIGHT_THUMB);

    EXPECT_NEAR(CabYaw(), 0.0, 1e-6);
    EXPECT_EQ(RecenterCalls(), 0);
}

TEST_F(VirtualGamepadButtonsTest, ThePadStaysOffAcrossASessionRestartWhileTheCompanionModStillFiresNothing) {
    ASSERT_NO_FATAL_FAILURE(StartMod());
    TurnPadOff();
    const std::string saved = EvalLua(L, "savedXml['vrSettings.virtualGamepad']");
    ASSERT_EQ(saved, "false");

    lua_close(L);
    L = luaL_newstate();
    luaL_openlibs(L);
    lua_pushcclosure(L, &MockPrint, "print", 0);
    lua_setglobal(L, "print");
    bridgeOwner = std::make_unique<fs25vr::VRBridge>(headset.manager, nullptr);
    ASSERT_NO_FATAL_FAILURE(StartMod("_G.savedXml = { ['vrSettings.virtualGamepad'] = false }"));

    XINPUT_STATE state{};
    EXPECT_EQ(Pad().GetState(3, &state), static_cast<DWORD>(ERROR_DEVICE_NOT_CONNECTED)) << "off stays off";
    ExpectNoCompanionModActionFromAnyHand();
}

TEST_F(VirtualGamepadButtonsTest, TheOldButtonMappingCommandIsNotRegistered) {
    ASSERT_NO_FATAL_FAILURE(StartMod());
    EXPECT_EQ(EvalLua(L, "registeredCommands['vrMotionControllerMap']"), "nil");
    EXPECT_NE(EvalLua(L, "registeredCommands['vrMotionControllerStatus']"), "nil") << "the status command is still there";
    EXPECT_NE(EvalLua(L, "registeredCommands['vrVirtualGamepad']"), "nil");
}

TEST_F(VirtualGamepadButtonsTest, ASettingsFileHoldingTheOldMappingChangesNothingAndLogsNoWarning) {
    ASSERT_NO_FATAL_FAILURE(StartMod());
    NextFrame(&headset);
    const std::vector<std::string> cleanLog = s_capturedLogs;

    lua_close(L);
    L = luaL_newstate();
    luaL_openlibs(L);
    lua_pushcclosure(L, &MockPrint, "print", 0);
    lua_setglobal(L, "print");
    s_capturedLogs.clear();
    bridgeOwner = std::make_unique<fs25vr::VRBridge>(headset.manager, nullptr);

    ASSERT_NO_FATAL_FAILURE(StartMod(
        "_G.savedXml = { ['vrSettings.motionControllerMap.snapTurn'] = 'none', "
        "['vrSettings.motionControllerMap.recenter'] = 'buttonUpper', "
        "['vrSettings.motionControllerMap.hudToggle'] = 'nonsense' }"));
    NextFrame(&headset);

    EXPECT_EQ(s_capturedLogs, cleanLog) << "the game log reads exactly as it does without the old settings";
    for (const std::string& line : s_capturedLogs) {
        EXPECT_EQ(line.find("motionControllerMap"), std::string::npos) << line;
        EXPECT_EQ(line.find("mapping"), std::string::npos) << line;
    }

    Tap(kRight, Pressed(&FakeOpenXrControllers::Inputs::buttonUpper));
    Tap(kLeft, Pressed(&FakeOpenXrControllers::Inputs::buttonUpper));
    ExpectNoCompanionModActionFromAnyHand();
    TurnPadOff();
    Tap(kRight, Pressed(&FakeOpenXrControllers::Inputs::buttonUpper));
    ExpectNoCompanionModActionFromAnyHand();
    EXPECT_EQ(RecenterCalls(), 0);

    for (const char* list : { "readKeys", "writtenKeys" }) {
        EXPECT_EQ(EvalLua(L, std::string("(function() for _, key in ipairs(_G.") + list +
                                 ") do if string.find(key, 'otionControllerMap') then return key end end return 'none' end)()"),
                  "none")
            << list;
    }
    EXPECT_EQ(EvalLua(L, "savedXml['vrSettings.motionControllerMap.recenter']"), "buttonUpper") << "left as it was";
    EXPECT_NE(EvalLua(L, "#writtenKeys"), "0") << "settings were saved at all";
}

TEST_F(VirtualGamepadButtonsTest, TheIndexTrackpadPressIsNeitherStartNorBackUntilThePlayerTurnsTheOptionOn) {
    ASSERT_NO_FATAL_FAILURE(StartMod());
    UseIndexControllers();

    Hold(kLeft, TrackpadPress());
    EXPECT_EQ(Read().Gamepad.wButtons, 0);
    Release(kLeft);
    Hold(kRight, TrackpadPress());
    EXPECT_EQ(Read().Gamepad.wButtons, 0);
    EXPECT_EQ(EvalLua(L, "VRCompanion.virtualGamepadTrackpad"), "false");
}

TEST_F(VirtualGamepadButtonsTest, WithTheOptionOnTheLeftTrackpadPressIsStartAndTheRightOneIsBack) {
    ASSERT_NO_FATAL_FAILURE(StartMod());
    UseIndexControllers();
    EvalLua(L, "runCommand('vrVirtualGamepadTrackpad', 'on')");
    NextFrame(&headset);

    Hold(kLeft, TrackpadPress());
    EXPECT_EQ(Read().Gamepad.wButtons, XINPUT_GAMEPAD_START);
    Release(kLeft);
    EXPECT_EQ(Read().Gamepad.wButtons, 0);

    Hold(kRight, TrackpadPress());
    EXPECT_EQ(Read().Gamepad.wButtons, XINPUT_GAMEPAD_BACK);
    Release(kRight);
    EXPECT_EQ(Read().Gamepad.wButtons, 0);

    Hold(kRight, TrackpadPress(0.2f));
    EXPECT_EQ(Read().Gamepad.wButtons, 0) << "a touch is not a press";
}

TEST_F(VirtualGamepadButtonsTest, TheOptionTurnedBackOffTakesStartAndBackAwayAgainAndControllersThatAreNotIndexNeverGiveThem) {
    ASSERT_NO_FATAL_FAILURE(StartMod());
    headset.runtime->controllers.BindProfile(0, "/interaction_profiles/oculus/touch_controller");
    headset.runtime->controllers.BindProfile(1, "/interaction_profiles/oculus/touch_controller");
    EvalLua(L, "runCommand('vrVirtualGamepadTrackpad', 'on')");
    NextFrame(&headset);
    Hold(kLeft, TrackpadPress());
    EXPECT_EQ(Read().Gamepad.wButtons, 0) << "a Touch controller has no trackpad";
    Release(kLeft);

    UseIndexControllers();
    EvalLua(L, "runCommand('vrVirtualGamepadTrackpad', 'off')");
    NextFrame(&headset);
    Hold(kRight, TrackpadPress());
    EXPECT_EQ(Read().Gamepad.wButtons, 0);
}

TEST_F(VirtualGamepadButtonsTest, TheBridgeTakesTheTrackpadOptionAsTheThirdArgumentAndAnythingButABooleanIsOff) {
    ASSERT_NO_FATAL_FAILURE(StartMod());
    UseIndexControllers();

    EvalLua(L, "VRBridge.setVirtualGamepadOptions(nil, nil, true)");
    Hold(kLeft, TrackpadPress());
    EXPECT_EQ(Read().Gamepad.wButtons, XINPUT_GAMEPAD_START);
    Release(kLeft);

    EvalLua(L, "VRBridge.setVirtualGamepadOptions(nil, nil, 1)");
    Hold(kLeft, TrackpadPress());
    EXPECT_EQ(Read().Gamepad.wButtons, 0);
    Release(kLeft);

    EvalLua(L, "VRBridge.setVirtualGamepadOptions(nil, nil, true)");
    EvalLua(L, "VRBridge.setVirtualGamepadOptions()");
    Hold(kRight, TrackpadPress());
    EXPECT_EQ(Read().Gamepad.wButtons, 0);
}

TEST_F(VirtualGamepadButtonsTest, TheTrackpadCommandWithoutAnArgumentPrintsTheStateAndTheUsageAndChangesNothing) {
    ASSERT_NO_FATAL_FAILURE(StartMod());

    const std::string fresh = EvalLua(L, "runCommand('vrVirtualGamepadTrackpad')");
    EXPECT_NE(fresh.find("off"), std::string::npos) << fresh;
    EXPECT_NE(fresh.find("Usage: vrVirtualGamepadTrackpad <on|off> (saved, off by default)"), std::string::npos) << fresh;
    EXPECT_EQ(EvalLua(L, "tostring(savedXml['vrSettings.virtualGamepadTrackpad'])"), "nil");
}

TEST_F(VirtualGamepadButtonsTest, TheTrackpadCommandSetsSavesAndRefusesWhatIsNotOnOrOff) {
    ASSERT_NO_FATAL_FAILURE(StartMod());

    const std::string on = EvalLua(L, "runCommand('vrVirtualGamepadTrackpad', 'on')");
    EXPECT_NE(on.find("Virtual Gamepad trackpad Start and Back set to: on (Saved)"), std::string::npos) << on;
    EXPECT_EQ(EvalLua(L, "tostring(savedXml['vrSettings.virtualGamepadTrackpad'])"), "true");
    EXPECT_NE(EvalLua(L, "runCommand('vrVirtualGamepadTrackpad')").find("is on"), std::string::npos);

    const std::string bad = EvalLua(L, "runCommand('vrVirtualGamepadTrackpad', 'loud')");
    EXPECT_NE(bad.find("Usage: vrVirtualGamepadTrackpad <on|off>"), std::string::npos) << bad;
    EXPECT_EQ(EvalLua(L, "tostring(savedXml['vrSettings.virtualGamepadTrackpad'])"), "true");

    EvalLua(L, "runCommand('vrVirtualGamepadTrackpad', 'off')");
    EXPECT_EQ(EvalLua(L, "tostring(savedXml['vrSettings.virtualGamepadTrackpad'])"), "false");
}

TEST_F(VirtualGamepadButtonsTest, TheSavedTrackpadOptionSurvivesARestartAndReachesTheInjectorAgain) {
    ASSERT_NO_FATAL_FAILURE(StartMod());
    EvalLua(L, "runCommand('vrVirtualGamepadTrackpad', 'on')");
    ASSERT_EQ(EvalLua(L, "tostring(savedXml['vrSettings.virtualGamepadTrackpad'])"), "true");

    ASSERT_NO_FATAL_FAILURE(RestartSession("_G.savedXml = { ['vrSettings.virtualGamepadTrackpad'] = true }"));
    UseIndexControllers();
    NextFrame(&headset);

    Hold(kLeft, TrackpadPress());
    EXPECT_EQ(Read().Gamepad.wButtons, XINPUT_GAMEPAD_START);
}


namespace {

const std::string kPad = "3_XINPUT_GAMEPAD";
const std::string kRealPad = "0_XINPUT_GAMEPAD";

class VirtualGamepadDefaultBindingsTest : public CompanionModTest {
protected:
    FakeTrackedHeadset headset;
    std::unique_ptr<fs25vr::VRBridge> bridgeOwner = std::make_unique<fs25vr::VRBridge>(headset.manager, nullptr);

    void StartGame(const std::string& bindings = "{}", const std::string& settingsFile = "", bool turnOn = true) {
        ASSERT_TRUE(bridgeOwner->Inject(L));
        ASSERT_EQ(LoadCompanionModChecked(L), 0);
        ASSERT_EQ(RunLuauChunk(L, kConsoleStubs, "=consoleStubs"), 0);
        ASSERT_EQ(RunLuauChunk(L, kXmlStubs, "=xmlStubs"), 0);
        ASSERT_EQ(RunLuauChunk(L, settingsFile, "=settingsFile"), 0);
        if (!turnOn) ASSERT_EQ(RunLuauChunk(L, "savedXml['vrSettings.virtualGamepad'] = false", "=padSavedOff"), 0);
        ASSERT_EQ(RunLuauChunk(L, StubChunk("input_binding"), "=inputBindingStub"), 0);
        ASSERT_EQ(RunLuauChunk(L, "StubInput.install(" + bindings + ")", "=installBindings"), 0);
        ASSERT_EQ(RunLuauChunk(L, "VRCompanion:loadMap('x')", "=loadMap"), 0);
        SetGameTime(10000);
        NextFrame(&headset);
        if (turnOn) Frames(5);
    }

    void Frames(int count) {
        for (int i = 0; i < count; ++i) NextFrame(&headset);
    }

    void RestartGameSession(const std::string& stubOptions = "", bool settingsOfAnEarlierBuild = false) {
        const std::string saved = EvalLua(L, "StubInput.serialize()");
        const std::string flag = EvalLua(L, "savedXml['vrSettings.virtualGamepadDefaultsWritten']");
        const std::string migrated = EvalLua(L, "savedXml['vrSettings.virtualGamepadRecenterMigrated']");
        const std::string enabled = EvalLua(L, "savedXml['vrSettings.virtualGamepad']");
        lua_close(L);
        L = luaL_newstate();
        luaL_openlibs(L);
        lua_pushcclosure(L, &MockPrint, "print", 0);
        lua_setglobal(L, "print");
        s_capturedLogs.clear();
        bridgeOwner = std::make_unique<fs25vr::VRBridge>(headset.manager, nullptr);
        std::string seed = "_G.savedXml = {}";
        if (flag != "nil") seed += "; savedXml['vrSettings.virtualGamepadDefaultsWritten'] = " + flag;
        if (migrated != "nil" && !settingsOfAnEarlierBuild) seed += "; savedXml['vrSettings.virtualGamepadRecenterMigrated'] = " + migrated;
        if (enabled != "nil") seed += "; savedXml['vrSettings.virtualGamepad'] = " + enabled;
        StartGame("{ state = [[" + saved + "]]" + (stubOptions.empty() ? "" : ", " + stubOptions) + " }", seed, false);
        TurnOn();
    }

    void TurnOn() {
        EvalLua(L, "runCommand('vrVirtualGamepad', 'on')");
        Frames(5);
    }

    void PlayFor(int seconds) { Frames(seconds * 60); }

    std::string Lua(const std::string& expression) { return EvalLua(L, expression); }
    std::string List(const std::string& action, const std::string& device) {
        return Lua("StubInput.list('" + action + "', '" + device + "')");
    }
    std::string Dump(const std::string& device) { return Lua("StubInput.dump('" + device + "')"); }

    int LogLinesContaining(const std::string& text) {
        int count = 0;
        for (const std::string& line : s_capturedLogs) {
            if (line.find(text) != std::string::npos) ++count;
        }
        return count;
    }
};

}

TEST_F(VirtualGamepadDefaultBindingsTest, TheFirstSessionRewritesTheVirtualGamepadToTheComfortLayoutAndSavesIt) {
    ASSERT_NO_FATAL_FAILURE(StartGame());
    ASSERT_EQ(Lua("select(2, VRBridge.getVirtualGamepad())"), "3") << "the test machine's Virtual Gamepad slot";

    EXPECT_EQ(List("VR_SNAP_TURN_LEFT", kPad), "AXIS_3-/+@4") << "Snap Turn left on the right stick's left half, off LB";
    EXPECT_EQ(List("VR_SNAP_TURN_RIGHT", kPad), "AXIS_3+/+@4") << "Snap Turn right on the right stick's right half, off RB";
    EXPECT_EQ(List("AXIS_LOOK_LEFTRIGHT_PLAYER", kPad), "") << "smooth look is off the right stick X on foot";
    EXPECT_EQ(List("AXIS_LOOK_LEFTRIGHT_VEHICLE", kPad), "") << "and in vehicles";
    EXPECT_EQ(List("VR_RECENTER_VIEW", kPad), "BUTTON_11/+@4") << "the Recenter Action keeps the game's default for the pad";
    EXPECT_EQ(Lua("StubInput.get('VR_RECENTER_VIEW', 'KB_MOUSE_DEFAULT').inputString"), "KEY_numPad5") << "and the keyboard's";
    EXPECT_EQ(List("VR_TOGGLE_VIEW", kPad), "BUTTON_11 BUTTON_10/+@4") << "the VR View Toggle Action on left stick click + Start";
    EXPECT_EQ(List("VR_HUD_TOGGLE", kPad), "BUTTON_10/+@4") << "the rest of the Companion Mod's pad defaults stay";
    EXPECT_EQ(List("JUMP", kPad), "BUTTON_2/+@4") << "and so do the game's other bindings";
    EXPECT_EQ(List("VR_SET_SEAT", kPad), "") << "the Seat Set Action gets no pad input from the rewrite: the player binds it in the Controls screen";
    EXPECT_EQ(Lua("StubInput.get('VR_SET_SEAT', 'KB_MOUSE_DEFAULT').inputString"), "KEY_rctrl KEY_numPad5") << "and keeps its keyboard default";
    EXPECT_EQ(List("AXIS_LOOK_UPDOWN_PLAYER", kPad), "AXIS_4+/+@4 ; AXIS_4-/-@4");

    EXPECT_EQ(Lua("StubInput.saves"), "1") << "the bindings were saved, once";
    EXPECT_EQ(Lua("StubInput.saved == StubInput.dump(nil)"), "true") << "after the rewrite, not before";
    EXPECT_EQ(Lua("savedXml['vrSettings.virtualGamepadDefaultsWritten']"), "true") << "and the flag is saved with the settings";
    EXPECT_EQ(Lua("savedXml['vrSettings.virtualGamepadRecenterMigrated']"), "true")
        << "a fresh profile also saves the migration flag: it never needs the Recenter migration";
    EXPECT_EQ(LogLinesContaining("Virtual Gamepad default bindings written"), 1) << "the game log says the rewrite ran";
}

TEST_F(VirtualGamepadDefaultBindingsTest, AFreshProfileNeverRunsTheRecenterMigrationLater) {
    ASSERT_NO_FATAL_FAILURE(StartGame());
    ASSERT_EQ(Lua("StubInput.saves"), "1");

    ASSERT_EQ(RunLuauChunk(L, "StubInput.change('VR_RECENTER_VIEW', '3_XINPUT_GAMEPAD', 'BUTTON_11', 'BUTTON_12')", "=playerChange"), 0);
    ASSERT_NO_FATAL_FAILURE(RestartGameSession());
    PlayFor(3);
    EXPECT_EQ(List("VR_RECENTER_VIEW", kPad), "BUTTON_12/+@4");
    EXPECT_EQ(Lua("StubInput.saves"), "0");
    EXPECT_EQ(LogLinesContaining("Recenter binding"), 0);
}

class VirtualGamepadRecenterMigrationTest : public VirtualGamepadDefaultBindingsTest {
protected:
    void LeaveProfileOfAnEarlierBuild(const std::string& edits, const std::string& firstSession = "{}") {
        ASSERT_NO_FATAL_FAILURE(StartGame(firstSession));
        ASSERT_EQ(RunLuauChunk(L, edits, "=profileEdits"), 0);
    }

    void StartNextSession(const std::string& stubOptions = "") {
        ASSERT_NO_FATAL_FAILURE(RestartGameSession(stubOptions, true));
    }

    static std::string RecenterOnRs(const std::string& device) {
        return "StubInput.change('VR_RECENTER_VIEW', '" + device + "', 'BUTTON_11', 'BUTTON_12')";
    }

    std::string Logs() {
        std::string all;
        for (const std::string& line : s_capturedLogs) all += line + "\n";
        return all;
    }
};

TEST_F(VirtualGamepadRecenterMigrationTest, RecenterOnRsOfTheVirtualGamepadGoesBackToTheStickClickOnceAndIsSaved) {
    ASSERT_NO_FATAL_FAILURE(LeaveProfileOfAnEarlierBuild(RecenterOnRs(kPad)));
    ASSERT_EQ(List("VR_RECENTER_VIEW", kPad), "BUTTON_12/+@4") << "the profile the earlier build left";
    std::string expectedDump = Dump(kPad);
    const std::string rsLine = "VR_RECENTER_VIEW 3_XINPUT_GAMEPAD: BUTTON_12/+@4";
    ASSERT_NE(expectedDump.find(rsLine), std::string::npos);
    expectedDump.replace(expectedDump.find(rsLine), rsLine.size(), "VR_RECENTER_VIEW 3_XINPUT_GAMEPAD: BUTTON_11/+@4");

    ASSERT_NO_FATAL_FAILURE(StartNextSession());
    PlayFor(3);

    EXPECT_EQ(List("VR_RECENTER_VIEW", kPad), "BUTTON_11/+@4") << "off RS, onto the left stick click, in the slot RS had";
    EXPECT_EQ(Lua("StubInput.listActive('VR_RECENTER_VIEW', '3_XINPUT_GAMEPAD')"), "BUTTON_11/+@4") << "and what the game acts on follows";
    EXPECT_EQ(Lua("StubInput.get('VR_RECENTER_VIEW', 'KB_MOUSE_DEFAULT').inputString"), "KEY_numPad5") << "the keyboard keeps numpad 5";
    EXPECT_EQ(Lua("StubInput.saves"), "1") << "saved, once";
    EXPECT_EQ(Lua("StubInput.saved == StubInput.dump(nil)"), "true") << "after the change, not before";
    EXPECT_EQ(Lua("savedXml['vrSettings.virtualGamepadRecenterMigrated']"), "true");
    EXPECT_EQ(LogLinesContaining("Virtual Gamepad Recenter binding migrated"), 1) << "the game log says it ran";
    EXPECT_EQ(LogLinesContaining("default bindings written"), 0) << "the comfort rewrite does not run again";
    EXPECT_EQ(Dump(kPad), expectedDump) << "nothing else of the device was touched";
}

TEST_F(VirtualGamepadRecenterMigrationTest, ItNeverRunsAgainEvenIfThePlayerPutsRecenterBackOnRs) {
    ASSERT_NO_FATAL_FAILURE(LeaveProfileOfAnEarlierBuild(RecenterOnRs(kPad)));
    ASSERT_NO_FATAL_FAILURE(StartNextSession());
    PlayFor(3);
    ASSERT_EQ(Lua("StubInput.saves"), "1");
    ASSERT_EQ(List("VR_RECENTER_VIEW", kPad), "BUTTON_11/+@4");

    ASSERT_EQ(RunLuauChunk(L, RecenterOnRs(kPad), "=playerChange"), 0);
    ASSERT_NO_FATAL_FAILURE(RestartGameSession());
    PlayFor(3);
    EXPECT_EQ(List("VR_RECENTER_VIEW", kPad), "BUTTON_12/+@4") << "their choice, however the engine takes it";
    EXPECT_EQ(Lua("StubInput.saves"), "0");
    EXPECT_EQ(LogLinesContaining("Recenter binding"), 0);
}

TEST_F(VirtualGamepadRecenterMigrationTest, ARealPadsRecenterOnRsAndEveryOtherDevicesBindingsAreNeverTouched) {
    const std::string devices = "{ devices = { '0_XINPUT_GAMEPAD', '1_XINPUT_GAMEPAD', '3_XINPUT_GAMEPAD' } }";
    ASSERT_NO_FATAL_FAILURE(LeaveProfileOfAnEarlierBuild(
        RecenterOnRs(kPad) + "; " + RecenterOnRs(kRealPad) + "; " + RecenterOnRs("1_XINPUT_GAMEPAD"), devices));
    const std::string realPad = Dump(kRealPad);
    const std::string unpluggedPad = Dump("1_XINPUT_GAMEPAD");
    const std::string keyboard = Dump("KB_MOUSE_DEFAULT");
    ASSERT_EQ(List("VR_RECENTER_VIEW", kRealPad), "BUTTON_12/+@1");

    ASSERT_NO_FATAL_FAILURE(StartNextSession());
    PlayFor(3);

    EXPECT_EQ(List("VR_RECENTER_VIEW", kPad), "BUTTON_11/+@4") << "the Virtual Gamepad was migrated";
    EXPECT_EQ(Dump(kRealPad), realPad) << "a real pad that has BUTTON_12 on Recenter keeps it";
    EXPECT_EQ(List("VR_RECENTER_VIEW", kRealPad), "BUTTON_12/+@1");
    EXPECT_EQ(Dump("1_XINPUT_GAMEPAD"), unpluggedPad) << "also a pad that is not plugged in";
    EXPECT_EQ(Dump("KB_MOUSE_DEFAULT"), keyboard);
}

TEST_F(VirtualGamepadRecenterMigrationTest, AProfileWhoseRecenterIsAlreadyRightIsLeftAloneAndFlagged) {
    ASSERT_NO_FATAL_FAILURE(LeaveProfileOfAnEarlierBuild("-- the file is as the new build writes it"));
    const std::string all = Lua("StubInput.dump(nil)");
    ASSERT_NE(Lua("savedXml['vrSettings.virtualGamepadDefaultsWritten']"), "nil");

    ASSERT_NO_FATAL_FAILURE(StartNextSession());
    PlayFor(3);

    EXPECT_EQ(Lua("StubInput.dump(nil)"), all);
    EXPECT_EQ(List("VR_RECENTER_VIEW", kPad), "BUTTON_11/+@4");
    EXPECT_EQ(Lua("StubInput.saves"), "0") << "nothing to change, nothing saved";
    EXPECT_EQ(Lua("savedXml['vrSettings.virtualGamepadRecenterMigrated']"), "true") << "and it is not looked at again";
    EXPECT_EQ(LogLinesContaining("Recenter binding migrated"), 0);
    EXPECT_EQ(LogLinesContaining("[Warning] Virtual Gamepad"), 0) << Logs();
}

TEST_F(VirtualGamepadRecenterMigrationTest, ARecenterThePlayerMovedElsewhereIsLeftAlone) {
    ASSERT_NO_FATAL_FAILURE(LeaveProfileOfAnEarlierBuild(
        "StubInput.change('VR_RECENTER_VIEW', '3_XINPUT_GAMEPAD', 'BUTTON_11', 'BUTTON_8')"));
    ASSERT_NO_FATAL_FAILURE(StartNextSession());
    PlayFor(3);
    EXPECT_EQ(List("VR_RECENTER_VIEW", kPad), "BUTTON_8/+@4") << "no BUTTON_12 on it: not ours to move";
    EXPECT_EQ(Lua("StubInput.saves"), "0");
    EXPECT_EQ(Lua("savedXml['vrSettings.virtualGamepadRecenterMigrated']"), "true");
}

TEST_F(VirtualGamepadRecenterMigrationTest, OtherBindingsOfThePlayerOnRecenterStayWhenRsGoesAndTheStickClickComes) {
    ASSERT_NO_FATAL_FAILURE(LeaveProfileOfAnEarlierBuild(
        RecenterOnRs(kPad) + "; StubInput.add('VR_RECENTER_VIEW', '3_XINPUT_GAMEPAD', 'BUTTON_2', 1)"));
    ASSERT_EQ(List("VR_RECENTER_VIEW", kPad), "BUTTON_12/+@4 ; BUTTON_2/+@1");
    ASSERT_NO_FATAL_FAILURE(StartNextSession());
    PlayFor(3);
    EXPECT_EQ(List("VR_RECENTER_VIEW", kPad), "BUTTON_11/+@4 ; BUTTON_2/+@1") << "RS out, the stick click in, the player's own kept";
    EXPECT_EQ(Lua("StubInput.saves"), "1");
}

TEST_F(VirtualGamepadRecenterMigrationTest, WhenTheStickClickIsAlreadyOnRecenterAlongsideRsOnlyRsGoes) {
    ASSERT_NO_FATAL_FAILURE(LeaveProfileOfAnEarlierBuild(
        "StubInput.add('VR_RECENTER_VIEW', '3_XINPUT_GAMEPAD', 'BUTTON_12', 1)"));
    ASSERT_EQ(List("VR_RECENTER_VIEW", kPad), "BUTTON_11/+@4 ; BUTTON_12/+@1");
    ASSERT_NO_FATAL_FAILURE(StartNextSession());
    PlayFor(3);
    EXPECT_EQ(List("VR_RECENTER_VIEW", kPad), "BUTTON_11/+@4") << "no second BUTTON_11";
    EXPECT_EQ(Lua("StubInput.listActive('VR_RECENTER_VIEW', '3_XINPUT_GAMEPAD')"), "BUTTON_11/+@4");
    EXPECT_EQ(Lua("StubInput.saves"), "1");
}

TEST_F(VirtualGamepadRecenterMigrationTest, ItWaitsUntilTheGameHasTheVirtualGamepadAttachedAndLeavesAnOldPadsBindingsMeanwhile) {
    ASSERT_NO_FATAL_FAILURE(LeaveProfileOfAnEarlierBuild(RecenterOnRs(kPad)));
    ASSERT_NO_FATAL_FAILURE(StartNextSession("unplugged = { '3_XINPUT_GAMEPAD' }"));
    const std::string oldPad = Dump(kPad);
    PlayFor(3);
    EXPECT_EQ(Dump(kPad), oldPad);
    EXPECT_EQ(List("VR_RECENTER_VIEW", kPad), "BUTTON_12/+@4");
    EXPECT_EQ(Lua("StubInput.saves"), "0");
    EXPECT_NE(Lua("savedXml['vrSettings.virtualGamepadRecenterMigrated']"), "true");
    EXPECT_EQ(LogLinesContaining("[Warning] Virtual Gamepad"), 0) << Logs();

    ASSERT_EQ(RunLuauChunk(L, "StubInput.plug('3_XINPUT_GAMEPAD')", "=plug"), 0);
    PlayFor(2);
    EXPECT_EQ(List("VR_RECENTER_VIEW", kPad), "BUTTON_11/+@4");
    EXPECT_EQ(Lua("savedXml['vrSettings.virtualGamepadRecenterMigrated']"), "true");
}

class VirtualGamepadRecenterMigrationFallbackTest : public VirtualGamepadRecenterMigrationTest,
                                                    public ::testing::WithParamInterface<const char*> {};

TEST_P(VirtualGamepadRecenterMigrationFallbackTest, GivesOneWarningNoFlagAndUnchangedBindings) {
    ASSERT_NO_FATAL_FAILURE(LeaveProfileOfAnEarlierBuild(RecenterOnRs(kPad)));
    const std::string before = Lua("StubInput.dump(nil)");
    const std::string activeBefore = Lua("StubInput.dumpActive(nil)");

    ASSERT_NO_FATAL_FAILURE(StartNextSession(std::string("variant = '") + GetParam() + "'"));
    PlayFor(5);

    if (Lua("g_inputBinding ~= nil") == "true") {
        EXPECT_EQ(Lua("StubInput.dump(nil)"), before) << "the bindings are as the game had them";
        EXPECT_EQ(Lua("StubInput.dumpActive(nil)"), activeBefore) << "and so are the ones the game acts on";
        EXPECT_EQ(List("VR_RECENTER_VIEW", kPad), "BUTTON_12/+@4");
    }
    EXPECT_EQ(Lua("StubInput.saves"), "0") << "and nothing was saved";
    EXPECT_NE(Lua("savedXml['vrSettings.virtualGamepadRecenterMigrated']"), "true") << "the flag stays unset";
    EXPECT_EQ(LogLinesContaining("[Warning] Virtual Gamepad Recenter binding not migrated"), 1) << "one warning for the session";
    EXPECT_EQ(LogLinesContaining("Recenter binding migrated"), 0);
}

INSTANTIATE_TEST_SUITE_P(BindingApi, VirtualGamepadRecenterMigrationFallbackTest,
    ::testing::Values("missing", "reshaped", "saveRaises", "noReset", "resetRaises"));

TEST_F(VirtualGamepadDefaultBindingsTest, SnapTurnLeftAndRightLandOnTheTwoDifferentHalvesOfTheRightStick) {
    ASSERT_NO_FATAL_FAILURE(StartGame());
    EXPECT_EQ(List("VR_SNAP_TURN_LEFT", kPad), "AXIS_3-/+@4") << "the left half, not the right one";
    EXPECT_EQ(List("VR_SNAP_TURN_RIGHT", kPad), "AXIS_3+/+@4");
    EXPECT_EQ(Lua("StubInput.get('VR_SNAP_TURN_LEFT', '3_XINPUT_GAMEPAD').inputComponent"), "-");
    EXPECT_EQ(Lua("StubInput.get('VR_SNAP_TURN_RIGHT', '3_XINPUT_GAMEPAD').inputComponent"), "+");
}

TEST_F(VirtualGamepadDefaultBindingsTest, ABindingTakenOffTheVirtualGamepadStopsActingInTheGameAndARealPadsKeepsActing) {
    ASSERT_NO_FATAL_FAILURE(StartGame("{ devices = { '0_XINPUT_GAMEPAD', '3_XINPUT_GAMEPAD' } }", "", false));
    ASSERT_EQ(Lua("StubInput.listActive('AXIS_LOOK_LEFTRIGHT_PLAYER', '3_XINPUT_GAMEPAD')"), "AXIS_3+/+@4 ; AXIS_3-/-@4");
    TurnOn();

    EXPECT_EQ(Lua("StubInput.listActive('AXIS_LOOK_LEFTRIGHT_PLAYER', '3_XINPUT_GAMEPAD')"), "") << "no smooth look on the pad on foot";
    EXPECT_EQ(Lua("StubInput.listActive('AXIS_LOOK_LEFTRIGHT_VEHICLE', '3_XINPUT_GAMEPAD')"), "") << "nor in vehicles";
    EXPECT_EQ(Lua("StubInput.listActive('VR_SNAP_TURN_LEFT', '3_XINPUT_GAMEPAD')"), "AXIS_3-/+@4") << "and what was given acts";
    EXPECT_EQ(Lua("StubInput.listActive('VR_SNAP_TURN_RIGHT', '3_XINPUT_GAMEPAD')"), "AXIS_3+/+@4");
    EXPECT_EQ(Lua("StubInput.listActive('VR_SNAP_TURN_LEFT', '0_XINPUT_GAMEPAD')"), "BUTTON_5/+@1") << "a real pad is as it was";
    EXPECT_EQ(Lua("StubInput.listActive('AXIS_LOOK_LEFTRIGHT_PLAYER', '0_XINPUT_GAMEPAD')"), "AXIS_3+/+@1 ; AXIS_3-/-@1");
}

TEST_F(VirtualGamepadDefaultBindingsTest, ARealPadsBindingsAndEveryOtherDevicesAreNeverTouched) {
    ASSERT_NO_FATAL_FAILURE(StartGame("{ devices = { '0_XINPUT_GAMEPAD', '1_XINPUT_GAMEPAD', '3_XINPUT_GAMEPAD' } }", "", false));
    const std::string realPad = Dump(kRealPad);
    const std::string unpluggedPad = Dump("1_XINPUT_GAMEPAD");
    const std::string keyboard = Dump("KB_MOUSE_DEFAULT");
    ASSERT_NE(realPad.find("VR_SNAP_TURN_LEFT"), std::string::npos);
    const std::string virtualPadBefore = Dump(kPad);

    TurnOn();

    ASSERT_NE(Dump(kPad), virtualPadBefore) << "the Virtual Gamepad was rewritten";
    EXPECT_EQ(Dump(kRealPad), realPad);
    EXPECT_EQ(Dump("1_XINPUT_GAMEPAD"), unpluggedPad) << "also a pad that is not plugged in";
    EXPECT_EQ(Dump("KB_MOUSE_DEFAULT"), keyboard);
    EXPECT_EQ(List("VR_SNAP_TURN_LEFT", kRealPad), "BUTTON_5/+@1") << "a real pad keeps Snap Turn on LB";
    EXPECT_EQ(List("AXIS_LOOK_LEFTRIGHT_PLAYER", kRealPad), "AXIS_3+/+@1 ; AXIS_3-/-@1") << "and smooth look on the right stick";
}

TEST_F(VirtualGamepadDefaultBindingsTest, ALaterSessionDoesNotRewriteAgain) {
    ASSERT_NO_FATAL_FAILURE(StartGame());
    const std::string rewritten = Dump(kPad);
    ASSERT_EQ(Lua("StubInput.saves"), "1");

    ASSERT_NO_FATAL_FAILURE(RestartGameSession());
    PlayFor(3);

    EXPECT_EQ(Dump(kPad), rewritten);
    EXPECT_EQ(Lua("StubInput.saves"), "0") << "nothing was saved again";
    EXPECT_EQ(LogLinesContaining("default bindings written"), 0);
}

TEST_F(VirtualGamepadDefaultBindingsTest, AChangeThePlayerMadeToARewrittenBindingSticksThroughLaterSessions) {
    ASSERT_NO_FATAL_FAILURE(StartGame());
    ASSERT_EQ(List("VR_SNAP_TURN_LEFT", kPad), "AXIS_3-/+@4");

    ASSERT_EQ(RunLuauChunk(L, "StubInput.change('VR_SNAP_TURN_LEFT', '3_XINPUT_GAMEPAD', 'AXIS_3-', 'BUTTON_4')", "=playerChange"), 0);
    PlayFor(3);
    EXPECT_EQ(List("VR_SNAP_TURN_LEFT", kPad), "BUTTON_4/+@4") << "not rewritten later in the same session";
    EXPECT_EQ(Lua("StubInput.saves"), "1");

    ASSERT_NO_FATAL_FAILURE(RestartGameSession());
    PlayFor(3);
    EXPECT_EQ(List("VR_SNAP_TURN_LEFT", kPad), "BUTTON_4/+@4") << "nor in the next";
    EXPECT_EQ(List("VR_SNAP_TURN_RIGHT", kPad), "AXIS_3+/+@4");
    EXPECT_EQ(Lua("StubInput.saves"), "0");

    EvalLua(L, "runCommand('vrVirtualGamepad', 'off')");
    Frames(5);
    TurnOn();
    PlayFor(3);
    EXPECT_EQ(List("VR_SNAP_TURN_LEFT", kPad), "BUTTON_4/+@4");
    EXPECT_EQ(Lua("StubInput.saves"), "0");
}

TEST_F(VirtualGamepadDefaultBindingsTest, WithTheVirtualGamepadOffNothingIsRewrittenAndNothingIsFlagged) {
    ASSERT_NO_FATAL_FAILURE(StartGame("{}", "", false));
    const std::string before = Lua("StubInput.dump(nil)");
    PlayFor(3);
    EXPECT_EQ(Lua("StubInput.dump(nil)"), before);
    EXPECT_EQ(Lua("StubInput.saves"), "0");
    EXPECT_NE(Lua("savedXml['vrSettings.virtualGamepadDefaultsWritten']"), "true");
}

TEST_F(VirtualGamepadDefaultBindingsTest, ItWaitsQuietlyUntilTheGameListsTheDeviceAndThenRewritesIt) {
    ASSERT_NO_FATAL_FAILURE(StartGame("{ devices = { '0_XINPUT_GAMEPAD' } }"));
    const std::string before = Lua("StubInput.dump(nil)");
    PlayFor(3);
    EXPECT_EQ(Lua("StubInput.dump(nil)"), before) << "no bindings of the Virtual Gamepad's device to rewrite yet";
    EXPECT_EQ(Lua("StubInput.saves"), "0");
    EXPECT_NE(Lua("savedXml['vrSettings.virtualGamepadDefaultsWritten']"), "true");
    EXPECT_EQ(LogLinesContaining("[Warning] Virtual Gamepad"), 0) << "waiting is not a failure";
    EXPECT_EQ(LogLinesContaining("waiting for the game to list 3_XINPUT_GAMEPAD"), 1) << "and the log says so, once";

    ASSERT_EQ(RunLuauChunk(L, "StubInput.addDevice('3_XINPUT_GAMEPAD')", "=addDevice"), 0);
    PlayFor(2);
    EXPECT_EQ(List("VR_SNAP_TURN_LEFT", kPad), "AXIS_3-/+@4");
    EXPECT_EQ(Lua("StubInput.saves"), "1");
    EXPECT_EQ(Lua("savedXml['vrSettings.virtualGamepadDefaultsWritten']"), "true");
}

TEST_F(VirtualGamepadDefaultBindingsTest, BindingsOfAnOldPadThatUsedTheSameSlotAreNotRewrittenUntilTheGameHasThePadAttached) {
    ASSERT_NO_FATAL_FAILURE(StartGame("{ devices = { '0_XINPUT_GAMEPAD', '3_XINPUT_GAMEPAD' }, unplugged = { '3_XINPUT_GAMEPAD' } }"));
    ASSERT_EQ(Lua("select(2, VRBridge.getVirtualGamepad())"), "3");
    const std::string oldPad = Dump(kPad);
    PlayFor(3);

    EXPECT_EQ(Dump(kPad), oldPad) << "the old pad's saved bindings are left alone";
    EXPECT_EQ(Lua("StubInput.saves"), "0");
    EXPECT_NE(Lua("savedXml['vrSettings.virtualGamepadDefaultsWritten']"), "true") << "and no flag is set for a device the game has not attached";

    ASSERT_EQ(RunLuauChunk(L, "StubInput.plug('3_XINPUT_GAMEPAD')", "=plug"), 0);
    PlayFor(2);
    EXPECT_EQ(List("VR_SNAP_TURN_LEFT", kPad), "AXIS_3-/+@4");
    EXPECT_EQ(Lua("StubInput.saves"), "1");
    EXPECT_EQ(Lua("savedXml['vrSettings.virtualGamepadDefaultsWritten']"), "true");
}

TEST_F(VirtualGamepadDefaultBindingsTest, ANewBindingTakesAFreeIndexSlotWhenThereIsNoBindingToReplace) {
    ASSERT_NO_FATAL_FAILURE(StartGame(
        "{ omit = { 'VR_TOGGLE_VIEW@3_XINPUT_GAMEPAD' }, extra = { { action = 'VR_TOGGLE_VIEW', device = '3_XINPUT_GAMEPAD', input = 'BUTTON_2', index = 1 } } }"));
    EXPECT_EQ(List("VR_TOGGLE_VIEW", kPad), "BUTTON_11 BUTTON_10/+@2 ; BUTTON_2/+@1") << "the first slot the device has free on the action";
    EXPECT_EQ(List("VR_SNAP_TURN_LEFT", kPad), "AXIS_3-/+@4") << "a replaced binding hands its slot on";
    EXPECT_EQ(Lua("StubInput.saves"), "1");
}

TEST_F(VirtualGamepadDefaultBindingsTest, TheStatusCommandSaysWhetherTheDefaultBindingsWereWritten) {
    ASSERT_NO_FATAL_FAILURE(StartGame("{ devices = { '0_XINPUT_GAMEPAD' } }"));
    EXPECT_NE(Lua("runCommand('vrMotionControllerStatus')").find("default bindings not written yet"), std::string::npos)
        << Lua("runCommand('vrMotionControllerStatus')");
    ASSERT_EQ(RunLuauChunk(L, "StubInput.addDevice('3_XINPUT_GAMEPAD')", "=addDevice"), 0);
    PlayFor(2);
    EXPECT_NE(Lua("runCommand('vrMotionControllerStatus')").find("default bindings written"), std::string::npos)
        << Lua("runCommand('vrMotionControllerStatus')");
}

class VirtualGamepadDefaultBindingsFallbackTest : public VirtualGamepadDefaultBindingsTest,
                                                  public ::testing::WithParamInterface<const char*> {};

TEST_P(VirtualGamepadDefaultBindingsFallbackTest, GivesOneWarningNoFlagAndUnchangedBindings) {
    ASSERT_NO_FATAL_FAILURE(StartGame(std::string("{ variant = '") + GetParam() + "' }", "", false));
    const bool hasBindings = Lua("g_inputBinding ~= nil") == "true";
    const std::string before = hasBindings ? Lua("StubInput.dump(nil)") : "";
    const std::string activeBefore = hasBindings ? Lua("StubInput.dumpActive(nil)") : "";

    TurnOn();
    PlayFor(5);

    if (hasBindings) EXPECT_EQ(Lua("StubInput.dump(nil)"), before) << "the bindings are as the game had them";
    if (hasBindings) EXPECT_EQ(Lua("StubInput.dumpActive(nil)"), activeBefore) << "and so are the ones the game acts on";
    EXPECT_EQ(Lua("StubInput.saves"), "0") << "and nothing was saved";
    EXPECT_NE(Lua("savedXml['vrSettings.virtualGamepadDefaultsWritten']"), "true") << "the flag stays unset";
    EXPECT_EQ(LogLinesContaining("[Warning] Virtual Gamepad default bindings not written"), 1) << "one warning for the session";
    EXPECT_EQ(LogLinesContaining("default bindings written"), 0);
    EXPECT_NE(Lua("runCommand('vrMotionControllerStatus')").find("default bindings not written"), std::string::npos);
}

INSTANTIATE_TEST_SUITE_P(BindingApi, VirtualGamepadDefaultBindingsFallbackTest,
    ::testing::Values("missing", "reshaped", "raises", "saveRaises", "noReset", "resetRaises"));


namespace {

constexpr WORD kFull = 0xFFFF;

class VirtualGamepadRumbleTest : public CompanionModTest {
protected:
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge{headset.manager, nullptr};

    void SetUp() override {
        CompanionModTest::SetUp();
        bridge.GetVirtualGamepad().SetClockForTesting([this] { return GameTime(); });
        ASSERT_TRUE(bridge.Inject(L));
        ASSERT_EQ(LoadCompanionModChecked(L), 0);
        ASSERT_EQ(RunLuauChunk(L, kConsoleStubs, "=consoleStubs"), 0);
        ASSERT_EQ(RunLuauChunk(L, kXmlStubs, "=xmlStubs"), 0);
        ASSERT_EQ(RunLuauChunk(L, StubChunk("scene_graph"), "=sceneGraph"), 0);
        ASSERT_EQ(RunLuauChunk(L, StubChunk("interactive_control"), "=interactiveControl"), 0);
        ASSERT_EQ(RunLuauChunk(L, "StubIC.install('ok')", "=installIc"), 0);
        ASSERT_EQ(RunLuauChunk(L, "StubScene.cab({})", "=scene"), 0);
        ASSERT_EQ(RunLuauChunk(L, "VRCompanion:loadMap('x')", "=loadMap"), 0);
        SetGameTime(10000);
        NextFrame(&headset);
    }

    void PreFrame() {
        ASSERT_EQ(RunLuauChunk(L, R"luau(
            if StubScene.updateCamera then StubScene.updateCamera() end
            if StubIC.tick then StubIC.tick() end
        )luau", "=preFrame"), 0);
    }

    void Frame(double dtMs = 16.667) {
        PreFrame();
        NextFrame(&headset, dtMs);
    }

    int FramesUntilAnotherPulseTo(int hand, double dtMs, int maxFrames) {
        const size_t before = PulsesTo(hand).size();
        for (int frame = 1; frame <= maxFrames; ++frame) {
            Frame(dtMs);
            if (PulsesTo(hand).size() > before) return frame;
        }
        return -1;
    }

    void AimRightHandAtAClickPoint() {
        ASSERT_EQ(RunLuauChunk(L, "StubIC.addPoint('center', -0.3, 1.5, 2.3)", "=addPoint"), 0);
        headset.SetHandPointing(kRight, HandAt(0.2f, 0.0f, -0.3f));
        Frame();
        headset.SetHandPointing(kRight, HandAt(0.3f, 0.0f, -0.3f));
        Frame(1.0);
    }

    static fs25vr::HeadPose HandAt(float x, float y, float z) {
        fs25vr::HeadPose pose;
        pose.position = fs25vr::Vector3(x, y, z);
        pose.isValid = true;
        pose.positionTracked = true;
        pose.orientationTracked = true;
        return pose;
    }

    void TurnPadOn() {
        EvalLua(L, "runCommand('vrVirtualGamepad', 'on')");
        NextFrame(&headset);
    }

    DWORD GameRumbles(WORD left, WORD right, DWORD slot = 3) {
        XINPUT_VIBRATION vibration{ left, right };
        return bridge.GetVirtualGamepad().SetState(slot, &vibration);
    }

    std::vector<fs25vr::FakeOpenXrControllers::HapticPulse> PulsesTo(int hand) const {
        std::vector<fs25vr::FakeOpenXrControllers::HapticPulse> pulses;
        for (const auto& pulse : headset.HapticPulses()) {
            if (pulse.hand == hand) pulses.push_back(pulse);
        }
        return pulses;
    }
};

}

TEST_F(VirtualGamepadRumbleTest, EachMotorPlaysOnItsOwnHandSofterThanTheGamepadAndZeroSpeedStopsIt) {
    TurnPadOn();

    ASSERT_EQ(GameRumbles(kFull, 0), static_cast<DWORD>(ERROR_SUCCESS));
    NextFrame(&headset);
    ASSERT_FALSE(PulsesTo(kLeft).empty()) << "the left motor plays on the left hand";
    EXPECT_TRUE(PulsesTo(kRight).empty()) << "and the right hand feels nothing";
    const float fullLeft = PulsesTo(kLeft).back().amplitude;
    EXPECT_GT(fullLeft, 0.0f);
    EXPECT_LT(fullLeft, 1.0f) << "softer than a gamepad's full speed";

    GameRumbles(0, 0);
    headset.runtime->controllers.hapticPulses.clear();
    NextFrame(&headset);
    NextFrame(&headset);
    EXPECT_TRUE(headset.HapticPulses().empty()) << "zero speed stops the pulses";

    GameRumbles(0, kFull / 2 + 1);
    NextFrame(&headset);
    ASSERT_FALSE(PulsesTo(kRight).empty()) << "the right motor plays on the right hand";
    EXPECT_TRUE(PulsesTo(kLeft).empty());
    EXPECT_NEAR(PulsesTo(kRight).back().amplitude, fullLeft / 2.0f, 0.01f) << "the motor speed sets the strength";
}

TEST_F(VirtualGamepadRumbleTest, AClickPointTickOnAHandPlaysAsItAlwaysDidAndRumbleResumesAfterIt) {
    TurnPadOn();
    ASSERT_EQ(GameRumbles(0, 13107), static_cast<DWORD>(ERROR_SUCCESS));
    Frame();
    ASSERT_FALSE(PulsesTo(kRight).empty());
    const float rumble = PulsesTo(kRight).back().amplitude;
    ASSERT_GT(rumble, 0.0f);
    ASSERT_LT(rumble, 0.2f) << "a rumble clearly weaker than a Click Point tick, so the two can be told apart";

    AimRightHandAtAClickPoint();
    ASSERT_EQ(EvalLua(L, "StubIC.selected()"), "center");
    ASSERT_GT(PulsesTo(kRight).back().amplitude, rumble) << "the landing tick is the last thing the hand was told";
    EXPECT_TRUE(PulsesTo(kLeft).empty());

    const int frames = FramesUntilAnotherPulseTo(kRight, 5.0, 10);
    EXPECT_GE(frames, 5) << "the rumble came back while the tick was still playing";
    EXPECT_LE(frames, 6) << "the rumble did not come back after the tick";
    EXPECT_FLOAT_EQ(PulsesTo(kRight).back().amplitude, rumble);
}

TEST_F(VirtualGamepadRumbleTest, AClickOnAHandPlaysOverTheRumbleAndTheRumbleComesBackAfterIt) {
    TurnPadOn();
    ASSERT_EQ(GameRumbles(0, 13107), static_cast<DWORD>(ERROR_SUCCESS));
    AimRightHandAtAClickPoint();
    for (int i = 0; i < 4; ++i) Frame();
    const float rumble = PulsesTo(kRight).back().amplitude;

    FakeOpenXrControllers::Inputs pull;
    pull.trigger = 1.0f;
    headset.SetHandInputs(kRight, pull);
    Frame(1.0);
    ASSERT_EQ(EvalLua(L, "#StubIC.executed"), "1");
    EXPECT_GT(PulsesTo(kRight).back().amplitude, rumble) << "the click is the last thing the hand was told, and it is felt";

    const int frames = FramesUntilAnotherPulseTo(kRight, 5.0, 14);
    EXPECT_GE(frames, 9) << "the rumble came back while the click was still playing";
    EXPECT_LE(frames, 10) << "the rumble did not come back after the click";
    EXPECT_FLOAT_EQ(PulsesTo(kRight).back().amplitude, rumble);
    EXPECT_TRUE(PulsesTo(kLeft).empty());
}

TEST_F(VirtualGamepadRumbleTest, VibrationWhileMotionControllersAreOffReachesNoHand) {
    TurnPadOn();
    EXPECT_NE(EvalLua(L, "runCommand('vrMotionControllers', 'off')").find("off"), std::string::npos);
    NextFrame(&headset);

    EXPECT_EQ(GameRumbles(kFull, kFull), static_cast<DWORD>(ERROR_SUCCESS)) << "the game still sees its pad";
    for (int i = 0; i < 4; ++i) Frame();
    EXPECT_TRUE(headset.HapticPulses().empty());

    EXPECT_NE(EvalLua(L, "runCommand('vrMotionControllers', 'on')").find("on"), std::string::npos);
    Frame();
    Frame();
    ASSERT_FALSE(headset.HapticPulses().empty());
    EvalLua(L, "runCommand('vrMotionControllers', 'off')");
    Frame();
    headset.runtime->controllers.hapticPulses.clear();
    Frame();
    Frame();
    EXPECT_TRUE(headset.HapticPulses().empty());
}

TEST_F(VirtualGamepadRumbleTest, VibrationWithoutTheVirtualGamepadReachesNoHand) {
    EvalLua(L, "runCommand('vrVirtualGamepad', 'off')");
    NextFrame(&headset);
    EXPECT_EQ(GameRumbles(kFull, kFull), static_cast<DWORD>(ERROR_DEVICE_NOT_CONNECTED));
    for (int i = 0; i < 3; ++i) Frame();
    EXPECT_TRUE(headset.HapticPulses().empty());

    TurnPadOn();
    GameRumbles(kFull, kFull);
    Frame();
    ASSERT_FALSE(headset.HapticPulses().empty());
    EvalLua(L, "runCommand('vrVirtualGamepad', 'off')");
    NextFrame(&headset);
    headset.runtime->controllers.hapticPulses.clear();
    Frame();
    Frame();
    EXPECT_TRUE(headset.HapticPulses().empty());
    EXPECT_EQ(GameRumbles(kFull, kFull), static_cast<DWORD>(ERROR_DEVICE_NOT_CONNECTED));

    TurnPadOn();
    Frame();
    Frame();
    EXPECT_TRUE(headset.HapticPulses().empty()) << "the game has not asked for any rumble from the new pad";
}

TEST_F(VirtualGamepadRumbleTest, TheRumbleStrengthSetThroughVRBridgeScalesEveryPulseAndAFreshBridgePlaysHalf) {
    TurnPadOn();
    ASSERT_EQ(GameRumbles(kFull, 0), static_cast<DWORD>(ERROR_SUCCESS));
    NextFrame(&headset);
    ASSERT_FALSE(PulsesTo(kLeft).empty());
    EXPECT_NEAR(PulsesTo(kLeft).back().amplitude, 0.5f, 0.001f) << "nothing sent: today's fixed scale";

    EvalLua(L, "VRBridge.setVirtualGamepadOptions(1.0)");
    NextFrame(&headset);
    EXPECT_NEAR(PulsesTo(kLeft).back().amplitude, 1.0f, 0.001f);

    EvalLua(L, "VRBridge.setVirtualGamepadOptions(0.25)");
    NextFrame(&headset);
    EXPECT_NEAR(PulsesTo(kLeft).back().amplitude, 0.25f, 0.001f);
}

TEST_F(VirtualGamepadRumbleTest, ARumbleStrengthOutsideZeroToOneIsClampedAndNoNumberLeavesTheDefault) {
    TurnPadOn();
    ASSERT_EQ(GameRumbles(kFull, 0), static_cast<DWORD>(ERROR_SUCCESS));

    EvalLua(L, "VRBridge.setVirtualGamepadOptions(7)");
    NextFrame(&headset);
    EXPECT_NEAR(PulsesTo(kLeft).back().amplitude, 1.0f, 0.001f);

    EvalLua(L, "VRBridge.setVirtualGamepadOptions(0.8)");
    NextFrame(&headset);
    EvalLua(L, "VRBridge.setVirtualGamepadOptions(nil)");
    NextFrame(&headset);
    EXPECT_NEAR(PulsesTo(kLeft).back().amplitude, 0.5f, 0.001f);

    EvalLua(L, "VRBridge.setVirtualGamepadOptions(0.8)");
    EvalLua(L, "VRBridge.setVirtualGamepadOptions(0/0)");
    NextFrame(&headset);
    EXPECT_NEAR(PulsesTo(kLeft).back().amplitude, 0.5f, 0.001f);

    EvalLua(L, "VRBridge.setVirtualGamepadOptions(-3)");
    headset.runtime->controllers.hapticPulses.clear();
    NextFrame(&headset);
    EXPECT_TRUE(headset.HapticPulses().empty());
}

TEST_F(VirtualGamepadRumbleTest, AtZeroTheGamesRumblePlaysNoPulseAndTheCompanionModsOwnPulsesStillPlay) {
    TurnPadOn();
    EvalLua(L, "VRBridge.setVirtualGamepadOptions(0)");
    ASSERT_EQ(GameRumbles(kFull, kFull), static_cast<DWORD>(ERROR_SUCCESS));
    headset.runtime->controllers.hapticPulses.clear();
    for (int i = 0; i < 4; ++i) Frame();
    EXPECT_TRUE(headset.HapticPulses().empty());

    EvalLua(L, "VRBridge.pulseHaptic(1, 25, 0.25)");
    ASSERT_FALSE(PulsesTo(kRight).empty()) << "a Companion Mod pulse is not scaled by the setting";
    EXPECT_NEAR(PulsesTo(kRight).back().amplitude, 0.25f, 0.001f);

    EvalLua(L, "VRBridge.setVirtualGamepadOptions(0.5)");
    for (int i = 0; i < 6; ++i) Frame();
    EXPECT_NEAR(PulsesTo(kLeft).back().amplitude, 0.5f, 0.001f) << "turned up again, the rumble plays again";
}

TEST_F(VirtualGamepadRumbleTest, TheRumbleCommandWithoutAnArgumentPrintsTheValueAndChangesNothing) {
    const std::string fresh = EvalLua(L, "runCommand('vrVirtualGamepadRumble')");
    EXPECT_NE(fresh.find("Virtual Gamepad rumble strength is 0.5"), std::string::npos) << fresh;
    EXPECT_NE(fresh.find("Usage: vrVirtualGamepadRumble [0.0-1.0] (saved, 0.5 by default)"), std::string::npos) << fresh;

    EvalLua(L, "runCommand('vrVirtualGamepadRumble', '0.2')");
    EXPECT_NE(EvalLua(L, "runCommand('vrVirtualGamepadRumble')").find("is 0.2"), std::string::npos);
    EXPECT_EQ(EvalLua(L, "tostring(savedXml['vrSettings.virtualGamepadRumble'])"), "0.2");
}

TEST_F(VirtualGamepadRumbleTest, TheRumbleCommandAppliesTheStrengthAtOnceAndAFreshProfilePlaysHalf) {
    TurnPadOn();
    ASSERT_EQ(GameRumbles(kFull, 0), static_cast<DWORD>(ERROR_SUCCESS));
    Frame();
    EXPECT_NEAR(PulsesTo(kLeft).back().amplitude, 0.5f, 0.001f) << "a fresh profile plays today's strength";

    const std::string reply = EvalLua(L, "runCommand('vrVirtualGamepadRumble', '0.8')");
    EXPECT_NE(reply.find("Virtual Gamepad rumble strength set to: 0.8 (Saved)"), std::string::npos) << reply;
    NextFrame(&headset);
    EXPECT_NEAR(PulsesTo(kLeft).back().amplitude, 0.8f, 0.001f) << "the next frame plays it";

    EvalLua(L, "runCommand('vrVirtualGamepadRumble', '0')");
    headset.runtime->controllers.hapticPulses.clear();
    NextFrame(&headset);
    NextFrame(&headset);
    EXPECT_TRUE(headset.HapticPulses().empty());
}

TEST_F(VirtualGamepadRumbleTest, TheRumbleCommandClampsToZeroToOneAndRefusesWhatIsNotANumber) {
    EvalLua(L, "runCommand('vrVirtualGamepadRumble', '7')");
    EXPECT_EQ(EvalLua(L, "tostring(savedXml['vrSettings.virtualGamepadRumble'])"), "1");
    EvalLua(L, "runCommand('vrVirtualGamepadRumble', '-2')");
    EXPECT_EQ(EvalLua(L, "tostring(savedXml['vrSettings.virtualGamepadRumble'])"), "0");

    EvalLua(L, "runCommand('vrVirtualGamepadRumble', '0.4')");
    for (const char* bad : { "loud", "nan", "inf", "0.4x", "on" }) {
        const std::string reply = EvalLua(L, std::string("runCommand('vrVirtualGamepadRumble', '") + bad + "')");
        EXPECT_NE(reply.find("Usage: vrVirtualGamepadRumble [0.0-1.0]"), std::string::npos) << bad << ": " << reply;
        EXPECT_EQ(EvalLua(L, "tostring(savedXml['vrSettings.virtualGamepadRumble'])"), "0.4") << bad;
    }
}

TEST_F(VirtualGamepadRumbleTest, TheSavedStrengthSurvivesARestartAndReachesTheInjectorOnTheNextMap) {
    EvalLua(L, "runCommand('vrVirtualGamepadRumble', '0.2')");
    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:deleteMap(); VRCompanion = nil; VRBridge.setVirtualGamepadOptions()", "=endSession"), 0);
    ASSERT_EQ(RunLuauChunk(L, kConsoleStubs, "=consoleStubs"), 0);
    ASSERT_EQ(LoadCompanionModChecked(L), 0);
    EXPECT_NE(EvalLua(L, "VRCompanion.virtualGamepadRumble"), "0.2") << "a fresh Companion Mod starts from the default";
    ASSERT_EQ(RunLuauChunk(L, "VRCompanion:loadMap('again')", "=loadMap"), 0);

    TurnPadOn();
    ASSERT_EQ(GameRumbles(kFull, 0), static_cast<DWORD>(ERROR_SUCCESS));
    Frame();
    Frame();
    EXPECT_NEAR(PulsesTo(kLeft).back().amplitude, 0.2f, 0.001f);
}

TEST_F(VirtualGamepadRumbleTest, VibrationSetForAnotherSlotReachesNoHandAndGoesToTheRealDevices) {
    TurnPadOn();
    EXPECT_EQ(GameRumbles(kFull, kFull, 0), static_cast<DWORD>(ERROR_DEVICE_NOT_CONNECTED))
        << "no real library to pass to in this test, and the answer is the one a missing pad gives";
    for (int i = 0; i < 3; ++i) Frame();
    EXPECT_TRUE(headset.HapticPulses().empty());
}

TEST_F(VirtualGamepadRumbleTest, AShorterCompanionPulseDoesNotShortenAnActiveLongerOne) {
    TurnPadOn();
    ASSERT_EQ(GameRumbles(0, 13107), static_cast<DWORD>(ERROR_SUCCESS));
    Frame();
    ASSERT_FALSE(PulsesTo(kRight).empty());

    bridge.GetVirtualGamepad().NoteCompanionPulse(kRight, 45.0);
    Frame(5.0);
    bridge.GetVirtualGamepad().NoteCompanionPulse(kRight, 10.0);

    const int frames = FramesUntilAnotherPulseTo(kRight, 5.0, 14);
    EXPECT_GE(frames, 8);
    EXPECT_LE(frames, 9);
}

TEST(VirtualGamepadRumbleConcurrencyTest, RumbleHapticPulsesInvokeOpenXrOutsideTheGamepadMutex) {
    class ReentrantHapticRuntime : public fs25vr::FakeOpenXrRuntime {
    public:
        fs25vr::VirtualGamepad* pad = nullptr;
        bool reentered = false;

        XrResult ApplyHapticFeedback(XrSession session, const XrHapticActionInfo* info,
                                     const XrHapticBaseHeader* feedback) override {
            if (pad) {
                pad->SetInputsInUse(kLeft, 0);
                reentered = true;
            }
            return FakeOpenXrRuntime::ApplyHapticFeedback(session, info, feedback);
        }
    };

    auto runtime = std::make_shared<ReentrantHapticRuntime>();
    auto manager = std::make_shared<fs25vr::OpenXrManager>(runtime);
    ASSERT_TRUE(manager->Initialize() && manager->CreateSession() && manager->CreateTrackingSpaces());
    manager->PollEvents();
    ASSERT_TRUE(manager->IsSessionRunning());

    fs25vr::VRBridge localBridge(manager, nullptr);
    runtime->pad = &localBridge.GetVirtualGamepad();
    localBridge.GetVirtualGamepad().Configure(true, true);
    ASSERT_TRUE(manager->BeginFrame());
    XINPUT_VIBRATION vibration{ kFull, 0 };
    ASSERT_EQ(localBridge.GetVirtualGamepad().SetState(3, &vibration), static_cast<DWORD>(ERROR_SUCCESS));
    manager->EndFrame();
    ASSERT_TRUE(manager->BeginFrame());
    EXPECT_TRUE(runtime->reentered);
    runtime->pad = nullptr;
}


namespace {

constexpr const char* kGuiStubs = R"luau(
    _G.registeredCommands = {}
    _G.addConsoleCommand = function(name, desc, method, target)
        _G.registeredCommands[name] = { desc = desc, method = method, target = target }
    end
    _G.removeConsoleCommand = function(name) _G.registeredCommands[name] = nil end
    _G.runCommand = function(name, ...)
        local command = _G.registeredCommands[name]
        assert(command ~= nil, name .. " is not registered")
        return command.target[command.method](command.target, ...)
    end
    _G.Input = {
        MOUSE_BUTTON_NONE = 0, MOUSE_BUTTON_LEFT = 1, MOUSE_BUTTON_WHEEL_UP = 4, MOUSE_BUTTON_WHEEL_DOWN = 5,
        isMouseButtonPressed = function(button) return false end,
    }
    _G.InputAction = { MENU_BACK = "MENU_BACK" }
    _G.list = { x0 = 0.2, y0 = 0.2, x1 = 0.8, y1 = 0.8 }
    _G.scrolls, _G.backs, _G.clicks = {}, {}, 0
    _G.g_gui = {
        visible = false,
        getIsGuiVisible = function(self) return self.visible end,
        mouseEvent = function(self, x, y, isDown, isUp, button)
            if button == Input.MOUSE_BUTTON_LEFT and isDown then _G.clicks = _G.clicks + 1 end
            local over = x >= list.x0 and x <= list.x1 and y >= list.y0 and y <= list.y1
            if over and isDown then
                if Input.isMouseButtonPressed(Input.MOUSE_BUTTON_WHEEL_UP) then
                    table.insert(_G.scrolls, -1)
                elseif Input.isMouseButtonPressed(Input.MOUSE_BUTTON_WHEEL_DOWN) then
                    table.insert(_G.scrolls, 1)
                end
            end
        end,
        onMenuInput = function(self, action, value)
            table.insert(_G.backs, { action = action, value = value })
        end,
    }
    -- The pause menu as measured in the game: while it shows, g_gui.currentGuiName is "InGameMenu" and
    -- g_inGameMenu.currentPage is the page object whose id says which page ("pageSettings" holds the Controls screen).
    _G.g_inGameMenu = {
        pageSettings = { id = "pageSettings", name = "ingameMenuSettings" },
        pageMapOverview = { id = "pageMapOverview", name = "ingameMenuMapOverview" },
        pageSave = { id = "pageSave", name = "ingameMenuSave" },
    }
    _G.showPausePage = function(pageName)
        g_gui.visible = true
        g_gui.currentGuiName = "InGameMenu"
        g_inGameMenu.currentPage = g_inGameMenu[pageName]
    end
)luau";

HeadPose PoseAt(float x, float y, float z) {
    HeadPose pose;
    pose.position = Vector3(x, y, z);
    pose.isValid = true;
    pose.positionTracked = true;
    pose.orientationTracked = true;
    return pose;
}

HeadPose AimAt(float u, float v) {
    return PoseAt((u - 0.5f) * 1.6f, 1.6f + (0.5f - v) * 0.9f, 0.0f);
}

FakeOpenXrControllers::Inputs Grip(float value) {
    FakeOpenXrControllers::Inputs inputs;
    inputs.grip = value;
    return inputs;
}

FakeOpenXrControllers::Inputs Stick(float x, float y) {
    FakeOpenXrControllers::Inputs inputs;
    inputs.thumbX = x;
    inputs.thumbY = y;
    return inputs;
}

FakeOpenXrControllers::Inputs Everything(bool stickClick = true) {
    FakeOpenXrControllers::Inputs inputs;
    inputs.trigger = 1.0f;
    inputs.grip = 1.0f;
    inputs.thumbX = 1.0f;
    inputs.thumbY = 1.0f;
    inputs.thumbClick = stickClick;
    inputs.buttonLower = true;
    inputs.buttonUpper = true;
    inputs.menu = true;
    return inputs;
}

FakeOpenXrControllers::Inputs IndexTrackpadPress() {
    FakeOpenXrControllers::Inputs inputs;
    inputs.trackpadTouch = true;
    inputs.trackpadForce = 1.0f;
    return inputs;
}

class VirtualGamepadMenuUseTest : public CompanionModTest {
protected:
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge{ headset.manager, nullptr };

    void StartWithPadOn() {
        headset.SetHeadPose(PoseAt(0.0f, 1.6f, 0.0f));
        headset.manager->PollHeadPose();
        SetGameTime(10000);
        ASSERT_TRUE(bridge.Inject(L));
        ASSERT_EQ(LoadCompanionModChecked(L), 0);
        ASSERT_EQ(RunLuauChunk(L, kGuiStubs, "=guiStubs"), 0);
        ASSERT_EQ(RunLuauChunk(L, "VRCompanion:loadMap('x')", "=loadMap"), 0);
        ASSERT_EQ(RunLuauChunk(L, "runCommand('vrVirtualGamepad', 'on')", "=padOn"), 0);
        headset.SetHandPointing(kRight, AimAt(0.5f, 0.5f));
        NextFrame(&headset);
        headset.SetHandPointing(kRight, AimAt(0.55f, 0.5f));
        NextFrame(&headset);
    }

    void OpenMenu() { ASSERT_EQ(RunLuauChunk(L, "g_gui.visible = true", "=openMenu"), 0); NextFrame(&headset); }
    void ShowPausePage(const char* page) {
        ASSERT_EQ(RunLuauChunk(L, (std::string("showPausePage('") + page + "')").c_str(), "=showPausePage"), 0);
        NextFrame(&headset);
    }
    void CloseMenu() { ASSERT_EQ(RunLuauChunk(L, "g_gui.visible = false", "=closeMenu"), 0); NextFrame(&headset); }

    void Hold(uint32_t hand, const FakeOpenXrControllers::Inputs& inputs) {
        headset.SetHandInputs(hand, inputs);
        NextFrame(&headset);
    }
    void Release(uint32_t hand) { Hold(hand, FakeOpenXrControllers::Inputs{}); }

    XINPUT_GAMEPAD Pad() {
        XINPUT_STATE state{};
        EXPECT_EQ(bridge.GetVirtualGamepad().GetState(3, &state), static_cast<DWORD>(ERROR_SUCCESS));
        return state.Gamepad;
    }

    static bool IsNeutral(const XINPUT_GAMEPAD& pad) {
        return pad.wButtons == 0 && pad.bLeftTrigger == 0 && pad.bRightTrigger == 0 && pad.sThumbLX == 0 &&
               pad.sThumbLY == 0 && pad.sThumbRX == 0 && pad.sThumbRY == 0;
    }

    int Clicks() { return std::stoi(EvalLua(L, "_G.clicks")); }
    int Backs() { return std::stoi(EvalLua(L, "#backs")); }
    int Scrolls() { return std::stoi(EvalLua(L, "#scrolls")); }
};

}

TEST_F(VirtualGamepadMenuUseTest, WhileAMenuShowsTheWholePadReadsNeutralOnBothHands) {
    StartWithPadOn();
    ASSERT_FALSE(HasFatalFailure());

    headset.SetHandInputs(kLeft, Everything());
    headset.SetHandInputs(kRight, Everything(false));
    NextFrame(&headset);
    ASSERT_FALSE(IsNeutral(Pad())) << "outside menus the pad carries the Motion Controllers";
    Release(kLeft);
    Release(kRight);
    ASSERT_TRUE(IsNeutral(Pad()));

    OpenMenu();
    headset.SetHandInputs(kLeft, Everything());
    headset.SetHandInputs(kRight, Everything());
    NextFrame(&headset);
    const XINPUT_GAMEPAD pad = Pad();
    EXPECT_EQ(pad.wButtons, 0) << "no button of either hand";
    EXPECT_EQ(pad.bLeftTrigger, 0);
    EXPECT_EQ(pad.bRightTrigger, 0);
    EXPECT_EQ(pad.sThumbLX, 0);
    EXPECT_EQ(pad.sThumbLY, 0);
    EXPECT_EQ(pad.sThumbRX, 0);
    EXPECT_EQ(pad.sThumbRY, 0);
}

TEST_F(VirtualGamepadMenuUseTest, WhileAMenuShowsAnIndexTrackpadPressGivesNeitherStartNorBack) {
    StartWithPadOn();
    ASSERT_FALSE(HasFatalFailure());
    headset.runtime->controllers.BindProfile(0, "/interaction_profiles/valve/index_controller");
    headset.runtime->controllers.BindProfile(1, "/interaction_profiles/valve/index_controller");
    ASSERT_EQ(RunLuauChunk(L, "runCommand('vrVirtualGamepadTrackpad', 'on')", "=trackpadOn"), 0);
    NextFrame(&headset);
    Hold(kLeft, IndexTrackpadPress());
    ASSERT_EQ(Pad().wButtons, XINPUT_GAMEPAD_START) << "outside menus the option works";
    Release(kLeft);

    OpenMenu();
    Hold(kLeft, IndexTrackpadPress());
    Hold(kRight, IndexTrackpadPress());
    EXPECT_EQ(Pad().wButtons, 0);
}

TEST_F(VirtualGamepadMenuUseTest, TheMenusOwnTriggerClickBackAndScrollStillWorkAndNoneOfThemReachesThePad) {
    StartWithPadOn();
    ASSERT_FALSE(HasFatalFailure());
    OpenMenu();
    ASSERT_EQ(Clicks(), 0);

    Hold(kRight, Trigger(1.0f));
    EXPECT_EQ(Clicks(), 1) << "the Pointer Hand's trigger clicks at the cursor";
    EXPECT_TRUE(IsNeutral(Pad())) << "and fires no binding";
    Release(kRight);

    Hold(kRight, Grip(1.0f));
    EXPECT_EQ(Backs(), 1) << "the grip goes back";
    EXPECT_TRUE(IsNeutral(Pad()));
    Release(kRight);

    FakeOpenXrControllers::Inputs lower;
    lower.buttonLower = true;
    Hold(kLeft, lower);
    EXPECT_EQ(Backs(), 2) << "so does the lower face button, on either hand";
    EXPECT_TRUE(IsNeutral(Pad()));
    Release(kLeft);

    Hold(kRight, Stick(0.0f, 1.0f));
    EXPECT_EQ(Scrolls(), 1) << "the thumbstick scrolls the list under the cursor";
    EXPECT_TRUE(IsNeutral(Pad())) << "and walks nobody anywhere";
    Release(kRight);
    EXPECT_TRUE(IsNeutral(Pad()));
}

TEST_F(VirtualGamepadMenuUseTest, AnInputHeldWhenTheMenuOpensKeepsItsBindingUntilItIsLetGoWhileTheRestReadsNeutral) {
    StartWithPadOn();
    ASSERT_FALSE(HasFatalFailure());

    FakeOpenXrControllers::Inputs left;
    left.menu = true;
    left.trigger = 1.0f;
    Hold(kLeft, left);
    OpenMenu();
    XINPUT_GAMEPAD pad = Pad();
    EXPECT_NE(pad.wButtons & XINPUT_GAMEPAD_START, 0) << "Start was held before the menu: it keeps its binding";
    EXPECT_EQ(pad.bLeftTrigger, 255) << "so does the trigger";

    Hold(kRight, Everything());
    pad = Pad();
    EXPECT_EQ(pad.wButtons & ~XINPUT_GAMEPAD_START, 0);
    EXPECT_EQ(pad.bRightTrigger, 0);
    EXPECT_EQ(pad.sThumbRX, 0);

    left.trigger = 0.0f;
    Hold(kLeft, left);
    EXPECT_EQ(Pad().bLeftTrigger, 0);
    left.trigger = 1.0f;
    Hold(kLeft, left);
    EXPECT_EQ(Pad().bLeftTrigger, 0) << "a fresh pull in the menu";
    EXPECT_NE(Pad().wButtons & XINPUT_GAMEPAD_START, 0) << "Start is still held, still its binding's";

    Release(kLeft);
    left.menu = true;
    Hold(kLeft, left);
    EXPECT_EQ(Pad().wButtons & XINPUT_GAMEPAD_START, 0) << "pressed again in the menu, it is the menu's";
}

TEST_F(VirtualGamepadMenuUseTest, AnInputThePlayerPressedInTheMenuStaysOffThePadUntilLetGoEvenAfterTheMenuCloses) {
    StartWithPadOn();
    ASSERT_FALSE(HasFatalFailure());
    OpenMenu();

    Hold(kRight, Grip(1.0f));
    CloseMenu();
    EXPECT_EQ(Pad().wButtons & XINPUT_GAMEPAD_RIGHT_SHOULDER, 0) << "the grip that went back does not fire its binding as the menu goes";

    Release(kRight);
    Hold(kRight, Grip(1.0f));
    EXPECT_NE(Pad().wButtons & XINPUT_GAMEPAD_RIGHT_SHOULDER, 0) << "pressed afresh outside the menu it is the pad's again";
}

TEST_F(VirtualGamepadMenuUseTest, OnThePauseMenusSettingsPageTheMotionControllersReachThePadSoTheyCanBeBoundInTheControlsScreen) {
    StartWithPadOn();
    ASSERT_FALSE(HasFatalFailure());
    ASSERT_NO_FATAL_FAILURE(ShowPausePage("pageSettings"));

    headset.SetHandInputs(kLeft, Everything());
    headset.SetHandInputs(kRight, Everything(false));
    NextFrame(&headset);
    const XINPUT_GAMEPAD pad = Pad();
    EXPECT_EQ(pad.bLeftTrigger, 255) << "the pad is not neutral here: the game's binding capture needs its inputs";
    EXPECT_EQ(pad.bRightTrigger, 255);
    EXPECT_NE(pad.wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER, 0);
    EXPECT_NE(pad.wButtons & XINPUT_GAMEPAD_RIGHT_SHOULDER, 0);
    EXPECT_NE(pad.wButtons & XINPUT_GAMEPAD_A, 0);
    EXPECT_NE(pad.wButtons & XINPUT_GAMEPAD_START, 0);
    EXPECT_NE(pad.sThumbLX, 0);
    EXPECT_NE(pad.sThumbRX, 0);
    EXPECT_NE(EvalLua(L, "runCommand('vrMotionControllerStatus')").find("the Companion Mod is using: none"), std::string::npos)
        << EvalLua(L, "runCommand('vrMotionControllerStatus')");
}

TEST_F(VirtualGamepadMenuUseTest, OnTheSettingsPageThePointerRayMenuStillWorksAndItsTriggerClickAlsoReachesTheGameAsRT) {
    StartWithPadOn();
    ASSERT_FALSE(HasFatalFailure());
    ASSERT_NO_FATAL_FAILURE(ShowPausePage("pageSettings"));

    Hold(kRight, Trigger(1.0f));
    EXPECT_EQ(Clicks(), 1) << "the Pointer Hand's trigger still clicks at the cursor";
    EXPECT_EQ(Pad().bRightTrigger, 255) << "the documented trade-off: the click is also RT on the pad";
    Release(kRight);

    Hold(kRight, Grip(1.0f));
    EXPECT_EQ(Backs(), 0);
    EXPECT_NE(Pad().wButtons & XINPUT_GAMEPAD_RIGHT_SHOULDER, 0);
    Release(kRight);

    FakeOpenXrControllers::Inputs lower;
    lower.buttonLower = true;
    Hold(kLeft, lower);
    EXPECT_EQ(Backs(), 0);
    EXPECT_NE(Pad().wButtons & XINPUT_GAMEPAD_X, 0);
    Release(kLeft);

    Hold(kRight, Stick(0.0f, 1.0f));
    EXPECT_EQ(Scrolls(), 0);
    EXPECT_GT(Pad().sThumbRY, 0);
    Release(kRight);

    Hold(kRight, Grip(1.0f));
    ASSERT_NO_FATAL_FAILURE(ShowPausePage("pageSave"));
    EXPECT_EQ(Backs(), 0);
    Release(kRight);

    Hold(kRight, Grip(1.0f));
    EXPECT_EQ(Backs(), 1);
    Release(kRight);

    Hold(kRight, Stick(0.0f, 1.0f));
    EXPECT_EQ(Scrolls(), 1);
}

TEST_F(VirtualGamepadMenuUseTest, In2DFloatingWindowModeWithNoMenuOpenTriggerReachesPadWithoutGuiClick) {
    StartWithPadOn();
    ASSERT_FALSE(HasFatalFailure());
    bridge.Set2DViewActive(true);
    NextFrame(&headset);

    Hold(kRight, Trigger(1.0f));
    EXPECT_EQ(Clicks(), 0);
    EXPECT_EQ(Pad().bRightTrigger, 255);
    Release(kRight);

    OpenMenu();
    Hold(kRight, Trigger(1.0f));
    EXPECT_EQ(Clicks(), 1);
    EXPECT_EQ(Pad().bRightTrigger, 0);
}

TEST_F(VirtualGamepadMenuUseTest, EveryOtherPausePageKeepsThePadNeutral) {
    StartWithPadOn();
    ASSERT_FALSE(HasFatalFailure());
    for (const char* page : { "pageMapOverview", "pageSave" }) {
        ASSERT_NO_FATAL_FAILURE(ShowPausePage(page));
        Hold(kLeft, Everything());
        Hold(kRight, Everything());
        EXPECT_TRUE(IsNeutral(Pad())) << page;
        Release(kLeft);
        Release(kRight);
    }
}

TEST_F(VirtualGamepadMenuUseTest, MovingFromAnotherPageToSettingsAKeptInputStaysOffThePadUntilLetGoAndThenItIsThePads) {
    StartWithPadOn();
    ASSERT_FALSE(HasFatalFailure());
    ASSERT_NO_FATAL_FAILURE(ShowPausePage("pageMapOverview"));

    Hold(kRight, Trigger(1.0f));
    ASSERT_EQ(Pad().bRightTrigger, 0);
    ASSERT_NO_FATAL_FAILURE(ShowPausePage("pageSettings"));
    EXPECT_EQ(Pad().bRightTrigger, 0) << "taken by the menu, it does not fire a binding as the page changes";
    Release(kRight);
    Hold(kRight, Trigger(1.0f));
    EXPECT_EQ(Pad().bRightTrigger, 255) << "pressed afresh on the Settings page it is the pad's";
}

TEST_F(VirtualGamepadMenuUseTest, MovingFromSettingsToAnotherPageAnInputHeldOnTheSettingsPageKeepsItsBindingUntilLetGo) {
    StartWithPadOn();
    ASSERT_FALSE(HasFatalFailure());
    ASSERT_NO_FATAL_FAILURE(ShowPausePage("pageSettings"));

    Hold(kRight, Trigger(1.0f));
    ASSERT_EQ(Pad().bRightTrigger, 255);
    ASSERT_NO_FATAL_FAILURE(ShowPausePage("pageSave"));
    EXPECT_EQ(Pad().bRightTrigger, 255) << "already held when the menu use began, so it keeps its binding";
    Hold(kLeft, Grip(1.0f));
    EXPECT_EQ(Pad().wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER, 0) << "while anything pressed there is the menu's";
    Release(kRight);
    EXPECT_EQ(Pad().bRightTrigger, 0);
    Hold(kRight, Trigger(1.0f));
    EXPECT_EQ(Pad().bRightTrigger, 0) << "pulled afresh on the other page it is the menu's click";
}

TEST_F(VirtualGamepadMenuUseTest, LeavingTheSettingsPageForTheGameGivesTheSamePadAsAnyOtherTime) {
    StartWithPadOn();
    ASSERT_FALSE(HasFatalFailure());
    ASSERT_NO_FATAL_FAILURE(ShowPausePage("pageSettings"));
    CloseMenu();
    ASSERT_EQ(RunLuauChunk(L, "g_gui.currentGuiName = ''", "=guiGone"), 0);
    Hold(kRight, Trigger(1.0f));
    EXPECT_EQ(Pad().bRightTrigger, 255);
}

TEST_F(VirtualGamepadMenuUseTest, WithoutTheInGameMenuOrAPageTheMenuIsTreatedAsAnyOtherAndNothingRaises) {
    StartWithPadOn();
    ASSERT_FALSE(HasFatalFailure());

    ASSERT_EQ(RunLuauChunk(L, "showPausePage('pageSettings'); g_inGameMenu.currentPage = nil", "=noPage"), 0);
    Hold(kRight, Trigger(1.0f));
    EXPECT_EQ(Pad().bRightTrigger, 0);
    Release(kRight);

    ASSERT_EQ(RunLuauChunk(L, "_G.g_inGameMenu = nil", "=noMenu"), 0);
    Hold(kRight, Trigger(1.0f));
    EXPECT_EQ(Pad().bRightTrigger, 0);
    Release(kRight);

    ASSERT_EQ(RunLuauChunk(L, "_G.g_gui.currentGuiName = nil; _G.g_gui.visible = true", "=noName"), 0);
    Hold(kRight, Trigger(1.0f));
    EXPECT_EQ(Pad().bRightTrigger, 0);
}

TEST_F(VirtualGamepadMenuUseTest, TheStatusCommandListsTheInputsTheCompanionModIsUsing) {
    StartWithPadOn();
    ASSERT_FALSE(HasFatalFailure());
    EXPECT_NE(EvalLua(L, "runCommand('vrMotionControllerStatus')").find("Virtual Gamepad: present in XInput slot 3; the Companion Mod is using: none"),
              std::string::npos) << EvalLua(L, "runCommand('vrMotionControllerStatus')");

    OpenMenu();
    const std::string status = EvalLua(L, "runCommand('vrMotionControllerStatus')");
    EXPECT_NE(status.find("the Companion Mod is using: left trigger, left grip, left thumbstick, left thumbstick click, left lower button, "
                          "left upper button, left menu button, left trackpad press, right trigger, right grip, right thumbstick, "
                          "right thumbstick click, right lower button, right upper button, right trackpad press"),
              std::string::npos) << status;

    CloseMenu();
    EXPECT_NE(EvalLua(L, "runCommand('vrMotionControllerStatus')").find("the Companion Mod is using: none"), std::string::npos);
}

TEST_F(VirtualGamepadMenuUseTest, WithMotionControllersOffTheMenuUsesNothingAndTheCompanionModIsUsingNothing) {
    StartWithPadOn();
    ASSERT_FALSE(HasFatalFailure());
    EvalLua(L, "runCommand('vrMotionControllers', 'off')");
    OpenMenu();
    EXPECT_NE(EvalLua(L, "runCommand('vrMotionControllerStatus')").find("the Companion Mod is using: none"), std::string::npos);
}
TEST_F(CompanionModTest, TheInputsTheCompanionModSaysItIsUsingReadReleasedOnThePadPerHandAndOnlyThose) {
    FakeTrackedHeadset headset;
    fs25vr::VRBridge bridge(headset.manager, nullptr);
    ASSERT_TRUE(bridge.Inject(L));
    ASSERT_EQ(RunLuauChunk(L, "VRBridge.setVirtualGamepad(true, true)", "=padOn"), 0);
    headset.SetHandInputs(kLeft, Everything());
    headset.SetHandInputs(kRight, Everything(false));
    headset.NextFrame();
    const auto read = [&] {
        XINPUT_STATE state{};
        EXPECT_EQ(bridge.GetVirtualGamepad().GetState(3, &state), static_cast<DWORD>(ERROR_SUCCESS));
        return state.Gamepad;
    };
    const WORD all = XINPUT_GAMEPAD_LEFT_SHOULDER | XINPUT_GAMEPAD_RIGHT_SHOULDER | XINPUT_GAMEPAD_LEFT_THUMB |
                     XINPUT_GAMEPAD_A | XINPUT_GAMEPAD_B | XINPUT_GAMEPAD_X |
                     XINPUT_GAMEPAD_Y | XINPUT_GAMEPAD_START;
    ASSERT_EQ(read().wButtons, all);

    ASSERT_EQ(RunLuauChunk(L, "VRBridge.setVirtualGamepadUse(1 + 2 + 8, 4)", "=use"), 0);
    XINPUT_GAMEPAD pad = read();
    EXPECT_EQ(pad.bLeftTrigger, 0);
    EXPECT_EQ(pad.wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER, 0);
    EXPECT_EQ(pad.bRightTrigger, 255) << "the right hand's trigger is not in use";
    EXPECT_NE(pad.wButtons & XINPUT_GAMEPAD_RIGHT_SHOULDER, 0);
    EXPECT_EQ(pad.sThumbRX, 0);
    EXPECT_EQ(pad.sThumbRY, 0);
    EXPECT_EQ(pad.wButtons & XINPUT_GAMEPAD_LEFT_THUMB, 0) << "the left thumbstick click is in use";
    EXPECT_EQ(pad.sThumbLX, 32767) << "the left thumbstick is not";
    EXPECT_NE(pad.wButtons & (XINPUT_GAMEPAD_A | XINPUT_GAMEPAD_B | XINPUT_GAMEPAD_X | XINPUT_GAMEPAD_Y | XINPUT_GAMEPAD_START), 0);

    ASSERT_EQ(RunLuauChunk(L, "VRBridge.setVirtualGamepadUse(16 + 32 + 64, 16 + 32 + 64)", "=buttons"), 0);
    pad = read();
    EXPECT_EQ(pad.wButtons & (XINPUT_GAMEPAD_A | XINPUT_GAMEPAD_B | XINPUT_GAMEPAD_X | XINPUT_GAMEPAD_Y | XINPUT_GAMEPAD_START), 0);
    EXPECT_NE(pad.wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER, 0);

    ASSERT_EQ(RunLuauChunk(L, "VRBridge.setVirtualGamepadUse()", "=none"), 0);
    EXPECT_EQ(read().wButtons, all) << "a call with no masks puts everything back";
}
