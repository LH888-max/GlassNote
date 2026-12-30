# --- GlassNote Build-time Architecture, Isolation & Hygiene Guards ---
# Enforces AGENTS.md §1 at configure time so violations fail fast before compiling.

function(gn_collect_deps target out_var visited_var)
    set(visited "${${visited_var}}")
    list(FIND visited "${target}" seen_idx)
    if(NOT seen_idx EQUAL -1)
        return()
    endif()
    list(APPEND visited "${target}")
    set(collected "${${out_var}}")
    if(TARGET "${target}")
        get_target_property(direct_libs "${target}" LINK_LIBRARIES)
        get_target_property(iface_libs "${target}" INTERFACE_LINK_LIBRARIES)
        set(all_libs)
        if(direct_libs)
            list(APPEND all_libs ${direct_libs})
        endif()
        if(iface_libs)
            list(APPEND all_libs ${iface_libs})
        endif()
        foreach(item IN LISTS all_libs)
            string(REGEX REPLACE "^\\$<LINK_ONLY:(.+)>$" "\\1" clean_item "${item}")
            if(clean_item MATCHES "^\\$<")
                continue()
            endif()
            list(APPEND collected "${clean_item}")
            if(TARGET "${clean_item}" AND clean_item MATCHES "^gn_")
                gn_collect_deps("${clean_item}" collected visited)
            endif()
        endforeach()
    endif()
    list(REMOVE_DUPLICATES collected)
    set(${out_var} "${collected}" PARENT_SCOPE)
    set(${visited_var} "${visited}" PARENT_SCOPE)
endfunction()

function(gn_assert_no_forbidden_deps target)
    cmake_parse_arguments(ARG "" "" "FORBIDDEN" ${ARGN})
    set(deps)
    set(visited)
    gn_collect_deps("${target}" deps visited)
    foreach(bad IN LISTS ARG_FORBIDDEN)
        list(FIND deps "${bad}" found_idx)
        if(NOT found_idx EQUAL -1)
            message(FATAL_ERROR
"Architecture boundary violation: target '${target}' transitively links forbidden dependency '${bad}'.
  Next action: remove '${bad}' from '${target}' and route cross-module interactions through gn_app/gn_ui_kit or gn_shell.")
        endif()
    endforeach()
endfunction()

function(gn_assert_guard_selftest NAME REGEX FIXTURE)
    if(NOT EXISTS "${FIXTURE}")
        message(FATAL_ERROR "Guard self-test fixture missing for '${NAME}': ${FIXTURE}")
    endif()
    file(READ "${FIXTURE}" self_content)
    string(REGEX MATCH "${REGEX}" self_hit "${self_content}")
    if(self_hit STREQUAL "")
        message(FATAL_ERROR
"Guard self-test FAILED for '${NAME}': regex does not match fixture ${FIXTURE}.
  Next action: widen the regex so the guard cannot silently pass 0 forever.")
    endif()
    message(STATUS "Guard self-test OK: ${NAME}")
endfunction()

function(gn_assert_zero_matches NAME REGEX HINT)
    cmake_parse_arguments(ARG "" "" "FILES" ${ARGN})
    set(offenders)
    foreach(f IN LISTS ARG_FILES)
        file(READ "${f}" content)
        string(REGEX MATCHALL "${REGEX}" hits "${content}")
        list(LENGTH hits hit_count)
        if(hit_count GREATER 0)
            file(RELATIVE_PATH rel "${CMAKE_CURRENT_SOURCE_DIR}" "${f}")
            list(APPEND offenders "${rel}(${hit_count})")
        endif()
    endforeach()
    if(offenders)
        message(FATAL_ERROR
"Architecture/Hygiene guard '${NAME}' violated: ${offenders}
  Next action: ${HINT}")
    endif()
    message(STATUS "Guard OK: ${NAME} = 0")
endfunction()

set(GN_SELFTEST_DIR "${CMAKE_CURRENT_SOURCE_DIR}/cmake/guard_selftest")

# 1. A5 Vertical Link Isolation (Core layer must never link platform/gfx/ui)
set(GN_UI_FEATURE_MODULES gn_ui_note gn_ui_dock gn_ui_tray gn_ui_panels)
set(GN_NON_CORE_DEPS gn_platform gn_glass_gfx gn_ui_kit ${GN_UI_FEATURE_MODULES})

gn_assert_no_forbidden_deps(gn_domain  FORBIDDEN gn_storage gn_app ${GN_NON_CORE_DEPS})
gn_assert_no_forbidden_deps(gn_storage FORBIDDEN gn_app ${GN_NON_CORE_DEPS})
gn_assert_no_forbidden_deps(gn_app     FORBIDDEN ${GN_NON_CORE_DEPS})

# 2. A6 Horizontal Link Isolation (UI feature modules must never link each other)
gn_assert_no_forbidden_deps(gn_ui_kit FORBIDDEN ${GN_UI_FEATURE_MODULES})
foreach(ui_mod IN LISTS GN_UI_FEATURE_MODULES)
    set(siblings ${GN_UI_FEATURE_MODULES})
    list(REMOVE_ITEM siblings "${ui_mod}")
    gn_assert_no_forbidden_deps(${ui_mod} FORBIDDEN ${siblings})
endforeach()

# 3. Source-level guards with self-tests
file(GLOB_RECURSE GN_CORE_AND_UI_FILES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/ui/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/ui/*.cpp")
list(FILTER GN_CORE_AND_UI_FILES EXCLUDE REGEX "/src/third_party/")

file(GLOB_RECURSE GN_ALL_OWN_FILES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/platform/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/platform/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/ui/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/ui/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/installer/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/installer/*.cpp")
list(FILTER GN_ALL_OWN_FILES EXCLUDE REGEX "/src/third_party/")

file(GLOB_RECURSE GN_TEST_FILES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/*.cpp")

# 3a. Win32 / Direct2D / DirectComposition / RichEdit header confinement to platform/
set(GN_WIN32_HEADER_REGEX "#include[ \t]*<(windows|d2d1[^>]*|d3d11[^>]*|dcomp|dxgi[^>]*|dwrite[^>]*|textserv|dwmapi|windows\\.ui\\.composition[^>]*)\\.h>")
gn_assert_guard_selftest("win32_header_isolation" "${GN_WIN32_HEADER_REGEX}" "${GN_SELFTEST_DIR}/win32_header_leak.txt")
gn_assert_zero_matches("win32_header_isolation" "${GN_WIN32_HEADER_REGEX}"
    "Move Win32/D2D/DComp/RichEdit includes into platform/win32 or platform/glass_gfx."
    FILES ${GN_CORE_AND_UI_FILES})

# 3b. Zero stale Qt/WebView framework includes
set(GN_FORBIDDEN_FRAMEWORK_REGEX "#include[ \t]*<(Q[A-Z][A-Za-z0-9_]*|Qt[A-Za-z0-9_/]+|WebView2\\.h)>")
gn_assert_guard_selftest("forbidden_framework_headers" "${GN_FORBIDDEN_FRAMEWORK_REGEX}" "${GN_SELFTEST_DIR}/forbidden_framework.txt")
gn_assert_zero_matches("forbidden_framework_headers" "${GN_FORBIDDEN_FRAMEWORK_REGEX}"
    "Remove forbidden Qt/WebView2 headers; GlassNote uses pure C++20 + Win32 + DComp + Direct2D."
    FILES ${GN_ALL_OWN_FILES} ${GN_TEST_FILES})

# 3c. Zero raw delete in owned production code
set(GN_RAW_DELETE_REGEX "(^|[^A-Za-z0-9_])delete([ \t]*\\[\\])?[ \t]+[A-Za-z_]")
gn_assert_guard_selftest("zero_raw_delete" "${GN_RAW_DELETE_REGEX}" "${GN_SELFTEST_DIR}/raw_delete.txt")
gn_assert_zero_matches("zero_raw_delete" "${GN_RAW_DELETE_REGEX}"
    "Replace raw delete with std::unique_ptr, ComPtr, or RAII handle wrapper."
    FILES ${GN_ALL_OWN_FILES})

# 3d. Zero skipped tests
set(GN_TEST_SKIP_REGEX "(^|[^A-Za-z0-9_])SKIP[ \t]*\\(")
gn_assert_guard_selftest("zero_test_skip" "${GN_TEST_SKIP_REGEX}" "${GN_SELFTEST_DIR}/test_skip.txt")
gn_assert_zero_matches("zero_test_skip" "${GN_TEST_SKIP_REGEX}"
    "Remove SKIP() from tests; every test case must assert real behavior."
    FILES ${GN_TEST_FILES})

# 3e. Horizontal UI include isolation
foreach(mod IN ITEMS note dock tray panels)
    file(GLOB_RECURSE mod_files CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/ui/${mod}/*.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/ui/${mod}/*.cpp")
    set(other_mods note dock tray panels)
    list(REMOVE_ITEM other_mods "${mod}")
    string(JOIN "|" other_pat ${other_mods})
    set(cross_regex "#include[ \t]*\"(\\.\\./)?(${other_pat}|win32|glass_gfx)/")
    gn_assert_zero_matches("ui_${mod}_horizontal_isolation" "${cross_regex}"
        "Do not #include sibling UI modules or platform internals from ui/${mod}/; route through gn_ui_kit/gn_app interfaces or gn_shell."
        FILES ${mod_files})
endforeach()

# 4. File size limits (.cpp <= 600, .h <= 250)
foreach(f IN LISTS GN_ALL_OWN_FILES)
    file(STRINGS "${f}" file_lines)
    list(LENGTH file_lines line_count)
    get_filename_component(ext "${f}" EXT)
    file(RELATIVE_PATH rel "${CMAKE_CURRENT_SOURCE_DIR}" "${f}")
    if(ext STREQUAL ".cpp" AND line_count GREATER 600)
        message(FATAL_ERROR "File size guard EXCEEDED: '${rel}' has ${line_count} lines (limit 600).")
    elseif(ext STREQUAL ".h" AND line_count GREATER 250)
        message(FATAL_ERROR "File size guard EXCEEDED: '${rel}' has ${line_count} lines (limit 250).")
    endif()
endforeach()
message(STATUS "Guard OK: file_size_limits (.cpp <= 600, .h <= 250)")
