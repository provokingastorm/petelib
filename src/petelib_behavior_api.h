/**
 * @file petelib_behavior_api.h
 * @brief Behavior trees as a function table.
 *
 * See petelib_behavior.h for what trees, styles and actors are.  Trees and
 * styles are shared between actors and must outlive them.  One thread per
 * actor; nothing else may change its tree meanwhile.
 *
 * @par Reloading
 * A tree holds functions of the plugin that built it, and those move when it is
 * reloaded.  So every node with a function needs a name.  In `resume`, call
 * tree_bind with the names and the new functions: the tree, its actors and what
 * they are doing all go on.
 */

#ifndef PETELIB_BEHAVIOR_API_H
#define PETELIB_BEHAVIOR_API_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "petelib_core.h"
#include "petelib_plugin.h"

#include "petelib_behavior.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define PLIB_BEHAVIOR_API_NAME "plib.behavior"
#define PLIB_BEHAVIOR_API_MAJOR 1
#define PLIB_BEHAVIOR_API_MINOR 1

#define PLIB_BEHAVIOR_MAX_NAME 32

    typedef struct plib_behavior_graph_s plib_behavior_graph_t;     /**< a tree */
    typedef struct plib_behavior_profile_s plib_behavior_profile_t; /**< a style */
    typedef struct plib_behavior_agent_s plib_behavior_agent_t;     /**< an actor */

    /** @brief The functions of every node called `name`. */
    typedef struct plib_behavior_binding_s
    {
        const char *name;
        plib_behavior_relevance_fn relevance;
        plib_behavior_enter_fn enter;
        plib_behavior_update_fn update;
        plib_behavior_exit_fn exit;
    } plib_behavior_binding_t;

    /** @brief How a node is built, for tools.  Since 1.1. */
    typedef struct plib_behavior_node_info_s
    {
        uint32_t struct_size; /**< set it before the call */
        const char *name;     /**< "?" without one; valid as long as the tree */
        plib_behavior_node_type_t type;
        int32_t target; /**< what an impulse refers to, or #PLIB_BEHAVIOR_INVALID_NODE */
        int32_t child_count;
        int32_t children[PLIB_BEHAVIOR_MAX_CHILDREN];
    } plib_behavior_node_info_t;

    /**
     * @brief What a node is doing for one actor, for tools.  Since 1.1.
     *
     * A node only starts when `is_enabled`, `has_tags` and `has_stimulus` are true, no cooldown is
     * left, and its own relevance test agrees.  That test isn't run here, because it is the
     * game's code.
     */
    typedef struct plib_behavior_node_view_s
    {
        uint32_t struct_size; /**< set it before the call */
        bool is_active;
        bool has_run;
        bool is_enabled;   /**< by the actor's style */
        bool has_tags;     /**< the actor has one of the node's tags, or it needs none */
        bool has_stimulus; /**< one of the node's stimuli is active, or it needs none */
        float run_seconds;           /**< in this run; 0 when not active */
        float seconds_since_run;     /**< since it last ended; 0 when active or never run */
        float cooldown_seconds_left; /**< 0 when it may start */
    } plib_behavior_node_view_t;

    typedef struct plib_behavior_api_s
    {
        uint32_t struct_size;

        plib_result_t (*tree_create)(const plib_core_api_t *core, plib_behavior_graph_t **out_tree);
        void (*tree_destroy)(plib_behavior_graph_t *tree);
        /** @brief Adds an action.  Names are copied, and needed when the node has functions. */
        plib_result_t (*tree_add_action)(plib_behavior_graph_t *tree, const plib_behavior_node_config_t *config, int32_t *out_node);
        plib_result_t (*tree_add_decider)(plib_behavior_graph_t *tree, plib_behavior_node_type_t type,
                                          const plib_behavior_node_config_t *config, int32_t *out_node);
        plib_result_t (*tree_add_impulse)(plib_behavior_graph_t *tree, int32_t target, const plib_behavior_node_config_t *config, int32_t *out_node);
        /** @brief `weight` is above 0 and only matters under a random decider; 1 is usual. */
        plib_result_t (*tree_add_child)(plib_behavior_graph_t *tree, int32_t parent, int32_t child, float weight);
        plib_result_t (*tree_set_root)(plib_behavior_graph_t *tree, int32_t node);
        /**
         * @brief Replaces every node's functions, after a reload.
         * @return PLIB_ERROR_NOT_FOUND, with the name in the log and nothing changed, when a node
         *     that has functions is not in the list or would lose one.
         */
        plib_result_t (*tree_bind)(plib_behavior_graph_t *tree, const plib_behavior_binding_t *bindings, int32_t binding_count);
        const char *(*tree_get_node_name)(const plib_behavior_graph_t *tree, int32_t node); /**< "?" without one */

        plib_result_t (*style_create)(const plib_core_api_t *core, const plib_behavior_profile_t *parent, plib_behavior_profile_t **out_style);
        void (*style_destroy)(plib_behavior_profile_t *style);
        plib_result_t (*style_set)(plib_behavior_profile_t *style, int32_t node, plib_behavior_style_setting_t setting);

        /** @brief Creates an actor.  `style` may be NULL; `context` goes to the node functions. */
        plib_result_t (*actor_create)(const plib_core_api_t *core, const plib_behavior_graph_t *tree, const plib_behavior_profile_t *style,
                                      void *context, plib_behavior_agent_t **out_actor);
        /** @brief Frees the actor without calling `exit`; call actor_stop first for that. */
        void (*actor_destroy)(plib_behavior_agent_t *actor);
        void (*actor_set_context)(plib_behavior_agent_t *actor, void *context);
        plib_behavior_status_t (*actor_tick)(plib_behavior_agent_t *actor, float delta_seconds);
        void (*actor_stop)(plib_behavior_agent_t *actor);
        void (*actor_set_tags)(plib_behavior_agent_t *actor, uint32_t active_tags);
        plib_result_t (*actor_post_stimulus)(plib_behavior_agent_t *actor, int32_t stimulus, float duration_seconds);
        bool (*actor_has_stimulus)(const plib_behavior_agent_t *actor, int32_t stimulus);
        bool (*actor_is_node_active)(const plib_behavior_agent_t *actor, int32_t node);
        /** @brief The active nodes from the root down.  @return How many were written. */
        int32_t (*actor_get_active_path)(const plib_behavior_agent_t *actor, int32_t *out_nodes, int32_t capacity);

        /* Since 1.1, for tools such as `draw_behavior` in petelib_devtools_api.h. */
        int32_t (*tree_get_node_count)(const plib_behavior_graph_t *tree);
        int32_t (*tree_get_root)(const plib_behavior_graph_t *tree); /**< #PLIB_BEHAVIOR_INVALID_NODE without one */
        plib_result_t (*tree_get_node)(const plib_behavior_graph_t *tree, int32_t node, plib_behavior_node_info_t *out_info);
        const plib_behavior_graph_t *(*actor_get_tree)(const plib_behavior_agent_t *actor);
        plib_result_t (*actor_get_node_view)(const plib_behavior_agent_t *actor, int32_t node, plib_behavior_node_view_t *out_view);
    } plib_behavior_api_t;

    /** @brief The table, for programs that don't use the plugin registry.  Never NULL. */
    const plib_behavior_api_t *plib_behavior_get_api(void);

    /** @brief Behavior trees as a plugin, for plib_plugin_add_static_v2. */
    const plib_plugin_desc_v2_t *plib_behavior_get_plugin_desc(void);

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_BEHAVIOR_API_H */
