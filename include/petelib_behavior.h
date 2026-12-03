/*
 * petelib_behavior.h
 * ----------------------------------------------------------------------------
 * Hierarchical AI behavior system, modeled on the architecture Bungie
 * described publicly for Halo 2 ("Handling Complexity in the Halo 2 AI",
 * GDC 2005).  This is an independent implementation of those ideas:
 *
 *   Behavior tree    Behaviors form a tree.  Leaves (actions) do the work,
 *                    composite nodes decide which child runs.  Every node
 *                    has a relevance test ("could I run right now?").
 *
 *   Deciders         PRIORITY        prioritized list, re-evaluated every
 *                                    tick; a more important relevant child
 *                                    interrupts the running one.
 *                    SEQUENCE        children in order, then done.
 *                    SEQUENCE_LOOP   children in order, forever.
 *                    RANDOM          weighted random pick of a relevant child.
 *                    ONE_OFF_RANDOM  random pick, but each child runs at
 *                                    most once until all have been used.
 *
 *   Impulses         A reference to a behavior that lives elsewhere in the
 *                    tree, letting one behavior appear at several priorities
 *                    (e.g. "flee" is normally low priority, but an impulse
 *                    raises it to the top while a grenade is nearby).  The
 *                    impulse shares the target's state and cooldown.
 *
 *   Stimuli          Event driven behaviors.  A node with a stimulus mask is
 *                    only relevant while one of those stimuli is active on
 *                    the actor.  Game code posts stimuli with a duration
 *                    (e.g. "got shot" for 2 seconds).
 *
 *   Behavior tags    Each node can list the actor states it is meant for
 *                    (idle, alert, combat, in vehicle, ...).  Nodes whose
 *                    tags do not match the actor's current tags are skipped
 *                    without running their relevance tests.
 *
 *   Styles           Character customization.  A style enables or disables
 *                    individual behaviors and can inherit from a parent
 *                    style, so "elite" can be "grunt" plus a few changes.
 *
 *   Memory           Each actor remembers, per behavior, whether it ran and
 *                    when it last stopped.  Cooldowns ("grenade at most once
 *                    every 8 s") and run time limits use that memory.
 *
 * One pl_behavior_tree_t (shared, built once) drives any number of
 * pl_behavior_actor_t (one per character, holds that character's state).
 *
 * Usage sketch
 *   static pl_behavior_tree_t tree;
 *   pl_behavior_tree_init(&tree);
 *   const pl_behavior_node_config_t attack_config = {
 *       .name = "attack", .relevance = has_target, .update = attack_update,
 *       .tag_mask = TAG_COMBAT
 *   };
 *   const int attack = pl_behavior_add_action(&tree, &attack_config);
 *   ...
 *   pl_behavior_actor_init(&actor, &tree, NULL, &my_enemy);
 *   each frame: pl_behavior_actor_tick(&actor, delta_seconds);
 *
 * All storage is fixed size (no heap allocation), matching the games.
 * ----------------------------------------------------------------------------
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

#define PL_BEHAVIOR_MAX_NODES 128
#define PL_BEHAVIOR_MAX_CHILDREN 16   /* must stay <= 32 (bit masks)   */
#define PL_BEHAVIOR_MAX_DEPTH 24      /* guards against impulse cycles */
#define PL_BEHAVIOR_MAX_STIMULI 32    /* stimulus indices 0 .. 31      */
#define PL_BEHAVIOR_MAX_STYLE_DEPTH 8 /* style inheritance chain limit */
#define PL_BEHAVIOR_INVALID_NODE (-1)

    /* ========================================================================== */
    /* Types                                                                      */
    /* ========================================================================== */

    typedef enum pl_behavior_status_e
    {
        PL_BEHAVIOR_STATUS_RUNNING,
        PL_BEHAVIOR_STATUS_SUCCEEDED,
        PL_BEHAVIOR_STATUS_FAILED,
        PL_BEHAVIOR_STATUS_INTERRUPTED /* only ever passed to exit callbacks  */
    }
    pl_behavior_status_t;

    typedef enum pl_behavior_node_type_e
    {
        PL_BEHAVIOR_NODE_ACTION,
        PL_BEHAVIOR_NODE_PRIORITY,
        PL_BEHAVIOR_NODE_SEQUENCE,
        PL_BEHAVIOR_NODE_SEQUENCE_LOOP,
        PL_BEHAVIOR_NODE_RANDOM,
        PL_BEHAVIOR_NODE_ONE_OFF_RANDOM,
        PL_BEHAVIOR_NODE_IMPULSE
    }
    pl_behavior_node_type_t;

/* Node flags. */
#define PL_BEHAVIOR_FLAG_NONE 0u
#define PL_BEHAVIOR_FLAG_NON_INTERRUPTIBLE                                                         \
    (1u << 0) /* finishes before a                                                                 \
                 higher priority child                                                             \
                 may take over        */

    /* Callbacks.  `context` is the pointer given to pl_behavior_actor_init
     * (usually the game's enemy struct).  Every callback is optional except
     * `update` on action nodes. */
    typedef bool (*pl_behavior_relevance_fn)(void *context);
    typedef void (*pl_behavior_enter_fn)(void *context);
    typedef pl_behavior_status_t (*pl_behavior_update_fn)(void *context, float delta_seconds);
    typedef void (*pl_behavior_exit_fn)(void *context, pl_behavior_status_t exit_status);

    /* Everything needed to add a node.  Zero means "not used" for every field,
     * so designated initializers only need to name what matters. */
    typedef struct pl_behavior_node_config_s
    {
        const char *name; /* for debugging, may be NULL */
        pl_behavior_relevance_fn relevance;
        pl_behavior_enter_fn enter;
        pl_behavior_update_fn update; /* action nodes only          */
        pl_behavior_exit_fn exit;
        unsigned int tag_mask;      /* 0 = relevant in any state  */
        unsigned int stimulus_mask; /* 0 = not a stimulus node    */
        float cooldown_seconds;     /* min gap between runs       */
        float max_run_seconds;      /* 0 = no limit; on timeout
                                       the node succeeds          */
        unsigned int flags;         /* PL_BEHAVIOR_FLAG_*         */
    }
    pl_behavior_node_config_t;

    /* One node of the shared tree.  Treat as read only; use the functions. */
    typedef struct pl_behavior_node_s
    {
        pl_behavior_node_type_t type;
        pl_behavior_node_config_t config;
        int child_count;
        int children[PL_BEHAVIOR_MAX_CHILDREN];
        float child_weights[PL_BEHAVIOR_MAX_CHILDREN];
        int impulse_target; /* impulse nodes only        */
    }
    pl_behavior_node_t;

    typedef struct pl_behavior_tree_s
    {
        pl_behavior_node_t nodes[PL_BEHAVIOR_MAX_NODES];
        int node_count;
        int root;
    }
    pl_behavior_tree_t;

    typedef enum pl_behavior_style_setting_e
    {
        PL_BEHAVIOR_STYLE_INHERIT, /* zero: ask the parent style             */
        PL_BEHAVIOR_STYLE_ENABLE,
        PL_BEHAVIOR_STYLE_DISABLE
    }
    pl_behavior_style_setting_t;

    /* Per character type customization.  Zero initialized = inherit all. */
    typedef struct pl_behavior_style_s
    {
        const struct pl_behavior_style_s *parent; /* may be NULL               */
        unsigned char settings[PL_BEHAVIOR_MAX_NODES];
    }
    pl_behavior_style_t;

    /* What one actor remembers about one node. */
    typedef struct pl_behavior_node_state_s
    {
        bool is_active;
        bool has_run;
        float run_time_seconds;       /* time in the current run        */
        float last_exit_time_seconds; /* actor time when it last ended  */
        int active_child;             /* node index or INVALID_NODE     */
        int active_child_slot;        /* position in the children list  */
        int sequence_slot;
        unsigned int one_off_used_mask; /* kept across runs on purpose    */
    }
    pl_behavior_node_state_t;

    /* One AI controlled character. */
    typedef struct pl_behavior_actor_s
    {
        const pl_behavior_tree_t *tree;
        const pl_behavior_style_t *style; /* may be NULL                    */
        void *context;
        unsigned int active_tags;
        float time_seconds;
        float stimulus_remaining_seconds[PL_BEHAVIOR_MAX_STIMULI];
        pl_behavior_node_state_t node_states[PL_BEHAVIOR_MAX_NODES];
    }
    pl_behavior_actor_t;

    /* ========================================================================== */
    /* Building a tree                                                            */
    /* ========================================================================== */

    void pl_behavior_tree_init(pl_behavior_tree_t *tree);

    /* Each add function returns the new node index, or PL_BEHAVIOR_INVALID_NODE
     * when the tree is full or the arguments are invalid. */
    int pl_behavior_add_action(pl_behavior_tree_t *tree, const pl_behavior_node_config_t *config);

    /* `type` must be one of the decider types (PRIORITY, SEQUENCE, ...). */
    int pl_behavior_add_decider(pl_behavior_tree_t *tree, pl_behavior_node_type_t type,
                                const pl_behavior_node_config_t *config);

    /* The impulse's own relevance (from config) gates the target's relevance. */
    int pl_behavior_add_impulse(pl_behavior_tree_t *tree, int target_node,
                                const pl_behavior_node_config_t *config);

    /* Appends a child.  For PRIORITY, earlier children are more important.
     * Weight only matters for RANDOM / ONE_OFF_RANDOM parents. */
    bool pl_behavior_add_child(pl_behavior_tree_t *tree, int parent_node, int child_node);
    bool pl_behavior_add_weighted_child(pl_behavior_tree_t *tree, int parent_node, int child_node,
                                        float weight);

    void pl_behavior_set_root(pl_behavior_tree_t *tree, int root_node);

    const char *pl_behavior_get_node_name(const pl_behavior_tree_t *tree, int node);

    /* ========================================================================== */
    /* Styles                                                                     */
    /* ========================================================================== */

    void pl_behavior_style_init(pl_behavior_style_t *style, const pl_behavior_style_t *parent);
    void pl_behavior_style_set(pl_behavior_style_t *style, int node,
                               pl_behavior_style_setting_t setting);
    bool pl_behavior_style_is_enabled(const pl_behavior_style_t *style, int node);

    /* ========================================================================== */
    /* Running actors                                                             */
    /* ========================================================================== */

    void pl_behavior_actor_init(pl_behavior_actor_t *actor, const pl_behavior_tree_t *tree,
                                const pl_behavior_style_t *style, void *context);

    /* Advances time, expires stimuli and runs the tree for one frame.  Returns
     * the root's status (SUCCEEDED / FAILED for one tick when it completes; the
     * next tick starts it again). */
    pl_behavior_status_t pl_behavior_actor_tick(pl_behavior_actor_t *actor, float delta_seconds);

    /* Stops every running behavior (exit callbacks get INTERRUPTED). */
    void pl_behavior_actor_stop(pl_behavior_actor_t *actor);

    void pl_behavior_actor_set_tags(pl_behavior_actor_t *actor, unsigned int active_tags);

    /* Activates stimulus `stimulus_index` for at least `duration_seconds`. */
    void pl_behavior_actor_post_stimulus(pl_behavior_actor_t *actor, int stimulus_index,
                                         float duration_seconds);
    bool pl_behavior_actor_has_stimulus(const pl_behavior_actor_t *actor, int stimulus_index);

    bool pl_behavior_actor_is_node_active(const pl_behavior_actor_t *actor, int node);

    /* Writes the running path (root first) into out_nodes; returns its length.
     * Handy for drawing "what is this enemy thinking" debug text. */
    int pl_behavior_actor_get_active_path(const pl_behavior_actor_t *actor, int *out_nodes,
                                          int max_nodes);

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_BEHAVIOR_H */
