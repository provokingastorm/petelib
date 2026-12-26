/**
 * @file petelib_console_api.c
 * @brief The console as a plugin (see petelib_console_api.h).
 */

#include "petelib_console_api.h"
#include "petelib_internal.h"

/** @brief What `create` allocates.  The console comes first, so both have the same address. */
typedef struct console_box_s
{
    plib_console_t console;
    const plib_core_api_t *core;
} console_box_t;

static plib_result_t create(const plib_core_api_t *const core, plib_console_t **const out_console)
{
    if (out_console != NULL)
    {
        *out_console = NULL;
    }

    if (core == NULL || out_console == NULL)
    {
        return plib_internal_bad_call(core, PLIB_CONSOLE_API_NAME, "create: a pointer is NULL");
    }

    console_box_t *const box = (console_box_t *)plib_internal_allocate(core, PLIB_CONSOLE_API_NAME, sizeof(*box));

    if (box == NULL)
    {
        return PLIB_ERROR_OUT_OF_MEMORY;
    }

    box->core = core;
    plib_console_init(&box->console);

    *out_console = &box->console;
    return PLIB_OK;
}

static void destroy(plib_console_t *const console)
{
    if (console != NULL)
    {
        ((console_box_t *)(void *)console)->core->release(console);
    }
}

static plib_result_t register_command(plib_console_t *const console, const char *const owner, const char *const name, const plib_console_command_fn call, void *const user)
{
    if (console == NULL || owner == NULL || name == NULL || call == NULL)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    if (plib_console_register_owned(console, owner, name, call, user))
    {
        return PLIB_OK;
    }

    return (console->command_count >= PLIB_CONSOLE_MAX_COMMANDS) ? PLIB_ERROR_CAPACITY : PLIB_ERROR_INVALID_ARGUMENT;
}

static plib_result_t unregister_command(plib_console_t *const console, const char *const name)
{
    if (console == NULL || name == NULL)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    return plib_console_unregister(console, name) ? PLIB_OK : PLIB_ERROR_NOT_FOUND;
}

static int32_t unregister_owner(plib_console_t *const console, const char *const owner)
{
    return (console != NULL) ? plib_console_unregister_owner(console, owner) : 0;
}

static plib_result_t execute(plib_console_t *const console, const char *const line)
{
    if (console == NULL || line == NULL)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    return plib_console_execute(console, line) ? PLIB_OK : PLIB_ERROR_NOT_FOUND;
}

static void print(plib_console_t *const console, const char *const line)
{
    if (console != NULL && line != NULL)
    {
        plib_console_print(console, line);
    }
}

static void set_open(plib_console_t *const console, const bool is_open)
{
    if (console != NULL)
    {
        console->is_open = is_open;
    }
}

static bool get_is_open(const plib_console_t *const console)
{
    return console != NULL && console->is_open;
}

static bool update(plib_console_t *const console)
{
    return console != NULL && plib_console_update(console);
}

static void draw(const plib_console_t *const console)
{
    if (console != NULL)
    {
        plib_console_draw(console);
    }
}

static const plib_console_api_t console_api = {
    .struct_size = sizeof(plib_console_api_t),
    .create = create,
    .destroy = destroy,
    .register_command = register_command,
    .unregister_command = unregister_command,
    .unregister_owner = unregister_owner,
    .execute = execute,
    .print = print,
    .set_open = set_open,
    .is_open = get_is_open,
    .update = update,
    .draw = draw,
};

PLIB_INTERNAL_DEFINE_PLUGIN(console, CONSOLE, console_api, NULL, 0)
