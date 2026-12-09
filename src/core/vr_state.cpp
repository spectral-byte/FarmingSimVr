#include "core/vr_state.h"

#include <atomic>

namespace fs25vr {

namespace {

constexpr std::uint32_t kLifecycleMask = 0xFF;
constexpr std::uint32_t kSessionMask = 0xFF00;
constexpr int kSessionShift = 8;

std::atomic<std::uint32_t> g_published{0};
static_assert(std::atomic<std::uint32_t>::is_always_lock_free, "The crash path reads the published VR state without a lock.");

void Replace(std::uint32_t keepMask, std::uint32_t bits) {
    std::uint32_t current = g_published.load(std::memory_order_relaxed);
    while (!g_published.compare_exchange_weak(current, (current & keepMask) | bits, std::memory_order_relaxed)) {
    }
}

}

void PublishVrLifecycle(OpenXrState lifecycle) {
    Replace(kSessionMask, static_cast<std::uint32_t>(lifecycle));
}

void PublishVrSessionState(std::int32_t sessionState) {
    Replace(kLifecycleMask, (static_cast<std::uint32_t>(sessionState) << kSessionShift) & kSessionMask);
}

VrState PublishedVrState() {
    const std::uint32_t packed = g_published.load(std::memory_order_relaxed);
    return {static_cast<OpenXrState>(packed & kLifecycleMask), static_cast<std::int32_t>((packed & kSessionMask) >> kSessionShift)};
}

const char* VrLifecycleName(OpenXrState lifecycle) {
    switch (lifecycle) {
        case OpenXrState::Uninitialized: return "Uninitialized";
        case OpenXrState::PassThrough: return "PassThrough";
        case OpenXrState::Active: return "Active";
    }
    return "Unrecognized";
}

const char* VrSessionStateName(std::int32_t sessionState) {
    switch (sessionState) {
        case 0: return "Unknown";
        case 1: return "Idle";
        case 2: return "Ready";
        case 3: return "Synchronized";
        case 4: return "Visible";
        case 5: return "Focused";
        case 6: return "Stopping";
        case 7: return "LossPending";
        case 8: return "Exiting";
    }
    return "Unrecognized";
}

}
