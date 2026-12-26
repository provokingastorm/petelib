/**
 * @file petelib_crowd_api.h
 * @brief Characters that walk around each other, as a function table.
 *
 * A path leads around walls, and a crowd leads around everybody else.  Give
 * each agent the next point of its path, and `update` moves them all.
 *
 * @code{.c}
 * crowd->create(core, &config, &guards);
 * crowd->add_agent(guards, &agent_config, &guard);
 * ...
 * crowd->set_goal(guards, guard, path.points[next_point]);  // when the point changes
 * crowd->update(guards, delta_seconds);                     // once per step
 * crowd->get_agent(guards, guard, &view);                   // where it is now
 * @endcode
 *
 * Positions are on the ground: x, and y for a level seen from above.  With a
 * petelib_navigation.h grid, y is the grid's z.
 *
 * Agents look ahead and choose a speed and direction that avoids the others,
 * and expect them to do half of the work.  Where there is no room they push:
 * a crowd can't solve a doorway that two groups want to pass at once.
 *
 * @par Walls
 * With a grid, the middle of an agent stays on open cells.  So block the cells
 * next to a wall too when your agents are wide.
 *
 * @par Threads
 * One thread per crowd.  The grid must not change during `update`.
 */

#ifndef PETELIB_CROWD_API_H
#define PETELIB_CROWD_API_H

#include <stdbool.h>
#include <stdint.h>

#include "petelib_core.h"
#include "petelib_plugin.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define PLIB_CROWD_API_NAME "plib.crowd"
#define PLIB_CROWD_API_MAJOR 1
#define PLIB_CROWD_API_MINOR 0

#define PLIB_CROWD_MAX_AGENTS 65535
#define PLIB_CROWD_NONE 0u /**< not an agent */

    typedef struct plib_crowd_s plib_crowd_t;
    typedef uint32_t plib_crowd_agent_t; /**< stays invalid after remove_agent */

    typedef struct plib_crowd_config_s
    {
        uint32_t struct_size; /**< sizeof(plib_crowd_config_t) */
        int32_t max_agents;   /**< 1 to #PLIB_CROWD_MAX_AGENTS; memory is taken for all of them */
        /** @brief How far agents plan ahead; 0 for 1.5.  More avoids earlier and keeps more distance. */
        float look_ahead_seconds;
        /** @brief Walls, or NULL.  Must outlive the crowd. */
        const struct plib_navigation_grid_s *grid;
    } plib_crowd_config_t;

    typedef struct plib_crowd_agent_config_s
    {
        uint32_t struct_size; /**< sizeof(plib_crowd_agent_config_t) */
        plib_vec2_t position;
        float radius;       /**< above 0 */
        float max_speed;    /**< per second; 0 for one that others only walk around, such as the player */
        float acceleration; /**< per second; 0 to change speed at once */
    } plib_crowd_agent_config_t;

    typedef struct plib_crowd_agent_view_s
    {
        uint32_t struct_size; /**< set it before the call */
        plib_vec2_t position;
        plib_vec2_t velocity; /**< per second, for the facing and the walk animation */
        bool is_at_goal;      /**< true without a goal */
    } plib_crowd_agent_view_t;

    typedef struct plib_crowd_api_s
    {
        uint32_t struct_size;
        plib_result_t (*create)(const plib_core_api_t *core, const plib_crowd_config_t *config, plib_crowd_t **out_crowd);
        void (*destroy)(plib_crowd_t *crowd);
        /** @return PLIB_ERROR_CAPACITY when the crowd is full. */
        plib_result_t (*add_agent)(plib_crowd_t *crowd, const plib_crowd_agent_config_t *config, plib_crowd_agent_t *out_agent);
        plib_result_t (*remove_agent)(plib_crowd_t *crowd, plib_crowd_agent_t agent);
        /** @brief Walks to a point and stops there.  It slows down in time when it has an acceleration. */
        plib_result_t (*set_goal)(plib_crowd_t *crowd, plib_crowd_agent_t agent, plib_vec2_t goal);
        /** @brief Walks this way until told otherwise, instead of to a goal.  Zero stops. */
        plib_result_t (*set_velocity)(plib_crowd_t *crowd, plib_crowd_agent_t agent, plib_vec2_t wanted_velocity);
        /**
         * @brief Puts an agent somewhere, for example after a knockback.
         *
         * For the player, call it every step.  The others use `velocity` to walk around where the
         * player is going.
         */
        plib_result_t (*set_position)(plib_crowd_t *crowd, plib_crowd_agent_t agent, plib_vec2_t position, plib_vec2_t velocity);
        /** @brief Moves everybody.  Call it at fixed steps for the same result every time. */
        plib_result_t (*update)(plib_crowd_t *crowd, float delta_seconds);
        plib_result_t (*get_agent)(const plib_crowd_t *crowd, plib_crowd_agent_t agent, plib_crowd_agent_view_t *out_view);
        int32_t (*get_agent_count)(const plib_crowd_t *crowd);
    } plib_crowd_api_t;

    /** @brief The table, for programs that don't use the plugin registry.  Never NULL. */
    const plib_crowd_api_t *plib_crowd_get_api(void);

    /** @brief Crowds as a plugin, for plib_plugin_add_static_v2. */
    const plib_plugin_desc_v2_t *plib_crowd_get_plugin_desc(void);

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_CROWD_API_H */
