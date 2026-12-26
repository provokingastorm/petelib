# Installs petelib, then builds and runs a separate project with the installed copy.
#
#   cmake -DPETELIB_BUILD=<build folder> -DWORK=<scratch folder> -DFOLDER=<below the prefix>
#         [-DRAYLIB_SOURCE=<folder>] [-DGENERATOR=...] [-DPLATFORM=...] [-DCOMPILER=...] -P run.cmake
function(run)
    execute_process(COMMAND ${ARGN} RESULT_VARIABLE _result OUTPUT_VARIABLE _output ERROR_VARIABLE _output)

    if (NOT _result EQUAL 0)
        string(REPLACE ";" " " _command "${ARGN}")
        message(FATAL_ERROR "${_command}\n${_output}")
    endif()
endfunction()

file(REMOVE_RECURSE "${WORK}")
run("${CMAKE_COMMAND}" --install "${PETELIB_BUILD}" --config Release --component petelib --prefix "${WORK}/installed")

# Moved, so nothing can depend on the folder it was installed to.
file(RENAME "${WORK}/installed" "${WORK}/moved")
file(MAKE_DIRECTORY "${WORK}/project")
set(_example "${WORK}/moved/${FOLDER}/examples/hello")

if (NOT EXISTS "${_example}/hello.c" OR NOT EXISTS "${WORK}/moved/${FOLDER}/LICENSE")
    message(FATAL_ERROR "The package is not complete")
endif()

file(COPY "${_example}/hello.c" DESTINATION "${WORK}/project")
file(READ "${_example}/CMakeLists.txt" _text)
string(REGEX REPLACE " PATHS \"[^)]*" "" _text "${_text}")
file(WRITE "${WORK}/project/CMakeLists.txt" "${_text}")

set(_options -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF "-DCMAKE_PREFIX_PATH=${WORK}/moved")

if (GENERATOR)
    list(APPEND _options -G "${GENERATOR}")
endif()

if (PLATFORM)
    list(APPEND _options -A "${PLATFORM}")
endif()

if (COMPILER)
    list(APPEND _options "-DCMAKE_C_COMPILER=${COMPILER}")
endif()

if (RAYLIB_SOURCE)
    list(APPEND _options "-DFETCHCONTENT_SOURCE_DIR_RAYLIB=${RAYLIB_SOURCE}")
endif()

# A game to ship, then the one for development (which needs shared raylib).
foreach (_kind ship develop)
    set(_build "${WORK}/${_kind}")
    set(_program "${_build}/ship/hello/hello")
    set(_mode -DPETELIB_HOT_RELOAD=OFF)

    if (_kind STREQUAL "develop")
        set(_program "${_build}/bin/hello")
        set(_mode -DPETELIB_HOT_RELOAD=ON -DBUILD_SHARED_LIBS=ON)
    endif()

    run("${CMAKE_COMMAND}" -S "${WORK}/project" -B "${_build}" ${_options} ${_mode})
    run("${CMAKE_COMMAND}" --build "${_build}" --config Release)

    file(GLOB_RECURSE _programs "${_program}" "${_program}.exe" "${_build}/bin/Release/hello.exe" "${_build}/ship/hello/Release/hello.exe")
    list(GET _programs 0 _found)
    run("${_found}" --check)
    get_filename_component(_folder "${_found}" DIRECTORY)

    if (_kind STREQUAL "ship" AND NOT EXISTS "${_folder}/THIRD_PARTY_NOTICES.md")
        message(FATAL_ERROR "The game to ship lacks the licence notices")
    endif()

    message(STATUS "${_kind}: ${_found} works")
endforeach()

# A program that needs a newer petelib must be told.
string(REPLACE "petelib 1.0" "petelib 1.99" _text "${_text}")
file(MAKE_DIRECTORY "${WORK}/newer")
file(WRITE "${WORK}/newer/CMakeLists.txt" "${_text}")
execute_process(COMMAND "${CMAKE_COMMAND}" -S "${WORK}/newer" -B "${WORK}/newer/build" ${_options} RESULT_VARIABLE _result OUTPUT_QUIET ERROR_VARIABLE _error)

if (_result EQUAL 0 OR NOT _error MATCHES "compatible with requested version")
    message(FATAL_ERROR "petelib 1.99 was accepted:\n${_error}")
endif()

file(REMOVE_RECURSE "${WORK}")
