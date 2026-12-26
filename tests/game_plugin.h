/**
 * @file game_plugin.h
 * @brief What test_game_host.c and the games it reloads agree on.
 */

#ifndef GAME_PLUGIN_H
#define GAME_PLUGIN_H

#include "petelib_behavior_api.h"
#include "petelib_game.h"

/** @brief Which build a library is.  CMake builds one for each. */
enum
{
    GAME_FIRST = 1,
    GAME_SECOND,
    GAME_RESUME_FAILS, /**< after spoiling the state */
    GAME_OLD_FIRST,    /**< these use petelib_game_module.h */
    GAME_OLD_SECOND,   /**< larger state */
    GAME_OLD_INIT_FAILS
};

#define GAME_EXIT_CODE 7

/** @brief The test's side.  Its address is passed as the first argument. */
typedef struct game_record_s
{
    int starts; /**< start, or init */
    int stops;  /**< stop, or shutdown */
    int suspends;
    int resumes;
    int build;     /**< the code that ran the last frame */
    int act_build; /**< the code that ran the last behavior node */
    bool should_quit;
    bool refuse_all; /**< every init fails */
} game_record_t;

/** @brief The new kind of game. */
typedef struct game_state_s
{
    int frames;
    float node_seconds; /**< how long the behavior node has been running */
    int node_enters;
    game_record_t *record;
    const plib_behavior_api_t *behavior;
    plib_behavior_graph_t *tree;
    plib_behavior_agent_t *actor;
} game_state_t;

/** @brief The older kind. */
typedef struct old_game_state_s
{
    int frames;
    game_record_t *record;
} old_game_state_t;

#endif /* GAME_PLUGIN_H */
