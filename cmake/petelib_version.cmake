# Reads the version from src/petelib_version.h, the only place it is written.
file(READ "${CMAKE_CURRENT_LIST_DIR}/../src/petelib_version.h" _petelib_header)

foreach (_part MAJOR MINOR PATCH)
    string(REGEX MATCH "PLIB_VERSION_${_part} ([0-9]+)" _match "${_petelib_header}")
    set(PETELIB_VERSION_${_part} "${CMAKE_MATCH_1}")
endforeach()

string(REGEX MATCH "PLIB_VERSION_TEXT \"([^\"]+)\"" _match "${_petelib_header}")
set(PETELIB_VERSION_TEXT "${CMAKE_MATCH_1}")
set(PETELIB_VERSION_NUMBERS "${PETELIB_VERSION_MAJOR}.${PETELIB_VERSION_MINOR}.${PETELIB_VERSION_PATCH}")

if (NOT PETELIB_VERSION_TEXT MATCHES "^${PETELIB_VERSION_NUMBERS}(-.+)?$")
    message(FATAL_ERROR "petelib_version.h: PLIB_VERSION_TEXT is ${PETELIB_VERSION_TEXT}, but the numbers say ${PETELIB_VERSION_NUMBERS}")
endif()
