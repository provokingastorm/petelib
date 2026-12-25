/**
 * @file reload_plugin.h
 * @brief What test_reload.c and the plugin it reloads agree on.
 */

#ifndef RELOAD_PLUGIN_H
#define RELOAD_PLUGIN_H

#include "petelib_plugin.h"

/** @brief Lives in the host, so it has to survive every reload. */
typedef struct reload_state_s
{
    int loads;
    int reloads;
    int count;
} reload_state_t;

typedef struct reload_api_s
{
    int (*get_build)(void); /**< which build is running */
    int (*count_up)(void *state);
} reload_api_t;

#endif /* RELOAD_PLUGIN_H */
