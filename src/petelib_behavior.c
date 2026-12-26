/**
 * @file petelib_behavior.c
 * @brief Hierarchical AI behavior system.
 *
 * See petelib_behavior.h for an overview of the concepts.
 *
 * @par How a tick works
 * 1. The actor's clock advances and stimuli count down.
 * 2. Starting at the root, every decider picks which child should run,
 *    using is_node_eligible() (style, tags, stimuli, cooldown, relevance).
 * 3. When a decider changes its mind, the old child (and everything below
 *    it) is exited with PLIB_BEHAVIOR_STATUS_INTERRUPTED before the new
 *    child is entered.
 * 4. A node that finishes (succeeds, fails or hits its run time limit) is
 *    exited and its parent decides what that means.
 *
 * @par Cost
 * Relevance tests of deciders look at their children, so very deep trees
 * cost more to evaluate.  The trees in these games are small, so clarity
 * wins over caching here.
 */

#include <stddef.h>
#include <string.h>

#include "petelib_math.h"
#include "petelib_behavior.h"
#include "petelib_behavior_internal.h"

#define PLIB_BEHAVIOR_NO_SLOT (-1)
#define PLIB_BEHAVIOR_DEFAULT_WEIGHT 1.0f
#define PLIB_BEHAVIOR_IMPULSE_SLOT 0 /**< an impulse has one "child" */

/** @brief What every node of one tick needs. */
typedef struct tick_s
{
    float delta_seconds;
    uint64_t *random_stream; /**< NULL for raylib's random numbers */
} tick_t;

/* ========================================================================== */
/* Small helpers                                                              */
/* ========================================================================== */

static bool is_valid_node(const plib_behavior_tree_t *const tree, const int node)
{
    return tree != NULL && node >= 0 && node < tree->node_count;
}

/** @brief Is there a tree with a root to run? */
static bool has_root(const plib_behavior_actor_t *const actor)
{
    return actor != NULL && actor->tree != NULL && is_valid_node(actor->tree, actor->tree->root);
}

static bool is_decider_type(const plib_behavior_node_type_t type)
{
    return type == PLIB_BEHAVIOR_NODE_PRIORITY || type == PLIB_BEHAVIOR_NODE_SEQUENCE ||
           type == PLIB_BEHAVIOR_NODE_SEQUENCE_LOOP || type == PLIB_BEHAVIOR_NODE_RANDOM ||
           type == PLIB_BEHAVIOR_NODE_ONE_OFF_RANDOM;
}

static bool has_flag(const plib_behavior_node_t *const node, const unsigned int flag)
{
    return (node->config.flags & flag) != 0u;
}

static bool has_any_stimulus(const plib_behavior_actor_t *const actor,
                             const unsigned int stimulus_mask)
{
    for (int index = 0; index < PLIB_BEHAVIOR_MAX_STIMULI; ++index)
    {
        if ((stimulus_mask & (1u << index)) != 0u &&
            actor->stimulus_remaining_seconds[index] > 0.0f)
        {
            return true;
        }
    }

    return false;
}

static void reset_node_state(plib_behavior_node_state_t *const state)
{
    const unsigned int kept_one_off_mask = state->one_off_used_mask;

    memset(state, 0, sizeof(*state));

    state->active_child = PLIB_BEHAVIOR_INVALID_NODE;
    state->active_child_slot = PLIB_BEHAVIOR_NO_SLOT;
    state->one_off_used_mask = kept_one_off_mask;
}

/* ========================================================================== */
/* Building a tree                                                            */
/* ========================================================================== */

void plib_behavior_tree_init(plib_behavior_tree_t *const tree)
{
    if (tree == NULL)
    {
        return;
    }

    memset(tree, 0, sizeof(*tree));

    tree->root = PLIB_BEHAVIOR_INVALID_NODE;
}

static int add_node(plib_behavior_tree_t *const tree, const plib_behavior_node_type_t type,
                    const plib_behavior_node_config_t *const config)
{
    if (tree == NULL || tree->node_count >= PLIB_BEHAVIOR_MAX_NODES)
    {
        return PLIB_BEHAVIOR_INVALID_NODE;
    }

    const int index = tree->node_count;
    plib_behavior_node_t *const node = &tree->nodes[index];

    memset(node, 0, sizeof(*node));

    node->type = type;
    node->impulse_target = PLIB_BEHAVIOR_INVALID_NODE;

    if (config != NULL)
    {
        node->config = *config;
    }

    tree->node_count += 1;
    return index;
}

int plib_behavior_add_action(plib_behavior_tree_t *const tree,
                           const plib_behavior_node_config_t *const config)
{
    if (config == NULL || config->update == NULL)
    {
        return PLIB_BEHAVIOR_INVALID_NODE; /* an action must do something */
    }

    return add_node(tree, PLIB_BEHAVIOR_NODE_ACTION, config);
}

int plib_behavior_add_decider(plib_behavior_tree_t *const tree, const plib_behavior_node_type_t type,
                            const plib_behavior_node_config_t *const config)
{
    if (!is_decider_type(type))
    {
        return PLIB_BEHAVIOR_INVALID_NODE;
    }

    return add_node(tree, type, config);
}

int plib_behavior_add_impulse(plib_behavior_tree_t *const tree, const int target_node,
                            const plib_behavior_node_config_t *const config)
{
    if (!is_valid_node(tree, target_node))
    {
        return PLIB_BEHAVIOR_INVALID_NODE;
    }

    const int index = add_node(tree, PLIB_BEHAVIOR_NODE_IMPULSE, config);

    if (index != PLIB_BEHAVIOR_INVALID_NODE)
    {
        tree->nodes[index].impulse_target = target_node;
    }

    return index;
}

bool plib_behavior_add_weighted_child(plib_behavior_tree_t *const tree, const int parent_node,
                                    const int child_node, const float weight)
{
    if (!is_valid_node(tree, parent_node) || !is_valid_node(tree, child_node) ||
        parent_node == child_node || weight <= 0.0f)
    {
        return false;
    }

    plib_behavior_node_t *const parent = &tree->nodes[parent_node];

    if (!is_decider_type(parent->type) || parent->child_count >= PLIB_BEHAVIOR_MAX_CHILDREN)
    {
        return false;
    }

    parent->children[parent->child_count] = child_node;
    parent->child_weights[parent->child_count] = weight;
    parent->child_count += 1;
    return true;
}

bool plib_behavior_add_child(plib_behavior_tree_t *const tree, const int parent_node,
                           const int child_node)
{
    return plib_behavior_add_weighted_child(tree, parent_node, child_node, PLIB_BEHAVIOR_DEFAULT_WEIGHT);
}

void plib_behavior_set_root(plib_behavior_tree_t *const tree, const int root_node)
{
    if (is_valid_node(tree, root_node))
    {
        tree->root = root_node;
    }
}

const char *plib_behavior_get_node_name(const plib_behavior_tree_t *const tree, const int node)
{
    if (!is_valid_node(tree, node) || tree->nodes[node].config.name == NULL)
    {
        return "?";
    }

    return tree->nodes[node].config.name;
}

/* ========================================================================== */
/* Styles                                                                     */
/* ========================================================================== */

void plib_behavior_style_init(plib_behavior_style_t *const style,
                            const plib_behavior_style_t *const parent)
{
    if (style == NULL)
    {
        return;
    }

    memset(style, 0, sizeof(*style));

    style->parent = parent;
}

void plib_behavior_style_set(plib_behavior_style_t *const style, const int node,
                           const plib_behavior_style_setting_t setting)
{
    if (style == NULL || node < 0 || node >= PLIB_BEHAVIOR_MAX_NODES)
    {
        return;
    }

    style->settings[node] = (unsigned char)setting;
}

/**
 * @brief Walks up the inheritance chain; the closest explicit setting wins.
 *
 * Behaviors are enabled unless some style says otherwise.
 */
bool plib_behavior_style_is_enabled(const plib_behavior_style_t *const style, const int node)
{
    if (node < 0 || node >= PLIB_BEHAVIOR_MAX_NODES)
    {
        return false;
    }

    const plib_behavior_style_t *current = style;

    for (int depth = 0; current != NULL && depth < PLIB_BEHAVIOR_MAX_STYLE_DEPTH; ++depth)
    {
        const plib_behavior_style_setting_t setting = (plib_behavior_style_setting_t)current->settings[node];

        if (setting == PLIB_BEHAVIOR_STYLE_ENABLE)
        {
            return true;
        }

        if (setting == PLIB_BEHAVIOR_STYLE_DISABLE)
        {
            return false;
        }

        current = current->parent;
    }

    return true;
}

/* ========================================================================== */
/* Eligibility                                                                */
/* ========================================================================== */

static bool is_node_eligible(const plib_behavior_actor_t *const actor, const int node_index,
                             const int depth);

static bool has_eligible_child(const plib_behavior_actor_t *const actor,
                               const plib_behavior_node_t *const node, const int depth)
{
    for (int slot = 0; slot < node->child_count; ++slot)
    {
        if (is_node_eligible(actor, node->children[slot], depth + 1))
        {
            return true;
        }
    }

    return false;
}

/**
 * @brief Could this node run right now?
 *
 * Cheap checks (style, tags, stimuli, cooldown) run before the game's relevance callback.
 */
static bool is_node_eligible(const plib_behavior_actor_t *const actor, const int node_index,
                             const int depth)
{
    if (depth > PLIB_BEHAVIOR_MAX_DEPTH)
    {
        return false; /* impulse cycle or absurdly deep tree */
    }

    const plib_behavior_node_t *const node = &actor->tree->nodes[node_index];
    const plib_behavior_node_state_t *const state = &actor->node_states[node_index];
    const plib_behavior_node_config_t *const config = &node->config;

    if (!plib_behavior_style_is_enabled(actor->style, node_index))
    {
        return false;
    }

    if (config->tag_mask != 0u && (config->tag_mask & actor->active_tags) == 0u)
    {
        return false;
    }

    if (config->stimulus_mask != 0u && !has_any_stimulus(actor, config->stimulus_mask))
    {
        return false;
    }

    /* Cooldowns only stop a behavior from starting, never a running one. */
    const bool is_cooling_down = !state->is_active && state->has_run && config->cooldown_seconds > 0.0f && actor->time_seconds - state->last_exit_time_seconds < config->cooldown_seconds;

    if (is_cooling_down)
    {
        return false;
    }

    if (config->relevance != NULL && !config->relevance(actor->context))
    {
        return false;
    }

    switch (node->type)
    {
    case PLIB_BEHAVIOR_NODE_ACTION:
        return true;
    case PLIB_BEHAVIOR_NODE_IMPULSE:
        return is_node_eligible(actor, node->impulse_target, depth + 1);
    default:
        return has_eligible_child(actor, node, depth);
    }
}

/* ========================================================================== */
/* Entering and exiting                                                       */
/* ========================================================================== */

static void enter_node(plib_behavior_actor_t *const actor, const int node_index)
{
    const plib_behavior_node_t *const node = &actor->tree->nodes[node_index];
    plib_behavior_node_state_t *const state = &actor->node_states[node_index];

    reset_node_state(state);

    state->is_active = true;
    state->has_run = true;

    if (node->config.enter != NULL)
    {
        node->config.enter(actor->context);
    }
}

/** @brief Exits a node after first exiting its running child (deepest first). */
static void exit_node(plib_behavior_actor_t *const actor, const int node_index,
                      const plib_behavior_status_t exit_status)
{
    const plib_behavior_node_t *const node = &actor->tree->nodes[node_index];
    plib_behavior_node_state_t *const state = &actor->node_states[node_index];

    if (!state->is_active)
    {
        return;
    }

    if (state->active_child != PLIB_BEHAVIOR_INVALID_NODE)
    {
        exit_node(actor, state->active_child, PLIB_BEHAVIOR_STATUS_INTERRUPTED);
    }

    state->is_active = false;
    state->active_child = PLIB_BEHAVIOR_INVALID_NODE;
    state->active_child_slot = PLIB_BEHAVIOR_NO_SLOT;
    state->last_exit_time_seconds = actor->time_seconds;

    if (node->config.exit != NULL)
    {
        node->config.exit(actor->context, exit_status);
    }
}

/** @brief Interrupts the running child of `state`, if there is one. */
static void interrupt_active_child(plib_behavior_actor_t *const actor,
                                   plib_behavior_node_state_t *const state)
{
    if (state->active_child != PLIB_BEHAVIOR_INVALID_NODE)
    {
        exit_node(actor, state->active_child, PLIB_BEHAVIOR_STATUS_INTERRUPTED);

        state->active_child = PLIB_BEHAVIOR_INVALID_NODE;
        state->active_child_slot = PLIB_BEHAVIOR_NO_SLOT;
    }
}

/**
 * @brief A running child keeps going while it stays eligible, or regardless when it is flagged non
 * interruptible.
 */
static bool should_keep_active_child(const plib_behavior_actor_t *const actor,
                                     const plib_behavior_node_state_t *const state, const int depth)
{
    const int child = state->active_child;
    return has_flag(&actor->tree->nodes[child], PLIB_BEHAVIOR_FLAG_NON_INTERRUPTIBLE) || is_node_eligible(actor, child, depth + 1);
}

/* ========================================================================== */
/* Ticking                                                                    */
/* ========================================================================== */

static plib_behavior_status_t tick_node(plib_behavior_actor_t *const actor, const int node_index,
                                      const tick_t *const tick, const int depth);

/** @brief Runs one child of a decider and clears it once it has finished. */
static plib_behavior_status_t tick_child(plib_behavior_actor_t *const actor,
                                       plib_behavior_node_state_t *const state, const int slot,
                                       const int child, const tick_t *const tick, const int depth)
{
    state->active_child = child;
    state->active_child_slot = slot;
    const plib_behavior_status_t status = tick_node(actor, child, tick, depth + 1);

    if (status != PLIB_BEHAVIOR_STATUS_RUNNING)
    {
        state->active_child = PLIB_BEHAVIOR_INVALID_NODE;
        state->active_child_slot = PLIB_BEHAVIOR_NO_SLOT;
    }

    return status;
}

/**
 * @brief Prioritized list: the first eligible child runs, and a more important child that becomes
 * eligible interrupts a less important one.
 */
static plib_behavior_status_t tick_priority(plib_behavior_actor_t *const actor,
                                          const plib_behavior_node_t *const node,
                                          plib_behavior_node_state_t *const state,
                                          const tick_t *const tick, const int depth)
{
    int chosen_slot = PLIB_BEHAVIOR_NO_SLOT;

    const bool is_child_locked = state->active_child != PLIB_BEHAVIOR_INVALID_NODE && has_flag(&actor->tree->nodes[state->active_child], PLIB_BEHAVIOR_FLAG_NON_INTERRUPTIBLE);

    if (is_child_locked)
    {
        chosen_slot = state->active_child_slot;
    }
    else
    {
        for (int slot = 0; slot < node->child_count; ++slot)
        {
            if (is_node_eligible(actor, node->children[slot], depth + 1))
            {
                chosen_slot = slot;
                break;
            }
        }
    }

    if (chosen_slot != state->active_child_slot)
    {
        interrupt_active_child(actor, state);
    }

    if (chosen_slot == PLIB_BEHAVIOR_NO_SLOT)
    {
        return PLIB_BEHAVIOR_STATUS_FAILED;
    }

    return tick_child(actor, state, chosen_slot, node->children[chosen_slot], tick, depth);
}

/**
 * @brief Sequence: children run in order, ineligible ones are skipped.
 *
 * A failed child fails the sequence. One child starts per tick at most.
 */
static plib_behavior_status_t tick_sequence(plib_behavior_actor_t *const actor,
                                          const plib_behavior_node_t *const node,
                                          plib_behavior_node_state_t *const state,
                                          const tick_t *const tick, const int depth,
                                          const bool loops)
{
    if (state->active_child != PLIB_BEHAVIOR_INVALID_NODE &&
        !should_keep_active_child(actor, state, depth))
    {
        interrupt_active_child(actor, state);
        return PLIB_BEHAVIOR_STATUS_FAILED;
    }

    if (state->active_child == PLIB_BEHAVIOR_INVALID_NODE)
    {
        bool found_child = false;

        for (int skipped = 0; skipped <= node->child_count && !found_child; ++skipped)
        {
            if (state->sequence_slot >= node->child_count)
            {
                if (!loops)
                {
                    return PLIB_BEHAVIOR_STATUS_SUCCEEDED;
                }

                state->sequence_slot = 0;
            }

            if (is_node_eligible(actor, node->children[state->sequence_slot], depth + 1))
            {
                found_child = true;
            }
            else
            {
                state->sequence_slot += 1;
            }
        }

        if (!found_child)
        {
            return PLIB_BEHAVIOR_STATUS_FAILED; /* looping, nothing eligible */
        }
    }

    const int slot = state->sequence_slot;
    const plib_behavior_status_t status = tick_child(actor, state, slot, node->children[slot], tick, depth);

    if (status == PLIB_BEHAVIOR_STATUS_SUCCEEDED)
    {
        state->sequence_slot += 1;

        if (!loops && state->sequence_slot >= node->child_count)
        {
            return PLIB_BEHAVIOR_STATUS_SUCCEEDED;
        }

        return PLIB_BEHAVIOR_STATUS_RUNNING;
    }

    return status;
}

/**
 * @brief Weighted random choice among eligible children.
 *
 * With `one_off`, a child that already ran is skipped until every child has had its turn.
 */
static int pick_random_slot(const plib_behavior_actor_t *const actor, const plib_behavior_node_t *const node, const unsigned int excluded_mask, uint64_t *const stream, const int depth)
{
    bool is_candidate[PLIB_BEHAVIOR_MAX_CHILDREN] = { false };
    float total_weight = 0.0f;

    for (int slot = 0; slot < node->child_count; ++slot)
    {
        const bool is_excluded = (excluded_mask & (1u << slot)) != 0u;

        if (!is_excluded && is_node_eligible(actor, node->children[slot], depth + 1))
        {
            is_candidate[slot] = true;
            total_weight += node->child_weights[slot];
        }
    }

    if (total_weight <= 0.0f)
    {
        return PLIB_BEHAVIOR_NO_SLOT;
    }

    float roll = (stream != NULL) ? plib_random_float_range_from(stream, 0.0f, total_weight) : plib_random_float_range(0.0f, total_weight);
    int last_candidate = PLIB_BEHAVIOR_NO_SLOT;

    for (int slot = 0; slot < node->child_count; ++slot)
    {
        if (!is_candidate[slot])
        {
            continue;
        }

        last_candidate = slot;
        roll -= node->child_weights[slot];

        if (roll <= 0.0f)
        {
            return slot;
        }
    }

    return last_candidate; /* float rounding landed past the end */
}

static plib_behavior_status_t tick_random(plib_behavior_actor_t *const actor,
                                        const plib_behavior_node_t *const node,
                                        plib_behavior_node_state_t *const state,
                                        const tick_t *const tick, const int depth,
                                        const bool one_off)
{
    if (state->active_child != PLIB_BEHAVIOR_INVALID_NODE &&
        !should_keep_active_child(actor, state, depth))
    {
        interrupt_active_child(actor, state);
        return PLIB_BEHAVIOR_STATUS_FAILED;
    }

    if (state->active_child == PLIB_BEHAVIOR_INVALID_NODE)
    {
        const unsigned int excluded_mask = one_off ? state->one_off_used_mask : 0u;
        int slot = pick_random_slot(actor, node, excluded_mask, tick->random_stream, depth);

        if (slot == PLIB_BEHAVIOR_NO_SLOT && one_off && excluded_mask != 0u)
        {
            /* Everyone eligible has had a turn: start a new round. */
            state->one_off_used_mask = 0u;
            slot = pick_random_slot(actor, node, 0u, tick->random_stream, depth);
        }

        if (slot == PLIB_BEHAVIOR_NO_SLOT)
        {
            return PLIB_BEHAVIOR_STATUS_FAILED;
        }

        if (one_off)
        {
            state->one_off_used_mask |= 1u << slot;
        }

        state->active_child_slot = slot;
        state->active_child = node->children[slot];
    }

    return tick_child(actor, state, state->active_child_slot, state->active_child, tick, depth);
}

/** @brief An impulse runs its target behavior in the impulse's place. */
static plib_behavior_status_t tick_impulse(plib_behavior_actor_t *const actor,
                                         const plib_behavior_node_t *const node,
                                         plib_behavior_node_state_t *const state,
                                         const tick_t *const tick, const int depth)
{
    const int target = node->impulse_target;

    /* Siblings were already exited, so an active target that is not ours
     * must be one of our ancestors: refuse to recurse into it. */
    if (actor->node_states[target].is_active && state->active_child != target)
    {
        return PLIB_BEHAVIOR_STATUS_FAILED;
    }

    return tick_child(actor, state, PLIB_BEHAVIOR_IMPULSE_SLOT, target, tick, depth);
}

static plib_behavior_status_t tick_node(plib_behavior_actor_t *const actor, const int node_index,
                                      const tick_t *const tick, const int depth)
{
    if (depth > PLIB_BEHAVIOR_MAX_DEPTH)
    {
        return PLIB_BEHAVIOR_STATUS_FAILED;
    }

    const plib_behavior_node_t *const node = &actor->tree->nodes[node_index];
    plib_behavior_node_state_t *const state = &actor->node_states[node_index];

    if (!state->is_active)
    {
        enter_node(actor, node_index);
    }

    state->run_time_seconds += tick->delta_seconds;

    plib_behavior_status_t status = PLIB_BEHAVIOR_STATUS_FAILED;
    const float max_run_seconds = node->config.max_run_seconds;

    if (max_run_seconds > 0.0f && state->run_time_seconds >= max_run_seconds)
    {
        status = PLIB_BEHAVIOR_STATUS_SUCCEEDED; /* ran its allotted time */
    }
    else
    {
        switch (node->type)
        {
        case PLIB_BEHAVIOR_NODE_ACTION:
            status = node->config.update(actor->context, tick->delta_seconds);
            break;

        case PLIB_BEHAVIOR_NODE_PRIORITY:
            status = tick_priority(actor, node, state, tick, depth);
            break;

        case PLIB_BEHAVIOR_NODE_SEQUENCE:
            status = tick_sequence(actor, node, state, tick, depth, false);
            break;

        case PLIB_BEHAVIOR_NODE_SEQUENCE_LOOP:
            status = tick_sequence(actor, node, state, tick, depth, true);
            break;

        case PLIB_BEHAVIOR_NODE_RANDOM:
            status = tick_random(actor, node, state, tick, depth, false);
            break;

        case PLIB_BEHAVIOR_NODE_ONE_OFF_RANDOM:
            status = tick_random(actor, node, state, tick, depth, true);
            break;

        case PLIB_BEHAVIOR_NODE_IMPULSE:
            status = tick_impulse(actor, node, state, tick, depth);
            break;
        }
    }

    /* An action reporting INTERRUPTED is treated as a plain failure. */
    if (status == PLIB_BEHAVIOR_STATUS_INTERRUPTED)
    {
        status = PLIB_BEHAVIOR_STATUS_FAILED;
    }

    if (status != PLIB_BEHAVIOR_STATUS_RUNNING)
    {
        exit_node(actor, node_index, status);
    }

    return status;
}

/* ========================================================================== */
/* Actors                                                                     */
/* ========================================================================== */

void plib_behavior_actor_init(plib_behavior_actor_t *const actor, const plib_behavior_tree_t *const tree,
                            const plib_behavior_style_t *const style, void *const context)
{
    if (actor == NULL)
    {
        return;
    }

    memset(actor, 0, sizeof(*actor));

    actor->tree = tree;
    actor->style = style;
    actor->context = context;

    for (int index = 0; index < PLIB_BEHAVIOR_MAX_NODES; ++index)
    {
        reset_node_state(&actor->node_states[index]);
    }
}

plib_behavior_status_t plib_behavior_actor_tick(plib_behavior_actor_t *const actor, const float delta_seconds)
{
    return plib_behavior_actor_tick_random(actor, delta_seconds, NULL);
}

plib_behavior_status_t plib_behavior_actor_tick_random(plib_behavior_actor_t *const actor, const float delta_seconds, uint64_t *const random_stream)
{
    const tick_t tick = { .delta_seconds = delta_seconds, .random_stream = random_stream };

    if (!has_root(actor))
    {
        return PLIB_BEHAVIOR_STATUS_FAILED;
    }

    actor->time_seconds += delta_seconds;

    for (int index = 0; index < PLIB_BEHAVIOR_MAX_STIMULI; ++index)
    {
        float *const remaining = &actor->stimulus_remaining_seconds[index];
        *remaining = (*remaining > delta_seconds) ? *remaining - delta_seconds : 0.0f;
    }

    const int root = actor->tree->root;

    if (!is_node_eligible(actor, root, 0))
    {
        exit_node(actor, root, PLIB_BEHAVIOR_STATUS_INTERRUPTED);
        return PLIB_BEHAVIOR_STATUS_FAILED;
    }

    return tick_node(actor, root, &tick, 0);
}

void plib_behavior_actor_stop(plib_behavior_actor_t *const actor)
{
    if (has_root(actor))
    {
        exit_node(actor, actor->tree->root, PLIB_BEHAVIOR_STATUS_INTERRUPTED);
    }
}

void plib_behavior_actor_set_tags(plib_behavior_actor_t *const actor, const unsigned int active_tags)
{
    if (actor != NULL)
    {
        actor->active_tags = active_tags;
    }
}

void plib_behavior_actor_post_stimulus(plib_behavior_actor_t *const actor, const int stimulus_index,
                                     const float duration_seconds)
{
    if (actor == NULL || stimulus_index < 0 || stimulus_index >= PLIB_BEHAVIOR_MAX_STIMULI)
    {
        return;
    }

    float *const remaining = &actor->stimulus_remaining_seconds[stimulus_index];

    if (duration_seconds > *remaining)
    {
        *remaining = duration_seconds;
    }
}

bool plib_behavior_actor_has_stimulus(const plib_behavior_actor_t *const actor,
                                    const int stimulus_index)
{
    if (actor == NULL || stimulus_index < 0 || stimulus_index >= PLIB_BEHAVIOR_MAX_STIMULI)
    {
        return false;
    }

    return actor->stimulus_remaining_seconds[stimulus_index] > 0.0f;
}

bool plib_behavior_actor_is_node_active(const plib_behavior_actor_t *const actor, const int node)
{
    return actor != NULL && is_valid_node(actor->tree, node) && actor->node_states[node].is_active;
}

int plib_behavior_actor_get_active_path(const plib_behavior_actor_t *const actor, int *const out_nodes,
                                      const int max_nodes)
{
    if (out_nodes == NULL || !has_root(actor))
    {
        return 0;
    }

    int count = 0;
    int node = actor->tree->root;

    while (node != PLIB_BEHAVIOR_INVALID_NODE && count < max_nodes &&
           actor->node_states[node].is_active)
    {
        out_nodes[count] = node;
        count += 1;
        node = actor->node_states[node].active_child;
    }

    return count;
}
