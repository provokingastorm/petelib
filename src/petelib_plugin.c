/**
 * @file petelib_plugin.c
 * @brief Plugin registry: static and shared library plugins, requirement
 * ordering, state blocks and hot reload (see petelib_plugin.h).
 *
 * Both descriptor versions are read into a build_t, so that only the calls to
 * the hooks have to know which one it was.
 */

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "petelib_plugin.h"

#define PLIB_PLUGIN_UNVISITED 0
#define PLIB_PLUGIN_VISITING 1
#define PLIB_PLUGIN_VISITED 2
#define PLIB_PLUGIN_MODULE_NAME "plugin"
#define PLIB_PLUGIN_TABLE_RESERVE (64 * sizeof(void *)) /**< for functions added by a reload */

/** @brief What the registry needs to know about a descriptor of either version. */
typedef struct build_s
{
    uint32_t abi_version;
    const char *name;
    int major; /**< version 1: its version */
    int minor;
    const void *api;
    size_t table_size; /**< 0 for version 1 */
    size_t state_size;
    uint32_t state_version;
    int requirement_count;
    const plib_plugin_desc_t *desc;
    const plib_plugin_desc_v2_t *desc_v2;
} build_t;

static void set_error(plib_plugin_registry_t *const registry, const char *const format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(registry->error, sizeof(registry->error), format, arguments);
    va_end(arguments);
}

static int find_index(const plib_plugin_registry_t *const registry, const char *const name)
{
    for (int index = 0; index < registry->plugin_count; ++index)
    {
        if (strcmp(registry->plugins[index].name, name) == 0)
        {
            return index;
        }
    }

    return -1;
}

/** @brief Fills `build` from a version 1 descriptor. */
static void read_desc(const plib_plugin_desc_t *const desc, build_t *const build)
{
    memset(build, 0, sizeof(*build));

    build->abi_version = PLIB_PLUGIN_ABI_VERSION;
    build->name = desc->name;
    build->major = desc->version;
    build->api = desc->api;
    build->state_size = desc->state_size;
    build->desc = desc;

    while (build->requirement_count < PLIB_PLUGIN_MAX_REQUIRES && desc->requirements[build->requirement_count].name != NULL)
    {
        build->requirement_count += 1;
    }
}

/** @brief Fills `build` from a version 2 descriptor. */
static void read_desc_v2(const plib_plugin_desc_v2_t *const desc, build_t *const build)
{
    memset(build, 0, sizeof(*build));

    build->abi_version = PLIB_PLUGIN_ABI_VERSION_2;
    build->name = desc->name;
    build->major = desc->api_major;
    build->minor = desc->api_minor;
    build->api = desc->api;
    build->table_size = desc->api_size;
    build->state_size = desc->state_size;
    build->state_version = desc->state_version;
    build->requirement_count = (int)desc->requirement_count;
    build->desc_v2 = desc;
}

/** @brief The build that is running now. */
static build_t get_build(const plib_plugin_t *const plugin)
{
    build_t build;

    if (plugin->desc_v2 != NULL)
    {
        read_desc_v2(plugin->desc_v2, &build);
    }
    else
    {
        read_desc(plugin->desc, &build);
    }

    return build;
}

static bool check_name(plib_plugin_registry_t *const registry, const char *const name)
{
    if (name == NULL || name[0] == '\0' || strlen(name) >= PLIB_PLUGIN_MAX_NAME)
    {
        set_error(registry, "plugin name missing or too long");
        return false;
    }

    return true;
}

/** @brief Checks a version 2 descriptor on its own (not against other plugins). */
static bool check_desc_v2(plib_plugin_registry_t *const registry, const plib_plugin_desc_v2_t *const desc)
{
    if (desc->struct_size < sizeof(*desc))
    {
        set_error(registry, "plugin descriptor has struct_size %u, expected %u", (unsigned int)desc->struct_size, (unsigned int)sizeof(*desc));
        return false;
    }

    if (!check_name(registry, desc->name))
    {
        return false;
    }

    if (desc->requirement_count > PLIB_PLUGIN_MAX || (desc->requirement_count > 0 && desc->requirements == NULL))
    {
        set_error(registry, "plugin '%s' has a bad requirement list", desc->name);
        return false;
    }

    for (uint32_t index = 0; index < desc->requirement_count; ++index)
    {
        if (desc->requirements[index].name == NULL)
        {
            set_error(registry, "plugin '%s' has a requirement without a name", desc->name);
            return false;
        }
    }

    const bool has_table = desc->api != NULL && desc->api_size >= sizeof(uint32_t);
    uint32_t stored_size = 0;

    if (has_table)
    {
        memcpy(&stored_size, desc->api, sizeof(stored_size));
    }

    if (stored_size != desc->api_size)
    {
        set_error(registry, "plugin '%s': api_size and the function table's struct_size differ", desc->name);
        return false;
    }

    return true;
}

/** @brief Checks and reads a descriptor of either version. */
static bool read_build(plib_plugin_registry_t *const registry, const void *const descriptor, build_t *const build)
{
    uint32_t abi_version = 0;

    if (descriptor == NULL)
    {
        set_error(registry, "plugin descriptor is NULL");
        return false;
    }

    /* The first field of both. */
    memcpy(&abi_version, descriptor, sizeof(abi_version));

    if (abi_version == PLIB_PLUGIN_ABI_VERSION)
    {
        const plib_plugin_desc_t *const desc = (const plib_plugin_desc_t *)descriptor;

        read_desc(desc, build);
        return check_name(registry, desc->name);
    }

    if (abi_version == PLIB_PLUGIN_ABI_VERSION_2)
    {
        const plib_plugin_desc_v2_t *const desc = (const plib_plugin_desc_v2_t *)descriptor;

        if (!check_desc_v2(registry, desc))
        {
            return false;
        }

        read_desc_v2(desc, build);
        return true;
    }

    /* Nothing else can be read from a layout this petelib doesn't know. */
    set_error(registry, "a plugin has ABI version %u, expected %d or %d", (unsigned int)abi_version, PLIB_PLUGIN_ABI_VERSION, PLIB_PLUGIN_ABI_VERSION_2);
    return false;
}

/** @brief Name of a requirement, and whether `provider` (may be NULL) meets it. */
static const char *check_requirement(const build_t *const build, const int index, const plib_plugin_registry_t *const registry, int *const out_provider, bool *const out_is_met, int *const out_wanted)
{
    const char *const name = (build->desc_v2 != NULL) ? build->desc_v2->requirements[index].name : build->desc->requirements[index].name;

    *out_provider = find_index(registry, name);
    *out_is_met = false;
    *out_wanted = (build->desc_v2 != NULL) ? build->desc_v2->requirements[index].major : build->desc->requirements[index].min_version;

    if (*out_provider >= 0)
    {
        const build_t provider = get_build(&registry->plugins[*out_provider]);

        *out_is_met = (build->desc_v2 != NULL) ? provider.major == *out_wanted && provider.minor >= build->desc_v2->requirements[index].minor : provider.major >= *out_wanted;
    }

    return name;
}

/** @brief Sets the error of a requirement that is not met. */
static void report_requirement(plib_plugin_registry_t *const registry, const char *const plugin_name, const char *const name, const int provider, const int wanted)
{
    if (provider < 0)
    {
        set_error(registry, "plugin '%s' requires '%s', which is missing", plugin_name, name);
        return;
    }

    const build_t found = get_build(&registry->plugins[provider]);

    set_error(registry, "plugin '%s' requires '%s' version %d, found %d.%d", plugin_name, name, wanted, found.major, found.minor);
}

static plib_plugin_t *add_plugin(plib_plugin_registry_t *const registry, const build_t *const build)
{
    if (registry->started_count > 0)
    {
        set_error(registry, "cannot add plugin '%s' after start", build->name);
        return NULL;
    }

    if (registry->plugin_count >= PLIB_PLUGIN_MAX)
    {
        set_error(registry, "too many plugins (max %d)", PLIB_PLUGIN_MAX);
        return NULL;
    }

    if (find_index(registry, build->name) >= 0)
    {
        set_error(registry, "plugin '%s' added twice", build->name);
        return NULL;
    }

    plib_plugin_t *const plugin = &registry->plugins[registry->plugin_count];

    memset(plugin, 0, sizeof(*plugin));
    snprintf(plugin->name, sizeof(plugin->name), "%s", build->name);

    plugin->desc = build->desc;
    plugin->desc_v2 = build->desc_v2;
    plugin->api = (build->desc_v2 != NULL) ? NULL : build->api; /* the table is copied at start */
    registry->plugin_count += 1;
    return plugin;
}

/** @brief Depth first walk that appends each plugin after its requirements. */
static bool order_plugin(plib_plugin_registry_t *const registry, const int index,
                         unsigned char *const marks, int *const order, int *const order_count)
{
    if (marks[index] == PLIB_PLUGIN_VISITED)
    {
        return true;
    }

    plib_plugin_t *const plugin = &registry->plugins[index];

    if (marks[index] == PLIB_PLUGIN_VISITING)
    {
        set_error(registry, "plugin '%s' is part of a requirement cycle", plugin->name);
        return false;
    }

    marks[index] = PLIB_PLUGIN_VISITING;

    const build_t build = get_build(plugin);

    for (int slot = 0; slot < build.requirement_count; ++slot)
    {
        int other = -1;
        int wanted = 0;
        bool is_met = false;
        const char *const name = check_requirement(&build, slot, registry, &other, &is_met, &wanted);

        if (!is_met)
        {
            report_requirement(registry, plugin->name, name, other, wanted);
            return false;
        }

        if (!order_plugin(registry, other, marks, order, order_count))
        {
            return false;
        }
    }

    marks[index] = PLIB_PLUGIN_VISITED;
    order[*order_count] = index;
    *order_count += 1;
    return true;
}

/* ========================================================================== */
/* Hooks and state                                                            */
/* ========================================================================== */

static const void *find_api_for_plugin(const plib_plugin_context_v2_t *const context, const char *const name, const uint16_t major, const uint16_t minor)
{
    if (context == NULL || name == NULL)
    {
        return NULL;
    }

    const void *const api = plib_plugin_find_api(context->registry, name, major, minor);

    return (api != NULL) ? api : context->core->find_api(name, major, minor);
}

static plib_plugin_context_v2_t make_context_v2(const plib_plugin_t *const plugin)
{
    const plib_plugin_context_v2_t context = {
        .struct_size = sizeof(context),
        .core = plib_core_get_api(),
        .registry = plugin->context.registry,
        .host = plugin->context.host,
        .host_services = plugin->context.host_services,
        .host_services_version = plugin->context.host_services_version,
        .state = plugin->context.state,
        .state_size = plugin->context.state_size,
        .find_api = find_api_for_plugin,
    };

    return context;
}

/** @brief Allocates zeroed bytes in the plugin's name. */
static void *allocate_for_plugin(const plib_plugin_t *const plugin, const size_t size)
{
    void *const memory = plib_core_get_api()->allocate(size, 0, plugin->name);

    if (memory != NULL)
    {
        memset(memory, 0, size);
    }

    return memory;
}

/** @brief Puts a build's function table at its lasting address. */
static void write_table(plib_plugin_t *const plugin, const build_t *const build)
{
    if (build->desc_v2 == NULL)
    {
        plugin->api = build->api;
        return;
    }

    if (plugin->table != NULL)
    {
        memset(plugin->table, 0, plugin->table_capacity);
        memcpy(plugin->table, build->api, build->table_size);
    }

    plugin->api = plugin->table;
}

static bool create_table(plib_plugin_t *const plugin, const build_t *const build)
{
    if (build->table_size == 0)
    {
        return true;
    }

    plugin->table_capacity = build->table_size + PLIB_PLUGIN_TABLE_RESERVE;
    plugin->table = allocate_for_plugin(plugin, plugin->table_capacity);

    if (plugin->table == NULL)
    {
        return false;
    }

    write_table(plugin, build);
    return true;
}

/** @brief Also lists the table in the core, for code that only knows the core. */
static void publish_table(plib_plugin_t *const plugin, const build_t *const build)
{
    if (plugin->table == NULL)
    {
        return;
    }

    /* The first registry in a program wins; plugins look in their own registry first. */
    if (!plugin->is_published && plib_core_get_api()->find_api(plugin->name, (uint16_t)build->major, 0) != NULL)
    {
        return;
    }

    plugin->is_published = plib_core_publish_api(plugin->name, (uint16_t)build->major, (uint16_t)build->minor, plugin->table) == PLIB_OK;
}

static void free_plugin_memory(plib_plugin_t *const plugin)
{
    const plib_core_api_t *const core = plib_core_get_api();

    if (plugin->is_published)
    {
        plib_core_withdraw_api(plugin->name);
    }

    core->release(plugin->context.state);
    core->release(plugin->table);

    plugin->context.state = NULL;
    plugin->table = NULL;
    plugin->is_published = false;

    if (plugin->desc_v2 != NULL)
    {
        plugin->api = NULL;
    }
}

static bool start_plugin(plib_plugin_registry_t *const registry, plib_plugin_t *const plugin)
{
    const build_t build = get_build(plugin);
    plib_plugin_context_t *const context = &plugin->context;

    context->registry = registry;
    context->host = registry->host;
    context->host_services = registry->host_services;
    context->host_services_version = registry->host_services_version;
    context->state_size = build.state_size;
    context->state = (build.state_size > 0) ? allocate_for_plugin(plugin, build.state_size) : NULL;

    if ((context->state == NULL && build.state_size > 0) || !create_table(plugin, &build))
    {
        set_error(registry, "out of memory for plugin '%s' state", plugin->name);
        free_plugin_memory(plugin);
        return false;
    }

    /* Started before the hook, so the plugin can find itself and its requirements. */
    plugin->is_started = true;
    publish_table(plugin, &build);

    plib_result_t result = PLIB_OK;

    if (build.desc_v2 != NULL && build.desc_v2->start != NULL)
    {
        const plib_plugin_context_v2_t context_v2 = make_context_v2(plugin);

        result = build.desc_v2->start(&context_v2);
    }
    else if (build.desc != NULL && build.desc->load != NULL && !build.desc->load(context))
    {
        result = PLIB_ERROR_UNSUPPORTED; /* version 1 can't say why */
    }

    if (result != PLIB_OK)
    {
        if (build.desc_v2 != NULL)
        {
            set_error(registry, "plugin '%s' failed to start: %s", plugin->name, plib_result_get_text(result));
        }
        else
        {
            set_error(registry, "plugin '%s' failed to load", plugin->name);
        }

        plugin->is_started = false;
        free_plugin_memory(plugin);
        return false;
    }

    return true;
}

static void stop_plugin(plib_plugin_t *const plugin)
{
    if (plugin->is_started && plugin->desc_v2 != NULL && plugin->desc_v2->stop != NULL)
    {
        const plib_plugin_context_v2_t context = make_context_v2(plugin);

        plugin->desc_v2->stop(&context);
    }
    else if (plugin->is_started && plugin->desc != NULL && plugin->desc->unload != NULL)
    {
        plugin->desc->unload(&plugin->context);
    }

    plugin->is_started = false;
    plugin->is_suspended = false;
    free_plugin_memory(plugin);
}

/* ========================================================================== */
/* Reload                                                                     */
/* ========================================================================== */

/** @brief Where a plugin is in the start order. */
static int get_start_slot(const plib_plugin_registry_t *const registry, const int index)
{
    int slot = 0;

    while (slot < registry->started_count && registry->start_order[slot] != index)
    {
        ++slot;
    }

    return slot;
}

/** @brief Can `next` take over from the running build?  Runs no plugin code. */
static bool check_next_build(plib_plugin_registry_t *const registry, const plib_plugin_t *const plugin, const build_t *const next)
{
    const build_t running = get_build(plugin);
    const char *const name = plugin->name;

    if (strcmp(next->name, name) != 0)
    {
        set_error(registry, "rebuilt '%s' now calls itself '%s'", name, next->name);
        return false;
    }

    if (next->abi_version != running.abi_version)
    {
        set_error(registry, "rebuilt '%s' uses another ABI version (%u -> %u); restart to apply", name, (unsigned int)running.abi_version, (unsigned int)next->abi_version);
        return false;
    }

    if (next->desc_v2 != NULL && next->major != running.major)
    {
        set_error(registry, "rebuilt '%s' has a new major version (%d -> %d); restart to apply", name, running.major, next->major);
        return false;
    }

    if (next->major < running.major || next->minor < running.minor)
    {
        set_error(registry, "rebuilt '%s' has a lower version (%d.%d -> %d.%d)", name, running.major, running.minor, next->major, next->minor);
        return false;
    }

    if (next->table_size < running.table_size || next->table_size > plugin->table_capacity)
    {
        set_error(registry, "rebuilt '%s' has a function table that lost functions or grew too much (%u -> %u bytes); restart to apply", name, (unsigned int)running.table_size, (unsigned int)next->table_size);
        return false;
    }

    if (next->state_version != running.state_version)
    {
        if (next->desc_v2 == NULL || next->desc_v2->migrate == NULL)
        {
            set_error(registry, "rebuilt '%s' has a new state version (%u -> %u) and no migrate hook; restart to apply", name, (unsigned int)running.state_version, (unsigned int)next->state_version);
            return false;
        }
    }
    else if (next->state_size != running.state_size)
    {
        set_error(registry, "rebuilt '%s' changed its state size (%u -> %u)%s; restart to apply", name, (unsigned int)running.state_size, (unsigned int)next->state_size, (next->desc_v2 != NULL) ? " without a new state version" : "");
        return false;
    }

    const int own_slot = get_start_slot(registry, (int)(plugin - registry->plugins));

    for (int index = 0; index < next->requirement_count; ++index)
    {
        int provider = -1;
        int wanted = 0;
        bool is_met = false;
        const char *const required = check_requirement(next, index, registry, &provider, &is_met, &wanted);

        if (!is_met)
        {
            report_requirement(registry, name, required, provider, wanted);
            return false;
        }

        if (get_start_slot(registry, provider) >= own_slot)
        {
            set_error(registry, "rebuilt '%s' now requires '%s', which starts after it; restart to apply", name, required);
            return false;
        }
    }

    return true;
}

/** @brief Makes a build the one that runs. */
static void use_build(plib_plugin_t *const plugin, const build_t *const build, void *const state)
{
    plugin->desc = build->desc;
    plugin->desc_v2 = build->desc_v2;
    plugin->context.state = state;
    plugin->context.state_size = build->state_size;

    write_table(plugin, build);
}

/** @brief Lets the current build take over: `resume`, or version 1's `reload`. */
static plib_result_t resume_plugin(const plib_plugin_t *const plugin)
{
    if (plugin->desc_v2 != NULL)
    {
        const plib_plugin_context_v2_t context = make_context_v2(plugin);

        return (plugin->desc_v2->resume != NULL) ? plugin->desc_v2->resume(&context) : PLIB_OK;
    }

    /* Version 1 can't say why it failed. */
    return (plugin->desc->reload == NULL || plugin->desc->reload(&plugin->context)) ? PLIB_OK : PLIB_ERROR_UNSUPPORTED;
}

typedef enum swap_result_e
{
    SWAP_DONE = 0,
    SWAP_FAILED, /**< the error is set; the old build runs, or the plugin is suspended */
    SWAP_LATER   /**< the old code is busy */
} swap_result_t;

/** @brief Swaps in the build that waits in the plugin's module, or undoes the attempt. */
static swap_result_t swap_build(plib_plugin_registry_t *const registry, plib_plugin_t *const plugin)
{
    const plib_core_api_t *const core = plib_core_get_api();
    const build_t running = get_build(plugin);
    build_t next;

    if (!read_build(registry, plugin->module.next_api, &next) || !check_next_build(registry, plugin, &next))
    {
        return SWAP_FAILED;
    }

    /* Everything that needs memory comes before the old code is disturbed. */
    void *const old_state = plugin->context.state;
    const bool is_migrating = next.state_version != running.state_version;
    void *const saved = (running.state_size > 0) ? allocate_for_plugin(plugin, running.state_size) : NULL;
    void *const new_state = (is_migrating && next.state_size > 0) ? allocate_for_plugin(plugin, next.state_size) : NULL;

    if ((saved == NULL && running.state_size > 0) || (new_state == NULL && is_migrating && next.state_size > 0))
    {
        core->release(saved);
        core->release(new_state);
        set_error(registry, "out of memory while reloading plugin '%s'", plugin->name);
        return SWAP_FAILED;
    }

    if (running.desc_v2 != NULL && running.desc_v2->suspend != NULL && !plugin->is_suspended)
    {
        const plib_plugin_context_v2_t context = make_context_v2(plugin);
        const plib_result_t result = running.desc_v2->suspend(&context);

        if (result != PLIB_OK)
        {
            core->release(saved);
            core->release(new_state);
            set_error(registry, "plugin '%s' could not be suspended: %s", plugin->name, plib_result_get_text(result));
            return (result == PLIB_ERROR_WOULD_BLOCK) ? SWAP_LATER : SWAP_FAILED;
        }
    }

    if (saved != NULL)
    {
        memcpy(saved, old_state, running.state_size);
    }

    const char *step = "resume";
    plib_result_t result = PLIB_OK;

    use_build(plugin, &next, is_migrating ? new_state : old_state);

    if (is_migrating)
    {
        const plib_plugin_context_v2_t context = make_context_v2(plugin);

        step = "migrate";
        result = next.desc_v2->migrate(&context, old_state, running.state_size, running.state_version);
    }

    if (result == PLIB_OK)
    {
        step = (next.desc_v2 != NULL) ? "resume" : "reload";
        result = resume_plugin(plugin);
    }

    if (result == PLIB_OK)
    {
        core->release(saved);

        if (is_migrating)
        {
            core->release(old_state);
        }

        plugin->is_suspended = false;
        return SWAP_DONE;
    }

    /* Undo. */
    if (saved != NULL)
    {
        memcpy(old_state, saved, running.state_size);
    }

    core->release(saved);
    core->release(new_state);
    use_build(plugin, &running, old_state);

    const plib_result_t undo_result = resume_plugin(plugin);

    plugin->is_suspended = undo_result != PLIB_OK;

    if (plugin->is_suspended)
    {
        set_error(registry, "plugin '%s' failed to reload (%s: %s), and the old build could not resume: %s", plugin->name, step, plib_result_get_text(result), plib_result_get_text(undo_result));
    }
    else
    {
        set_error(registry, "plugin '%s' failed to reload (%s: %s); the old build goes on", plugin->name, step, plib_result_get_text(result));
    }

    return SWAP_FAILED;
}

/** @brief Deals with what the module found.  @return SWAP_LATER also when there was nothing. */
static swap_result_t finish_check(plib_plugin_registry_t *const registry, plib_plugin_t *const plugin, const plib_hot_module_check_t found)
{
    swap_result_t result = SWAP_LATER;

    if (found == PLIB_HOT_MODULE_FAILED)
    {
        set_error(registry, "plugin '%s': %s", plugin->name, plib_hot_module_get_last_error());
        result = SWAP_FAILED;
    }
    else if (found == PLIB_HOT_MODULE_READY)
    {
        result = swap_build(registry, plugin);

        if (result == SWAP_DONE)
        {
            const build_t build = get_build(plugin);

            plib_hot_module_commit(&plugin->module);
            publish_table(plugin, &build);
            plugin->reload_count += 1;
        }
        else if (result == SWAP_FAILED)
        {
            plib_hot_module_reject(&plugin->module);
        }
    }

    if (result == SWAP_FAILED)
    {
        plib_core_get_api()->log(PLIB_LOG_ERROR, PLIB_PLUGIN_MODULE_NAME, registry->error);
    }

    return result;
}

/* ========================================================================== */
/* Public API                                                                 */
/* ========================================================================== */

void plib_plugin_registry_init(plib_plugin_registry_t *const registry, void *const host,
                             const void *const host_services, const int host_services_version)
{
    memset(registry, 0, sizeof(*registry));

    registry->host = host;
    registry->host_services = host_services;
    registry->host_services_version = host_services_version;
}

static plib_plugin_t *add_static(plib_plugin_registry_t *const registry, const void *const descriptor)
{
    build_t build;

    if (!read_build(registry, descriptor, &build))
    {
        return NULL;
    }

    plib_plugin_t *const plugin = add_plugin(registry, &build);

    if (plugin != NULL)
    {
        plugin->source = PLIB_PLUGIN_SOURCE_STATIC;
    }

    return plugin;
}

plib_plugin_t *plib_plugin_add_static(plib_plugin_registry_t *const registry,
                                  const plib_plugin_desc_t *const desc)
{
    return add_static(registry, desc);
}

plib_plugin_t *plib_plugin_add_static_v2(plib_plugin_registry_t *const registry, const plib_plugin_desc_v2_t *const desc)
{
    return add_static(registry, desc);
}

plib_plugin_t *plib_plugin_add_library(plib_plugin_registry_t *const registry, const char *const library_path, const bool hot_reload)
{
    plib_hot_module_t module;
    build_t build;

    if (!plib_hot_module_load(&module, library_path, PLIB_PLUGIN_ENTRY_SYMBOL))
    {
        set_error(registry, "%s", plib_hot_module_get_last_error());
        return NULL;
    }

    plib_plugin_t *const plugin = read_build(registry, module.api, &build) ? add_plugin(registry, &build) : NULL;

    if (plugin == NULL)
    {
        plib_hot_module_unload(&module);
        return NULL;
    }

    plugin->source = PLIB_PLUGIN_SOURCE_LIBRARY;
    plugin->hot_reload = hot_reload;
    plugin->module = module;
    return plugin;
}

bool plib_plugin_start_all(plib_plugin_registry_t *const registry)
{
    if (registry->started_count > 0)
    {
        set_error(registry, "plugins already started");
        return false;
    }

    unsigned char marks[PLIB_PLUGIN_MAX] = { 0 };

    int order_count = 0;

    for (int index = 0; index < registry->plugin_count; ++index)
    {
        if (!order_plugin(registry, index, marks, registry->start_order, &order_count))
        {
            return false;
        }
    }

    for (int slot = 0; slot < order_count; ++slot)
    {
        if (!start_plugin(registry, &registry->plugins[registry->start_order[slot]]))
        {
            /* Unwind what already started. */
            for (int started_slot = slot - 1; started_slot >= 0; --started_slot)
            {
                stop_plugin(&registry->plugins[registry->start_order[started_slot]]);
            }

            registry->started_count = 0;
            return false;
        }

        registry->started_count = slot + 1;
    }

    registry->error[0] = '\0';
    return true;
}

int plib_plugin_poll(plib_plugin_registry_t *const registry, int *const failures)
{
    int reloaded = 0;
    int failed = 0;

    for (int index = 0; index < registry->plugin_count; ++index)
    {
        plib_plugin_t *const plugin = &registry->plugins[index];

        if (!plugin->is_started || plugin->source != PLIB_PLUGIN_SOURCE_LIBRARY || !plugin->hot_reload)
        {
            continue;
        }

        const swap_result_t result = finish_check(registry, plugin, plib_hot_module_check(&plugin->module));

        reloaded += result == SWAP_DONE;
        failed += result == SWAP_FAILED;
    }

    if (failures != NULL)
    {
        *failures = failed;
    }

    return reloaded;
}

bool plib_plugin_reload(plib_plugin_registry_t *const registry, const char *const name)
{
    const int index = (name != NULL) ? find_index(registry, name) : -1;

    if (index < 0 || !registry->plugins[index].is_started || registry->plugins[index].source != PLIB_PLUGIN_SOURCE_LIBRARY)
    {
        set_error(registry, "plugin '%s' is not a started library plugin", (name != NULL) ? name : "?");
        return false;
    }

    plib_plugin_t *const plugin = &registry->plugins[index];

    return finish_check(registry, plugin, plib_hot_module_check_now(&plugin->module)) == SWAP_DONE;
}

void plib_plugin_update_all(plib_plugin_registry_t *const registry, const float delta_seconds)
{
    for (int slot = 0; slot < registry->started_count; ++slot)
    {
        const plib_plugin_t *const plugin = &registry->plugins[registry->start_order[slot]];

        if (plugin->desc_v2 != NULL && plugin->desc_v2->update != NULL && !plugin->is_suspended)
        {
            const plib_plugin_context_v2_t context = make_context_v2(plugin);

            plugin->desc_v2->update(&context, delta_seconds);
        }
    }
}

void plib_plugin_stop_all(plib_plugin_registry_t *const registry)
{
    for (int slot = registry->started_count - 1; slot >= 0; --slot)
    {
        stop_plugin(&registry->plugins[registry->start_order[slot]]);
    }

    for (int index = 0; index < registry->plugin_count; ++index)
    {
        plib_plugin_t *const plugin = &registry->plugins[index];

        if (plugin->source == PLIB_PLUGIN_SOURCE_LIBRARY)
        {
            plib_hot_module_unload(&plugin->module);
        }
    }

    plib_plugin_registry_init(registry, registry->host, registry->host_services, registry->host_services_version);
}

plib_plugin_t *plib_plugin_find(plib_plugin_registry_t *const registry, const char *const name)
{
    const int index = find_index(registry, name);
    return index >= 0 ? &registry->plugins[index] : NULL;
}

const void *plib_plugin_get_api(const plib_plugin_registry_t *const registry, const char *const name, const int min_version)
{
    const int index = find_index(registry, name);

    if (index < 0)
    {
        return NULL;
    }

    const plib_plugin_t *const plugin = &registry->plugins[index];

    if (!plugin->is_started || plugin->is_suspended || get_build(plugin).major < min_version)
    {
        return NULL;
    }

    return plugin->api;
}

const void *plib_plugin_find_api(const plib_plugin_registry_t *const registry, const char *const name, const uint16_t major, const uint16_t minor)
{
    const int index = (name != NULL) ? find_index(registry, name) : -1;

    if (index < 0)
    {
        return NULL;
    }

    const plib_plugin_t *const plugin = &registry->plugins[index];

    if (!plugin->is_started || plugin->is_suspended || plugin->desc_v2 == NULL || plugin->desc_v2->api_major != major || plugin->desc_v2->api_minor < minor)
    {
        return NULL;
    }

    return plugin->table;
}

const char *plib_plugin_get_error(const plib_plugin_registry_t *const registry)
{
    return registry->error;
}
