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

}
