cmake_minimum_required(VERSION 3.14)

# On its own, or as one of petelib's tests.
if (CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(star_catcher C)
    find_package(petelib 1.0 REQUIRED PATHS "${CMAKE_CURRENT_SOURCE_DIR}/../..")
endif()

petelib_add_game(star_catcher
    SOURCES star_catcher.c star_catcher.h star_catcher_test.c
    ASSETS assets)

if (NOT COMMAND petelib_set_test_flags)
    return()
endif()

if (TARGET star_catcher_game)
    petelib_set_test_flags(star_catcher_game)
else()
    petelib_set_test_flags(star_catcher)
endif()

add_test(NAME petelib_star_catcher COMMAND star_catcher --self-test)
set_tests_properties(petelib_star_catcher PROPERTIES TIMEOUT 120)
petelib_set_test_path(petelib_star_catcher)
