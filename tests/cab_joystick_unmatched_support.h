#pragma once

#include "cab_joystick_test_support.h"
#include <string>

namespace cab_joystick_test {

constexpr int kMainArm = 1;
constexpr int kHead = 2;

inline void StartUnmatchedSticksMod(lua_State* L, fs25vr::VRBridge& bridge, const std::string& scene) {
    static const std::string stubs = StubChunk("cylindered_unmatched_sticks");
    StartOptions start;
    start.extraStubs = stubs.c_str();
    ASSERT_NO_FATAL_FAILURE(StartCabControlsMod(L, bridge, scene, start));
}

inline double DrawnWith(lua_State* L, const std::string& dashboard, int tool, double smoothedMove) {
    return wheel_grab_test::Number(L, "(function() cab.vehicle.spec_cylindered.movingTools[" + std::to_string(tool) + "].smoothedMove = " +
                                          std::to_string(smoothedMove) + "; return (" + dashboard + ".valueType:getValue(" + dashboard +
                                          ")) end)()");
}

}
