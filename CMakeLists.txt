cmake_minimum_required(VERSION 3.20)
set(CMAKE_POLICY_VERSION_MINIMUM 3.5 CACHE STRING "" FORCE)
project(FarmingSimVr LANGUAGES C CXX RC)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
    add_compile_options(/W4 /utf-8 /permissive-)
endif()

if(MSVC)
    set(CMAKE_CXX_FLAGS_RELWITHDEBINFO "/Zi /O2 /Ob2 /DNDEBUG" CACHE STRING "RelWithDebInfo C++ flags (full inlining)" FORCE)
    set(CMAKE_C_FLAGS_RELWITHDEBINFO "/Zi /O2 /Ob2 /DNDEBUG" CACHE STRING "RelWithDebInfo C flags (full inlining)" FORCE)
endif()

set(FS25VR_DEP_COMPILER_LAUNCHER "" CACHE STRING "Compiler launcher for third-party dependencies")

if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

include(FetchContent)

set(DYNAMIC_LOADER OFF CACHE BOOL "Build static OpenXR loader" FORCE)
set(BUILD_TESTS OFF CACHE BOOL "Do not build OpenXR tests" FORCE)

if(MSVC)
    set(CMAKE_CXX_FLAGS_RELWITHDEBINFO "/Z7 /O2 /Ob2 /DNDEBUG")
    set(CMAKE_C_FLAGS_RELWITHDEBINFO "/Z7 /O2 /Ob2 /DNDEBUG")
endif()
if(FS25VR_DEP_COMPILER_LAUNCHER)
    set(CMAKE_C_COMPILER_LAUNCHER "${FS25VR_DEP_COMPILER_LAUNCHER}")
    set(CMAKE_CXX_COMPILER_LAUNCHER "${FS25VR_DEP_COMPILER_LAUNCHER}")
endif()

FetchContent_Declare(
    OpenXR
    GIT_REPOSITORY https://github.com/KhronosGroup/OpenXR-SDK.git
    GIT_TAG f2448a8797c85814aa892efc1ab8707900fbcc78 # release-1.1.63
)
FetchContent_MakeAvailable(OpenXR)
set_property(DIRECTORY "${openxr_SOURCE_DIR}" PROPERTY EXCLUDE_FROM_ALL TRUE)
if(MSVC)
    set_target_properties(openxr_loader PROPERTIES
        MSVC_RUNTIME_LIBRARY "${CMAKE_MSVC_RUNTIME_LIBRARY}")
endif()

FetchContent_Declare(
    googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG b514bdc898e2951020cbdca1304b75f5950d1f59 # v1.15.2
)
set(gtest_force_shared_crt OFF CACHE BOOL "" FORCE)
set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)
set_property(DIRECTORY "${googletest_SOURCE_DIR}" PROPERTY EXCLUDE_FROM_ALL TRUE)

set(LUAU_BUILD_CLI OFF CACHE BOOL "Do not build Luau CLI" FORCE)
set(LUAU_BUILD_TESTS OFF CACHE BOOL "Do not build Luau tests" FORCE)
set(FS25VR_LUAU_TAG 0.662)
FetchContent_Declare(
    luau
    GIT_REPOSITORY https://github.com/luau-lang/luau.git
    GIT_TAG c2e72666d9925b4d76d1e6689b176b770e52998c # 0.662 (FS25VR_LUAU_TAG)
)
FetchContent_MakeAvailable(luau)
set_property(DIRECTORY "${luau_SOURCE_DIR}" PROPERTY EXCLUDE_FROM_ALL TRUE)

FetchContent_Declare(
    minhook
    GIT_REPOSITORY https://github.com/TsudaKageyu/minhook.git
    GIT_TAG c3fcafdc10146beb5919319d0683e44e3c30d537 # v1.3.4
)
FetchContent_MakeAvailable(minhook)
set_property(DIRECTORY "${minhook_SOURCE_DIR}" PROPERTY EXCLUDE_FROM_ALL TRUE)

if(MSVC)
    set(CMAKE_CXX_FLAGS_RELWITHDEBINFO "/Zi /DNDEBUG")
    set(CMAKE_C_FLAGS_RELWITHDEBINFO "/Zi /DNDEBUG")
endif()
if(FS25VR_DEP_COMPILER_LAUNCHER)
    unset(CMAKE_C_COMPILER_LAUNCHER)
    unset(CMAKE_CXX_COMPILER_LAUNCHER)
endif()

enable_testing()

set(CORE_SOURCES
    src/core/logger.cpp
    src/core/logger.h
    src/core/crash_reporter.cpp
    src/core/crash_reporter.h
    src/core/vr_state.cpp
    src/core/vr_state.h
    src/core/thread_trace.cpp
    src/core/thread_trace.h
    src/core/perf_trace.cpp
    src/core/perf_trace.h
    src/core/math_utils.h
    src/core/raii_utils.h
    src/core/hresult_text.h
    src/core/camera_records.cpp
    src/core/camera_records.h
    src/core/detour.cpp
    src/core/detour.h
    src/core/injector_runtime.cpp
    src/core/injector_runtime.h
    src/core/companion_settings.cpp
    src/core/companion_settings.h
    src/core/texture_snapshot.cpp
    src/core/texture_snapshot.h
    src/core/dll_lifecycle.cpp
    src/core/dll_lifecycle.h
    src/core/injector_startup.cpp
    src/core/injector_startup.h
    src/input/virtual_gamepad.cpp
    src/input/virtual_gamepad.h
    src/luau/vr_bridge.cpp
    src/luau/vr_bridge.h
    src/luau/luau_interceptor.cpp
    src/luau/luau_interceptor.h
    src/openxr/openxr_dispatch.h
    src/openxr/d3d12_eye_copy.h
    src/openxr/d3d12_eye_copy.cpp
    src/openxr/menu_quad.h
    src/openxr/menu_quad.cpp
    src/openxr/openxr_cursor_overlay.h
    src/openxr/openxr_cursor_overlay.cpp
    src/openxr/openxr_input.h
    src/openxr/openxr_input.cpp
    src/openxr/openxr_manager.cpp
    src/openxr/openxr_manager.h
    src/openxr/openxr_types.h
    src/proxy/system_dxgi.h
    src/proxy/system_dxgi.cpp
    src/proxy/system_version.cpp
    src/proxy/version_exports.h
    src/proxy/dxgi_export_hooks.h
    src/proxy/dxgi_export_hooks.cpp
    src/proxy/desktop_cursor_port.h
    src/proxy/desktop_cursor_port.cpp
    src/proxy/mirror_window_controller.h
    src/proxy/mirror_window_controller.cpp
    src/proxy/present_plan.cpp
    src/proxy/present_plan.h
    src/proxy/dxgi_proxy.cpp
    src/proxy/dxgi_proxy.h
    src/ngx/ngx_defs.h
    src/ngx/virtual_ngx_handle.h
    src/ngx/ngx_interceptor.h
    src/ngx/ngx_interceptor.cpp
    src/ngx/mv_pass.h
    src/ngx/mv_pass.cpp
    src/ngx/upscaler_mv_helper.h
    src/ngx/upscaler_mv_helper.cpp
    src/ngx/mv_reprojection.h
    src/ngx/mv_reprojection.cpp
    src/ngx/near_estimator.h
    src/ngx/near_estimator.cpp
    src/fidelityfx/ffx_defs.h
    src/fidelityfx/ffx_mv_conventions.h
    src/fidelityfx/fidelityfx_interceptor.h
    src/fidelityfx/fidelityfx_interceptor.cpp
)

add_library(fs25_vr_core STATIC ${CORE_SOURCES})

target_include_directories(fs25_vr_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(fs25_vr_core PUBLIC
    openxr_loader
    minhook
    Luau.VM
    d3d12.lib
    comctl32.lib
)

target_compile_definitions(fs25_vr_core PUBLIC
    XR_USE_GRAPHICS_API_D3D12
    NOMINMAX
    WIN32_LEAN_AND_MEAN
)

set(FS25VR_MODDESC "${CMAKE_CURRENT_SOURCE_DIR}/mods/FS25_VRCompanion/modDesc.xml")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${FS25VR_MODDESC}")
file(READ "${FS25VR_MODDESC}" FS25VR_MODDESC_TEXT)
if(NOT FS25VR_MODDESC_TEXT MATCHES "<version>([0-9]+(\\.[0-9]+)*)</version>")
    message(FATAL_ERROR "No numeric <version> found in ${FS25VR_MODDESC}")
endif()
set(FS25VR_VERSION "${CMAKE_MATCH_1}")
string(REPLACE "." ";" FS25VR_VERSION_PARTS "${FS25VR_VERSION}.0.0.0")
list(SUBLIST FS25VR_VERSION_PARTS 0 4 FS25VR_VERSION_PARTS)
string(REPLACE ";" "," FS25VR_VERSION_COMMA "${FS25VR_VERSION_PARTS}")
configure_file(src/injector.rc.in "${CMAKE_CURRENT_BINARY_DIR}/injector.rc" @ONLY)
target_compile_definitions(fs25_vr_core PUBLIC FS25VR_VERSION="${FS25VR_VERSION}")

add_library(injector SHARED
    src/dllmain.cpp
    src/proxy/version_exports.cpp
    src/proxy/version_exports.def
    "${CMAKE_CURRENT_BINARY_DIR}/injector.rc"
)
set_target_properties(injector PROPERTIES OUTPUT_NAME version)

target_link_libraries(injector PRIVATE fs25_vr_core)

add_library(fake_nvngx SHARED tests/fake_nvngx.cpp)
set_target_properties(fake_nvngx PROPERTIES OUTPUT_NAME nvngx)

add_executable(stack_overflow_probe tests/stack_overflow_probe.cpp)

add_executable(fs25_vr_tests
    tests/test_dll_lifecycle.cpp
    tests/test_math_utils.cpp
    tests/test_camera_records.cpp
    tests/test_mv_reprojection.cpp
    tests/test_near_estimator.cpp
    tests/test_logger.cpp
    tests/test_thread_trace.cpp
    tests/test_perf_trace.cpp
    tests/test_openxr_cursor_overlay.cpp
    tests/test_openxr_manager.cpp
    tests/test_fov_coverage.cpp
    tests/test_fov_overscan.cpp
    tests/test_menu_distance.cpp
    tests/test_menu_quad.cpp
    tests/test_texture_snapshot.cpp
    tests/test_openxr_eye_copy_d3d12.cpp
    tests/test_openxr_motion_controllers.cpp
    tests/test_interaction_profiles.cpp
    tests/test_mirror_window_controller.cpp
    tests/test_dxgi_proxy.cpp
    tests/test_present_plan.cpp
    tests/test_d3d11on12_unwrap.cpp
    tests/test_dxgi_export_hooks.cpp
    tests/test_injector_binary.cpp
    tests/test_process_isolation.cpp
    tests/test_detour.cpp
    tests/test_vr_bridge.cpp
    tests/test_vr_bridge_collector.cpp
    tests/test_vr_bridge_per_frame_allocation.cpp
    tests/test_vr_bridge_upscaler_status.cpp
    tests/test_luau_interceptor.cpp
    tests/test_companion_mod.cpp
    tests/test_subsystem_registry.cpp
    tests/test_subsystem_settings.cpp
    tests/test_companion_mod_stubs.cpp
    tests/test_companion_mod_globals.cpp
    tests/test_injector_version_warning.cpp
    tests/test_hud_load_alert.cpp
    tests/test_notification_texts.cpp
    tests/test_hud_reset.cpp
    tests/test_motion_controllers.cpp
    tests/test_pointer_ray.cpp
    tests/test_virtual_hands.cpp
    tests/test_pointer_handover.cpp
    tests/test_haptics.cpp
    tests/test_virtual_gamepad.cpp
    tests/test_virtual_gamepad_rumble.cpp
    tests/test_xinput_hooks.cpp
    tests/test_interactive_control_auto_on.cpp
    tests/test_menu_pointer_panel.cpp
    tests/test_menu_pointer.cpp
    tests/test_pointer_hand_switch.cpp
    tests/test_virtual_gamepad_buttons.cpp
    tests/test_menu_scroll_back.cpp
    tests/test_wheel_grab_steering_wrap.cpp
    tests/test_wheel_grab_shared_steering.cpp
    tests/test_wheel_grab.cpp
    tests/test_wheel_grab_pinned_hand.cpp
    tests/test_wheel_grab_vehicles.cpp
    tests/test_wheel_grab_pointer.cpp
    tests/test_wheel_grab_ending.cpp
    tests/test_wheel_grab_two_hands.cpp
    tests/test_wheel_grab_gain.cpp
    tests/test_wheel_grab_rim.cpp
    tests/test_wheel_grab_gain_pull_away.cpp
    tests/test_grab_module.cpp
    tests/test_cab_joystick_input.cpp
    tests/test_cab_joystick_game_changes.cpp
    tests/test_cab_joystick_hands_win.cpp
    tests/test_cab_joystick_diagnostics.cpp
    tests/test_cab_joystick_settings.cpp
    tests/test_cab_joystick_availability.cpp
    tests/test_cab_joystick_discovery.cpp
    tests/test_cab_joystick_grab.cpp
    tests/test_cab_joystick_ending.cpp
    tests/test_cab_joystick_ending_axes.cpp
    tests/test_cab_joystick_axes.cpp
    tests/test_cab_joystick_tilt_settings.cpp
    tests/test_cab_joystick_pinned_hand.cpp
    tests/test_cab_joystick_pointer.cpp
    tests/test_cab_joystick_haptics.cpp
    tests/test_cab_joystick_two_hands.cpp
    tests/test_cab_joystick_allocations.cpp
    tests/test_cab_joystick_skid_steer.cpp
    tests/test_cab_joystick_drive.cpp
    tests/test_cab_joystick_drive_steering.cpp
    tests/test_cab_joystick_drive_holding.cpp
    tests/test_cab_joystick_drive_pedals.cpp
    tests/test_cab_joystick_full_deflection.cpp
    tests/test_cab_joystick_loader_dashboard.cpp
    tests/test_cab_joystick_drive_reverse.cpp
    tests/test_cab_joystick_unmatched_sticks.cpp
    tests/test_virtual_gamepad_menu_use.cpp
    tests/test_virtual_gamepad_cab_use.cpp
    tests/test_virtual_gamepad_default_bindings.cpp
    tests/test_virtual_ngx_handle.cpp
    tests/test_dlss_evaluation.cpp
    tests/test_ngx_interceptor.cpp
    tests/test_fidelityfx_interceptor.cpp
    tests/test_hand_tools_lance.cpp
    tests/test_hand_tools_trigger.cpp
    tests/test_hand_tools_look_ray.cpp
    tests/test_hand_tools_flashlight.cpp
    tests/luau_test_runner.cpp
    tests/test_luau_suites.cpp
    tests/test_hand_tools_left_hand.cpp
    tests/test_hand_tools_chainsaw.cpp
    tests/test_hand_tools_haptics.cpp
    tests/test_hand_tools_wrist_roll.cpp
    tests/test_hand_tools_offset_tuning.cpp
    tests/test_hand_tool_offset_persistence.cpp
    tests/test_hand_tools_describe_unsupported.cpp
    tests/test_hand_tools_spray_can.cpp
    tests/test_hand_tools_spray_can_feedback.cpp
    tests/test_hand_tools_draw.cpp
    tests/test_hand_tools_horse_brush.cpp
    tests/test_hand_tools_fishing_rod.cpp
    tests/test_hand_tools_fishing_rod_haptics.cpp
    tests/test_hand_tools_fishing_rod_diagnostics.cpp
    tests/test_dialog_diagnostics.cpp
    tests/test_stereo_dialogs.cpp
    tests/test_fish_catch_auto_answer.cpp
    tests/test_settings_subsystems.cpp
    tests/test_object_grab_aim.cpp
    tests/test_object_grab_carry.cpp
    tests/test_object_grab_diagnostics.cpp
    tests/test_object_grab_feedback.cpp
    tests/test_object_grab_game_actions.cpp
    tests/test_object_grab_grip.cpp
    tests/test_object_grab_off_hand.cpp
    tests/test_object_grab_snap.cpp
    tests/test_object_grab_throw.cpp
    tests/test_object_grab_wraps.cpp
    tests/test_animated_objects.cpp
    tests/test_animated_objects_haptics.cpp
    tests/test_animated_objects_nearer.cpp
    tests/test_animated_objects_pointer.cpp
    tests/test_animated_objects_wraps.cpp
    tests/test_hover_label.cpp
    tests/test_hover_label_setting.cpp
    tests/test_hover_label_object_grab.cpp
    tests/test_hover_label_coupling.cpp
    tests/test_hover_label_click_point.cpp
    tests/test_manual_attach_shared_cone.cpp
    tests/test_manual_attach_hitch.cpp
    tests/test_manual_attach_reach.cpp
    tests/test_manual_attach_pointer.cpp
    tests/test_manual_attach_wraps.cpp
    tests/test_manual_attach_pto_hoses.cpp
    tests/test_manual_attach_prompts.cpp
    tests/test_crash_reporter.cpp
    tests/test_crash_dump_consistency.cpp
)

target_link_libraries(fs25_vr_tests PRIVATE
    fs25_vr_core
    GTest::gtest_main
    Luau.Compiler
    dxgi.lib
    xinput.lib
)

add_dependencies(fs25_vr_tests injector)

target_compile_definitions(fs25_vr_tests PRIVATE
    XR_USE_PLATFORM_WIN32
    PROJECT_ROOT_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
    FAKE_NVNGX_PATH="$<TARGET_FILE:fake_nvngx>"
    INJECTOR_DLL_PATH="$<TARGET_FILE:injector>"
    STACK_OVERFLOW_PROBE_PATH="$<TARGET_FILE:stack_overflow_probe>"
    FS25VR_LUAU_TAG="${FS25VR_LUAU_TAG}"
)
add_dependencies(fs25_vr_tests fake_nvngx stack_overflow_probe)

target_precompile_headers(fs25_vr_tests PRIVATE
    <windows.h>
    <d3d12.h>
    <dxgi1_6.h>
    <wrl/client.h>
    <openxr/openxr.h>
    <openxr/openxr_platform.h>
    <gtest/gtest.h>
    <algorithm>
    <array>
    <atomic>
    <chrono>
    <cmath>
    <cstdint>
    <cstring>
    <filesystem>
    <fstream>
    <functional>
    <iterator>
    <memory>
    <mutex>
    <optional>
    <regex>
    <sstream>
    <string>
    <string_view>
    <thread>
    <vector>
    <lua.h>
    <lualib.h>
    <luacode.h>
    "tests/luau_test_runner.h"
    "tests/companion_mod_stubs.h"
)

if(MSVC)
    foreach(target fs25_vr_core injector fake_nvngx stack_overflow_probe)
        target_compile_options(${target} PRIVATE $<$<CONFIG:RelWithDebInfo>:/O2 /Ob2>)
    endforeach()
    target_compile_options(fs25_vr_tests PRIVATE $<$<CONFIG:RelWithDebInfo>:/O1>)
endif()

option(FS25VR_WARNINGS_AS_ERRORS "Treat compiler warnings in the project's own code as errors" OFF)
if(FS25VR_WARNINGS_AS_ERRORS AND MSVC)
    foreach(target fs25_vr_core injector fs25_vr_tests fake_nvngx stack_overflow_probe)
        target_compile_options(${target} PRIVATE /WX)
    endforeach()
endif()

include(GoogleTest)
gtest_discover_tests(fs25_vr_tests DISCOVERY_TIMEOUT 30)

add_custom_target(run_luau_tests
    COMMAND fs25_vr_tests --gtest_filter=LuauTestSuiteTest.*
    DEPENDS fs25_vr_tests
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    COMMENT "Running standalone Luau test suites via GoogleTest runner"
)
