#pragma once

#include <cstdint>

namespace fs25vr {

enum class OpenXrState : std::uint8_t {
    Uninitialized,
    PassThrough,
    Active
};

struct VrState {
    OpenXrState lifecycle = OpenXrState::Uninitialized;
    std::int32_t sessionState = 0;
};

void PublishVrLifecycle(OpenXrState lifecycle);

void PublishVrSessionState(std::int32_t sessionState);

VrState PublishedVrState();

const char* VrLifecycleName(OpenXrState lifecycle);

const char* VrSessionStateName(std::int32_t sessionState);

}
