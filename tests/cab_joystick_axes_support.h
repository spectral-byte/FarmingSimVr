#pragma once

#include "cab_joystick_test_support.h"
#include <cmath>
#include <string>

namespace cab_joystick_test {

constexpr int kArm = 1;
constexpr int kBucket = 2;

inline const std::string& AxesStubs() {
    static const std::string stubs = StubChunk("cylindered_joystick_axes");
    return stubs;
}

inline void StartAxesMod(lua_State* L, fs25vr::VRBridge& bridge, const std::string& scene, bool enabled = true,
                         const char* extraStubs = nullptr) {
    static std::string combined;
    combined = AxesStubs() + "\n" + (extraStubs != nullptr ? extraStubs : "");
    StartOptions options;
    options.enabled = enabled;
    options.extraStubs = combined.c_str();
    ASSERT_NO_FATAL_FAILURE(StartCabControlsMod(L, bridge, scene, options));
}

inline Point SwungAbout(lua_State* L, const std::string& node, double pitchDegrees, double rollDegrees, double reach = kStickReach) {
    const Point pivot = PivotOf(L, node);
    const double x = -std::tan(Rad(rollDegrees));
    const double z = std::tan(Rad(pitchDegrees));
    const double length = std::sqrt(x * x + 1.0 + z * z);
    return { pivot.x + reach * x / length, pivot.y + reach / length, pivot.z + reach * z / length };
}

inline std::string ValuesSentTo(lua_State* L, const std::string& vehicle, int tool) {
    return EvalLua(L, "(function() local out = {} for _, c in ipairs(StubCyl.callsTo(" + vehicle + ", " + std::to_string(tool) +
                      ")) do table.insert(out, string.format('%.3f', c.value)) end return table.concat(out, ' ') end)()");
}

}
