#pragma once

#ifndef CAB_JOYSTICK_PRE_FRAME_EXTRA_LUA
#define CAB_JOYSTICK_PRE_FRAME_EXTRA_LUA "if StubSteer then StubSteer.tick(16.667) end if StubDrive and StubDrive.tick then StubDrive.tick() end"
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

inline Point DriveHandAt(lua_State* L, double degrees, double forwardDegrees = 0.0) {
    const std::string call = "StubDrive.handAt(" + std::to_string(degrees) + ", " + std::to_string(forwardDegrees) + ")";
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

inline int PedalCalls(lua_State* L) { return static_cast<int>(Number(L, "#StubSteer.pedalCalls")); }

inline int PedalCallsNamed(lua_State* L, const std::string& pedal) {
    return static_cast<int>(Number(L, "(function() local n = 0 for _, call in ipairs(StubSteer.pedalCalls) do "
                                      "if call.pedal == '" + pedal + "' then n = n + 1 end end return n end)()"));
}

inline double LastPedalValue(lua_State* L, const std::string& pedal) {
    return Number(L, "(function() for i = #StubSteer.pedalCalls, 1, -1 do local call = StubSteer.pedalCalls[i] "
                     "if call.pedal == '" + pedal + "' then return call.value end end return 0/0 end)()");
}

inline int PedalCallsWithValue(lua_State* L, double value) {
    return static_cast<int>(Number(L, "(function() local n = 0 for _, call in ipairs(StubSteer.pedalCalls) do "
                                      "if math.abs(call.value - (" + std::to_string(value) + ")) < 1e-6 then n = n + 1 end end return n end)()"));
}

inline void ClearPedalCalls(lua_State* L) { EXPECT_EQ(RunLuauChunk(L, "StubSteer.pedalCalls = {}", "=clearPedalCalls"), 0); }

inline double CruiseState(lua_State* L) { return Number(L, "cab.vehicle.spec_drivable.cruiseControl.state"); }

inline int CruiseCallsByAnyoneButTheGame(lua_State* L) { return static_cast<int>(Number(L, "StubDrive.cruiseCallsByAnyoneButTheGame()")); }

inline int DirectionEvents(lua_State* L, const std::string& shiftType) {
    return static_cast<int>(Number(L, "StubDrive.eventsOfType('" + shiftType + "')"));
}

inline int AllDirectionEvents(lua_State* L) { return static_cast<int>(Number(L, "#StubDrive.directionEvents")); }

inline double SelectedDirection(lua_State* L) { return Number(L, "StubDrive.direction()"); }

inline void SetVehicleSpeed(lua_State* L, double kmh) {
    EXPECT_EQ(RunLuauChunk(L, "StubDrive.setSpeed(" + std::to_string(kmh) + ")", "=setSpeed"), 0);
}

inline double DriveStickAngle(lua_State* L) { return Number(L, "StubSteer.wheelAngle(cab.vehicle)"); }

}
