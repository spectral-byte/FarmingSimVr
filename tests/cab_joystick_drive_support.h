#pragma once

#ifndef CAB_JOYSTICK_PRE_FRAME_EXTRA_LUA
#define CAB_JOYSTICK_PRE_FRAME_EXTRA_LUA "if StubSteer then StubSteer.tick(16.667) end"
#endif

#include "cab_joystick_test_support.h"
#include <string>

namespace cab_joystick_test {

inline void StartDriveJoystickMod(lua_State* L, fs25vr::VRBridge& bridge, const std::string& options = "") {
    static const std::string stubs =
        StubChunk("steering_vehicle") + "\n" + StubChunk("cylindered_skid_steer") + "\n" + StubChunk("drive_joystick_vehicle");
    StartOptions start;
    start.extraStubs = stubs.c_str();
    ASSERT_NO_FATAL_FAILURE(StartCabControlsMod(L, bridge, "StubDrive.cab({ " + options + " })\n", start));
}

inline std::string CabControlsDiagnostics(lua_State* L) { return EvalLua(L, "runCommand('vrCabControlsDiagnostics')"); }

inline std::string WheelGrabDiagnostics(lua_State* L) { return EvalLua(L, "runCommand('vrWheelGrabDiagnostics')"); }

inline bool RimWasMeasured(lua_State* L) { return EvalLua(L, "tostring(next(StubSteer.sphereQueries) ~= nil)") == "true"; }

inline Point DriveHandAt(lua_State* L, double degrees) {
    const std::string call = "StubDrive.handAt(" + std::to_string(degrees) + ")";
    return { Number(L, "select(1, " + call + ")"), Number(L, "select(2, " + call + ")"), Number(L, "select(3, " + call + ")") };
}

inline int SteeringCalls(lua_State* L) { return static_cast<int>(Number(L, "#StubSteer.calls")); }

inline double LastSteering(lua_State* L) {
    return Number(L, "StubSteer.calls[#StubSteer.calls] and StubSteer.calls[#StubSteer.calls].value or 0/0");
}

inline void ClearSteeringCalls(lua_State* L) { EXPECT_EQ(RunLuauChunk(L, "StubSteer.calls = {}", "=clearSteeringCalls"), 0); }

inline int SteeringCallsWithValue(lua_State* L, double value) {
    return static_cast<int>(Number(L, "(function() local n = 0 for _, call in ipairs(StubSteer.calls) do "
                                      "if math.abs(call.value - (" + std::to_string(value) + ")) < 1e-6 then n = n + 1 end end return n end)()"));
}

inline double DriveStickAngle(lua_State* L) { return Number(L, "StubSteer.wheelAngle(cab.vehicle)"); }

}
