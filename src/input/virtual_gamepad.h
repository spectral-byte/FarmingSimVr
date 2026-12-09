#pragma once

#include "core/detour.h"
#include "core/in_flight_gate.h"
#include "openxr/openxr_types.h"
#include <windows.h>
#include <xinput.h>
#include <array>
#include <atomic>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <span>

namespace fs25vr {

class OpenXrManager;

class VirtualGamepad {
public:
    explicit VirtualGamepad(std::shared_ptr<OpenXrManager> openXrManager);
    ~VirtualGamepad();

    VirtualGamepad(const VirtualGamepad&) = delete;
    VirtualGamepad& operator=(const VirtualGamepad&) = delete;

    void Configure(bool enabled, bool live);

    static constexpr float kDefaultRumbleScale = 0.5f;
    struct Options {
        enum class DpadStick { Right, Left, Off };
        float rumbleScale = kDefaultRumbleScale;
        DpadStick dpadStick = DpadStick::Right;
        bool indexTrackpadStartBack = false;
    };
    void SetOptions(const Options& options);

    static constexpr uint32_t kInputTrigger = 1u << 0;
    static constexpr uint32_t kInputGrip = 1u << 1;
    static constexpr uint32_t kInputStick = 1u << 2;        // both axes
    static constexpr uint32_t kInputStickClick = 1u << 3;
    static constexpr uint32_t kInputLowerButton = 1u << 4;  // A (right) / X (left)
    static constexpr uint32_t kInputUpperButton = 1u << 5;  // B (right) / Y (left)
    static constexpr uint32_t kInputMenuButton = 1u << 6;   // Start (left hand only)
    static constexpr uint32_t kInputTrackpadPress = 1u << 7;
    void SetInputsInUse(uint32_t hand, uint32_t inputs);

    static std::span<const char* const> Reasons();

    struct Status {
        bool present = false;
        int slot = -1;                      // 0..3 while present
        const char* reason = "off";         // why there is no pad, or "present"
        std::array<bool, 2> gripHeld{};     // per hand: the grip as the pad reads it (LB / RB), with its hysteresis
    };
    Status GetStatus();

    DWORD GetState(DWORD userIndex, XINPUT_STATE* state);
    DWORD GetCapabilities(DWORD userIndex, DWORD flags, XINPUT_CAPABILITIES* capabilities);
    DWORD SetState(DWORD userIndex, XINPUT_VIBRATION* vibration);

    void NoteCompanionPulse(uint32_t hand, double durationMs);

    void SetOwnedByRuntime(bool owned);
    bool AreHooksInstalled() const { return m_detourGetState.IsInstalled(); }

    using RealPadProbe = std::function<bool(DWORD slot)>;
    void SetRealPadProbeForTesting(RealPadProbe probe);

    using LibraryLoader = std::function<HMODULE(const wchar_t* name)>;
    void SetLibraryLoaderForTesting(LibraryLoader loader);

    using ClockMs = std::function<double()>;
    void SetClockForTesting(ClockMs clock);

    using GetStateFn = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);
    using GetCapabilitiesFn = DWORD(WINAPI*)(DWORD, DWORD, XINPUT_CAPABILITIES*);
    using SetStateFn = DWORD(WINAPI*)(DWORD, XINPUT_VIBRATION*);
    static void SetHookOriginalsForTesting(GetStateFn getState, GetCapabilitiesFn getCapabilities, SetStateFn setState);

    static DWORD WINAPI Intercept_XInputGetState(DWORD userIndex, XINPUT_STATE* state);
    static DWORD WINAPI Intercept_XInputGetCapabilities(DWORD userIndex, DWORD flags, XINPUT_CAPABILITIES* capabilities);
    static DWORD WINAPI Intercept_XInputSetState(DWORD userIndex, XINPUT_VIBRATION* vibration);

private:
    static constexpr int kSlotCount = 4;
    static constexpr int kNoSlot = -1;

    static constexpr float kGripPress = 0.6f;
    static constexpr float kGripRelease = 0.4f;

    static constexpr double kRumblePulseMs = 50.0;

    static constexpr float kStickEngage = 0.7f;
    static constexpr float kStickRelease = 0.4f;

    static constexpr double kStickReleasePulseMs = 100.0;

    static constexpr double kSlotRecheckMs = 1000.0;

    enum class Push { None, Up, Down, Left, Right };

    static VirtualGamepad* ForHook(FunctionDetour VirtualGamepad::*detour);

    void OnFrameBegin();
    void RefreshSnapshot();
    void EnsureHooks();
    void PlayRumble();

    // The ones below run with m_mutex held.
    const char* SessionProblemLocked() const;
    bool AllHooksInstalledLocked() const;
    Status Evaluate(std::unique_lock<std::mutex>& lock);
    bool IsPadSlot(std::unique_lock<std::mutex>& lock, DWORD userIndex);
    static bool ProbeRealPad(const RealPadProbe& probe, GetStateFn realGetState, DWORD slot);
    XINPUT_GAMEPAD BuildGamepadLocked();
    void ApplyStickChordLocked(uint32_t hand, const HandState& state, XINPUT_GAMEPAD& pad, bool stickClickSuppressed);
    void ResetStickChordLocked(uint32_t hand);
    void ResetStickChordsLocked();
    bool HoldsChordLocked(uint32_t hand) const;

    void InstallHooks(std::unique_lock<std::mutex>& lock);
    void RollBackHooks(std::unique_lock<std::mutex>& lock);
    void UninstallHooks(std::unique_lock<std::mutex>& lock);

    std::shared_ptr<OpenXrManager> m_openXrManager;
    std::mutex m_mutex;
    std::condition_variable m_hooksCv;
    InFlightCallGate m_trampolineGate;
    bool m_hooksStopping = false;
    bool m_enabled = true;
    bool m_live = true;
    Options m_options;
    bool m_owned = false;
    bool m_hooksFailed = false;      // an install was tried and failed: not tried again until the setting or the owner changes
    bool m_snapshotTaken = false;
    std::array<HandState, 2> m_snapshot{};  // both hands as the last OpenXR frame began; all the poll reads
    double m_nextSlotCheckMs = 0.0;
    int m_slot = kNoSlot;
    const char* m_reason = "off";
    bool m_loggedSlotsFull = false;

    XINPUT_GAMEPAD m_lastGamepad{};
    DWORD m_packetNumber = 0;
    std::array<bool, 2> m_gripDown{};
    std::array<uint32_t, 2> m_inUse{};
    std::array<WORD, 2> m_motorSpeed{};            // per hand: the left motor plays on the left hand, the right on the right
    std::array<double, 2> m_companionPulseUntilMs{}; // per hand, on the pad's clock

    struct StickChord {
        bool clickDown = false;
        Push push = Push::None;
        bool clickPushed = false;
        double pulseUntilMs = 0.0;
    };
    std::array<StickChord, 2> m_chord{};
    ClockMs m_clock;

    double NowMs() const;
    RealPadProbe m_realPadProbe;
    LibraryLoader m_libraryLoader;
    FunctionDetour m_detourGetState;
    FunctionDetour m_detourGetCapabilities;
    FunctionDetour m_detourSetState;
    GetStateFn m_targetGetState = nullptr;
    GetCapabilitiesFn m_targetGetCapabilities = nullptr;
    SetStateFn m_targetSetState = nullptr;
};

}

