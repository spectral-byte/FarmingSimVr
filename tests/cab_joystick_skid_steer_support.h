#pragma once

#include "cab_joystick_test_support.h"
#include <cmath>
#include <string>

namespace cab_joystick_test {

inline void StartSkidSteerMod(lua_State* L, fs25vr::VRBridge& bridge, const std::string& options = "") {
    static const std::string stubs = StubChunk("cylindered_skid_steer");
    StartOptions start;
    start.extraStubs = stubs.c_str();
    ASSERT_NO_FATAL_FAILURE(StartCabControlsMod(L, bridge, "StubCyl.skidSteerCab({ " + options + " })\n", start));
}

inline Point HandTargetSwungAboutX(lua_State* L, double degrees) {
    const Point pivot = PivotOf(L, "stick");
    const Point handle = PivotOf(L, "handTarget");
    const double dy = handle.y - pivot.y;
    const double dz = handle.z - pivot.z;
    const double radius = std::sqrt(dy * dy + dz * dz);
    const double angle = std::atan2(dz, dy) + Rad(degrees);
    return { handle.x, pivot.y + radius * std::cos(angle), pivot.z + radius * std::sin(angle) };
}

inline double HandTargetDistanceFromPivot(lua_State* L) {
    const Point pivot = PivotOf(L, "stick");
    const Point handle = PivotOf(L, "handTarget");
    return std::sqrt((handle.x - pivot.x) * (handle.x - pivot.x) + (handle.y - pivot.y) * (handle.y - pivot.y) +
                     (handle.z - pivot.z) * (handle.z - pivot.z));
}

}
