#include "companion_mod_fixture.h"
#include "input/virtual_gamepad.h"

namespace {

using fs25vr::FakeOpenXrControllers;
using fs25vr::FakeTrackedHeadset;
using fs25vr::FakeTrackedHeadsetOptions;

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
