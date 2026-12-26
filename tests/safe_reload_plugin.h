/**
 * @file safe_reload_plugin.h
 * @brief What test_safe_reload.c and the version 2 plugins it reloads agree on.
 */

#ifndef SAFE_RELOAD_PLUGIN_H
#define SAFE_RELOAD_PLUGIN_H

#include "petelib_console.h"
#include "petelib_plugin.h"

#define SAFE_PLUGIN_NAME "safe"

/** @brief Which build a library is.  CMake builds safe_reload_plugin.c once for each. */
enum
{
    SAFE_FIRST = 1,
    SAFE_SECOND,
    SAFE_NEW_LAYOUT,      /**< same size, other meaning, no migrate */
    SAFE_MIGRATES,        /**< larger state */
    SAFE_MIGRATE_FAILS,
    SAFE_RESUME_FAILS,    /**< after spoiling the state */
    SAFE_NEW_REQUIREMENT, /**< needs a plugin that is not there */
    SAFE_NEW_MAJOR,
    SAFE_MORE_FUNCTIONS,  /**< one more at the end of the table */
    SAFE_SILENT_SIZE,     /**< another state size, same state version */
    SAFE_CPP              /**< safe_reload_plugin.cpp */
};

/** @brief The host's side.  Lives in the test. */
typedef struct safe_host_s
{
    int starts;
    int stops;
    int suspends;
    int resumes;
    int updates;
    int busy_frames;  /**< suspend answers "not now" this many times */
    bool refuse_all;  /**< every resume fails */
    int command_calls; /**< build number of the code that ran the command last */
    plib_console_t *console;
    bool (*register_owned)(plib_console_t *console, const char *owner, const char *name,
                           plib_console_command_fn call, void *user);
    int (*unregister_owner)(plib_console_t *console, const char *owner);
} safe_host_t;

/** @brief State version 1. */
typedef struct safe_state_s
{
    int count;
    int unused;
} safe_state_t;

/** @brief State version 2, only used by SAFE_MIGRATES. */
typedef struct safe_state_v2_s
{
    double total; /**< was `count` */
    int migrations;
} safe_state_v2_t;

typedef struct safe_api_s
{
    uint32_t struct_size;
    int (*get_build)(void);
    int (*get_more)(void); /**< only in SAFE_MORE_FUNCTIONS */
} safe_api_t;

#endif /* SAFE_RELOAD_PLUGIN_H */
