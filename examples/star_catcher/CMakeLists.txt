petelib_add_game(star_catcher
    SOURCES star_catcher.c star_catcher.h star_catcher_test.c
    ASSETS assets)

if (TARGET star_catcher_game)
    petelib_set_test_flags(star_catcher_game)
else()
    petelib_set_test_flags(star_catcher)
endif()

add_test(NAME petelib_star_catcher COMMAND star_catcher --self-test)
set_tests_properties(petelib_star_catcher PROPERTIES TIMEOUT 120)
petelib_set_test_path(petelib_star_catcher)
