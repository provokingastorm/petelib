/**
 * @file petelib_version.h
 * @brief The version of petelib.  CMakeLists.txt reads it from here.
 *
 * docs/compatibility.md says what may change between versions.
 *
 * @par Threads
 * Any thread.
 */

#ifndef PETELIB_VERSION_H
#define PETELIB_VERSION_H

#define PLIB_VERSION_MAJOR 1
#define PLIB_VERSION_MINOR 0
#define PLIB_VERSION_PATCH 0
#define PLIB_VERSION_TEXT "1.0.0-rc.1" /**< with what comes after a dash in a version that is not final */

/** @brief One number per version, for comparisons: `PLIB_VERSION_NUMBER >= PLIB_VERSION_MAKE(1, 2, 0)`. */
#define PLIB_VERSION_MAKE(major, minor, patch) ((major) * 10000 + (minor) * 100 + (patch))
#define PLIB_VERSION_NUMBER PLIB_VERSION_MAKE(PLIB_VERSION_MAJOR, PLIB_VERSION_MINOR, PLIB_VERSION_PATCH)

#endif /* PETELIB_VERSION_H */
