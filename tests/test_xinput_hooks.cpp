#include <gtest/gtest.h>
#include "core/detour.h"
#include "core/injector_runtime.h"
#include "fake_openxr_runtime.h"
#include "input/virtual_gamepad.h"
#include "core/logger.h"
#include "luau/vr_bridge.h"
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {

using fs25vr::FakeOpenXrControllers;
using fs25vr::FakeTrackedHeadset;
using fs25vr::InjectorRuntime;
using fs25vr::VRBridge;

struct RealSlots {
    std::array<DWORD, 4> state{};
    std::array<DWORD, 4> capabilities{};
    std::array<DWORD, 4> vibration{};

    static RealSlots Read() {
        RealSlots real;
        for (DWORD slot = 0; slot < 4; ++slot) {
            XINPUT_STATE s{};
            XINPUT_CAPABILITIES c{};
            XINPUT_VIBRATION v{};
            real.state[slot] = XInputGetState(slot, &s);
            real.capabilities[slot] = XInputGetCapabilities(slot, 0, &c);
            real.vibration[slot] = XInputSetState(slot, &v);
        }
        return real;
    }

    int HighestFree() const {
        for (int slot = 3; slot >= 0; --slot) {
            if (state[slot] != ERROR_SUCCESS) return slot;
        }
        return -1;
    }
};

class XInputLogCapture {
public:
    XInputLogCapture() : m_path(std::filesystem::temp_directory_path() / "xinput_hooks_fallback.log") {
        fs25vr::Logger::Instance().SetLogFile(m_path);
    }
    ~XInputLogCapture() {
        fs25vr::Logger::Instance().SetLogFile(fs25vr::Logger::DefaultLogPath());
        std::filesystem::remove(m_path);
    }
    std::string Text() const {
        fs25vr::Logger::Instance().Flush();
        std::ifstream file(m_path);
        return std::string((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    }

private:
    std::filesystem::path m_path;
};

struct XInputLoaderStub {
    std::vector<std::wstring> asked;
    std::vector<std::wstring> loadable;

    fs25vr::VirtualGamepad::LibraryLoader Loader() {
        return [this](const wchar_t* name) -> HMODULE {
            asked.push_back(name);
            for (const auto& available : loadable) {
                if (available == name) {
                    HMODULE real = GetModuleHandleW(L"xinput1_4.dll");
                    return real ? real : LoadLibraryW(L"xinput1_4.dll");
                }
            }
            return nullptr;
        };
    }
};

class XInputHooksTest : public ::testing::Test {
protected:
    FakeTrackedHeadset headset;
    std::shared_ptr<VRBridge> bridge = std::make_shared<VRBridge>(headset.manager, nullptr);

    void SetUp() override {
        FakeOpenXrControllers::Inputs squeezed;
        squeezed.trigger = 1.0f;
        headset.SetHandInputs(1, squeezed);
        headset.NextFrame();
    }
};

}

TEST_F(XInputHooksTest, TheVirtualGamepadAnswersInTheHighestFreeSlotAndEveryOtherSlotPassesThrough) {
    const RealSlots real = RealSlots::Read();
    const int free = real.HighestFree();
    if (free < 0) GTEST_SKIP() << "all four XInput slots hold real pads on this machine";

    InjectorRuntime::Dependencies deps;
    deps.vrBridge = bridge;
    InjectorRuntime runtime(std::move(deps));
    ASSERT_TRUE(bridge->GetVirtualGamepad().AreHooksInstalled()) << "the pad is there from the moment the OpenXR session has its action set";
    bridge->GetVirtualGamepad().Configure(true, true);
    ASSERT_TRUE(bridge->GetVirtualGamepad().AreHooksInstalled());

    XINPUT_STATE state{};
    ASSERT_EQ(XInputGetState(static_cast<DWORD>(free), &state), static_cast<DWORD>(ERROR_SUCCESS));
    EXPECT_EQ(state.Gamepad.bRightTrigger, 255) << "the right trigger of the fake Motion Controller is RT";
    XINPUT_CAPABILITIES caps{};
    ASSERT_EQ(XInputGetCapabilities(static_cast<DWORD>(free), 0, &caps), static_cast<DWORD>(ERROR_SUCCESS));
    EXPECT_EQ(caps.Type, XINPUT_DEVTYPE_GAMEPAD);
    XINPUT_VIBRATION vibration{};
    EXPECT_EQ(XInputSetState(static_cast<DWORD>(free), &vibration), static_cast<DWORD>(ERROR_SUCCESS));

    const RealSlots during = RealSlots::Read();
    for (DWORD slot = 0; slot < 4; ++slot) {
        if (static_cast<int>(slot) == free) continue;
        EXPECT_EQ(during.state[slot], real.state[slot]) << "slot " << slot;
        EXPECT_EQ(during.capabilities[slot], real.capabilities[slot]) << "slot " << slot;
        EXPECT_EQ(during.vibration[slot], real.vibration[slot]) << "slot " << slot;
    }

    bridge->GetVirtualGamepad().Configure(false, true);
    EXPECT_FALSE(bridge->GetVirtualGamepad().AreHooksInstalled());
    const RealSlots after = RealSlots::Read();
    EXPECT_EQ(after.state, real.state);
    EXPECT_EQ(after.capabilities, real.capabilities);
    EXPECT_EQ(after.vibration, real.vibration);
}

TEST_F(XInputHooksTest, TheHooksComeWithTheOpenXrSessionAndItsActionSetWithoutTheCompanionModAndNotInPassThroughMode) {
    auto passThroughManager = std::make_shared<fs25vr::OpenXrManager>(std::make_shared<fs25vr::FakeOpenXrRuntime>());
    auto passThroughBridge = std::make_shared<VRBridge>(passThroughManager, nullptr);
    {
        InjectorRuntime::Dependencies deps;
        deps.vrBridge = passThroughBridge;
        InjectorRuntime runtime(std::move(deps));
        EXPECT_FALSE(passThroughBridge->GetVirtualGamepad().AreHooksInstalled());
        EXPECT_FALSE(passThroughBridge->GetVirtualGamepad().GetStatus().present);
    }

    auto fakeRuntime = std::make_shared<fs25vr::FakeOpenXrRuntime>();
    auto manager = std::make_shared<fs25vr::OpenXrManager>(fakeRuntime);
    auto lateBridge = std::make_shared<VRBridge>(manager, nullptr);
    InjectorRuntime::Dependencies deps;
    deps.vrBridge = lateBridge;
    InjectorRuntime runtime(std::move(deps));
    EXPECT_FALSE(lateBridge->GetVirtualGamepad().AreHooksInstalled()) << "no session yet";

    ASSERT_TRUE(manager->Initialize() && manager->CreateSession() && manager->CreateTrackingSpaces());
    manager->PollEvents();
    ASSERT_TRUE(manager->BeginFrame());
    EXPECT_TRUE(lateBridge->GetVirtualGamepad().AreHooksInstalled());
    EXPECT_TRUE(lateBridge->GetVirtualGamepad().GetStatus().present);
}

TEST_F(XInputHooksTest, WhenTheHooksCannotBeInstalledThereIsNoPadAndTheReasonSaysSo) {
    InjectorRuntime::Dependencies firstDeps;
    firstDeps.vrBridge = bridge;
    InjectorRuntime first(std::move(firstDeps));
    ASSERT_TRUE(bridge->GetVirtualGamepad().AreHooksInstalled());

    FakeTrackedHeadset secondHeadset;
    auto secondBridge = std::make_shared<VRBridge>(secondHeadset.manager, nullptr);
    InjectorRuntime::Dependencies secondDeps;
    secondDeps.vrBridge = secondBridge;
    InjectorRuntime second(std::move(secondDeps));
    secondHeadset.NextFrame();
    ASSERT_FALSE(secondBridge->GetVirtualGamepad().AreHooksInstalled());

    secondBridge->GetVirtualGamepad().Configure(true, true);
    const auto status = secondBridge->GetVirtualGamepad().GetStatus();
    EXPECT_FALSE(status.present) << "a pad the game cannot see is no pad";
    EXPECT_NE(std::string(status.reason).find("hook"), std::string::npos) << status.reason;
}

TEST_F(XInputHooksTest, ACallThatReachesNoPadStillGoesToTheRealFunctionSoRealPadsDoNotVanish) {
    static DWORD s_stateSlot = 99;
    const auto realGetState = +[](DWORD slot, XINPUT_STATE* state) -> DWORD {
        s_stateSlot = slot;
        state->Gamepad.wButtons = 0x1234;
        return ERROR_SUCCESS;
    };
    const auto realGetCapabilities = +[](DWORD, DWORD, XINPUT_CAPABILITIES*) -> DWORD { return 4242; };
    const auto realSetState = +[](DWORD, XINPUT_VIBRATION*) -> DWORD { return 4343; };
    fs25vr::VirtualGamepad::SetHookOriginalsForTesting(realGetState, realGetCapabilities, realSetState);

    XINPUT_STATE state{};
    XINPUT_CAPABILITIES caps{};
    XINPUT_VIBRATION vibration{};
    EXPECT_EQ(fs25vr::VirtualGamepad::Intercept_XInputGetState(2, &state), static_cast<DWORD>(ERROR_SUCCESS));
    EXPECT_EQ(s_stateSlot, 2u);
    EXPECT_EQ(state.Gamepad.wButtons, 0x1234);
    EXPECT_EQ(fs25vr::VirtualGamepad::Intercept_XInputGetCapabilities(2, 0, &caps), 4242u);
    EXPECT_EQ(fs25vr::VirtualGamepad::Intercept_XInputSetState(2, &vibration), 4343u);

    fs25vr::VirtualGamepad::SetHookOriginalsForTesting(nullptr, nullptr, nullptr);
    EXPECT_EQ(fs25vr::VirtualGamepad::Intercept_XInputGetState(2, &state), static_cast<DWORD>(ERROR_DEVICE_NOT_CONNECTED))
        << "with nothing to call there is nothing there";
}

TEST_F(XInputHooksTest, TheLibraryIsRestoredWhenTheInjectorGoesAwayWithThePadStillOn) {
    const RealSlots real = RealSlots::Read();
    const int free = real.HighestFree();
    if (free < 0) GTEST_SKIP() << "all four XInput slots hold real pads on this machine";

    {
        InjectorRuntime::Dependencies deps;
        deps.vrBridge = bridge;
        InjectorRuntime runtime(std::move(deps));
        bridge->GetVirtualGamepad().Configure(true, true);
        XINPUT_STATE state{};
        ASSERT_EQ(XInputGetState(static_cast<DWORD>(free), &state), static_cast<DWORD>(ERROR_SUCCESS));
    }
    EXPECT_FALSE(bridge->GetVirtualGamepad().AreHooksInstalled());
    EXPECT_EQ(RealSlots::Read().state, real.state);

    InjectorRuntime::Dependencies deps;
    deps.vrBridge = bridge;
    InjectorRuntime runtime(std::move(deps));
    EXPECT_TRUE(bridge->GetVirtualGamepad().AreHooksInstalled()) << "it is still wanted";
    XINPUT_STATE state{};
    EXPECT_EQ(XInputGetState(static_cast<DWORD>(free), &state), static_cast<DWORD>(ERROR_SUCCESS));
}

TEST_F(XInputHooksTest, AStandalonePadWithoutARuntimeNeverHooksTheLibrary) {
    bridge->GetVirtualGamepad().Configure(true, true);
    EXPECT_FALSE(bridge->GetVirtualGamepad().AreHooksInstalled());
}

TEST_F(XInputHooksTest, VibrationForThePadPlaysOnTheHandsAndVibrationForEverySlotElseStaysWithTheRealDevices) {
    const RealSlots real = RealSlots::Read();
    const int free = real.HighestFree();
    if (free < 0) GTEST_SKIP() << "all four XInput slots hold real pads on this machine";

    InjectorRuntime::Dependencies deps;
    deps.vrBridge = bridge;
    InjectorRuntime runtime(std::move(deps));
    bridge->GetVirtualGamepad().Configure(true, true);
    ASSERT_TRUE(bridge->GetVirtualGamepad().AreHooksInstalled());

    XINPUT_VIBRATION rumble{ 65535, 65535 };
    for (DWORD slot = 0; slot < 4; ++slot) {
        if (static_cast<int>(slot) == free) continue;
        EXPECT_EQ(XInputSetState(slot, &rumble), real.vibration[slot]) << "slot " << slot;
    }
    headset.NextFrame();
    headset.NextFrame();
    EXPECT_TRUE(headset.HapticPulses().empty()) << "not the pad's slot: nothing for the Motion Controllers";

    XINPUT_VIBRATION leftOnly{ 65535, 0 };
    ASSERT_EQ(XInputSetState(static_cast<DWORD>(free), &leftOnly), static_cast<DWORD>(ERROR_SUCCESS));
    headset.NextFrame();
    ASSERT_FALSE(headset.HapticPulses().empty());
    for (const auto& pulse : headset.HapticPulses()) EXPECT_EQ(pulse.hand, 0);

    bridge->GetVirtualGamepad().Configure(false, true);
    EXPECT_EQ(RealSlots::Read().vibration, real.vibration);
}

TEST_F(XInputHooksTest, RealXInputCallsNeverDropAcrossVirtualGamepadDisableOrTeardown) {
    InjectorRuntime::Dependencies deps;
    deps.vrBridge = bridge;
    auto runtime = std::make_unique<InjectorRuntime>(std::move(deps));
    bridge->GetVirtualGamepad().Configure(true, true);
    ASSERT_TRUE(bridge->GetVirtualGamepad().AreHooksInstalled());

    ASSERT_EQ(XInputGetState(99, nullptr), static_cast<DWORD>(ERROR_BAD_ARGUMENTS));
    ASSERT_EQ(XInputGetCapabilities(99, 0, nullptr), static_cast<DWORD>(ERROR_BAD_ARGUMENTS));
    ASSERT_EQ(XInputSetState(99, nullptr), static_cast<DWORD>(ERROR_BAD_ARGUMENTS));

    std::atomic<bool> stop{false};
    std::atomic<DWORD> unexpectedStateResult{0};
    std::atomic<DWORD> unexpectedCapsResult{0};
    std::atomic<DWORD> unexpectedSetResult{0};

    std::thread poller([&] {
        while (!stop.load()) {
            const DWORD st = XInputGetState(99, nullptr);
            if (st != ERROR_BAD_ARGUMENTS) {
                unexpectedStateResult.store(st);
                break;
            }
            const DWORD cap = XInputGetCapabilities(99, 0, nullptr);
            if (cap != ERROR_BAD_ARGUMENTS) {
                unexpectedCapsResult.store(cap);
                break;
            }
            const DWORD vib = XInputSetState(99, nullptr);
            if (vib != ERROR_BAD_ARGUMENTS) {
                unexpectedSetResult.store(vib);
                break;
            }
        }
    });

    for (int i = 0; i < 25; ++i) {
        bridge->GetVirtualGamepad().Configure(false, true);
        bridge->GetVirtualGamepad().Configure(true, true);
    }
    runtime.reset();
    stop.store(true);
    poller.join();

    EXPECT_EQ(unexpectedStateResult.load(), 0u);
    EXPECT_EQ(unexpectedCapsResult.load(), 0u);
    EXPECT_EQ(unexpectedSetResult.load(), 0u);
}

TEST_F(XInputHooksTest, PartialHookInstallFailureRollsBackAndPreservesRealXInputCalls) {
    HMODULE xinput = GetModuleHandleW(L"xinput1_4.dll");
    if (!xinput) xinput = LoadLibraryW(L"xinput1_4.dll");
    ASSERT_NE(xinput, nullptr);
    void* getStateTarget = reinterpret_cast<void*>(GetProcAddress(xinput, "XInputGetState"));
    ASSERT_NE(getStateTarget, nullptr);

    static fs25vr::FunctionDetour s_blockingDetour;
    const auto passthrough = +[](DWORD userIndex, XINPUT_STATE* state) -> DWORD {
        auto orig = reinterpret_cast<fs25vr::VirtualGamepad::GetStateFn>(s_blockingDetour.GetOriginal());
        return orig ? orig(userIndex, state) : ERROR_DEVICE_NOT_CONNECTED;
    };
    ASSERT_TRUE(s_blockingDetour.Install(getStateTarget, reinterpret_cast<void*>(passthrough)));

    std::atomic<bool> stop{false};
    std::atomic<DWORD> unexpectedCapsResult{0};
    std::atomic<DWORD> unexpectedSetResult{0};
    std::thread poller([&] {
        while (!stop.load()) {
            const DWORD cap = XInputGetCapabilities(99, 0, nullptr);
            if (cap != ERROR_BAD_ARGUMENTS) {
                unexpectedCapsResult.store(cap);
                break;
            }
            const DWORD vib = XInputSetState(99, nullptr);
            if (vib != ERROR_BAD_ARGUMENTS) {
                unexpectedSetResult.store(vib);
                break;
            }
        }
    });

    InjectorRuntime::Dependencies deps;
    deps.vrBridge = bridge;
    InjectorRuntime runtime(std::move(deps));

    stop.store(true);
    poller.join();

    EXPECT_EQ(unexpectedCapsResult.load(), 0u);
    EXPECT_EQ(unexpectedSetResult.load(), 0u);
    EXPECT_FALSE(bridge->GetVirtualGamepad().AreHooksInstalled());
    EXPECT_EQ(XInputGetCapabilities(99, 0, nullptr), static_cast<DWORD>(ERROR_BAD_ARGUMENTS));
    EXPECT_EQ(XInputSetState(99, nullptr), static_cast<DWORD>(ERROR_BAD_ARGUMENTS));
    EXPECT_EQ(XInputGetState(99, nullptr), static_cast<DWORD>(ERROR_BAD_ARGUMENTS));

    s_blockingDetour.Uninstall();
}

TEST_F(XInputHooksTest, ConfigureDisableWaitsForInFlightEvaluateProbeBeforeUninstallingHooks) {
    InjectorRuntime::Dependencies deps;
    deps.vrBridge = bridge;
    InjectorRuntime runtime(std::move(deps));
    auto& pad = bridge->GetVirtualGamepad();

    double fakeNowMs = 0.0;
    pad.SetClockForTesting([&] { return fakeNowMs; });
    pad.Configure(false, true);
    pad.Configure(true, true);
    ASSERT_TRUE(pad.AreHooksInstalled());

    std::mutex gateMutex;
    std::condition_variable gateCv;
    bool probeEntered = false;
    bool allowProbeExit = false;
    std::atomic<bool> blockFirstProbe{true};
    pad.SetRealPadProbeForTesting([&](DWORD) {
        if (blockFirstProbe.exchange(false)) {
            std::unique_lock<std::mutex> lock(gateMutex);
            probeEntered = true;
            gateCv.notify_all();
            gateCv.wait_for(lock, std::chrono::seconds(5), [&] { return allowProbeExit; });
        }
        return false;
    });

    fakeNowMs = 5000.0;
    std::thread prober([&] {
        (void)pad.GetStatus();
    });

    {
        std::unique_lock<std::mutex> lock(gateMutex);
        ASSERT_TRUE(gateCv.wait_for(lock, std::chrono::seconds(5), [&] { return probeEntered; }));
    }

    std::atomic<bool> configureDone{false};
    std::thread disabler([&] {
        pad.Configure(false, true);
        configureDone.store(true);
    });

    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    EXPECT_FALSE(configureDone.load());
    EXPECT_TRUE(pad.AreHooksInstalled());

    {
        std::lock_guard<std::mutex> lock(gateMutex);
        allowProbeExit = true;
        gateCv.notify_all();
    }

    prober.join();
    disabler.join();
    EXPECT_TRUE(configureDone.load());
    EXPECT_FALSE(pad.AreHooksInstalled());
}

TEST_F(XInputHooksTest, ConcurrentEvaluateRealTrampolineProbesAndConfigureTogglesCompleteSafely) {
    InjectorRuntime::Dependencies deps;
    deps.vrBridge = bridge;
    auto runtime = std::make_unique<InjectorRuntime>(std::move(deps));
    auto& pad = bridge->GetVirtualGamepad();

    std::atomic<double> fakeNowMs{0.0};
    pad.SetClockForTesting([&] {
        double current = fakeNowMs.load();
        while (!fakeNowMs.compare_exchange_weak(current, current + 2000.0)) {}
        return current + 2000.0;
    });
    pad.Configure(false, true);
    pad.Configure(true, true);
    ASSERT_TRUE(pad.AreHooksInstalled());

    std::atomic<bool> stop{false};
    std::thread prober([&] {
        while (!stop.load()) {
            (void)pad.GetStatus();
        }
    });

    for (int i = 0; i < 25; ++i) {
        pad.Configure(false, true);
        pad.Configure(true, true);
    }
    runtime.reset();
    stop.store(true);
    prober.join();
    EXPECT_FALSE(pad.AreHooksInstalled());
}

TEST_F(XInputHooksTest, WithXInput14LoadableTheHooksGoOnItAndTheLogIsUnchanged) {
    XInputLogCapture log;
    XInputLoaderStub stub;
    stub.loadable = { L"xinput1_4.dll", L"xinput1_3.dll", L"xinput9_1_0.dll" };
    bridge->GetVirtualGamepad().SetLibraryLoaderForTesting(stub.Loader());

    InjectorRuntime::Dependencies deps;
    deps.vrBridge = bridge;
    InjectorRuntime runtime(std::move(deps));

    EXPECT_TRUE(bridge->GetVirtualGamepad().AreHooksInstalled());
    EXPECT_EQ(stub.asked, std::vector<std::wstring>({ L"xinput1_4.dll" }));
    const std::string text = log.Text();
    EXPECT_EQ(text.find("xinput1_3"), std::string::npos) << text;
    EXPECT_EQ(text.find("xinput9_1_0"), std::string::npos) << text;
    EXPECT_EQ(text.find("not available"), std::string::npos) << text;
}

TEST_F(XInputHooksTest, WithoutXInput14TheHooksGoOnXInput13AndTheLogNamesIt) {
    XInputLogCapture log;
    XInputLoaderStub stub;
    stub.loadable = { L"xinput1_3.dll", L"xinput9_1_0.dll" };
    bridge->GetVirtualGamepad().SetLibraryLoaderForTesting(stub.Loader());

    InjectorRuntime::Dependencies deps;
    deps.vrBridge = bridge;
    InjectorRuntime runtime(std::move(deps));

    EXPECT_TRUE(bridge->GetVirtualGamepad().AreHooksInstalled());
    EXPECT_EQ(stub.asked, std::vector<std::wstring>({ L"xinput1_4.dll", L"xinput1_3.dll" }));
    const std::string text = log.Text();
    EXPECT_NE(text.find("xinput1_3.dll"), std::string::npos) << text;
    EXPECT_EQ(text.find("xinput9_1_0"), std::string::npos) << text;
}

TEST_F(XInputHooksTest, WithOnlyXInput910TheHooksGoOnItAndTheLogNamesIt) {
    XInputLogCapture log;
    XInputLoaderStub stub;
    stub.loadable = { L"xinput9_1_0.dll" };
    bridge->GetVirtualGamepad().SetLibraryLoaderForTesting(stub.Loader());

    InjectorRuntime::Dependencies deps;
    deps.vrBridge = bridge;
    InjectorRuntime runtime(std::move(deps));

    EXPECT_TRUE(bridge->GetVirtualGamepad().AreHooksInstalled());
    EXPECT_EQ(stub.asked, std::vector<std::wstring>({ L"xinput1_4.dll", L"xinput1_3.dll", L"xinput9_1_0.dll" }));
    EXPECT_NE(log.Text().find("xinput9_1_0.dll"), std::string::npos);
}

TEST_F(XInputHooksTest, WithNoXInputLibraryLoadableThereIsNoPadTheReasonSaysSoAndTheGameIsUnaffected) {
    XInputLogCapture log;
    XInputLoaderStub stub;
    bridge->GetVirtualGamepad().SetLibraryLoaderForTesting(stub.Loader());

    InjectorRuntime::Dependencies deps;
    deps.vrBridge = bridge;
    InjectorRuntime runtime(std::move(deps));
    bridge->GetVirtualGamepad().Configure(true, true);

    EXPECT_FALSE(bridge->GetVirtualGamepad().AreHooksInstalled());
    EXPECT_EQ(stub.asked, std::vector<std::wstring>({ L"xinput1_4.dll", L"xinput1_3.dll", L"xinput9_1_0.dll" }));
    const auto status = bridge->GetVirtualGamepad().GetStatus();
    EXPECT_FALSE(status.present);
    EXPECT_NE(std::string(status.reason).find("hook"), std::string::npos) << status.reason;
    EXPECT_NE(log.Text().find("not available"), std::string::npos);
    EXPECT_EQ(XInputGetState(99, nullptr), static_cast<DWORD>(ERROR_BAD_ARGUMENTS));
}

TEST_F(XInputHooksTest, WithNoXInputLibraryLoadableTheWarningNamesEveryLibraryThatWasTried) {
    XInputLogCapture log;
    XInputLoaderStub stub;
    bridge->GetVirtualGamepad().SetLibraryLoaderForTesting(stub.Loader());

    InjectorRuntime::Dependencies deps;
    deps.vrBridge = bridge;
    InjectorRuntime runtime(std::move(deps));

    const std::string text = log.Text();
    EXPECT_NE(text.find("not available"), std::string::npos) << text;
    EXPECT_NE(text.find("xinput1_4.dll"), std::string::npos) << text;
    EXPECT_NE(text.find("xinput1_3.dll"), std::string::npos) << text;
    EXPECT_NE(text.find("xinput9_1_0.dll"), std::string::npos) << text;
}
