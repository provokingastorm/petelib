/**
 * @file petelib_plugin.c
 * @brief Plugin registry: static and shared library plugins, requirement
 * ordering, state blocks and hot reload (see petelib_plugin.h).
 */

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "petelib_plugin.h"

#define PLIB_PLUGIN_UNVISITED 0
#define PLIB_PLUGIN_VISITING 1
#define PLIB_PLUGIN_VISITED 2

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

static int requirement_count(const plib_plugin_desc_t *const desc)
{
    int count = 0;

    while (count < PLIB_PLUGIN_MAX_REQUIRES && desc->requirements[count].name != NULL)
    {
        ++count;
    }

    return count;
}

/** @brief Checks a descriptor on its own (not against other plugins). */
static bool check_desc(plib_plugin_registry_t *const registry, const plib_plugin_desc_t *const desc)
{
    if (desc == NULL)
    {
        set_error(registry, "plugin descriptor is NULL");
        return false;
    }

    if (desc->abi_version != PLIB_PLUGIN_ABI_VERSION)
    {
        set_error(registry, "plugin '%s' has ABI version %d, expected %d", desc->name != NULL ? desc->name : "?", desc->abi_version, PLIB_PLUGIN_ABI_VERSION);
        return false;
    }

    if (desc->name == NULL || desc->name[0] == '\0' || strlen(desc->name) >= PLIB_PLUGIN_MAX_NAME)
    {
        set_error(registry, "plugin name missing or too long");
        return false;
    }

    return true;
}

static plib_plugin_t *add_plugin(plib_plugin_registry_t *const registry,
                               const plib_plugin_desc_t *const desc)
{
    if (registry->started_count > 0)
    {
        set_error(registry, "cannot add plugin '%s' after start", desc->name);
        return NULL;
    }

    if (registry->plugin_count >= PLIB_PLUGIN_MAX)
    {
        set_error(registry, "too many plugins (max %d)", PLIB_PLUGIN_MAX);
        return NULL;
    }

    if (find_index(registry, desc->name) >= 0)
    {
        set_error(registry, "plugin '%s' added twice", desc->name);
        return NULL;
    }

    plib_plugin_t *const plugin = &registry->plugins[registry->plugin_count];

    memset(plugin, 0, sizeof(*plugin));
    snprintf(plugin->name, sizeof(plugin->name), "%s", desc->name);

    plugin->desc = desc;
    plugin->api = desc->api;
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

    const plib_plugin_desc_t *const desc = plugin->desc;
    const int count = requirement_count(desc);

    for (int slot = 0; slot < count; ++slot)
    {
        const plib_plugin_requirement_t *const requirement = &desc->requirements[slot];
        const int other = find_index(registry, requirement->name);

        if (other < 0)
        {
            set_error(registry, "plugin '%s' requires '%s', which is missing", plugin->name, requirement->name);
            return false;
        }

        if (registry->plugins[other].desc->version < requirement->min_version)
        {
            set_error(registry, "plugin '%s' requires '%s' version %d, found %d", plugin->name, requirement->name, requirement->min_version, registry->plugins[other].desc->version);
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

static void stop_plugin(plib_plugin_t *const plugin)
{
    if (plugin->is_started && plugin->desc->unload != NULL)
    {
        plugin->desc->unload(&plugin->context);
    }

    plugin->is_started = false;

    free(plugin->context.state);

    plugin->context.state = NULL;
}

/** @brief Hot reload gate: runs on a new build before it replaces the old one. */
static bool accept_build(const void *const entry_result, void *const user)
{
    plib_plugin_t *const plugin = (plib_plugin_t *)user;
    plib_plugin_registry_t *const registry = plugin->context.registry;
    const plib_plugin_desc_t *const desc = (const plib_plugin_desc_t *)entry_result;

    if (!check_desc(registry, desc))
    {
        return false;
    }

    if (strcmp(desc->name, plugin->name) != 0)
    {
        set_error(registry, "rebuilt '%s' now calls itself '%s'", plugin->name, desc->name);
        return false;
    }

    if (desc->state_size != plugin->desc->state_size)
    {
        set_error(registry, "rebuilt '%s' changed its state size (%u -> %u); restart to apply", plugin->name, (unsigned int)plugin->desc->state_size, (unsigned int)desc->state_size);
        return false;
    }

    if (desc->version < plugin->desc->version)
    {
        set_error(registry, "rebuilt '%s' has a lower version (%d -> %d)", plugin->name, plugin->desc->version, desc->version);
        return false;
    }

    return true;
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

plib_plugin_t *plib_plugin_add_static(plib_plugin_registry_t *const registry,
                                  const plib_plugin_desc_t *const desc)
{
    if (!check_desc(registry, desc))
    {
        return NULL;
    }

    plib_plugin_t *const plugin = add_plugin(registry, desc);

    if (plugin != NULL)
    {
        plugin->source = PLIB_PLUGIN_SOURCE_STATIC;
    }

    return plugin;
}

plib_plugin_t *plib_plugin_add_library(plib_plugin_registry_t *const registry, const char *const library_path, const bool hot_reload)
{
    plib_hot_module_t module;

    if (!plib_hot_module_load(&module, library_path, PLIB_PLUGIN_ENTRY_SYMBOL))
    {
        set_error(registry, "%s", plib_hot_module_get_last_error());
        return NULL;
    }

    const plib_plugin_desc_t *const desc = (const plib_plugin_desc_t *)module.api;

    plib_plugin_t *const plugin = check_desc(registry, desc) ? add_plugin(registry, desc) : NULL;

    if (plugin == NULL)
    {
        plib_hot_module_unload(&module);
        return NULL;
    }

    plugin->source = PLIB_PLUGIN_SOURCE_LIBRARY;
    plugin->hot_reload = hot_reload;
    plugin->module = module;

    plib_hot_module_set_accept(&plugin->module, accept_build, plugin);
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
        plib_plugin_t *const plugin = &registry->plugins[registry->start_order[slot]];
        const plib_plugin_desc_t *const desc = plugin->desc;
        plib_plugin_context_t *const context = &plugin->context;
        context->registry = registry;
        context->host = registry->host;
        context->host_services = registry->host_services;
        context->host_services_version = registry->host_services_version;
        context->state_size = desc->state_size;
        context->state = NULL;

        if (desc->state_size > 0)
        {
            context->state = calloc(1, desc->state_size);

            if (context->state == NULL)
            {
                set_error(registry, "out of memory for plugin '%s' state", plugin->name);
            }
        }

        /* Started before load so the plugin can find itself and its
         * requirements with plib_plugin_get_api. */
        plugin->is_started = context->state != NULL || desc->state_size == 0;

        if (plugin->is_started && desc->load != NULL && !desc->load(context))
        {
            set_error(registry, "plugin '%s' failed to load", plugin->name);

            plugin->is_started = false;
        }

        if (!plugin->is_started)
        {
            free(context->state);

            context->state = NULL;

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

        if (!plugin->is_started || plugin->source != PLIB_PLUGIN_SOURCE_LIBRARY ||
            !plugin->hot_reload)
        {
            continue;
        }

        const int load_count = plugin->module.load_count;

        if (!plib_hot_module_poll(&plugin->module))
        {
            if (plugin->module.load_count != load_count)
            {
                failed += 1; /* a new build was rejected by accept_build */
            }

            continue;
        }

        plugin->desc = (const plib_plugin_desc_t *)plugin->module.api;
        plugin->api = plugin->desc->api;
        plugin->reload_count += 1;
        reloaded += 1;

        if (plugin->desc->reload != NULL && !plugin->desc->reload(&plugin->context))
        {
            set_error(registry, "plugin '%s' failed to reload", plugin->name);

            failed += 1;
        }
    }

    if (failures != NULL)
    {
        *failures = failed;
    }

    return reloaded;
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

    if (!plugin->is_started || plugin->desc->version < min_version)
    {
        return NULL;
    }

    return plugin->api;
}

const char *plib_plugin_get_error(const plib_plugin_registry_t *const registry)
{
    return registry->error;
}
