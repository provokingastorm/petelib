/**
 * @file petelib_behavior.h
 * @brief Hierarchical AI behavior system.
 *
 * Modeled on the architecture Bungie described publicly for Halo 2 ("Handling
 * Complexity in the Halo 2 AI", GDC 2005).  This is an independent
 * implementation of those ideas:
 *
 * @par Behavior tree
 * Behaviors form a tree.  Leaves (actions) do the work, composite nodes decide
 * which child runs.  Every node has a relevance test ("could I run right
 * now?").
 *
 * @par Deciders
 * - PRIORITY: prioritized list, re-evaluated every tick; a more important
 *   relevant child interrupts the running one.
 * - SEQUENCE: children in order, then done.
 * - SEQUENCE_LOOP: children in order, forever.
 * - RANDOM: weighted random pick of a relevant child.
 * - ONE_OFF_RANDOM: random pick, but each child runs at most once until all
 *   have been used.
 *
 * @par Impulses
 * A reference to a behavior that lives elsewhere in the tree, letting one
 * behavior appear at several priorities (e.g. "flee" is normally low priority,
 * but an impulse raises it to the top while a grenade is nearby).  The impulse
 * shares the target's state and cooldown.
 *
 * @par Stimuli
 * Event driven behaviors.  A node with a stimulus mask is only relevant while
 * one of those stimuli is active on the actor.  Game code posts stimuli with a
 * duration (e.g. "got shot" for 2 seconds).
 *
 * @par Behavior tags
 * Each node can list the actor states it is meant for (idle, alert, combat, in
 * vehicle, ...).  Nodes whose tags do not match the actor's current tags are
 * skipped without running their relevance tests.
 *
 * @par Styles
 * Character customization.  A style enables or disables individual behaviors
 * and can inherit from a parent style, so "elite" can be "grunt" plus a few
 * changes.
 *
 * @par Memory
 * Each actor remembers, per behavior, whether it ran and when it last stopped.
 * Cooldowns ("grenade at most once every 8 s") and run time limits use that
 * memory.
 *
 * One plib_behavior_tree_t (shared, built once) drives any number of
 * plib_behavior_actor_t (one per character, holds that character's state).
 *
 * @par Usage sketch
 * @code{.c}
 * static plib_behavior_tree_t tree;
 * plib_behavior_tree_init(&tree);
 * const plib_behavior_node_config_t attack_config = {
 *     .name = "attack", .relevance = has_target, .update = attack_update,
 *     .tag_mask = TAG_COMBAT
 * };
 * const int attack = plib_behavior_add_action(&tree, &attack_config);
 * ...
 * plib_behavior_actor_init(&actor, &tree, NULL, &my_enemy);
 *
 * // each frame:
 * plib_behavior_actor_tick(&actor, delta_seconds);
 * @endcode
 *
 * All storage is fixed size (no heap allocation), matching the games.
 */

#ifndef PETELIB_BEHAVIOR_H
#define PETELIB_BEHAVIOR_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /* ========================================================================== */
    /* Limits                                                                     */
    /* ========================================================================== */

#define PLIB_BEHAVIOR_MAX_NODES 128
#define PLIB_BEHAVIOR_MAX_CHILDREN 16   /**< must stay <= 32 (bit masks) */
#define PLIB_BEHAVIOR_MAX_DEPTH 24      /**< guards against impulse cycles */
#define PLIB_BEHAVIOR_MAX_STIMULI 32    /**< stimulus indices 0 .. 31 */
#define PLIB_BEHAVIOR_MAX_STYLE_DEPTH 8 /**< style inheritance chain limit */
#define PLIB_BEHAVIOR_INVALID_NODE (-1) /**< not a node */

    /* ========================================================================== */
    /* Types                                                                      */
    /* ========================================================================== */

    /** @brief Result of running a node. */
    typedef enum plib_behavior_status_e
    {
        PLIB_BEHAVIOR_STATUS_RUNNING,
        PLIB_BEHAVIOR_STATUS_SUCCEEDED,
        PLIB_BEHAVIOR_STATUS_FAILED,
        PLIB_BEHAVIOR_STATUS_INTERRUPTED /**< only ever passed to exit callbacks */
    } plib_behavior_status_t;

    typedef enum plib_behavior_node_type_e
    {
        PLIB_BEHAVIOR_NODE_ACTION,
        PLIB_BEHAVIOR_NODE_PRIORITY,
        PLIB_BEHAVIOR_NODE_SEQUENCE,
        PLIB_BEHAVIOR_NODE_SEQUENCE_LOOP,
        PLIB_BEHAVIOR_NODE_RANDOM,
        PLIB_BEHAVIOR_NODE_ONE_OFF_RANDOM,
        PLIB_BEHAVIOR_NODE_IMPULSE
    } plib_behavior_node_type_t;

/** @name Node flags
 * @{ */
#define PLIB_BEHAVIOR_FLAG_NONE 0u
/** @brief Finishes before a higher priority child may take over. */
#define PLIB_BEHAVIOR_FLAG_NON_INTERRUPTIBLE (1u << 0)
/** @} */

    /** @name Callbacks
     * `context` is the pointer given to plib_behavior_actor_init (usually the
     * game's enemy struct).  Every callback is optional except `update` on
     * action nodes.
     * @{ */

    /**
     * @brief Relevance test: could this node run right now?
     * @param context The actor's context pointer.
     * @return true if the node may run.
     */
    typedef bool (*plib_behavior_relevance_fn)(void *context);

    /**
     * @brief Called when a node starts running, before its first update.
     * @param context The actor's context pointer.
     */
    typedef void (*plib_behavior_enter_fn)(void *context);

    /**
     * @brief Runs an action for one tick.
     * @param context The actor's context pointer.
     * @param delta_seconds Time step in seconds.
     * @return RUNNING to continue next tick, or SUCCEEDED / FAILED to finish.  INTERRUPTED is
     *     treated as FAILED.
     */
    typedef plib_behavior_status_t (*plib_behavior_update_fn)(void *context, float delta_seconds);

    /**
     * @brief Called when a node stops running.
     * @param context The actor's context pointer.
     * @param exit_status How it ended: SUCCEEDED, FAILED or INTERRUPTED.
     */
    typedef void (*plib_behavior_exit_fn)(void *context, plib_behavior_status_t exit_status);
    /** @} */

    /**
     * @brief Everything needed to add a node.
     *
     * Zero means "not used" for every field, so designated initializers only need to name what
     * matters.
     */
    typedef struct plib_behavior_node_config_s
    {
        const char *name; /**< for debugging, may be NULL */
        plib_behavior_relevance_fn relevance;
        plib_behavior_enter_fn enter;
        plib_behavior_update_fn update; /**< action nodes only */
        plib_behavior_exit_fn exit;
        unsigned int tag_mask;      /**< 0 = relevant in any state */
        unsigned int stimulus_mask; /**< 0 = not a stimulus node */
        float cooldown_seconds;     /**< min gap between runs */
        /** @brief 0 = no limit; on timeout the node succeeds. */
        float max_run_seconds;
        unsigned int flags;         /**< PLIB_BEHAVIOR_FLAG_* */
    } plib_behavior_node_config_t;

    /** @brief One node of the shared tree.  Treat as read only; use the functions. */
    typedef struct plib_behavior_node_s
    {
        plib_behavior_node_type_t type;
        plib_behavior_node_config_t config;
        int child_count;
        int children[PLIB_BEHAVIOR_MAX_CHILDREN];
        float child_weights[PLIB_BEHAVIOR_MAX_CHILDREN];
        int impulse_target; /**< impulse nodes only */
    } plib_behavior_node_t;

    typedef struct plib_behavior_tree_s
    {
        plib_behavior_node_t nodes[PLIB_BEHAVIOR_MAX_NODES];
        int node_count;
        int root;
    } plib_behavior_tree_t;

    /** @brief A style's setting for one node. */
    typedef enum plib_behavior_style_setting_e
    {
        PLIB_BEHAVIOR_STYLE_INHERIT, /**< zero: ask the parent style */
        PLIB_BEHAVIOR_STYLE_ENABLE,
        PLIB_BEHAVIOR_STYLE_DISABLE
    } plib_behavior_style_setting_t;

    /** @brief Per character type customization.  Zero initialized = inherit all. */
    typedef struct plib_behavior_style_s
    {
        const struct plib_behavior_style_s *parent; /**< may be NULL */
        unsigned char settings[PLIB_BEHAVIOR_MAX_NODES];
    } plib_behavior_style_t;

    /** @brief What one actor remembers about one node. */
    typedef struct plib_behavior_node_state_s
    {
        bool is_active;
        bool has_run;
        float run_time_seconds;        /**< time in the current run */
        double last_exit_time_seconds; /**< actor time when it last ended */
        int active_child;              /**< node index or INVALID_NODE */
        int active_child_slot;         /**< position in the children list */
        int sequence_slot;
        unsigned int one_off_used_mask; /**< kept across runs on purpose */
    } plib_behavior_node_state_t;

    /** @brief One AI controlled character. */
    typedef struct plib_behavior_actor_s
    {
        const plib_behavior_tree_t *tree;
        const plib_behavior_style_t *style; /**< may be NULL */
        void *context;
        unsigned int active_tags;
        double time_seconds; /**< a float would slow down, then stop, within days */
        float stimulus_remaining_seconds[PLIB_BEHAVIOR_MAX_STIMULI];
        plib_behavior_node_state_t node_states[PLIB_BEHAVIOR_MAX_NODES];
    } plib_behavior_actor_t;

    /** @name Building a tree
     * @{ */

    /**
     * @brief Empties a tree.  Call before adding nodes.
     * @param[out] tree Tree to initialize.  It has no root yet.
     */
    void plib_behavior_tree_init(plib_behavior_tree_t *tree);

    /**
     * @brief Adds an action node.
     * @param tree Tree to add to.
     * @param config The node's configuration.
     * @return The new node index, or #PLIB_BEHAVIOR_INVALID_NODE when the tree is full or the
     *     arguments are invalid.
     */
    int plib_behavior_add_action(plib_behavior_tree_t *tree, const plib_behavior_node_config_t *config);

    /**
     * @brief Adds a decider node.
     * @param tree Tree to add to.
     * @param type Must be one of the decider types (PRIORITY, SEQUENCE, ...).
     * @param config The node's configuration.
     * @return The new node index, or #PLIB_BEHAVIOR_INVALID_NODE when the tree is full or the
     *     arguments are invalid.
     */
    int plib_behavior_add_decider(plib_behavior_tree_t *tree, plib_behavior_node_type_t type,
                                const plib_behavior_node_config_t *config);

    /**
     * @brief Adds an impulse node.
     *
     * The impulse's own relevance (from `config`) gates the target's relevance.
     * @param tree Tree to add to.
     * @param target_node Node the impulse refers to.
     * @param config The node's configuration.
     * @return The new node index, or #PLIB_BEHAVIOR_INVALID_NODE when the tree is full or the
     *     arguments are invalid.
     */
    int plib_behavior_add_impulse(plib_behavior_tree_t *tree, int target_node,
                                const plib_behavior_node_config_t *config);

    /**
     * @brief Appends a child.
     *
     * For PRIORITY, earlier children are more important.
     * @param tree Tree holding both nodes.
     * @param parent_node Decider that receives the child.
     * @param child_node Node to append.
     * @return true on success, false on failure.
     */
    bool plib_behavior_add_child(plib_behavior_tree_t *tree, int parent_node, int child_node);

    /**
     * @brief Appends a child with a weight.
     *
     * For PRIORITY, earlier children are more important.
     * @param tree Tree holding both nodes.
     * @param parent_node Decider that receives the child.
     * @param child_node Node to append.
     * @param weight Only matters for RANDOM / ONE_OFF_RANDOM parents.
     * @return true on success, false on failure.
     */
    bool plib_behavior_add_weighted_child(plib_behavior_tree_t *tree, int parent_node, int child_node,
                                        float weight);

    /**
     * @brief Sets the node where every tick starts.
     * @param tree Tree to change.
     * @param root_node Node index.  An invalid index is ignored.
     */
    void plib_behavior_set_root(plib_behavior_tree_t *tree, int root_node);

    /**
     * @brief Name of a node, for debugging.
     * @param tree Tree holding the node.
     * @param node Node index.
     * @return The configured name, or "?" when the node is invalid or unnamed.
     */
    const char *plib_behavior_get_node_name(const plib_behavior_tree_t *tree, int node);

    /** @} */

    /** @name Styles
     * @{ */

    /**
     * @brief Initializes a style that inherits every setting.
     * @param[out] style Style to initialize.
     * @param parent Style to inherit from, or NULL.  Must outlive `style`.
     */
    void plib_behavior_style_init(plib_behavior_style_t *style, const plib_behavior_style_t *parent);

    /**
     * @brief Overrides one node's setting.
     * @param style Style to change.
     * @param node Node index.  Out of range indices are ignored.
     * @param setting Inherit, enable or disable.
     */
    void plib_behavior_style_set(plib_behavior_style_t *style, int node,
                               plib_behavior_style_setting_t setting);

    /**
     * @brief Does the style allow a node to run?
     *
     * The closest explicit setting up the inheritance chain wins.  Nodes are enabled unless some
     * style says otherwise.
     * @param style Style to query.  NULL enables every node.
     * @param node Node index.
     * @return true if the node is enabled; false if disabled or out of range.
     */
    bool plib_behavior_style_is_enabled(const plib_behavior_style_t *style, int node);

    /** @} */

    /** @name Running actors
     * @{ */

    /**
     * @brief Initializes an actor with nothing running and no active tags or stimuli.
     * @param[out] actor Actor to initialize.
     * @param tree Shared tree to run.  Must outlive the actor.
     * @param style The actor's style, or NULL.  Must outlive the actor.
     * @param context Passed to every callback.
     */
    void plib_behavior_actor_init(plib_behavior_actor_t *actor, const plib_behavior_tree_t *tree,
                                const plib_behavior_style_t *style, void *context);

    /**
     * @brief Advances time, expires stimuli and runs the tree for one frame.
     * @param actor Actor to run.
     * @param delta_seconds Time step in seconds.
     * @return The root's status (SUCCEEDED / FAILED for one tick when it completes; the next tick
     *     starts it again).  FAILED when the actor has no tree.
     */
    plib_behavior_status_t plib_behavior_actor_tick(plib_behavior_actor_t *actor, float delta_seconds);

    /**
     * @brief Stops every running behavior (exit callbacks get INTERRUPTED).
     * @param actor Actor to stop.
     */
    void plib_behavior_actor_stop(plib_behavior_actor_t *actor);

    /**
     * @brief Replaces the actor's active tags.
     * @param actor Actor to change.
     * @param active_tags Bit mask matched against each node's `tag_mask`.
     */
    void plib_behavior_actor_set_tags(plib_behavior_actor_t *actor, unsigned int active_tags);

    /**
     * @brief Activates a stimulus.
     * @param actor Actor that receives the stimulus.
     * @param stimulus_index Stimulus to activate.
     * @param duration_seconds Minimum time the stimulus stays active.
     */
    void plib_behavior_actor_post_stimulus(plib_behavior_actor_t *actor, int stimulus_index,
                                         float duration_seconds);

    /**
     * @brief Is a stimulus active?
     * @param actor Actor to query.
     * @param stimulus_index Stimulus to check.
     * @return true while the stimulus has time left; false if the index is out of range.
     */
    bool plib_behavior_actor_has_stimulus(const plib_behavior_actor_t *actor, int stimulus_index);

    /**
     * @brief Is a node currently running?
     * @param actor Actor to query.
     * @param node Node index.
     * @return true if the node is running; false if not or if the index is invalid.
     */
    bool plib_behavior_actor_is_node_active(const plib_behavior_actor_t *actor, int node);

    /**
     * @brief Writes the running path (root first) into `out_nodes`.
     *
     * Handy for drawing "what is this enemy thinking" debug text.
     * @param actor Actor to query.
     * @param[out] out_nodes Receives the node indices.
     * @param max_nodes Capacity of `out_nodes`.
     * @return The path's length.
     */
    int plib_behavior_actor_get_active_path(const plib_behavior_actor_t *actor, int *out_nodes,
                                          int max_nodes);

    /** @} */

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_BEHAVIOR_H */
