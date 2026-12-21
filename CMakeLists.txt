cmake_minimum_required(VERSION 3.21)
project(editcraft VERSION 0.1.0 LANGUAGES C)
set(EC_BETA_NUMBER 1)
set(EC_VERSION_STRING "${PROJECT_VERSION}-beta.${EC_BETA_NUMBER}")

# ---------------------------------------------------------------------------
# Options
# ---------------------------------------------------------------------------
set(EC_CUI_DIR "" CACHE PATH "CUI source tree (default: third_party/cui, the copy kept in this project)")
if(NOT EC_CUI_DIR)
    set(EC_CUI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/cui")
endif()
if(NOT EXISTS "${EC_CUI_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "CUI was not found at '${EC_CUI_DIR}'. Pass -DEC_CUI_DIR=<path to CUI>.")
endif()
message(STATUS "EditCraft: using CUI from ${EC_CUI_DIR}")

option(EC_BUILD_TESTS "Build the unit tests" ON)
option(EC_BUILD_SELFTEST "Build the headless render self-test" ON)
option(EC_BUILD_APP "Build the application (the interface on CUI)" ON)
option(EC_CUI_TESTS "Build CUI's own test suite, to check changes made to the vendored copy" OFF)

# ---------------------------------------------------------------------------
# CUI, consumed in-tree as a subproject. Its examples are never built; its
# tests only on request (they register with the same ctest run).
# ---------------------------------------------------------------------------
set(CUI_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(CUI_BUILD_TESTS ${EC_CUI_TESTS} CACHE BOOL "" FORCE)
if(EC_BUILD_TESTS OR EC_CUI_TESTS)
    enable_testing()
endif()
if(EC_CUI_TESTS)
    add_subdirectory("${EC_CUI_DIR}" "${CMAKE_BINARY_DIR}/cui")            # its tests are part of the default build
else()
    add_subdirectory("${EC_CUI_DIR}" "${CMAKE_BINARY_DIR}/cui" EXCLUDE_FROM_ALL)
endif()

# ---------------------------------------------------------------------------
# Shared compile settings
# ---------------------------------------------------------------------------
add_library(ec_warnings INTERFACE)
if(MSVC)
    target_compile_options(ec_warnings INTERFACE /W4 /utf-8 /wd4267 /wd4244 /wd4100 /wd4996)
    target_compile_definitions(ec_warnings INTERFACE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(ec_warnings INTERFACE -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers)
endif()

# ---------------------------------------------------------------------------
# core: pure C99, no CUI. Everything here is unit tested.
# ---------------------------------------------------------------------------
add_library(editcraft_core STATIC
    src/core/ec_doc.c
    src/core/ec_doc_io.c
    src/core/ec_cliptext.c
    src/core/ec_font.c
    src/core/ec_datetime.c
    src/core/ec_print.c
    src/core/ec_fold.c
    src/core/ec_view.c
    src/core/ec_view_column.c
    src/core/ec_view_lines.c
    src/core/ec_view_text.c
    src/core/ec_view_utilities.c
    src/core/ec_syntax.c
    src/core/ec_syntax_lex.c
    src/core/ec_view_match.c
    src/core/ec_view_wrap.c
    src/core/ec_tags.c
    src/core/ec_search.c)
target_include_directories(editcraft_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(editcraft_core PRIVATE ec_warnings)

# ---------------------------------------------------------------------------
# app: the interface, built on CUI
# ---------------------------------------------------------------------------
# The syntax files the program comes with go next to its executable (and
# next to the self-test's, which finds them the same way).
function(ec_copy_assets target)
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/assets" "$<TARGET_FILE_DIR:${target}>/assets"
        COMMENT "Copying the assets next to ${target}" VERBATIM)
endfunction()

if(EC_BUILD_APP)
add_library(editcraft_app STATIC
    src/app/app.c
    src/app/commands.c
    src/app/chrome.c
    src/app/editor.c
    src/app/copy_html.c
    src/app/filetype.c
    src/app/find.c
    src/app/workspace.c
    src/app/project_store.c
    src/app/project_edit.c
    src/app/projects.c
    src/app/side.c
    src/app/cliptext.c
    src/app/functions_list.c
    src/app/preferences.c
    src/app/templates.c
    src/app/session.c
    src/app/inspect.c
    src/app/docopts.c
    src/app/fonts.c
    src/app/winlist.c
    src/app/datetime.c
    src/app/watch.c
    src/app/help.c
    src/app/directories.c
    src/app/workspace_session.c
    src/app/usertools.c
    src/app/layout.c
    src/app/colors.c
    src/app/filechanges.c
    src/app/uploads.c
    src/app/browser.c
    src/app/html_toolbar.c
    src/app/tidy.c
    src/app/vcs.c
    src/app/git_cli.c
    src/platform/git_host.c
    src/app/compare.c
    src/app/compare_sources.c
    src/app/compare_preview.c
    src/app/large_diff.c
    src/app/compare_map.c
    src/app/diff.c
    src/app/toolbar.c
    src/app/search_web.c
    src/app/spell.c
    src/app/spell_dict.c
    src/app/suggest.c
    src/app/tags.c
    src/app/tag_dialog.c
    src/app/acp.c
    src/app/hex.c
    src/app/print.c
    src/app/folding.c
    src/app/record.c
    src/app/window.c)
target_compile_definitions(editcraft_app PUBLIC EC_VERSION_STRING="${EC_VERSION_STRING}")
target_include_directories(editcraft_app PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(editcraft_app PUBLIC editcraft_core cui::cui PRIVATE ec_warnings)

# what the platform gives: the system code page, the configuration directory,
# the command line, a font for the scripts the built-in fonts lack, printing
if(WIN32)
    target_sources(editcraft_app PRIVATE src/platform/host_win32.c src/platform/tool_host_win32.c
                                        src/platform/filechange_host_win32.c src/platform/associations_win32.c)
    target_sources(editcraft_app PRIVATE src/platform/spell_win32.c)
    target_link_libraries(editcraft_app PRIVATE advapi32 comdlg32 winspool ole32)
else()
    target_sources(editcraft_app PRIVATE src/platform/host_posix.c src/platform/tool_host_posix.c src/platform/filechange_host_posix.c)
endif()

add_executable(editcraft WIN32 src/app/main.c)
target_link_libraries(editcraft PRIVATE editcraft_app ec_warnings)
cui_app_target(editcraft)
ec_copy_assets(editcraft)
add_executable(editcraft_cli src/app/cli.c src/platform/cli_file.c)
set_target_properties(editcraft_cli PROPERTIES OUTPUT_NAME editcraft-cli)
target_link_libraries(editcraft_cli PRIVATE editcraft_app ec_warnings)
if(WIN32)
    enable_language(RC)
    foreach(target IN ITEMS editcraft editcraft_cli)
        get_target_property(EC_EXE_NAME ${target} OUTPUT_NAME)
        if(NOT EC_EXE_NAME)
            set(EC_EXE_NAME ${target})
        endif()
        configure_file(src/platform/version.rc.in ${target}_version.rc @ONLY)
        target_sources(${target} PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/${target}_version.rc")
    endforeach()
endif()
endif()

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
if(EC_BUILD_TESTS)
    enable_testing()
    foreach(t ec_doc ec_view ec_syntax ec_search ec_font ec_datetime ec_print ec_tags)
        add_executable(test_${t} tests/test_${t}.c)
        target_link_libraries(test_${t} PRIVATE editcraft_core ec_warnings)
        if(t STREQUAL "ec_font")
            # with the font files that come with the interface library, read as the program reads the system's
            add_test(NAME ${t} COMMAND test_${t} "${CMAKE_CURRENT_SOURCE_DIR}/third_party/cui/assets/fonts")
        else()
            add_test(NAME ${t} COMMAND test_${t})
        endif()
    endforeach()
    # Exercise eviction separately so ec_doc still tests the production core.
    add_executable(test_ec_history_limit tests/test_ec_history_limit.c src/core/ec_doc.c src/core/ec_doc_io.c)
    target_include_directories(test_ec_history_limit PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(test_ec_history_limit PRIVATE ec_warnings)
    target_compile_definitions(test_ec_history_limit PRIVATE EC_UNDO_MAX_BYTES=262144)
    add_test(NAME ec_history_limit COMMAND test_ec_history_limit)
    if(TARGET editcraft_app)
        add_executable(test_diff tests/test_diff.c)
        target_link_libraries(test_diff PRIVATE editcraft_app ec_warnings)
        add_test(NAME diff COMMAND test_diff)
        add_executable(test_large_diff tests/test_large_diff.c)
        target_link_libraries(test_large_diff PRIVATE editcraft_app ec_warnings)
        add_test(NAME large_diff COMMAND test_large_diff)
        add_executable(test_compare_map tests/test_compare_map.c)
        target_link_libraries(test_compare_map PRIVATE editcraft_app ec_warnings)
        add_test(NAME compare_map COMMAND test_compare_map)
        add_executable(test_spell_dict tests/test_spell_dict.c)
        target_link_libraries(test_spell_dict PRIVATE editcraft_app ec_warnings)
        add_test(NAME spell_dict COMMAND test_spell_dict)
    endif()
    if(TARGET editcraft_cli)
        find_package(Python3 3.9 QUIET COMPONENTS Interpreter)
        if(Python3_Interpreter_FOUND)
            add_test(NAME cli COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_cli.py" $<TARGET_FILE:editcraft_cli>)
        endif()
    endif()
endif()

# The application without a window: frames built as the program builds them,
# input fed as the platform feeds it, the documents checked. Give it a
# directory to get PNG pictures of the interface as well.
if(EC_BUILD_SELFTEST AND EC_BUILD_APP)
    add_executable(ec_selftest tools/selftest.c)
    target_link_libraries(ec_selftest PRIVATE editcraft_app ec_warnings)
    # the self-test lists the fonts of the source tree's font folder, not the system's: what it finds must be the same everywhere
    target_compile_definitions(ec_selftest PRIVATE EC_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    ec_copy_assets(ec_selftest)
    if(CUI_STB_IMAGE)
        target_compile_definitions(ec_selftest PRIVATE EC_TEST_WORDMARK)
    endif()
    if(EC_BUILD_TESTS)
        add_test(NAME selftest COMMAND ec_selftest)
        if(WIN32)
            add_executable(test_file_drop_win32 tests/test_file_drop_win32.c)
            target_link_libraries(test_file_drop_win32 PRIVATE editcraft_app ec_warnings)
            add_test(NAME file_drop_win32 COMMAND test_file_drop_win32)
            set_tests_properties(file_drop_win32 PROPERTIES TIMEOUT 20 SKIP_RETURN_CODE 77)
        endif()
    endif()
endif()
