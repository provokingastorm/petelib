cmake_minimum_required(VERSION 3.10...4.4)
project(petelib VERSION 0.1.0 LANGUAGES C)

set(PETELIB_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}" PARENT_SCOPE)

# petelib: small C99 utility library that sits between raylib and the games.
#
# Use it from a game's CMakeLists.txt (after raylib is available):
#     add_subdirectory(../petelib ${CMAKE_BINARY_DIR}/petelib)
#     target_link_libraries(my_game PRIVATE petelib)
#
# It can also be configured on its own, in which case it locates raylib the
# same way the games do.

# --- Locate raylib (skipped when a parent project already provides it) -----
if (NOT TARGET raylib)
	find_package(raylib QUIET)

	if (NOT raylib_FOUND)
		include(FetchContent)
		set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
		set(BUILD_GAMES OFF CACHE BOOL "" FORCE)

		FetchContent_Declare(
			raylib
			GIT_REPOSITORY https://github.com/raysan5/raylib.git
			GIT_TAG 5.5
			GIT_SHALLOW TRUE
		)
		FetchContent_MakeAvailable(raylib)
	endif()
endif()

add_library(petelib STATIC
    src/petelib_aseprite.c
    src/petelib_aseprite_api.c
    src/petelib_behavior.c
    src/petelib_behavior_api.c
    src/petelib_builtin.c
    src/petelib_console.c
    src/petelib_console_api.c
    src/petelib_core.c
    src/petelib_devtools.c
    src/petelib_devtools_api.c
    src/petelib_game_module.c
    src/petelib_hot_reload.c
    src/petelib_input.c
    src/petelib_input_api.c
    src/petelib_math.c
    src/petelib_navigation.c
    src/petelib_navigation_v1.c
    src/petelib_net.c
    src/petelib_net_api.c
    src/petelib_packet.c
    src/petelib_plugin.c
    src/petelib_synth.c
    src/petelib_synth_api.c
    src/petelib_ui.c
    src/petelib_ui_api.c
    src/petelib.h
    src/petelib_aseprite.h
    src/petelib_aseprite_api.h
    src/petelib_behavior.h
    src/petelib_behavior_api.h
    src/petelib_builtin.h
    src/petelib_console.h
    src/petelib_console_api.h
    src/petelib_core.h
    src/petelib_devtools.h
    src/petelib_devtools_api.h
    src/petelib_game.h
    src/petelib_game_module.h
    src/petelib_hot_reload.h
    src/petelib_input.h
    src/petelib_internal.h
    src/petelib_input_api.h
    src/petelib_math.h
    src/petelib_navigation.h
    src/petelib_navigation_v1.h
    src/petelib_net.h
    src/petelib_net_api.h
    src/petelib_packet.h
    src/petelib_plugin.h
    src/petelib_synth.h
    src/petelib_synth_api.h
    src/petelib_ui.h
    src/petelib_ui_api.h
)

source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}/src"
    PREFIX "Header Files"
    FILES
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_aseprite.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_aseprite_api.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_behavior.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_behavior_api.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_builtin.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_console.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_console_api.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_core.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_devtools.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_devtools_api.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_game.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_game_module.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_hot_reload.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_input.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_input_api.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_internal.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_math.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_navigation.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_navigation_v1.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_net.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_net_api.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_packet.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_plugin.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_synth.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_synth_api.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_ui.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/petelib_ui_api.h"
)

# Users (and the tests) include the module headers by name.
target_include_directories(petelib PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")

# raylib is PUBLIC: petelib's header exposes raylib types (Vector2, Color).
target_link_libraries(petelib PUBLIC raylib)

# The hot reload module uses dlopen on Linux (empty elsewhere).
target_link_libraries(petelib PUBLIC ${CMAKE_DL_LIBS})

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
    add_executable(${host_target} "${PETELIB_SOURCE_DIR}/src/petelib_game_host.c")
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

# --- Tests (on when petelib is configured on its own; off by default when a
# game includes it) ---------------------------------------------------------
if (CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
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

    # petelib_add_test(math [arguments...]): builds tests/test_math.c as
    # petelib_test_math and runs it as the test petelib_math.
    function(petelib_add_test name)
        add_executable(petelib_test_${name} tests/test_${name}.c)
        target_link_libraries(petelib_test_${name} PRIVATE petelib)
        petelib_set_test_flags(petelib_test_${name})
        add_test(NAME petelib_${name} COMMAND petelib_test_${name} ${ARGN})
        set_tests_properties(petelib_${name} PROPERTIES TIMEOUT 300)

        if (MSVC AND PETELIB_SANITIZE)
            # The sanitizer's DLL sits next to the compiler.
            get_filename_component(_compiler_dir "${CMAKE_C_COMPILER}" DIRECTORY)
            set_tests_properties(petelib_${name} PROPERTIES
                ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_compiler_dir}")
        endif()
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

    find_package(Threads REQUIRED)
    petelib_add_test(core_threads)
    target_link_libraries(petelib_test_core_threads PRIVATE Threads::Threads)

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

    # Damaged files and packets.  Run it by hand for longer, or with another
    # seed: petelib_test_fuzz <seconds> <seed>
    petelib_add_test(fuzz)

    # These must build with nothing but petelib's own headers.
    add_library(petelib_no_raylib_check OBJECT
        src/petelib_core.c src/petelib_navigation.c src/petelib_behavior_api.c
        src/petelib_console_api.c src/petelib_net_api.c tests/no_raylib_headers.c)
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
endif()
