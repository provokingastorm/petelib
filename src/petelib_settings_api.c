/**
 * @file petelib_settings_api.c
 * @brief Settings (see petelib_settings_api.h).
 */

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "petelib_internal.h"
#include "petelib_os.h"
#include "petelib_settings_api.h"

#define MAX_DESCRIPTION 96
#define MAX_FILE_SIZE (1024 * 1024)
#define MESSAGE_SIZE 256
#define LINE_SIZE (PLIB_SETTINGS_MAX_NAME + PLIB_SETTINGS_MAX_TEXT + 8)
#define NEW_EXTENSION ".new"
#define BIGGEST_INTEGER 9007199254740992.0 /**< above this, a double skips whole numbers */

typedef struct setting_s
{
    char name[PLIB_SETTINGS_MAX_NAME];
    char description[MAX_DESCRIPTION];
    char text[PLIB_SETTINGS_MAX_TEXT]; /**< also the value of one that nobody added yet */
    char default_text[PLIB_SETTINGS_MAX_TEXT];
    double number;
    double default_number;
    double minimum;
    double maximum;
    plib_setting_type_t type;
    bool is_added; /**< false: only seen in a file so far */
    bool is_temporary;
} setting_t;

struct plib_settings_s
{
    const plib_core_api_t *core;
    const plib_console_api_t *console_api;
    uint32_t change_count;
    int32_t count;
    setting_t settings[PLIB_SETTINGS_MAX];
};

/* ========================================================================== */
/* Values                                                                     */
/* ========================================================================== */

static bool is_name(const char *const name)
{
    size_t length = 0;

    if (name == NULL)
    {
        return false;
    }

    while (name[length] != '\0')
    {
        const unsigned char character = (unsigned char)name[length];

        if (!isalnum(character) && character != '_' && character != '-' && character != '.')
        {
            return false;
        }

        length += 1;
    }

    return length > 0 && length < PLIB_SETTINGS_MAX_NAME;
}

/** @brief Fits in a value, on one line? */
static bool is_text(const char *const text)
{
    size_t length = 0;

    while (text[length] != '\0')
    {
        if ((unsigned char)text[length] < ' ')
        {
            return false;
        }

        length += 1;
    }

    return length < PLIB_SETTINGS_MAX_TEXT;
}

static setting_t *find_any(const plib_settings_t *const settings, const char *const name)
{
    for (int32_t index = 0; settings != NULL && name != NULL && index < settings->count; ++index)
    {
        if (strcmp(settings->settings[index].name, name) == 0)
        {
            return (setting_t *)&settings->settings[index];
        }
    }

    return NULL;
}

/** @brief A setting that was added, or NULL. */
static setting_t *find_setting(const plib_settings_t *const settings, const char *const name)
{
    setting_t *const setting = find_any(settings, name);

    return (setting != NULL && setting->is_added) ? setting : NULL;
}

static double limit_number(const setting_t *const setting, double value)
{
    if (setting->type == PLIB_SETTING_BOOL)
    {
        return (value != 0.0) ? 1.0 : 0.0;
    }

    if (setting->type == PLIB_SETTING_INTEGER)
    {
        value = floor(value + 0.5);
        value = fmax(-BIGGEST_INTEGER, fmin(value, BIGGEST_INTEGER));
    }

    if (setting->minimum < setting->maximum)
    {
        value = fmax(setting->minimum, fmin(value, setting->maximum));
    }

    return value;
}

static void change_number(plib_settings_t *const settings, setting_t *const setting, const double value)
{
    const double limited = limit_number(setting, value);

    if (limited != setting->number)
    {
        setting->number = limited;
        settings->change_count += 1;
    }
}

static void change_text(plib_settings_t *const settings, setting_t *const setting, const char *const text)
{
    if (strcmp(setting->text, text) != 0)
    {
        memmove(setting->text, text, strlen(text) + 1);

        settings->change_count += 1;
    }
}

static bool is_same_word(const char *left, const char *right)
{
    while (*left != '\0' && tolower((unsigned char)*left) == tolower((unsigned char)*right))
    {
        left += 1;
        right += 1;
    }

    return *left == *right;
}

static bool parse_number(const setting_t *const setting, const char *const text, double *const out_value)
{
    static const char *const words[2][4] = { { "off", "false", "no", "0" }, { "on", "true", "yes", "1" } };
    char *end = NULL;

    if (setting->type == PLIB_SETTING_BOOL)
    {
        for (int index = 0; index < 8; ++index)
        {
            if (is_same_word(text, words[index / 4][index % 4]))
            {
                *out_value = index / 4;
                return true;
            }
        }

        return false;
    }

    *out_value = strtod(text, &end);
    return end != text && *end == '\0' && isfinite(*out_value);
}

static plib_result_t apply_text(plib_settings_t *const settings, setting_t *const setting, const char *const text)
{
    double value = 0.0;

    if (!is_text(text))
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    if (setting->type == PLIB_SETTING_TEXT)
    {
        change_text(settings, setting, text);
        return PLIB_OK;
    }

    if (!parse_number(setting, text, &value))
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    change_number(settings, setting, value);
    return PLIB_OK;
}

static void format_value(const setting_t *const setting, char *const out_text)
{
    if (!setting->is_added || setting->type == PLIB_SETTING_TEXT)
    {
        memcpy(out_text, setting->text, PLIB_SETTINGS_MAX_TEXT);
    }
    else if (setting->type == PLIB_SETTING_BOOL)
    {
        snprintf(out_text, PLIB_SETTINGS_MAX_TEXT, "%s", (setting->number != 0.0) ? "on" : "off");
    }
    else if (setting->type == PLIB_SETTING_INTEGER)
    {
        snprintf(out_text, PLIB_SETTINGS_MAX_TEXT, "%.0f", setting->number);
    }
    else
    {
        /* Enough digits for a float, unless it takes more to get the same double back. */
        snprintf(out_text, PLIB_SETTINGS_MAX_TEXT, "%.7g", setting->number);

        if (strtod(out_text, NULL) != setting->number)
        {
            snprintf(out_text, PLIB_SETTINGS_MAX_TEXT, "%.17g", setting->number);
        }
    }
}

/* ========================================================================== */
/* The table                                                                  */
/* ========================================================================== */

static plib_result_t create(const plib_core_api_t *const core, plib_settings_t **const out_settings)
{
    if (out_settings != NULL)
    {
        *out_settings = NULL;
    }

    if (core == NULL || out_settings == NULL)
    {
        return plib_internal_bad_call(core, PLIB_SETTINGS_API_NAME, "create: a pointer is NULL");
    }

    plib_settings_t *const settings = (plib_settings_t *)plib_internal_allocate(core, PLIB_SETTINGS_API_NAME, sizeof(*settings));

    if (settings == NULL)
    {
        return PLIB_ERROR_OUT_OF_MEMORY;
    }

    settings->core = core;
    *out_settings = settings;
    return PLIB_OK;
}

static void destroy(plib_settings_t *const settings)
{
    if (settings != NULL)
    {
        settings->core->release(settings);
    }
}

static void log_value(const plib_settings_t *const settings, const char *const problem, const char *const name)
{
    char message[MESSAGE_SIZE];

    snprintf(message, sizeof(message), "%s: '%.*s'", problem, PLIB_SETTINGS_MAX_NAME, name);
    settings->core->log(PLIB_LOG_WARNING, PLIB_SETTINGS_API_NAME, message);
}

/** @brief A new entry after the others, or NULL when full. */
static setting_t *add_entry(plib_settings_t *const settings, const char *const name)
{
    if (settings->count >= PLIB_SETTINGS_MAX)
    {
        return NULL;
    }

    setting_t *const setting = &settings->settings[settings->count];

    memset(setting, 0, sizeof(*setting));
    memcpy(setting->name, name, strlen(name) + 1);

    settings->count += 1;
    return setting;
}

static plib_result_t add(plib_settings_t *const settings, const plib_setting_config_t *const config)
{
    if (settings == NULL)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    if (config == NULL || config->struct_size < sizeof(*config) || !is_name(config->name) || (config->default_text != NULL && !is_text(config->default_text)) || config->type < PLIB_SETTING_BOOL || config->type > PLIB_SETTING_TEXT || config->minimum > config->maximum)
    {
        return plib_internal_bad_call(settings->core, PLIB_SETTINGS_API_NAME, "add: a bad name, type, text or limit");
    }

    setting_t *setting = find_any(settings, config->name);
    const bool is_known = setting != NULL && setting->is_added;
    const bool has_loaded_text = setting != NULL && !setting->is_added;
    char loaded_text[PLIB_SETTINGS_MAX_TEXT] = "";

    if (is_known && setting->type != config->type)
    {
        return plib_internal_bad_call(settings->core, PLIB_SETTINGS_API_NAME, "add: the name is taken by a setting of another type");
    }

    if (setting == NULL)
    {
        setting = add_entry(settings, config->name);

        if (setting == NULL)
        {
            return PLIB_ERROR_CAPACITY;
        }
    }

    if (has_loaded_text)
    {
        memcpy(loaded_text, setting->text, sizeof(loaded_text));

        setting->text[0] = '\0';
    }

    setting->type = config->type;
    setting->minimum = config->minimum;
    setting->maximum = config->maximum;
    setting->is_temporary = config->is_temporary;
    setting->default_number = limit_number(setting, config->default_number);
    snprintf(setting->default_text, sizeof(setting->default_text), "%s", (config->default_text != NULL) ? config->default_text : "");
    snprintf(setting->description, sizeof(setting->description), "%s", (config->description != NULL) ? config->description : "");

    if (is_known)
    {
        change_number(settings, setting, setting->number); /* the limits may be new */
        return PLIB_OK;
    }

    setting->is_added = true;
    setting->number = setting->default_number;
    memcpy(setting->text, setting->default_text, sizeof(setting->text));

    if (has_loaded_text && apply_text(settings, setting, loaded_text) != PLIB_OK)
    {
        log_value(settings, "the file has a value that doesn't fit", setting->name);
    }

    return PLIB_OK;
}

static plib_result_t set_number(plib_settings_t *const settings, const char *const name, const double value)
{
    setting_t *const setting = find_setting(settings, name);

    if (setting == NULL)
    {
        return PLIB_ERROR_NOT_FOUND;
    }

    if (setting->type == PLIB_SETTING_TEXT || !isfinite(value))
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    change_number(settings, setting, value);
    return PLIB_OK;
}

static plib_result_t set_text(plib_settings_t *const settings, const char *const name, const char *const text)
{
    setting_t *const setting = find_setting(settings, name);

    if (setting == NULL)
    {
        return PLIB_ERROR_NOT_FOUND;
    }

    return (text != NULL) ? apply_text(settings, setting, text) : PLIB_ERROR_INVALID_ARGUMENT;
}

static void reset_one(plib_settings_t *const settings, setting_t *const setting)
{
    if (setting->is_added)
    {
        change_number(settings, setting, setting->default_number);
        change_text(settings, setting, setting->default_text);
    }
}

static plib_result_t reset(plib_settings_t *const settings, const char *const name)
{
    if (settings == NULL)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    if (name != NULL)
    {
        setting_t *const setting = find_setting(settings, name);

        if (setting == NULL)
        {
            return PLIB_ERROR_NOT_FOUND;
        }

        reset_one(settings, setting);
        return PLIB_OK;
    }

    for (int32_t index = 0; index < settings->count; ++index)
    {
        reset_one(settings, &settings->settings[index]);
    }

    return PLIB_OK;
}

static double get_number(const plib_settings_t *const settings, const char *const name)
{
    const setting_t *const setting = find_setting(settings, name);

    return (setting != NULL) ? setting->number : 0.0;
}

static bool get_bool(const plib_settings_t *const settings, const char *const name)
{
    return get_number(settings, name) != 0.0;
}

static plib_result_t get_text(const plib_settings_t *const settings, const char *const name, char *const out_text, const size_t capacity)
{
    char text[PLIB_SETTINGS_MAX_TEXT];

    if (out_text == NULL || capacity == 0)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    out_text[0] = '\0';

    const setting_t *const setting = find_setting(settings, name);

    if (setting == NULL)
    {
        return PLIB_ERROR_NOT_FOUND;
    }

    format_value(setting, text);

    const size_t length = strlen(text);

    if (length >= capacity)
    {
        return PLIB_ERROR_CAPACITY;
    }

    memcpy(out_text, text, length + 1);
    return PLIB_OK;
}

static uint32_t get_change_count(const plib_settings_t *const settings)
{
    return (settings != NULL) ? settings->change_count : 0;
}

static int32_t get_count(const plib_settings_t *const settings)
{
    int32_t count = 0;

    for (int32_t index = 0; settings != NULL && index < settings->count; ++index)
    {
        count += settings->settings[index].is_added;
    }

    return count;
}

static const char *get_name(const plib_settings_t *const settings, int32_t index)
{
    for (int32_t entry = 0; settings != NULL && index >= 0 && entry < settings->count; ++entry)
    {
        if (settings->settings[entry].is_added && index-- == 0)
        {
            return settings->settings[entry].name;
        }
    }

    return NULL;
}

/* ========================================================================== */
/* Files                                                                      */
/* ========================================================================== */

/** @brief Cuts spaces off both ends, in place.  @return The new start. */
static char *trim(char *text)
{
    while (*text == ' ' || *text == '\t')
    {
        text += 1;
    }

    size_t length = strlen(text);

    while (length > 0 && (text[length - 1] == ' ' || text[length - 1] == '\t' || text[length - 1] == '\r'))
    {
        length -= 1;
    }

    text[length] = '\0';
    return text;
}

static void load_line(plib_settings_t *const settings, char *const line)
{
    char *const start = trim(line);
    char *const equals = strchr(start, '=');

    if (start[0] == '\0' || start[0] == '#')
    {
        return;
    }

    if (equals == NULL)
    {
        log_value(settings, "the file has a line without '='", start);
        return;
    }

    *equals = '\0';

    const char *const name = trim(start);
    const char *const value = trim(equals + 1);

    if (!is_name(name) || !is_text(value))
    {
        log_value(settings, "the file has a bad name or value", name);
        return;
    }

    setting_t *setting = find_any(settings, name);

    if (setting != NULL && setting->is_added)
    {
        if (apply_text(settings, setting, value) != PLIB_OK)
        {
            log_value(settings, "the file has a value that doesn't fit", name);
        }

        return;
    }

    if (setting == NULL)
    {
        setting = add_entry(settings, name);
    }

    if (setting == NULL)
    {
        log_value(settings, "the file has too many settings", name);
        return;
    }

    memcpy(setting->text, value, strlen(value) + 1);
}

static plib_result_t load(plib_settings_t *const settings, const char *const path)
{
    void *contents = NULL;
    size_t size = 0;

    if (settings == NULL || path == NULL)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    const plib_result_t result = plib_os_read_file(settings->core, PLIB_SETTINGS_API_NAME, path, MAX_FILE_SIZE, &contents, &size);

    if (result != PLIB_OK)
    {
        return result;
    }

    char *line = (char *)contents;
    char *const end = line + size;

    /* Some editors put an invisible mark in front. */
    if (size >= 3 && memcmp(line, "\xEF\xBB\xBF", 3) == 0)
    {
        line += 3;
    }

    while (line < end)
    {
        char *const newline = (char *)memchr(line, '\n', (size_t)(end - line));
        char *const next = (newline != NULL) ? newline + 1 : end;

        if (newline != NULL)
        {
            *newline = '\0';
        }

        load_line(settings, line);

        line = next;
    }

    settings->core->release(contents);
    return PLIB_OK;
}

/** @brief The text of a file that waits to be written. */
typedef struct pending_file_s
{
    const plib_core_api_t *core;
    char path[PLIB_OS_MAX_PATH];
    char new_path[PLIB_OS_MAX_PATH];
    size_t length;
    char text[1];
} pending_file_t;

static plib_result_t prepare_file(const plib_settings_t *const settings, const char *const path, pending_file_t **const out_pending)
{
    if (settings == NULL || path == NULL || strlen(path) + sizeof(NEW_EXTENSION) > PLIB_OS_MAX_PATH)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    const size_t capacity = (size_t)settings->count * LINE_SIZE + 1;
    pending_file_t *const pending = (pending_file_t *)plib_internal_allocate(settings->core, PLIB_SETTINGS_API_NAME, sizeof(*pending) + capacity);

    if (pending == NULL)
    {
        return PLIB_ERROR_OUT_OF_MEMORY;
    }

    pending->core = settings->core;
    snprintf(pending->path, sizeof(pending->path), "%s", path);
    snprintf(pending->new_path, sizeof(pending->new_path), "%s%s", path, NEW_EXTENSION);

    for (int32_t index = 0; index < settings->count; ++index)
    {
        const setting_t *const setting = &settings->settings[index];
        char value[PLIB_SETTINGS_MAX_TEXT];

        if (!setting->is_temporary)
        {
            format_value(setting, value);

            pending->length += (size_t)snprintf(pending->text + pending->length, capacity - pending->length, "%s = %s\n", setting->name, value);
        }
    }

    *out_pending = pending;
    return PLIB_OK;
}

/** @brief Writes the file and frees `pending`. */
static plib_result_t finish_file(pending_file_t *const pending)
{
    const plib_core_api_t *const core = pending->core;
    plib_result_t result = plib_os_write_file(pending->new_path, pending->text, pending->length);

    if (result == PLIB_OK && !plib_os_replace_file(pending->new_path, pending->path))
    {
        result = PLIB_ERROR_PLATFORM;
    }

    if (result != PLIB_OK)
    {
        plib_os_remove_file(pending->new_path);
        core->log(PLIB_LOG_ERROR, PLIB_SETTINGS_API_NAME, "the settings could not be written");
    }

    core->release(pending);
    return result;
}

static plib_result_t save(const plib_settings_t *const settings, const char *const path)
{
    pending_file_t *pending = NULL;
    const plib_result_t result = prepare_file(settings, path, &pending);

    return (result == PLIB_OK) ? finish_file(pending) : result;
}

static void run_file(void *const user)
{
    finish_file((pending_file_t *)user);
}

static plib_result_t save_in_background(const plib_settings_t *const settings, const char *const path, const plib_jobs_api_t *const jobs_api, plib_jobs_t *const pool)
{
    pending_file_t *pending = NULL;

    if (jobs_api == NULL || pool == NULL)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    const plib_result_t result = prepare_file(settings, path, &pending);

    if (result != PLIB_OK)
    {
        return result;
    }

    /* In order, or an older file could win. */
    jobs_api->wait_for_owner(pool, PLIB_SETTINGS_API_NAME);

    return (jobs_api->submit(pool, PLIB_SETTINGS_API_NAME, run_file, pending, NULL) == PLIB_OK) ? PLIB_OK : finish_file(pending);
}

/* ========================================================================== */
/* Console                                                                    */
/* ========================================================================== */

static void print_setting(const plib_settings_t *const settings, plib_console_t *const console, const char *const name)
{
    const setting_t *const setting = find_setting(settings, name);
    char value[PLIB_SETTINGS_MAX_TEXT];
    char line[MESSAGE_SIZE * 2];

    if (setting == NULL)
    {
        snprintf(line, sizeof(line), "No setting is called '%.*s'.", PLIB_SETTINGS_MAX_NAME, name);
    }
    else
    {
        format_value(setting, value);
        snprintf(line, sizeof(line), "%s = %s%s%s", setting->name, value, (setting->description[0] != '\0') ? "  # " : "", setting->description);
    }

    settings->console_api->print(console, line);
}

static void run_get(plib_console_t *const console, const int count, const char *const *const arguments, void *const user)
{
    const plib_settings_t *const settings = (const plib_settings_t *)user;

    if (count != 1)
    {
        settings->console_api->print(console, "Usage: get <name>");
        return;
    }

    print_setting(settings, console, arguments[0]);
}

static void run_set(plib_console_t *const console, const int count, const char *const *const arguments, void *const user)
{
    plib_settings_t *const settings = (plib_settings_t *)user;

    if (count != 2)
    {
        settings->console_api->print(console, "Usage: set <name> <value>");
        return;
    }

    if (set_text(settings, arguments[0], arguments[1]) == PLIB_ERROR_INVALID_ARGUMENT)
    {
        settings->console_api->print(console, "That value doesn't fit this setting.");
    }

    print_setting(settings, console, arguments[0]);
}

static void run_reset(plib_console_t *const console, const int count, const char *const *const arguments, void *const user)
{
    plib_settings_t *const settings = (plib_settings_t *)user;

    if (count != 1)
    {
        settings->console_api->print(console, "Usage: reset <name>");
        return;
    }

    reset(settings, arguments[0]);
    print_setting(settings, console, arguments[0]);
}

static void run_list(plib_console_t *const console, const int count, const char *const *const arguments, void *const user)
{
    const plib_settings_t *const settings = (const plib_settings_t *)user;
    const char *const start = (count > 0) ? arguments[0] : "";

    for (int32_t index = 0; index < settings->count; ++index)
    {
        if (settings->settings[index].is_added && strncmp(settings->settings[index].name, start, strlen(start)) == 0)
        {
            print_setting(settings, console, settings->settings[index].name);
        }
    }
}

static plib_result_t add_commands(plib_settings_t *const settings, const plib_console_api_t *const console_api, plib_console_t *const console)
{
    static const struct
    {
        const char *name;
        plib_console_command_fn run;
    } commands[] = { { "get", run_get }, { "set", run_set }, { "reset", run_reset }, { "settings", run_list } };

    if (settings == NULL || console_api == NULL || console == NULL)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    settings->console_api = console_api;

    for (size_t index = 0; index < sizeof(commands) / sizeof(commands[0]); ++index)
    {
        const plib_result_t result = console_api->register_command(console, PLIB_SETTINGS_API_NAME, commands[index].name, commands[index].run, settings);

        if (result != PLIB_OK)
        {
            console_api->unregister_owner(console, PLIB_SETTINGS_API_NAME);
            return result;
        }
    }

    return PLIB_OK;
}

static const plib_settings_api_t settings_api = {
    .struct_size = sizeof(plib_settings_api_t),
    .create = create,
    .destroy = destroy,
    .add = add,
    .set_number = set_number,
    .set_text = set_text,
    .reset = reset,
    .get_number = get_number,
    .get_bool = get_bool,
    .get_text = get_text,
    .get_change_count = get_change_count,
    .get_count = get_count,
    .get_name = get_name,
    .load = load,
    .save = save,
    .add_commands = add_commands,
    .save_in_background = save_in_background,
};

PLIB_INTERNAL_DEFINE_PLUGIN(settings, SETTINGS, settings_api, NULL, 0)
