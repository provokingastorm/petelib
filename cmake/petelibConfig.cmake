# find_package(petelib 1.0 REQUIRED)
#
# petelib is built from source as part of your project, with your compiler and
# your settings.  That gives you the petelib target and petelib_add_game.
if (NOT TARGET petelib)
    get_filename_component(_petelib_folder "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
    add_subdirectory("${_petelib_folder}" "${CMAKE_BINARY_DIR}/petelib")
endif()
