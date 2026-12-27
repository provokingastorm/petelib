cmake_minimum_required(VERSION 3.10...4.4)
include("${CMAKE_CURRENT_LIST_DIR}/cmake/petelib_version.cmake")
project(petelib VERSION ${PETELIB_VERSION_NUMBERS} LANGUAGES C)

set(PETELIB_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
if (NOT CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(PETELIB_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}" PARENT_SCOPE)
endif()

# petelib: small C99 utility library that sits between raylib and the games.
#
# Use it from a game's CMakeLists.txt, in either way:
#     find_package(petelib 1.0 REQUIRED)
#     add_subdirectory(../petelib ${CMAKE_BINARY_DIR}/petelib)
# then:
#     petelib_add_game(my_game SOURCES main.c)
# or, for a program with its own main:
#     target_link_libraries(my_program PRIVATE petelib)
#
# It can also be configured on its own, in which case it locates raylib the
# same way the games do.

# --- Locate raylib (skipped when a parent project already provides it) -----
set(PETELIB_RAYLIB_VERSION 6.2 CACHE STRING "The raylib version to download: 6.2 or 5.5")

if (NOT TARGET raylib)
	find_package(raylib QUIET)

	if (NOT raylib_FOUND)
		include(FetchContent)
		set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
		set(BUILD_GAMES OFF CACHE BOOL "" FORCE)

		FetchContent_Declare(
			raylib
			GIT_REPOSITORY https://github.com/raysan5/raylib.git
			GIT_TAG ${PETELIB_RAYLIB_VERSION}
			GIT_SHALLOW TRUE
		)
		FetchContent_MakeAvailable(raylib)
	endif()
endif()

add_library(petelib STATIC
    src/petelib_archive_api.c
    src/petelib_archive_raylib.c
    src/petelib_archive_text.c
    src/petelib_aseprite.c
    src/petelib_aseprite_api.c
    src/petelib_assets_api.c
    src/petelib_audio_api.c
    src/petelib_behavior.c
    src/petelib_behavior_api.c
    src/petelib_behavior_text.c
    src/petelib_builtin.c
    src/petelib_console.c
    src/petelib_console_api.c
    src/petelib_core.c
    src/petelib_crash_api.c
    src/petelib_crowd_api.c
    src/petelib_devtools.c
    src/petelib_devtools_api.c
    src/petelib_game_module.c
    src/petelib_hot_reload.c
    src/petelib_input.c
    src/petelib_input_api.c
    src/petelib_jobs_api.c
    src/petelib_math.c
    src/petelib_messages_api.c
    src/petelib_navigation.c
    src/petelib_navigation_v1.c
    src/petelib_net.c
    src/petelib_net_api.c
    src/petelib_os.c
    src/petelib_packet.c
    src/petelib_plugin.c
    src/petelib_profiler_api.c
    src/petelib_replay_api.c
    src/petelib_save_api.c
    src/petelib_settings_api.c
    src/petelib_synth.c
    src/petelib_synth_api.c
    src/petelib_text_api.c
    src/petelib_ui.c
    src/petelib_ui_api.c
    src/petelib.h
    src/petelib_archive_api.h
    src/petelib_archive_internal.h
    src/petelib_archive_raylib.h
    src/petelib_aseprite.h
    src/petelib_aseprite_api.h
    src/petelib_assets_api.h
    src/petelib_audio_api.h
    src/petelib_behavior.h
    src/petelib_behavior_api.h
    src/petelib_behavior_internal.h
    src/petelib_builtin.h
    src/petelib_console.h
    src/petelib_console_api.h
    src/petelib_core.h
    src/petelib_crash_api.h
    src/petelib_crowd_api.h
    src/petelib_devtools.h
    src/petelib_devtools_api.h
    src/petelib_game.h
    src/petelib_game_module.h
    src/petelib_hot_reload.h
    src/petelib_input.h
    src/petelib_input_api.h
    src/petelib_internal.h
    src/petelib_jobs_api.h
    src/petelib_math.h
    src/petelib_messages_api.h
    src/petelib_navigation.h
    src/petelib_navigation_v1.h
    src/petelib_net.h
    src/petelib_net_api.h
    src/petelib_os.h
    src/petelib_packet.h
    src/petelib_plugin.h
    src/petelib_profiler_api.h
    src/petelib_replay_api.h
    src/petelib_save_api.h
    src/petelib_settings_api.h
    src/petelib_synth.h
    src/petelib_synth_api.h
    src/petelib_text_api.h
    src/petelib_ui.h
    src/petelib_version.h
    src/petelib_ui_api.h
)

source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}/src"
    PREFIX "Header Files"
    FILES
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_archive_api.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_archive_internal.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_archive_raylib.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_aseprite.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_aseprite_api.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_assets_api.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_audio_api.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_behavior.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_behavior_api.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_behavior_internal.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_builtin.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_console.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_console_api.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_core.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_crash_api.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_crowd_api.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_devtools.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_devtools_api.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_game.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_game_module.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_hot_reload.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_input.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_input_api.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_internal.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_jobs_api.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_math.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_messages_api.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_navigation.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_navigation_v1.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_net.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_net_api.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_os.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_packet.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_plugin.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_profiler_api.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_replay_api.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_save_api.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_settings_api.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_synth.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_synth_api.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_text_api.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_ui.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_version.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_ui_api.h"
)

# Users (and the tests) include the module headers by name.
target_include_directories(petelib PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")

# raylib is PUBLIC: petelib's header exposes raylib types (Vector2, Color).
target_link_libraries(petelib PUBLIC raylib)

# The hot reload module uses dlopen on Linux (empty elsewhere).
target_link_libraries(petelib PUBLIC ${CMAKE_DL_LIBS})

# Jobs, sound and background loading use threads.
find_package(Threads REQUIRED)
target_link_libraries(petelib PUBLIC Threads::Threads)

# The one switch for a build to ship: OFF leaves out all code that loads or
# watches libraries, and petelib_add_game makes one program without a console.
option(PETELIB_HOT_RELOAD "Reload code while the game runs; turn it off to ship" ON)
if (NOT PETELIB_HOT_RELOAD)
    target_compile_definitions(petelib PUBLIC PETELIB_NO_HOT_RELOAD)
endif()

# The synthesizer uses the standard math library on Unix-like platforms.
if (NOT MSVC)
    target_link_libraries(petelib PUBLIC m)
endif()

# The net module uses Winsock on Windows (BSD sockets need nothing extra).
if (WIN32)
    target_link_libraries(petelib PUBLIC ws2_32)
endif()

set_target_properties(petelib PROPERTIES
    C_STANDARD 99
    C_STANDARD_REQUIRED ON
)

if (MSVC)
    target_compile_options(petelib PRIVATE /W4 /wd4996)
else()
    target_compile_options(petelib PRIVATE -Wall -Wextra -Wpedantic)
endif()

# --- Options for the automated builds (see .github/workflows/ci.yml) -------
option(PETELIB_WARNINGS_AS_ERRORS "Fail the build on any petelib warning" OFF)
set(PETELIB_SANITIZE "" CACHE STRING
    "Sanitizers to build with: address, or address,undefined (GCC and Clang)")

set(PETELIB_WARNING_FLAGS "")
if (CMAKE_C_COMPILER_ID STREQUAL "GNU")
    # Long names and paths are cut to fit error messages on purpose.
    list(APPEND PETELIB_WARNING_FLAGS -Wno-format-truncation)
endif()
if (PETELIB_WARNINGS_AS_ERRORS)
    if (MSVC)
        list(APPEND PETELIB_WARNING_FLAGS /WX)
    else()
        list(APPEND PETELIB_WARNING_FLAGS -Werror)
    endif()
endif()
target_compile_options(petelib PRIVATE ${PETELIB_WARNING_FLAGS})

# PUBLIC, so whatever links petelib is built and linked the same way.
if (PETELIB_SANITIZE)
    if (MSVC)
        if (NOT PETELIB_SANITIZE STREQUAL "address")
            message(FATAL_ERROR "Visual Studio only has PETELIB_SANITIZE=address")
        endif()
        # Use a Release build: Debug adds /RTC1, which does not work with this.
        target_compile_options(petelib PUBLIC /fsanitize=address /Zi)
        target_link_options(petelib PUBLIC /INCREMENTAL:NO /DEBUG)
    else()
        target_compile_options(petelib PUBLIC
            -fsanitize=${PETELIB_SANITIZE} -fno-sanitize-recover=all
            -fno-omit-frame-pointer -g)
        target_link_options(petelib PUBLIC -fsanitize=${PETELIB_SANITIZE})
    endif()
endif()

# A small stable executable that hosts a project's reloadable game module.
function(petelib_add_game_host host_target module_target)
    if (NOT PETELIB_HOT_RELOAD)
        message(FATAL_ERROR "petelib_add_game_host needs PETELIB_HOT_RELOAD=ON. "
            "petelib_add_game builds the same game with it on or off.")
    endif()
    get_target_property(_raylib_type raylib TYPE)
    if (_raylib_type STREQUAL "STATIC_LIBRARY")
        message(FATAL_ERROR
            "Hot reload needs shared raylib so the host and game module use "
            "the same window and graphics state. Install shared raylib or "
            "configure this project with hot reload disabled.")
    endif()
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
    set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
    set_target_properties(${module_target} PROPERTIES
        PREFIX ""
        C_VISIBILITY_PRESET hidden
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
    set_target_properties(petelib PROPERTIES POSITION_INDEPENDENT_CODE ON)
    get_target_property(_petelib_folder petelib SOURCE_DIR)
    add_executable(${host_target} "${_petelib_folder}/src/petelib_game_host.c")
    target_link_libraries(${host_target} PRIVATE petelib ${CMAKE_DL_LIBS})
    target_compile_definitions(${host_target} PRIVATE
        "PLIB_GAME_MODULE_FILE=\"$<TARGET_FILE_NAME:${module_target}>\"")
    add_dependencies(${host_target} ${module_target})
    if (MSVC)
        target_compile_options(${host_target} PRIVATE /W4 /wd4996)
    else()
        target_compile_options(${host_target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endfunction()

# petelib_add_game(my_game SOURCES main.c ... [ASSETS folder])
#
# Builds a game written against petelib_game.h (or the older
# petelib_game_module.h).
# - PETELIB_HOT_RELOAD on: a host program and the game as a library beside it,
#   in <build>/bin.  Needs shared raylib (BUILD_SHARED_LIBS=ON); with static
#   raylib the code can't be reloaded, but changed assets still are.  Assets are
#   used from their source folder.
# - PETELIB_HOT_RELOAD off: <build>/ship/my_game holds one program, a copy of its
#   assets and the notices that raylib's licences ask for, ready to pack.
function(petelib_add_game target)
    cmake_parse_arguments(_game "" "ASSETS" "SOURCES" ${ARGN})
    get_target_property(_raylib_type raylib TYPE)

    if (PETELIB_HOT_RELOAD AND NOT _raylib_type STREQUAL "STATIC_LIBRARY")
        add_library(${target}_game MODULE ${_game_SOURCES})
        target_link_libraries(${target}_game PRIVATE petelib)
        set_target_properties(${target}_game PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON)
        petelib_add_game_host(${target} ${target}_game)
    else()
        get_target_property(_petelib_folder petelib SOURCE_DIR)
        add_executable(${target} ${_game_SOURCES} "${_petelib_folder}/src/petelib_game_host.c")
        target_link_libraries(${target} PRIVATE petelib)
        target_compile_definitions(${target} PRIVATE PLIB_PLUGIN_STATIC_ENTRY=plib_game_entry)
        set_target_properties(${target} PROPERTIES
            C_STANDARD 99 C_STANDARD_REQUIRED ON
            RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/ship/${target}")

        if (WIN32 AND NOT PETELIB_HOT_RELOAD)
            set_target_properties(${target} PROPERTIES WIN32_EXECUTABLE ON)

            if (MSVC)
                # Debug symbols beside the program, for crash reports.  Don't ship the
                # .pdb.  The program names it without its folder, which is yours.
                target_link_options(${target} PRIVATE /ENTRY:mainCRTStartup /DEBUG /INCREMENTAL:NO /OPT:REF /OPT:ICF /PDBALTPATH:%_PDB%)
            endif()
        endif()
    endif()

    if (WIN32 AND _raylib_type STREQUAL "SHARED_LIBRARY")
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different $<TARGET_FILE:raylib> $<TARGET_FILE_DIR:${target}>)
    endif()

    if (NOT PETELIB_HOT_RELOAD)
        get_target_property(_petelib_folder petelib SOURCE_DIR)
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${_petelib_folder}/THIRD_PARTY_NOTICES.md" $<TARGET_FILE_DIR:${target}>)
    endif()

    if (_game_ASSETS)
        get_filename_component(_assets "${_game_ASSETS}" ABSOLUTE)

        if (PETELIB_HOT_RELOAD)
            target_compile_definitions(${target} PRIVATE "PLIB_GAME_ASSETS_FOLDER=\"${_assets}\"")
        else()
            add_custom_target(${target}_assets ALL
                COMMAND "${CMAKE_COMMAND}" -E remove_directory "$<TARGET_FILE_DIR:${target}>/assets"
                COMMAND "${CMAKE_COMMAND}" -E copy_directory "${_assets}" "$<TARGET_FILE_DIR:${target}>/assets")
            add_dependencies(${target}_assets ${target})
        endif()
    endif()
endfunction()

# --- The package: petelib's source, for find_package(petelib) -------------
# Source, because a game needs petelib built twice: with hot reload to work on
# it, and without to ship.
if (CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(PETELIB_INSTALL_FOLDER share/petelib CACHE STRING "Where petelib goes, below the install prefix")

    install(FILES CMakeLists.txt README.md CHANGELOG.md LICENSE SECURITY.md THIRD_PARTY_NOTICES.md
        DESTINATION "${PETELIB_INSTALL_FOLDER}" COMPONENT petelib)
    install(FILES docs/manual.md docs/interface-rules.md docs/compatibility.md docs/Doxyfile
        DESTINATION "${PETELIB_INSTALL_FOLDER}/docs" COMPONENT petelib)
    install(DIRECTORY src cmake examples
        DESTINATION "${PETELIB_INSTALL_FOLDER}" COMPONENT petelib
        FILES_MATCHING PATTERN "*.c" PATTERN "*.h" PATTERN "*.cmake" PATTERN "CMakeLists.txt" PATTERN "*.aseprite" PATTERN "*.txt" PATTERN "*.tree"
        PATTERN "build*" EXCLUDE)
endif()

# --- Tests (on when petelib is configured on its own; off by default when a
# game includes it) ---------------------------------------------------------
if (CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/check.h")
    set(_petelib_tests_default ON)
else()
    set(_petelib_tests_default OFF)
endif()

option(PETELIB_BUILD_TESTS "Build petelib's test programs" ${_petelib_tests_default})

if (PETELIB_BUILD_TESTS)
    enable_testing()

    # The flags every test target shares.
    function(petelib_set_test_flags target)
        set_target_properties(${target} PROPERTIES
            C_STANDARD 99
            C_STANDARD_REQUIRED ON
        )
        if (MSVC)
            target_compile_options(${target} PRIVATE /W4 /wd4996)
        else()
            target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
        endif()
        target_compile_options(${target} PRIVATE ${PETELIB_WARNING_FLAGS})
    endfunction()

    # Lets a test find the DLLs it needs on Windows.
    function(petelib_set_test_path test)
        set(_changes "")

        if (MSVC AND PETELIB_SANITIZE)
            # The sanitizer's DLL sits next to the compiler.
            get_filename_component(_compiler_dir "${CMAKE_C_COMPILER}" DIRECTORY)
            list(APPEND _changes "PATH=path_list_prepend:${_compiler_dir}")
        endif()

        get_target_property(_raylib_type raylib TYPE)
        if (WIN32 AND _raylib_type STREQUAL "SHARED_LIBRARY")
            list(APPEND _changes "PATH=path_list_prepend:$<TARGET_FILE_DIR:raylib>")
        endif()

        set_tests_properties(${test} PROPERTIES ENVIRONMENT_MODIFICATION "${_changes}")
    endfunction()

    # petelib_add_test(math [arguments...]): builds tests/test_math.c as
    # petelib_test_math and runs it as the test petelib_math.
    function(petelib_add_test name)
        add_executable(petelib_test_${name} tests/test_${name}.c)
        target_link_libraries(petelib_test_${name} PRIVATE petelib)
        petelib_set_test_flags(petelib_test_${name})
        add_test(NAME petelib_${name} COMMAND petelib_test_${name} ${ARGN})
        set_tests_properties(petelib_${name} PROPERTIES TIMEOUT 300)

        petelib_set_test_path(petelib_${name})
    endfunction()

    petelib_add_test(core)
    petelib_add_test(behavior)
    petelib_add_test(math)
    petelib_add_test(plugin)
    petelib_add_test(net)
    petelib_add_test(input)
    petelib_add_test(navigation)
    petelib_add_test(console)
    petelib_add_test(synth)
    petelib_add_test(modules)

    petelib_add_test(core_threads)
    petelib_add_test(jobs)
    petelib_add_test(save)
    petelib_add_test(audio)
    petelib_add_test(assets)
    petelib_add_test(crash)
    petelib_add_test(messages)
    petelib_add_test(profiler)
    petelib_add_test(viewers)
    petelib_add_test(crowd)
    petelib_add_test(replay)
    petelib_add_test(behavior_text)
    petelib_add_test(text)
    petelib_add_test(archive)

    if (PETELIB_HOT_RELOAD)
    # Hot reload: builds of one plugin that the test swaps while it runs.
    petelib_add_test(reload "$<TARGET_FILE_DIR:petelib_reload_1>")
    target_compile_definitions(petelib_test_reload PRIVATE
        "PLIB_RELOAD_EXTENSION=\"${CMAKE_SHARED_MODULE_SUFFIX}\"")

    foreach (_variant RANGE 1 8)
        add_library(petelib_reload_${_variant} MODULE
            tests/reload_plugin.c tests/reload_plugin.h)
        target_include_directories(petelib_reload_${_variant} PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/src")
        target_compile_definitions(petelib_reload_${_variant} PRIVATE
            PLIB_RELOAD_VARIANT=${_variant})
        petelib_set_test_flags(petelib_reload_${_variant})
        set_target_properties(petelib_reload_${_variant} PROPERTIES PREFIX "")
        add_dependencies(petelib_test_reload petelib_reload_${_variant})
    endforeach()

    # The same for version 2 plugins; one build is C++, if there is a compiler for it.
    include(CheckLanguage)
    check_language(CXX)

    petelib_add_test(safe_reload "$<TARGET_FILE_DIR:petelib_safe_1>")
    target_compile_definitions(petelib_test_safe_reload PRIVATE
        "PLIB_RELOAD_EXTENSION=\"${CMAKE_SHARED_MODULE_SUFFIX}\"")

    foreach (_variant RANGE 1 11)
        set(_source tests/safe_reload_plugin.c)

        if (_variant EQUAL 11)
            if (NOT CMAKE_CXX_COMPILER)
                break()
            endif()

            enable_language(CXX)
            set(_source tests/safe_reload_plugin.cpp)
            target_compile_definitions(petelib_test_safe_reload PRIVATE PLIB_TEST_HAS_CPP)
        endif()

        add_library(petelib_safe_${_variant} MODULE ${_source} tests/safe_reload_plugin.h)
        target_include_directories(petelib_safe_${_variant} PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/src")
        target_compile_definitions(petelib_safe_${_variant} PRIVATE
            PLIB_RELOAD_VARIANT=${_variant})
        petelib_set_test_flags(petelib_safe_${_variant})
        set_target_properties(petelib_safe_${_variant} PROPERTIES
            PREFIX "" CXX_STANDARD 11 CXX_STANDARD_REQUIRED ON)

        if (MSVC)
            # Debug symbols in Release too: the test checks that each build gets its own.
            target_compile_options(petelib_safe_${_variant} PRIVATE /Zi)
            target_link_options(petelib_safe_${_variant} PRIVATE /DEBUG)
        endif()

        add_dependencies(petelib_test_safe_reload petelib_safe_${_variant})
    endforeach()

    # The game host with real game libraries.  4 and up use the older interface.
    petelib_add_test(game_host "$<TARGET_FILE_DIR:petelib_game_1>")
    target_compile_definitions(petelib_test_game_host PRIVATE
        "PLIB_RELOAD_EXTENSION=\"${CMAKE_SHARED_MODULE_SUFFIX}\"")

    foreach (_variant RANGE 1 6)
        if (_variant LESS 4)
            add_library(petelib_game_${_variant} MODULE tests/game_plugin.c tests/game_plugin.h)
        else()
            add_library(petelib_game_${_variant} MODULE
                tests/game_module_old.c tests/game_plugin.h src/petelib_game_module.c)
            target_include_directories(petelib_game_${_variant} PRIVATE
                $<TARGET_PROPERTY:raylib,INTERFACE_INCLUDE_DIRECTORIES>)
        endif()
        target_include_directories(petelib_game_${_variant} PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/src")
        target_compile_definitions(petelib_game_${_variant} PRIVATE
            PLIB_RELOAD_VARIANT=${_variant})
        petelib_set_test_flags(petelib_game_${_variant})
        set_target_properties(petelib_game_${_variant} PROPERTIES PREFIX "")
        add_dependencies(petelib_test_game_host petelib_game_${_variant})
    endforeach()
    endif() # PETELIB_HOT_RELOAD

    # Damaged files and packets.  Run it by hand for longer, or with another
    # seed: petelib_test_fuzz <seconds> <seed>
    petelib_add_test(fuzz)

    # These must build with nothing but petelib's own headers.
    add_library(petelib_no_raylib_check OBJECT
        src/petelib_core.c src/petelib_navigation.c src/petelib_behavior_api.c
        src/petelib_console_api.c src/petelib_net_api.c src/petelib_os.c
        src/petelib_jobs_api.c src/petelib_save_api.c src/petelib_settings_api.c
        src/petelib_crash_api.c src/petelib_messages_api.c src/petelib_profiler_api.c
        src/petelib_crowd_api.c src/petelib_replay_api.c src/petelib_text_api.c
        src/petelib_behavior_text.c src/petelib_archive_api.c src/petelib_archive_text.c
        tests/no_raylib_headers.c)
    target_include_directories(petelib_no_raylib_check PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    petelib_set_test_flags(petelib_no_raylib_check)

    # The game host as games build it; test_game_host.c replaces the window.
    add_library(petelib_game_host_check OBJECT src/petelib_game_host.c)
    target_link_libraries(petelib_game_host_check PRIVATE petelib)
    target_compile_definitions(petelib_game_host_check PRIVATE
        "PLIB_GAME_MODULE_FILE=\"game\"")
    petelib_set_test_flags(petelib_game_host_check)

    # Aseprite importer.  The checks build their own .ase files in memory;
    # the real-file checks and the demo use Mercia from a Wargroove install:
    #     cmake -DPETELIB_MERCIA_DIR=path/to/units/commanders/mercia ...
    set(PETELIB_MERCIA_DIR ""
        CACHE PATH "Folder holding battle_mercia.ase and map_mercia.ase (empty skips those checks)")

    if (PETELIB_MERCIA_DIR AND EXISTS "${PETELIB_MERCIA_DIR}/map_mercia.ase")
        petelib_add_test(aseprite "${PETELIB_MERCIA_DIR}")
    else()
        petelib_add_test(aseprite)
    endif()

    # Playable Mercia: every animation comes from the .ase tags.
    add_executable(petelib_aseprite_mercia_demo tests/aseprite_mercia_demo.c)
    target_link_libraries(petelib_aseprite_mercia_demo PRIVATE petelib)
    target_compile_definitions(petelib_aseprite_mercia_demo PRIVATE
        "PLIB_MERCIA_DIR=\"${PETELIB_MERCIA_DIR}\"")
    petelib_set_test_flags(petelib_aseprite_mercia_demo)

    # What version 1.x promised, and what the manual shows (tools/).
    if (NOT CMAKE_VERSION VERSION_LESS 3.12)
        find_package(Python3 COMPONENTS Interpreter QUIET)
    endif()

    if (Python3_Interpreter_FOUND)
        add_test(NAME petelib_interface COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/check_interface.py")
        add_test(NAME petelib_interface_tool COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_check_interface.py")
        add_test(NAME petelib_docs COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/check_docs.py")
    endif()

    # The programs in the manual.
    petelib_add_test(manual)

    # Installs petelib and builds a game with the installed copy.  Builds raylib twice more.
    option(PETELIB_TEST_PACKAGE "Test find_package(petelib) as well; takes some minutes" OFF)

    if (PETELIB_TEST_PACKAGE)
        set(_petelib_compiler "")

        if (NOT MSVC)
            set(_petelib_compiler "${CMAKE_C_COMPILER}")
        endif()

        add_test(NAME petelib_package COMMAND "${CMAKE_COMMAND}"
            "-DPETELIB_BUILD=${CMAKE_CURRENT_BINARY_DIR}" "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/package_test"
            "-DFOLDER=${PETELIB_INSTALL_FOLDER}" "-DRAYLIB_SOURCE=${raylib_SOURCE_DIR}" "-DGENERATOR=${CMAKE_GENERATOR}"
            "-DPLATFORM=${CMAKE_GENERATOR_PLATFORM}" "-DCOMPILER=${_petelib_compiler}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/package/run.cmake")
        set_tests_properties(petelib_package PROPERTIES TIMEOUT 1200)
    endif()

    # A small complete game.  It plays itself, without a window, as a test.
    add_subdirectory(examples/star_catcher)
endif()
