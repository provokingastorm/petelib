cmake_minimum_required(VERSION 3.14)
project(hello C)

# PATHS is only needed because this example lies inside petelib's own folder.
find_package(petelib 1.0 REQUIRED PATHS "${CMAKE_CURRENT_SOURCE_DIR}/../..")

petelib_add_game(hello SOURCES hello.c)
