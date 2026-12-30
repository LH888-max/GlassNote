cmake_minimum_required(VERSION 3.25)

file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION.txt" GN_VERSION_LINE LIMIT_COUNT 1)
string(STRIP "${GN_VERSION_LINE}" GN_VERSION_STR)
if(NOT GN_VERSION_STR MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+$")
    message(FATAL_ERROR "Invalid VERSION.txt value: '${GN_VERSION_STR}' (expected X.Y.Z)")
endif()

project(GlassNote
    VERSION ${GN_VERSION_STR}
    LANGUAGES C CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(GN_OFFSCREEN_TESTS "Run UI tests in WARP offscreen mode" ON)
option(GN_ENABLE_ASAN "Enable MSVC AddressSanitizer for core verification" OFF)
option(GN_BUILD_TESTS "Build automated test targets" ON)

add_library(gn_compile_options INTERFACE)
if(MSVC)
    cmake_path(NATIVE_PATH CMAKE_CURRENT_SOURCE_DIR GN_SRC_NATIVE)
    cmake_path(NATIVE_PATH CMAKE_BINARY_DIR GN_BIN_NATIVE)
    target_compile_options(gn_compile_options INTERFACE
        /W4
        /we4062
        /we4267
        /we4834
        /utf-8
        /permissive-
        /Zc:__cplusplus
        /experimental:deterministic
        "/pathmap:${GN_BIN_NATIVE}=build"
        "/pathmap:${GN_SRC_NATIVE}=GlassNote"
    )
    target_compile_definitions(gn_compile_options INTERFACE
        UNICODE
        _UNICODE
        NOMINMAX
        WIN32_LEAN_AND_MEAN
    )
    if(GN_ENABLE_ASAN)
        target_compile_options(gn_compile_options INTERFACE /fsanitize=address)
    else()
        target_compile_options(gn_compile_options INTERFACE $<$<CONFIG:Release>:/guard:cf /Brepro>)
        target_link_options(gn_compile_options INTERFACE
            $<$<CONFIG:Release>:/GUARD:CF /CETCOMPAT /Brepro /PDBALTPATH:%_PDB%>
        )
    endif()
endif()

# ---------------------------------------------------------------------------
# 1. Headless Pure C++20 Core Layer (src/) — Zero Win32 GUI / D2D / UI deps
# ---------------------------------------------------------------------------
add_library(gn_yyjson STATIC
    src/third_party/yyjson/yyjson.h
    src/third_party/yyjson/yyjson.c
)
target_include_directories(gn_yyjson PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
if(MSVC)
    target_compile_options(gn_yyjson PRIVATE
        /W0
        /utf-8
        /experimental:deterministic
        "/pathmap:${GN_BIN_NATIVE}=build"
        "/pathmap:${GN_SRC_NATIVE}=GlassNote"
    )
    if(GN_ENABLE_ASAN)
        target_compile_options(gn_yyjson PRIVATE /fsanitize=address)
    else()
        target_compile_options(gn_yyjson PRIVATE $<$<CONFIG:Release>:/guard:cf /Brepro>)
    endif()
endif()

add_library(gn_domain STATIC
    src/domain/app_settings.h
    src/domain/app_settings.cpp
    src/domain/clock.h
    src/domain/geometry.h
    src/domain/geometry.cpp
    src/domain/note_model.h
    src/domain/note_model.cpp
    src/domain/note_types.h
    src/domain/note_types.cpp
    src/domain/version_info.h
    src/domain/version_info.cpp
)
target_include_directories(gn_domain PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_definitions(gn_domain PRIVATE GN_VERSION_LITERAL="${PROJECT_VERSION}")
target_link_libraries(gn_domain PRIVATE gn_compile_options)

add_library(gn_storage STATIC
    src/storage/archive_store.h
    src/storage/archive_store.cpp
    src/storage/atomic_json_writer.h
    src/storage/atomic_json_writer.cpp
    src/storage/cached_preferences.h
    src/storage/cached_preferences.cpp
    src/storage/data_paths.h
    src/storage/data_paths.cpp
    src/storage/debounced_saver.h
    src/storage/debounced_saver.cpp
    src/storage/file_ops.h
    src/storage/file_ops.cpp
    src/storage/json_codec.h
    src/storage/json_codec.cpp
    src/storage/note_repository.h
    src/storage/note_repository.cpp
    src/storage/storage_module.h
    src/storage/storage_module.cpp
)
target_include_directories(gn_storage PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(gn_storage PUBLIC gn_domain PRIVATE gn_yyjson gn_compile_options)

add_library(gn_app STATIC
    src/app/app_module.h
    src/app/app_module.cpp
    src/app/dock_state_machine.h
    src/app/dock_state_machine.cpp
    src/app/note_manager.h
    src/app/note_manager.cpp
    src/app/preferences_bus.h
    src/app/preferences_bus.cpp
    src/app/startup_profiler.h
    src/app/startup_profiler.cpp
)
target_include_directories(gn_app PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(gn_app PUBLIC gn_domain gn_storage PRIVATE gn_compile_options)

# ---------------------------------------------------------------------------
# 2. Platform & GPU Liquid Glass Layer (platform/) — Sole Win32/D2D/DComp zone
# ---------------------------------------------------------------------------
if(WIN32)
    add_library(gn_platform STATIC
        platform/win32/platform_module.h
        platform/win32/platform_module.cpp
        platform/win32/win_handle.h
        platform/win32/screen_bounds.h
        platform/win32/screen_bounds.cpp
        platform/win32/system_prefs_observer.h
        platform/win32/system_prefs_observer.cpp
        platform/win32/process_metrics.h
        platform/win32/process_metrics.cpp
        platform/win32/global_hotkey.h
        platform/win32/global_hotkey.cpp
        platform/win32/single_instance_ipc.h
        platform/win32/single_instance_ipc.cpp
        platform/win32/startup_registry.h
        platform/win32/startup_registry.cpp
        platform/win32/tray_icon_host.h
        platform/win32/tray_icon_host.cpp
    )
    target_include_directories(gn_platform PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/platform")
    target_link_libraries(gn_platform PUBLIC gn_domain PRIVATE gn_compile_options user32 gdi32 advapi32 psapi shell32)

    find_program(GN_FXC_EXECUTABLE fxc)
    if(NOT GN_FXC_EXECUTABLE)
        message(FATAL_ERROR "fxc.exe not found in PATH; initialize Windows SDK environment before configuring.")
    endif()

    set(GN_SHADER_SRC "${CMAKE_CURRENT_SOURCE_DIR}/platform/glass_gfx/shaders/liquid_glass.hlsl")
    set(GN_SHADER_OUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
    set(GN_SHADER_VS_HDR "${GN_SHADER_OUT_DIR}/liquid_glass_vs.h")
    set(GN_SHADER_PS_HDR "${GN_SHADER_OUT_DIR}/liquid_glass_ps.h")

    add_custom_command(
        OUTPUT "${GN_SHADER_VS_HDR}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${GN_SHADER_OUT_DIR}"
        COMMAND "${GN_FXC_EXECUTABLE}" /nologo /T vs_4_0 /E VSMain /O3 /Fh "${GN_SHADER_VS_HDR}" /Vn kLiquidGlassVsBytecode "${GN_SHADER_SRC}"
        DEPENDS "${GN_SHADER_SRC}"
        COMMENT "Compiling HLSL vertex shader liquid_glass.hlsl (vs_4_0)"
        VERBATIM
    )
    add_custom_command(
        OUTPUT "${GN_SHADER_PS_HDR}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${GN_SHADER_OUT_DIR}"
        COMMAND "${GN_FXC_EXECUTABLE}" /nologo /T ps_4_0 /E PSMain /O3 /Fh "${GN_SHADER_PS_HDR}" /Vn kLiquidGlassPsBytecode "${GN_SHADER_SRC}"
        DEPENDS "${GN_SHADER_SRC}"
        COMMENT "Compiling HLSL pixel shader liquid_glass.hlsl (ps_4_0)"
        VERBATIM
    )

    add_library(gn_glass_gfx STATIC
        platform/glass_gfx/glass_gfx_module.h
        platform/glass_gfx/glass_gfx_module.cpp
        platform/glass_gfx/glass_types.h
        platform/glass_gfx/glass_types.cpp
        platform/glass_gfx/overlay_draw_list.h
        platform/glass_gfx/overlay_renderer_internal.h
        platform/glass_gfx/overlay_renderer.cpp
        platform/glass_gfx/d2d_device_hub.h
        platform/glass_gfx/d2d_device_hub_internal.h
        platform/glass_gfx/d2d_device_hub.cpp
        platform/glass_gfx/dcomp_effects_internal.h
        platform/glass_gfx/dcomp_effects.cpp
        platform/glass_gfx/dcomp_backdrop_internal.h
        platform/glass_gfx/dcomp_backdrop.cpp
        platform/glass_gfx/text_surface.h
        platform/glass_gfx/rich_edit_host_internal.h
        platform/glass_gfx/rich_edit_host.cpp
        platform/glass_gfx/rich_edit_checklist.cpp
        platform/glass_gfx/rich_edit_checklist_ui.cpp
        platform/glass_gfx/windowless_rich_edit_internal.h
        platform/glass_gfx/windowless_rich_edit.cpp
        platform/glass_gfx/glass_window.h
        platform/glass_gfx/glass_window_internal.h
        platform/glass_gfx/glass_window.cpp
        platform/glass_gfx/glass_window_proc.cpp
        "${GN_SHADER_VS_HDR}"
        "${GN_SHADER_PS_HDR}"
    )
    target_include_directories(gn_glass_gfx
        PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/platform"
        PRIVATE "${GN_SHADER_OUT_DIR}"
    )
    target_link_libraries(gn_glass_gfx
        PUBLIC gn_domain gn_platform
        PRIVATE gn_compile_options d3d11 dxgi d2d1 dwrite dcomp dwmapi dxguid imm32 ole32 runtimeobject user32 gdi32 uuid
    )
endif()

# ---------------------------------------------------------------------------
# 3. Horizontally Isolated UI Layer (ui/)
# ---------------------------------------------------------------------------
add_library(gn_ui_kit STATIC
    ui/kit/theme_tokens.h
    ui/kit/theme_tokens.cpp
    ui/kit/ui_geometry.h
    ui/kit/ui_geometry.cpp
    ui/kit/spring_physics.h
    ui/kit/spring_physics.cpp
    ui/kit/ui_draw_list.h
    ui/kit/vector_icons.h
    ui/kit/vector_icons.cpp
    ui/kit/ui_primitives.h
    ui/kit/ui_primitives.cpp
)
target_include_directories(gn_ui_kit PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/ui")
target_link_libraries(gn_ui_kit PUBLIC gn_domain gn_app PRIVATE gn_compile_options)

add_library(gn_ui_note STATIC
    ui/note/note_module.h
    ui/note/note_module.cpp
    ui/note/note_text_helpers.h
    ui/note/note_text_helpers.cpp
    ui/note/note_chrome_controller.h
    ui/note/note_chrome_controller.cpp
    ui/note/note_chrome_draw.cpp
)
target_include_directories(gn_ui_note PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/ui")
target_link_libraries(gn_ui_note PUBLIC gn_ui_kit PRIVATE gn_compile_options)

add_library(gn_ui_dock STATIC
    ui/dock/dock_module.h
    ui/dock/dock_module.cpp
    ui/dock/dock_capsule_controller.h
    ui/dock/dock_capsule_controller.cpp
)
target_include_directories(gn_ui_dock PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/ui")
target_link_libraries(gn_ui_dock PUBLIC gn_ui_kit PRIVATE gn_compile_options)

add_library(gn_ui_tray STATIC
    ui/tray/tray_module.h
    ui/tray/tray_module.cpp
    ui/tray/tray_menu_controller.h
    ui/tray/tray_menu_controller.cpp
)
target_include_directories(gn_ui_tray PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/ui")
target_link_libraries(gn_ui_tray PUBLIC gn_ui_kit PRIVATE gn_compile_options)

add_library(gn_ui_panels STATIC
    ui/panels/panels_module.h
    ui/panels/panels_module.cpp
    ui/panels/archive_panel_controller.h
    ui/panels/archive_panel_controller.cpp
    ui/panels/archive_panel_draw.cpp
    ui/panels/settings_panel_controller.h
    ui/panels/settings_panel_controller.cpp
    ui/panels/settings_panel_draw.cpp
)
target_include_directories(gn_ui_panels PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/ui")
target_link_libraries(gn_ui_panels PUBLIC gn_ui_kit PRIVATE gn_compile_options)

# Thin Host Executable (gn_shell -> GlassNote.exe)
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/GlassNote.manifest.in"
    "${CMAKE_CURRENT_BINARY_DIR}/GlassNote.manifest"
    @ONLY
)
string(REPLACE "\\" "/" GN_APP_ICON_RC_PATH "${CMAKE_CURRENT_SOURCE_DIR}/assets/GlassNote.ico")
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/GlassNote.rc.in"
    "${CMAKE_CURRENT_BINARY_DIR}/GlassNote.rc"
    @ONLY
)

add_executable(GlassNote WIN32
    ui/shell/glass_style_adapter.h
    ui/shell/glass_style_adapter.cpp
    ui/shell/note_window_host.h
    ui/shell/note_window_host.cpp
    ui/shell/note_window_host_actions.cpp
    ui/shell/panel_window_hosts.h
    ui/shell/panel_window_hosts.cpp
    ui/shell/main.cpp
    "${CMAKE_CURRENT_BINARY_DIR}/GlassNote.rc"
    "${CMAKE_CURRENT_BINARY_DIR}/GlassNote.manifest"
)
if(MSVC)
    target_link_options(GlassNote PRIVATE /ENTRY:mainCRTStartup)
endif()
target_link_libraries(GlassNote PRIVATE
    gn_compile_options
    gn_app
    gn_platform
    gn_glass_gfx
    gn_ui_kit
    gn_ui_note
    gn_ui_dock
    gn_ui_tray
    gn_ui_panels
)

# Native Single-File Windows GUI Installer (GlassNoteSetup.exe, embeds GlassNote.exe + GlassNote.ico)
if(WIN32 AND NOT GN_ENABLE_ASAN)
    set(GN_PAYLOAD_STAGE "${CMAKE_CURRENT_BINARY_DIR}/generated/payload_GlassNote.exe")
    string(REPLACE "\\" "/" GN_PAYLOAD_EXE_RC_PATH "${GN_PAYLOAD_STAGE}")
    configure_file(
        "${CMAKE_CURRENT_SOURCE_DIR}/installer/GlassNoteSetup.rc.in"
        "${CMAKE_CURRENT_BINARY_DIR}/GlassNoteSetup.rc"
        @ONLY
    )
    add_custom_command(
        OUTPUT "${GN_PAYLOAD_STAGE}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/generated"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:GlassNote>" "${GN_PAYLOAD_STAGE}"
        DEPENDS GlassNote
        COMMENT "Staging GlassNote.exe payload for native installer"
        VERBATIM
    )
    set_source_files_properties(
        "${CMAKE_CURRENT_BINARY_DIR}/GlassNoteSetup.rc"
        PROPERTIES OBJECT_DEPENDS "${GN_PAYLOAD_STAGE}"
    )
    add_executable(GlassNoteSetup WIN32
        installer/glassnote_setup.cpp
        installer/installer_ops.cpp
        "${CMAKE_CURRENT_BINARY_DIR}/GlassNoteSetup.rc"
        "${CMAKE_CURRENT_BINARY_DIR}/GlassNote.manifest"
    )
    add_dependencies(GlassNoteSetup GlassNote)
    target_compile_definitions(GlassNoteSetup PRIVATE GN_SETUP_VERSION_W=L"${PROJECT_VERSION}")
    target_link_libraries(GlassNoteSetup PRIVATE
        gn_compile_options
        user32 gdi32 shell32 ole32 uuid advapi32 comctl32
    )
endif()

# ---------------------------------------------------------------------------
# 4. Automated Test Targets (T1 / T2 / T3 — Fast-Link Tier Executables)
# ---------------------------------------------------------------------------
if(GN_BUILD_TESTS)
    enable_testing()

    add_library(gn_catch2 STATIC
        src/third_party/catch2/catch_amalgamated.hpp
        src/third_party/catch2/catch_amalgamated.cpp
    )
    target_include_directories(gn_catch2 PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src/third_party/catch2")
    if(MSVC)
        target_compile_options(gn_catch2 PRIVATE /W0 /utf-8 /EHsc)
        if(GN_ENABLE_ASAN)
            target_compile_options(gn_catch2 PRIVATE /fsanitize=address)
            target_compile_definitions(gn_catch2 PUBLIC CATCH_CONFIG_NO_WINDOWS_SEH)
        endif()
    endif()

    add_library(gn_test_support STATIC
        tests/support/fake_clock.h
        tests/support/fault_file_ops.h
        tests/support/test_sandbox.h
        tests/support/test_sandbox.cpp
    )
    target_include_directories(gn_test_support PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/tests")
    target_link_libraries(gn_test_support PUBLIC gn_domain gn_storage PRIVATE gn_compile_options)

    add_executable(test_smoke
        tests/t1_core/test_smoke.cpp
    )
    target_link_libraries(test_smoke PRIVATE gn_compile_options gn_app gn_test_support)
    add_test(NAME test_smoke COMMAND test_smoke)
    set_tests_properties(test_smoke PROPERTIES LABELS "t1_core;core_domain")

    add_executable(gn_tests_t1_core
        tests/t1_core/test_domain.cpp
        tests/t1_core/test_storage.cpp
        tests/t1_core/test_app.cpp
        tests/t1_core/test_devil_boundaries.cpp
        tests/t1_core/test_platform.cpp
    )
    target_link_libraries(gn_tests_t1_core PRIVATE gn_compile_options gn_app gn_platform gn_test_support gn_catch2)

    add_test(NAME test_domain COMMAND gn_tests_t1_core "[domain]")
    set_tests_properties(test_domain PROPERTIES LABELS "t1_core;core_domain")

    add_test(NAME test_storage COMMAND gn_tests_t1_core "[storage]")
    set_tests_properties(test_storage PROPERTIES LABELS "t1_core;core_storage")

    add_test(NAME test_app COMMAND gn_tests_t1_core "[app]")
    set_tests_properties(test_app PROPERTIES LABELS "t1_core;core_app")

    add_test(NAME test_devil_boundaries COMMAND gn_tests_t1_core "[devil]")
    set_tests_properties(test_devil_boundaries PROPERTIES LABELS "t1_core;core_devil")

    add_test(NAME test_platform COMMAND gn_tests_t1_core "[platform]")
    set_tests_properties(test_platform PROPERTIES LABELS "t1_core;platform")

    if(WIN32)
        add_executable(gn_tests_t2_ui
            ui/shell/glass_style_adapter.h
            ui/shell/glass_style_adapter.cpp
            tests/t2_ui/test_glass_gfx.cpp
            tests/t2_ui/test_ui_kit.cpp
            tests/t2_ui/test_ui_note.cpp
            tests/t2_ui/test_ui_dock.cpp
            tests/t2_ui/test_ui_tray.cpp
            tests/t2_ui/test_ui_panels.cpp
        )
        target_link_libraries(gn_tests_t2_ui PRIVATE
            gn_compile_options
            gn_app
            gn_platform
            gn_glass_gfx
            gn_ui_kit
            gn_ui_note
            gn_ui_dock
            gn_ui_tray
            gn_ui_panels
            gn_test_support
            gn_catch2
        )

        add_test(NAME test_glass_gfx COMMAND gn_tests_t2_ui "[glass_gfx]")
        set_tests_properties(test_glass_gfx PROPERTIES LABELS "t2_ui;glass_gfx")

        add_test(NAME test_ui_kit COMMAND gn_tests_t2_ui "[ui_kit]")
        set_tests_properties(test_ui_kit PROPERTIES LABELS "t2_ui;ui_kit")

        add_test(NAME test_ui_note COMMAND gn_tests_t2_ui "[ui_note]")
        set_tests_properties(test_ui_note PROPERTIES LABELS "t2_ui;ui_note")

        add_test(NAME test_ui_dock COMMAND gn_tests_t2_ui "[ui_dock]")
        set_tests_properties(test_ui_dock PROPERTIES LABELS "t2_ui;ui_dock")

        add_test(NAME test_ui_tray COMMAND gn_tests_t2_ui "[ui_tray]")
        set_tests_properties(test_ui_tray PROPERTIES LABELS "t2_ui;ui_tray")

        add_test(NAME test_ui_panels COMMAND gn_tests_t2_ui "[ui_panels]")
        set_tests_properties(test_ui_panels PROPERTIES LABELS "t2_ui;ui_panels")

        if(NOT GN_ENABLE_ASAN)
            add_executable(gn_tests_t3_perf
                ui/shell/glass_style_adapter.h
                ui/shell/glass_style_adapter.cpp
                tests/t3_perf/test_perf_budgets.cpp
            )
            add_dependencies(gn_tests_t3_perf GlassNote)
            target_link_libraries(gn_tests_t3_perf PRIVATE
                gn_compile_options
                gn_app
                gn_platform
                gn_glass_gfx
                gn_ui_kit
                gn_ui_note
                gn_test_support
                gn_catch2
            )

            add_test(NAME test_perf_cold_start COMMAND gn_tests_t3_perf "[cold_start]")
            set_tests_properties(test_perf_cold_start PROPERTIES
                LABELS "t3_perf;shell"
                RESOURCE_LOCK desktop_window
                RUN_SERIAL TRUE
                TIMEOUT 60
                ENVIRONMENT "GN_TEST_APP_EXE=$<TARGET_FILE:GlassNote>"
            )

            add_test(NAME test_perf_frame_time COMMAND gn_tests_t3_perf "[frame_time]")
            set_tests_properties(test_perf_frame_time PROPERTIES
                LABELS "t3_perf;shell"
                RESOURCE_LOCK desktop_window
                RUN_SERIAL TRUE
                TIMEOUT 60
            )

            add_test(NAME test_perf_zero_leak COMMAND gn_tests_t3_perf "[zero_leak]")
            set_tests_properties(test_perf_zero_leak PROPERTIES
                LABELS "t3_perf;shell"
                RESOURCE_LOCK desktop_window
                TIMEOUT 60
            )

            add_test(NAME test_perf_ten_windows COMMAND gn_tests_t3_perf "[ten_windows]")
            set_tests_properties(test_perf_ten_windows PROPERTIES
                LABELS "t3_perf;shell"
                RESOURCE_LOCK desktop_window
                TIMEOUT 60
            )

            add_test(NAME test_perf_live_blur COMMAND gn_tests_t3_perf "[live_blur]")
            set_tests_properties(test_perf_live_blur PROPERTIES
                LABELS "t3_perf;shell"
                RESOURCE_LOCK desktop_window
                TIMEOUT 60
            )
        endif()
    endif()
endif()

# ---------------------------------------------------------------------------
# 5. Build-time Architecture, Isolation & Hygiene Guards
# ---------------------------------------------------------------------------
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/arch_guards.cmake")
