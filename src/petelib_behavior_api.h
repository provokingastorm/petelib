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
 *
 * @par Trees in files
 * `tree_load` reads a tree from a text file, so it can change without building
 * the game again.  One node per line; what is further in belongs to the line
 * above:
 * @verbatim
 * # Comments start with #.  The first node is the root.
 * priority
 *     impulse panic target=flee stimuli=grenade,on_fire
 *     action shoot tags=armed cooldown=2.5
 *     random idle
 *         action look_around weight=3 limit=4
 *         action sing
 *     use patrol
 *
 * # Nodes beside the root run only through `use` and `impulse`.
 * action flee uninterruptible
 * loop patrol
 *     action walk
 *     action wait limit=2
 * @endverbatim
 * - Kinds: `action`, `priority`, `sequence`, `loop`, `random`, `once` (random,
 *   but each child has its turn first) and `impulse`.  `use` puts a node from
 *   elsewhere in the file here as well.
 * - A name connects a node with its functions in the config's `bindings`.  An
 *   action needs one with an `update`; for the others a binding is optional.
 * - Options: `tags`, `stimuli` (names from the config, with commas), `cooldown`
 *   and `limit` (seconds), `weight` (under `random` and `once`),
 *   `uninterruptible`, and `target` for an impulse.
 *
 * While you work on a file, ask tree_has_changed now and then.  Load the file
 * again when it says so, and give the new tree to the actors with
 * actor_set_tree.  When the file has a mistake, the log names the line, and the
 * old tree still works.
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
#define PLIB_BEHAVIOR_API_MINOR 2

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

    /** @brief What the names in a tree file mean.  Only used during the call.  Since 1.2. */
    typedef struct plib_behavior_text_config_s
    {
        uint32_t struct_size; /**< sizeof(plib_behavior_text_config_t) */
        const plib_behavior_binding_t *bindings;
        int32_t binding_count;
        const char *const *tag_names; /**< the first is bit 0 */
        int32_t tag_count;            /**< up to 32 */
        const char *const *stimulus_names; /**< the first is stimulus 0 */
        int32_t stimulus_count;            /**< up to #PLIB_BEHAVIOR_MAX_STIMULI */
    } plib_behavior_text_config_t;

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

        /* Since 1.2. */

        /**
         * @brief Reads a tree from a text file: see "Trees in files" above.
         * @return PLIB_ERROR_CORRUPT_DATA for a mistake in the file; the log names the line.
         */
        plib_result_t (*tree_load)(const plib_core_api_t *core, const char *path, const plib_behavior_text_config_t *config, plib_behavior_graph_t **out_tree);
        /** @brief The same from memory, for example from petelib_assets_api.h.  `name` is for the log. */
        plib_result_t (*tree_parse)(const plib_core_api_t *core, const char *text, size_t size, const char *name, const plib_behavior_text_config_t *config, plib_behavior_graph_t **out_tree);
        /** @brief Has the file of `tree_load` changed?  Says so once per change.  Looks at the disk. */
        bool (*tree_has_changed)(plib_behavior_graph_t *tree);
        /** @brief The first node with this name, for example for style_set, or #PLIB_BEHAVIOR_INVALID_NODE. */
        int32_t (*tree_find_node)(const plib_behavior_graph_t *tree, const char *name);
        /**
         * @brief Gives an actor another tree and style.  Not from inside a node's functions.
         *
         * Stops what it was doing, with `exit`.  Its context, tags and stimuli stay; cooldowns are
         * forgotten.  Afterwards the old tree can be destroyed, when no other actor uses it.
         */
        plib_result_t (*actor_set_tree)(plib_behavior_agent_t *actor, const plib_behavior_graph_t *tree, const plib_behavior_profile_t *style);
        /**
         * @brief Takes the random choices from your stream (see `random_u32` in petelib_core.h).
         *
         * Without one they come from raylib, which all threads and the whole game share.  Replays
         * and actors on other threads need a stream.  It must outlive the actor; NULL for raylib.
         */
        void (*actor_set_random)(plib_behavior_agent_t *actor, uint64_t *stream);
    } plib_behavior_api_t;

    /** @brief The table, for programs that don't use the plugin registry.  Never NULL. */
    const plib_behavior_api_t *plib_behavior_get_api(void);

    /** @brief Behavior trees as a plugin, for plib_plugin_add_static_v2. */
    const plib_plugin_desc_v2_t *plib_behavior_get_plugin_desc(void);

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_BEHAVIOR_API_H */
