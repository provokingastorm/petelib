/**
 * @file petelib_behavior_api.c
 * @brief Behavior trees as a plugin (see petelib_behavior_api.h).
 */

#include <stdio.h>

#include "petelib_behavior_api.h"
#include "petelib_behavior_internal.h"
#include "petelib_internal.h"
#include "petelib_os.h"

#define MESSAGE_SIZE 160
#define MAX_FILE_SIZE (1024 * 1024)

struct plib_behavior_graph_s
{
    const plib_core_api_t *core;
    plib_behavior_tree_t tree;
    char names[PLIB_BEHAVIOR_MAX_NODES][PLIB_BEHAVIOR_MAX_NAME]; /**< the caller's may vanish in a reload */
    char path[PLIB_OS_MAX_PATH];                                  /**< empty when it isn't from a file */
    plib_os_stamp_t stamp;
};

struct plib_behavior_profile_s
{
    const plib_core_api_t *core;
    plib_behavior_style_t style;
};

struct plib_behavior_agent_s
{
    const plib_core_api_t *core;
    const plib_behavior_graph_t *graph;
    plib_behavior_actor_t actor;
    uint64_t *random_stream;
};

/* ========================================================================== */
/* Trees                                                                      */
/* ========================================================================== */

static plib_result_t tree_create(const plib_core_api_t *const core, plib_behavior_graph_t **const out_tree)
{
    if (out_tree != NULL)
    {
        *out_tree = NULL;
    }

    if (core == NULL || out_tree == NULL)
    {
        return plib_internal_bad_call(core, PLIB_BEHAVIOR_API_NAME, "tree_create: a pointer is NULL");
    }

    plib_behavior_graph_t *const graph = (plib_behavior_graph_t *)plib_internal_allocate(core, PLIB_BEHAVIOR_API_NAME, sizeof(*graph));

    if (graph == NULL)
    {
        return PLIB_ERROR_OUT_OF_MEMORY;
    }

    graph->core = core;
    plib_behavior_tree_init(&graph->tree);

    *out_tree = graph;
    return PLIB_OK;
}

static void tree_destroy(plib_behavior_graph_t *const graph)
{
    if (graph != NULL)
    {
        graph->core->release(graph);
    }
}

static bool has_functions(const plib_behavior_node_config_t *const config)
{
    return config->relevance != NULL || config->enter != NULL || config->update != NULL || config->exit != NULL;
}

/** @brief Can a node with this config be added?  `config` may be NULL. */
static plib_result_t check_node(const plib_behavior_graph_t *const graph, const plib_behavior_node_config_t *const config, int32_t *const out_node)
{
    if (out_node != NULL)
    {
        *out_node = PLIB_BEHAVIOR_INVALID_NODE;
    }

    if (graph == NULL || out_node == NULL)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    if (config != NULL && config->name != NULL && strlen(config->name) >= PLIB_BEHAVIOR_MAX_NAME)
    {
        return plib_internal_bad_call(graph->core, PLIB_BEHAVIOR_API_NAME, "a node's name is too long");
    }

    if (config != NULL && has_functions(config) && (config->name == NULL || config->name[0] == '\0'))
    {
        return plib_internal_bad_call(graph->core, PLIB_BEHAVIOR_API_NAME, "a node with functions needs a name");
    }

    return (graph->tree.node_count >= PLIB_BEHAVIOR_MAX_NODES) ? PLIB_ERROR_CAPACITY : PLIB_OK;
}

/** @brief Copies the new node's name and reports its index. */
static plib_result_t finish_node(plib_behavior_graph_t *const graph, const int node, int32_t *const out_node)
{
    if (node == PLIB_BEHAVIOR_INVALID_NODE)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    plib_behavior_node_config_t *const config = &graph->tree.nodes[node].config;

    if (config->name != NULL)
    {
        memcpy(graph->names[node], config->name, strlen(config->name) + 1);

        config->name = graph->names[node];
    }

    *out_node = node;
    return PLIB_OK;
}

static plib_result_t tree_add_action(plib_behavior_graph_t *const graph, const plib_behavior_node_config_t *const config, int32_t *const out_node)
{
    const plib_result_t result = check_node(graph, config, out_node);

    return (result == PLIB_OK) ? finish_node(graph, plib_behavior_add_action(&graph->tree, config), out_node) : result;
}

static plib_result_t tree_add_decider(plib_behavior_graph_t *const graph, const plib_behavior_node_type_t type, const plib_behavior_node_config_t *const config, int32_t *const out_node)
{
    const plib_result_t result = check_node(graph, config, out_node);

    return (result == PLIB_OK) ? finish_node(graph, plib_behavior_add_decider(&graph->tree, type, config), out_node) : result;
}

static plib_result_t tree_add_impulse(plib_behavior_graph_t *const graph, const int32_t target, const plib_behavior_node_config_t *const config, int32_t *const out_node)
{
    const plib_result_t result = check_node(graph, config, out_node);

    return (result == PLIB_OK) ? finish_node(graph, plib_behavior_add_impulse(&graph->tree, target, config), out_node) : result;
}

static bool is_node(const plib_behavior_graph_t *const graph, const int32_t node)
{
    return graph != NULL && node >= 0 && node < graph->tree.node_count;
}

static plib_result_t tree_add_child(plib_behavior_graph_t *const graph, const int32_t parent, const int32_t child, const float weight)
{
    if (!is_node(graph, parent) || !is_node(graph, child))
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    if (graph->tree.nodes[parent].child_count >= PLIB_BEHAVIOR_MAX_CHILDREN)
    {
        return PLIB_ERROR_CAPACITY;
    }

    return plib_behavior_add_weighted_child(&graph->tree, parent, child, weight) ? PLIB_OK : PLIB_ERROR_INVALID_ARGUMENT;
}

static plib_result_t tree_set_root(plib_behavior_graph_t *const graph, const int32_t node)
{
    if (!is_node(graph, node))
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    plib_behavior_set_root(&graph->tree, node);
    return PLIB_OK;
}

static const plib_behavior_binding_t *find_binding(const plib_behavior_binding_t *const bindings, const int32_t binding_count, const char *const name)
{
    for (int32_t index = 0; index < binding_count; ++index)
    {
        if (bindings[index].name != NULL && strcmp(bindings[index].name, name) == 0)
        {
            return &bindings[index];
        }
    }

    return NULL;
}

/** @brief Does the binding have every function that the node has now? */
static bool covers_node(const plib_behavior_binding_t *const binding, const plib_behavior_node_config_t *const config)
{
    return binding != NULL && (config->relevance == NULL || binding->relevance != NULL) && (config->enter == NULL || binding->enter != NULL) && (config->update == NULL || binding->update != NULL) && (config->exit == NULL || binding->exit != NULL);
}

static plib_result_t tree_bind(plib_behavior_graph_t *const graph, const plib_behavior_binding_t *const bindings, const int32_t binding_count)
{
    if (graph == NULL || bindings == NULL || binding_count < 0)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    /* All or nothing: a half-bound tree would call code that is gone. */
    for (int node = 0; node < graph->tree.node_count; ++node)
    {
        const plib_behavior_node_config_t *const config = &graph->tree.nodes[node].config;

        if (has_functions(config) && !covers_node(find_binding(bindings, binding_count, config->name), config))
        {
            char message[MESSAGE_SIZE];

            snprintf(message, sizeof(message), "tree_bind: no complete binding for node '%s'", config->name);
            graph->core->log(PLIB_LOG_ERROR, PLIB_BEHAVIOR_API_NAME, message);
            return PLIB_ERROR_NOT_FOUND;
        }
    }

    for (int node = 0; node < graph->tree.node_count; ++node)
    {
        plib_behavior_node_config_t *const config = &graph->tree.nodes[node].config;

        if (has_functions(config))
        {
            const plib_behavior_binding_t *const binding = find_binding(bindings, binding_count, config->name);

            config->relevance = binding->relevance;
            config->enter = binding->enter;
            config->update = binding->update;
            config->exit = binding->exit;
        }
    }

    return PLIB_OK;
}

static const char *tree_get_node_name(const plib_behavior_graph_t *const graph, const int32_t node)
{
    return plib_behavior_get_node_name((graph != NULL) ? &graph->tree : NULL, node);
}

/* ========================================================================== */
/* Styles                                                                     */
/* ========================================================================== */

static plib_result_t style_create(const plib_core_api_t *const core, const plib_behavior_profile_t *const parent, plib_behavior_profile_t **const out_style)
{
    if (out_style != NULL)
    {
        *out_style = NULL;
    }

    if (core == NULL || out_style == NULL)
    {
        return plib_internal_bad_call(core, PLIB_BEHAVIOR_API_NAME, "style_create: a pointer is NULL");
    }

    plib_behavior_profile_t *const profile = (plib_behavior_profile_t *)plib_internal_allocate(core, PLIB_BEHAVIOR_API_NAME, sizeof(*profile));

    if (profile == NULL)
    {
        return PLIB_ERROR_OUT_OF_MEMORY;
    }

    profile->core = core;
    plib_behavior_style_init(&profile->style, (parent != NULL) ? &parent->style : NULL);

    *out_style = profile;
    return PLIB_OK;
}

static void style_destroy(plib_behavior_profile_t *const profile)
{
    if (profile != NULL)
    {
        profile->core->release(profile);
    }
}

static plib_result_t style_set(plib_behavior_profile_t *const profile, const int32_t node, const plib_behavior_style_setting_t setting)
{
    if (profile == NULL || node < 0 || node >= PLIB_BEHAVIOR_MAX_NODES)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    plib_behavior_style_set(&profile->style, node, setting);
    return PLIB_OK;
}

/* ========================================================================== */
/* Actors                                                                     */
/* ========================================================================== */

static plib_result_t actor_create(const plib_core_api_t *const core, const plib_behavior_graph_t *const graph, const plib_behavior_profile_t *const profile, void *const context, plib_behavior_agent_t **const out_actor)
{
    if (out_actor != NULL)
    {
        *out_actor = NULL;
    }

    if (core == NULL || graph == NULL || out_actor == NULL)
    {
        return plib_internal_bad_call(core, PLIB_BEHAVIOR_API_NAME, "actor_create: a pointer is NULL");
    }

    plib_behavior_agent_t *const agent = (plib_behavior_agent_t *)plib_internal_allocate(core, PLIB_BEHAVIOR_API_NAME, sizeof(*agent));

    if (agent == NULL)
    {
        return PLIB_ERROR_OUT_OF_MEMORY;
    }

    agent->core = core;
    agent->graph = graph;
    plib_behavior_actor_init(&agent->actor, &graph->tree, (profile != NULL) ? &profile->style : NULL, context);

    *out_actor = agent;
    return PLIB_OK;
}

static void actor_destroy(plib_behavior_agent_t *const agent)
{
    if (agent != NULL)
    {
        agent->core->release(agent);
    }
}

static void actor_set_context(plib_behavior_agent_t *const agent, void *const context)
{
    if (agent != NULL)
    {
        agent->actor.context = context;
    }
}

static plib_behavior_status_t actor_tick(plib_behavior_agent_t *const agent, const float delta_seconds)
{
    return (agent != NULL) ? plib_behavior_actor_tick_random(&agent->actor, delta_seconds, agent->random_stream) : PLIB_BEHAVIOR_STATUS_FAILED;
}

static void actor_stop(plib_behavior_agent_t *const agent)
{
    if (agent != NULL)
    {
        plib_behavior_actor_stop(&agent->actor);
    }
}

static void actor_set_tags(plib_behavior_agent_t *const agent, const uint32_t active_tags)
{
    if (agent != NULL)
    {
        plib_behavior_actor_set_tags(&agent->actor, active_tags);
    }
}

static plib_result_t actor_post_stimulus(plib_behavior_agent_t *const agent, const int32_t stimulus, const float duration_seconds)
{
    if (agent == NULL || stimulus < 0 || stimulus >= PLIB_BEHAVIOR_MAX_STIMULI)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    plib_behavior_actor_post_stimulus(&agent->actor, stimulus, duration_seconds);
    return PLIB_OK;
}

static bool actor_has_stimulus(const plib_behavior_agent_t *const agent, const int32_t stimulus)
{
    return agent != NULL && plib_behavior_actor_has_stimulus(&agent->actor, stimulus);
}

static bool actor_is_node_active(const plib_behavior_agent_t *const agent, const int32_t node)
{
    return agent != NULL && plib_behavior_actor_is_node_active(&agent->actor, node);
}

static int32_t actor_get_active_path(const plib_behavior_agent_t *const agent, int32_t *const out_nodes, const int32_t capacity)
{
    return (agent != NULL && out_nodes != NULL && capacity > 0) ? plib_behavior_actor_get_active_path(&agent->actor, out_nodes, capacity) : 0;
}

/* ========================================================================== */
/* For tools                                                                  */
/* ========================================================================== */

static int32_t tree_get_node_count(const plib_behavior_graph_t *const graph)
{
    return (graph != NULL) ? graph->tree.node_count : 0;
}

static int32_t tree_get_root(const plib_behavior_graph_t *const graph)
{
    return (graph != NULL) ? graph->tree.root : PLIB_BEHAVIOR_INVALID_NODE;
}

static plib_result_t tree_get_node(const plib_behavior_graph_t *const graph, const int32_t node, plib_behavior_node_info_t *const out_info)
{
    if (!is_node(graph, node) || out_info == NULL || out_info->struct_size < sizeof(*out_info))
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    const plib_behavior_node_t *const source = &graph->tree.nodes[node];

    out_info->name = tree_get_node_name(graph, node);
    out_info->type = source->type;
    out_info->target = (source->type == PLIB_BEHAVIOR_NODE_IMPULSE) ? source->impulse_target : PLIB_BEHAVIOR_INVALID_NODE;
    out_info->child_count = source->child_count;

    for (int32_t index = 0; index < PLIB_BEHAVIOR_MAX_CHILDREN; ++index)
    {
        out_info->children[index] = (index < source->child_count) ? source->children[index] : PLIB_BEHAVIOR_INVALID_NODE;
    }

    return PLIB_OK;
}

static const plib_behavior_graph_t *actor_get_tree(const plib_behavior_agent_t *const agent)
{
    return (agent != NULL) ? agent->graph : NULL;
}

static bool has_wanted_stimulus(const plib_behavior_actor_t *const actor, const unsigned int mask)
{
    for (int stimulus = 0; stimulus < PLIB_BEHAVIOR_MAX_STIMULI; ++stimulus)
    {
        if ((mask & (1u << stimulus)) != 0u && plib_behavior_actor_has_stimulus(actor, stimulus))
        {
            return true;
        }
    }

    return mask == 0u;
}

static plib_result_t actor_get_node_view(const plib_behavior_agent_t *const agent, const int32_t node, plib_behavior_node_view_t *const out_view)
{
    if (agent == NULL || !is_node(agent->graph, node) || out_view == NULL || out_view->struct_size < sizeof(*out_view))
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    const plib_behavior_actor_t *const actor = &agent->actor;
    const plib_behavior_node_state_t *const state = &actor->node_states[node];
    const plib_behavior_node_config_t *const config = &agent->graph->tree.nodes[node].config;
    const bool is_resting = state->has_run && !state->is_active;
    const float since_run = is_resting ? (float)(actor->time_seconds - state->last_exit_time_seconds) : 0.0f;

    out_view->is_active = state->is_active;
    out_view->has_run = state->has_run;
    out_view->is_enabled = plib_behavior_style_is_enabled(actor->style, node);
    out_view->has_tags = config->tag_mask == 0u || (config->tag_mask & actor->active_tags) != 0u;
    out_view->has_stimulus = has_wanted_stimulus(actor, config->stimulus_mask);
    out_view->run_seconds = state->is_active ? state->run_time_seconds : 0.0f;
    out_view->seconds_since_run = since_run;
    out_view->cooldown_seconds_left = (is_resting && since_run < config->cooldown_seconds) ? config->cooldown_seconds - since_run : 0.0f;
    return PLIB_OK;
}

/* ========================================================================== */
/* Trees in files                                                             */
/* ========================================================================== */

static plib_result_t tree_load(const plib_core_api_t *const core, const char *const path, const plib_behavior_text_config_t *const config, plib_behavior_graph_t **const out_tree)
{
    void *text = NULL;
    size_t size = 0;

    if (out_tree != NULL)
    {
        *out_tree = NULL;
    }

    if (core == NULL || path == NULL || out_tree == NULL || strlen(path) >= PLIB_OS_MAX_PATH)
    {
        return plib_internal_bad_call(core, PLIB_BEHAVIOR_API_NAME, "tree_load: a pointer is NULL or the path is too long");
    }

    /* Before reading: a change right after it is then noticed. */
    const plib_os_stamp_t stamp = plib_os_get_stamp(path);
    plib_result_t result = plib_os_read_file(core, PLIB_BEHAVIOR_API_NAME, path, MAX_FILE_SIZE, &text, &size);

    if (result != PLIB_OK)
    {
        char message[MESSAGE_SIZE];

        snprintf(message, sizeof(message), "%s: %s", path, plib_result_get_text(result));
        core->log(PLIB_LOG_ERROR, PLIB_BEHAVIOR_API_NAME, message);
        return result;
    }

    result = plib_behavior_parse(core, (const char *)text, size, path, config, out_tree);
    core->release(text);

    if (result == PLIB_OK)
    {
        memcpy((*out_tree)->path, path, strlen(path) + 1);

        (*out_tree)->stamp = stamp;
    }

    return result;
}

static bool tree_has_changed(plib_behavior_graph_t *const graph)
{
    if (graph == NULL || graph->path[0] == '\0')
    {
        return false;
    }

    const plib_os_stamp_t stamp = plib_os_get_stamp(graph->path);

    /* Some editors delete the file before they write the new one. */
    if (stamp.write_time == PLIB_OS_NO_TIME || plib_os_is_same_stamp(stamp, graph->stamp))
    {
        return false;
    }

    graph->stamp = stamp;
    return true;
}

static int32_t tree_find_node(const plib_behavior_graph_t *const graph, const char *const name)
{
    for (int32_t node = 0; graph != NULL && name != NULL && node < graph->tree.node_count; ++node)
    {
        const char *const node_name = graph->tree.nodes[node].config.name;

        if (node_name != NULL && strcmp(node_name, name) == 0)
        {
            return node;
        }
    }

    return PLIB_BEHAVIOR_INVALID_NODE;
}

static plib_result_t actor_set_tree(plib_behavior_agent_t *const agent, const plib_behavior_graph_t *const graph, const plib_behavior_profile_t *const profile)
{
    if (agent == NULL || graph == NULL)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    plib_behavior_actor_t *const actor = &agent->actor;
    float stimuli[PLIB_BEHAVIOR_MAX_STIMULI];

    plib_behavior_actor_stop(actor);
    memcpy(stimuli, actor->stimulus_remaining_seconds, sizeof(stimuli));

    const unsigned int tags = actor->active_tags;

    plib_behavior_actor_init(actor, &graph->tree, (profile != NULL) ? &profile->style : NULL, actor->context);
    memcpy(actor->stimulus_remaining_seconds, stimuli, sizeof(stimuli));

    actor->active_tags = tags;
    agent->graph = graph;
    return PLIB_OK;
}

static void actor_set_random(plib_behavior_agent_t *const agent, uint64_t *const stream)
{
    if (agent != NULL)
    {
        agent->random_stream = stream;
    }
}

static const plib_behavior_api_t behavior_api = {
    .struct_size = sizeof(plib_behavior_api_t),
    .tree_create = tree_create,
    .tree_destroy = tree_destroy,
    .tree_add_action = tree_add_action,
    .tree_add_decider = tree_add_decider,
    .tree_add_impulse = tree_add_impulse,
    .tree_add_child = tree_add_child,
    .tree_set_root = tree_set_root,
    .tree_bind = tree_bind,
    .tree_get_node_name = tree_get_node_name,
    .style_create = style_create,
    .style_destroy = style_destroy,
    .style_set = style_set,
    .actor_create = actor_create,
    .actor_destroy = actor_destroy,
    .actor_set_context = actor_set_context,
    .actor_tick = actor_tick,
    .actor_stop = actor_stop,
    .actor_set_tags = actor_set_tags,
    .actor_post_stimulus = actor_post_stimulus,
    .actor_has_stimulus = actor_has_stimulus,
    .actor_is_node_active = actor_is_node_active,
    .actor_get_active_path = actor_get_active_path,
    .tree_get_node_count = tree_get_node_count,
    .tree_get_root = tree_get_root,
    .tree_get_node = tree_get_node,
    .actor_get_tree = actor_get_tree,
    .actor_get_node_view = actor_get_node_view,
    .tree_load = tree_load,
    .tree_parse = plib_behavior_parse,
    .tree_has_changed = tree_has_changed,
    .tree_find_node = tree_find_node,
    .actor_set_tree = actor_set_tree,
    .actor_set_random = actor_set_random,
};

PLIB_INTERNAL_DEFINE_PLUGIN(behavior, BEHAVIOR, behavior_api, NULL, 0)
