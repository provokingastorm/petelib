/**
 * @file test_save.c
 * @brief Damages save and settings files in every way a crash or a player could.
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "petelib_os.h"
#include "petelib_save_api.h"
#include "petelib_settings_api.h"

#include "check.h"

static int checks_run = 0;
static int checks_failed = 0;

static size_t get_blocks(void)
{
    plib_core_memory_stats_t stats;

    plib_core_get_memory_stats(&stats, NULL);
    return stats.blocks;
}

#define SAVE_PATH "petelib_test.sav"
#define SETTINGS_PATH "petelib_test_settings.txt"
#define KIND "test_game"

static const plib_save_api_t *saves = NULL;
static const plib_settings_api_t *settings_api = NULL;
static const plib_core_api_t *core = NULL;

static int save_errors = 0;

/** @brief Keeps the output quiet, and counts the errors about files. */
static void count_errors(void *const user, const plib_log_level_t level, const char *const module, const char *const message)
{
    (void)user;
    (void)message;

    save_errors += level == PLIB_LOG_ERROR && (strcmp(module, PLIB_SAVE_API_NAME) == 0 || strcmp(module, PLIB_SETTINGS_API_NAME) == 0);
}

static bool write_version(const uint32_t version)
{
    char data[64];
    const int length = snprintf(data, sizeof(data), "data of version %u", (unsigned int)version);
    const plib_save_write_t save = { .struct_size = sizeof(save), .path = SAVE_PATH, .kind = KIND, .version = version, .data = data, .size = (size_t)length };

    return saves->write(core, &save) == PLIB_OK;
}

/** @brief The version that `read` finds, 0 for none.  Checks the contents too. */
static uint32_t read_version(bool *const out_is_recovered)
{
    plib_save_data_t save = { .struct_size = sizeof(save) };
    char expected[64];

    if (saves->read(core, SAVE_PATH, KIND, &save) != PLIB_OK)
    {
        CHECK(save.data == NULL);
        return 0;
    }

    const uint32_t version = save.version;

    snprintf(expected, sizeof(expected), "data of version %u", (unsigned int)version);
    CHECK(save.size == strlen(expected) && memcmp(save.data, expected, save.size) == 0);

    if (out_is_recovered != NULL)
    {
        *out_is_recovered = save.is_recovered;
    }

    saves->release(core, &save);
    CHECK(save.data == NULL);
    return version;
}

static void test_save(void)
{
    plib_save_data_t save = { .struct_size = sizeof(save) };
    bool is_recovered = false;
    void *file = NULL;
    size_t size = 0;

    saves->remove(SAVE_PATH);
    CHECK(saves->remove(SAVE_PATH) == PLIB_ERROR_NOT_FOUND);
    CHECK(saves->read(core, SAVE_PATH, KIND, &save) == PLIB_ERROR_NOT_FOUND);
    CHECK(write_version(1) && read_version(&is_recovered) == 1 && !is_recovered);
    CHECK(write_version(2) && read_version(&is_recovered) == 2 && !is_recovered);
    CHECK(saves->read(core, SAVE_PATH, "other_game", &save) == PLIB_ERROR_UNSUPPORTED && save.data == NULL);

    /* Every single damaged byte, and every shorter length, is noticed. */
    CHECK(plib_os_read_file(core, "test", SAVE_PATH, 1000, &file, &size) == PLIB_OK);

    unsigned char *const bytes = (unsigned char *)file;
    int noticed = 0;

    for (size_t index = 0; index < size; ++index)
    {
        bytes[index] ^= 0x10;
        CHECK(plib_os_write_file(SAVE_PATH, bytes, size) == PLIB_OK);
        noticed += read_version(&is_recovered) == 1 && is_recovered;
        bytes[index] ^= 0x10;
        CHECK(plib_os_write_file(SAVE_PATH, bytes, index) == PLIB_OK);
        noticed += read_version(&is_recovered) == 1 && is_recovered;
    }

    CHECK(noticed == (int)size * 2);

    /* A crash at each step of writing version 3. */
    CHECK(plib_os_write_file(SAVE_PATH, bytes, size) == PLIB_OK && read_version(NULL) == 2);
    CHECK(plib_os_write_file(SAVE_PATH ".new", "half a sa", 9) == PLIB_OK && read_version(NULL) == 2);
    CHECK(write_version(3) && plib_os_replace_file(SAVE_PATH, SAVE_PATH ".new"));
    CHECK(read_version(&is_recovered) == 3 && is_recovered);
    CHECK(plib_os_remove_file(SAVE_PATH ".new") && read_version(&is_recovered) == 2 && is_recovered);

    /* A damaged save must not end as the only backup without a good file in place. */
    CHECK(plib_os_write_file(SAVE_PATH, "junk", 4) == PLIB_OK && write_version(4) && read_version(NULL) == 4);
    CHECK(plib_os_write_file(SAVE_PATH, "junk", 4) == PLIB_OK);
    CHECK(saves->read(core, SAVE_PATH, KIND, &save) == PLIB_ERROR_CORRUPT_DATA);
    core->release(file);

    CHECK(saves->remove(SAVE_PATH) == PLIB_OK && read_version(NULL) == 0);
}

/** @brief Saves from jobs: always in order, and the data may change at once. */
static void test_background(void)
{
    const plib_jobs_api_t *const jobs = plib_jobs_get_api();
    plib_settings_t *settings = NULL;
    plib_jobs_t *pool = NULL;
    const plib_setting_config_t number = { .struct_size = sizeof(number), .name = "number", .type = PLIB_SETTING_INTEGER };

    CHECK(settings_api->create(core, &settings) == PLIB_OK && settings_api->add(settings, &number) == PLIB_OK);

    for (int32_t worker_count = PLIB_JOBS_NO_WORKERS; worker_count <= 4; worker_count += 5)
    {
        const plib_jobs_config_t config = { .struct_size = sizeof(config), .worker_count = worker_count };
        char data[64];
        plib_save_write_t save = { .struct_size = sizeof(save), .path = SAVE_PATH, .kind = KIND, .data = data };

        CHECK(jobs->create(core, &config, &pool) == PLIB_OK);

        save_errors = 0;

        for (uint32_t version = 1; version <= 30; ++version)
        {
            save.version = version;
            save.size = (size_t)snprintf(data, sizeof(data), "data of version %u", (unsigned int)version);
            CHECK(saves->write_in_background(core, &save, jobs, pool) == PLIB_OK);
            memset(data, 0, sizeof(data));
        }

        for (uint32_t version = 1; version <= 30; ++version)
        {
            CHECK(settings_api->set_number(settings, "number", version) == PLIB_OK && settings_api->save_in_background(settings, SETTINGS_PATH, jobs, pool) == PLIB_OK);
        }

        jobs->wait_for_owner(pool, PLIB_SAVE_API_NAME);
        jobs->wait_for_owner(pool, PLIB_SETTINGS_API_NAME);
        CHECK(save_errors == 0); /* two at once would get in each other's way */
        CHECK(saves->write_in_background(core, &save, jobs, NULL) == PLIB_ERROR_INVALID_ARGUMENT);
        save.path = "no_such_folder/petelib_test.sav";
        CHECK(saves->write_in_background(core, &save, jobs, pool) == PLIB_OK); /* only the log says it failed */
        jobs->destroy(pool);
        CHECK(read_version(NULL) == 30);
        CHECK(settings_api->set_number(settings, "number", 0.0) == PLIB_OK && settings_api->load(settings, SETTINGS_PATH) == PLIB_OK && settings_api->get_number(settings, "number") == 30.0);
        saves->remove(SAVE_PATH);
    }

    settings_api->destroy(settings);
    plib_os_remove_file(SETTINGS_PATH);
}

static void test_save_arguments(void)
{
    char folder[PLIB_OS_MAX_PATH];
    plib_save_write_t save = { .struct_size = sizeof(save), .path = SAVE_PATH, .kind = KIND };
    plib_save_data_t loaded = { .struct_size = sizeof(loaded) };

    CHECK(saves->write(core, &save) == PLIB_OK); /* nothing at all is fine */
    CHECK(saves->read(core, SAVE_PATH, KIND, &loaded) == PLIB_OK && loaded.size == 0 && loaded.data != NULL);
    saves->release(core, &loaded);
    saves->remove(SAVE_PATH);

    save.size = 10;
    CHECK(saves->write(core, &save) == PLIB_ERROR_INVALID_ARGUMENT);
    save.data = "0123456789";
    save.kind = "much too long a kind";
    CHECK(saves->write(core, &save) == PLIB_ERROR_INVALID_ARGUMENT);
    save.kind = KIND;
    save.path = "no_such_folder/petelib_test.sav";
    CHECK(saves->write(core, &save) == PLIB_ERROR_PLATFORM);

    CHECK(saves->get_folder("../escape", folder, sizeof(folder)) == PLIB_ERROR_INVALID_ARGUMENT && folder[0] == '\0');
    CHECK(saves->get_folder("", folder, sizeof(folder)) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(saves->get_folder("petelib_test", folder, 3) == PLIB_ERROR_CAPACITY && folder[0] == '\0');
}

/** @brief Folders and names outside ASCII, which Windows needs help with. */
static void test_unicode(void)
{
    const char *const folder = "petelib_t\xC3\xA9st/\xE6\x97\xA5\xE6\x9C\xAC";
    char path[128];
    void *data = NULL;
    size_t size = 0;

    snprintf(path, sizeof(path), "%s/\xC3\xBC.sav", folder);
    CHECK(plib_os_make_folder(folder) && plib_os_make_folder(folder));
    CHECK(plib_os_write_file(path, "abc", 3) == PLIB_OK && plib_os_get_stamp(path).write_time != PLIB_OS_NO_TIME);
    CHECK(plib_os_read_file(core, "test", path, 3, &data, &size) == PLIB_OK && size == 3 && strcmp((const char *)data, "abc") == 0);
    core->release(data);
    CHECK(plib_os_read_file(core, "test", path, 2, &data, &size) == PLIB_ERROR_CAPACITY && data == NULL);
    CHECK(!plib_os_make_folder(path)); /* a file is in the way */

    /* Another size is another version, even when both writes get the same time. */
    const plib_os_stamp_t stamp = plib_os_get_stamp(path);

    CHECK(stamp.size == 3 && plib_os_is_same_stamp(stamp, plib_os_get_stamp(path)));
    CHECK(plib_os_write_file(path, "abcd", 4) == PLIB_OK && !plib_os_is_same_stamp(stamp, plib_os_get_stamp(path)));
    CHECK(plib_os_remove_file(path) && plib_os_get_stamp(path).write_time == PLIB_OS_NO_TIME);
}

/* ========================================================================== */
/* Settings                                                                   */
/* ========================================================================== */

static plib_result_t add_number(plib_settings_t *const settings, const char *const name, const plib_setting_type_t type, const double value, const double low, const double high)
{
    const plib_setting_config_t config = { .struct_size = sizeof(config), .name = name, .description = "a test", .type = type, .default_number = value, .minimum = low, .maximum = high };

    return settings_api->add(settings, &config);
}

static bool has_text(const plib_settings_t *const settings, const char *const name, const char *const expected)
{
    char text[PLIB_SETTINGS_MAX_TEXT];

    return settings_api->get_text(settings, name, text, sizeof(text)) == PLIB_OK && strcmp(text, expected) == 0;
}

static void test_settings(void)
{
    static const char contents[] = "\xEF\xBB\xBF# a comment\r\n  volume =  0.25  \r\nfullscreen = maybe\nlives = 99\nname = Pete = B\nlater = 7\n= 3\nno value here\nlast = on";
    plib_settings_t *settings = NULL;
    plib_settings_t *second = NULL;
    const plib_setting_config_t name = { .struct_size = sizeof(name), .name = "name", .type = PLIB_SETTING_TEXT, .default_text = "nobody" };
    const plib_setting_config_t cheat = { .struct_size = sizeof(cheat), .name = "cheat", .type = PLIB_SETTING_BOOL, .default_number = 1.0, .is_temporary = true };
    void *file = NULL;
    size_t size = 0;

    CHECK(settings_api->create(core, &settings) == PLIB_OK);
    CHECK(add_number(settings, "volume", PLIB_SETTING_FLOAT, 0.8, 0.0, 1.0) == PLIB_OK);
    CHECK(add_number(settings, "fullscreen", PLIB_SETTING_BOOL, 1.0, 0.0, 0.0) == PLIB_OK);
    CHECK(add_number(settings, "lives", PLIB_SETTING_INTEGER, 3.0, 1.0, 9.0) == PLIB_OK);
    CHECK(settings_api->add(settings, &name) == PLIB_OK && settings_api->add(settings, &cheat) == PLIB_OK);
    CHECK(settings_api->get_number(settings, "volume") == 0.8 && settings_api->get_bool(settings, "fullscreen") && has_text(settings, "name", "nobody"));
    CHECK(settings_api->load(settings, "no such file") == PLIB_ERROR_NOT_FOUND);

    CHECK(plib_os_write_file(SETTINGS_PATH, contents, sizeof(contents) - 1) == PLIB_OK);
    CHECK(settings_api->load(settings, SETTINGS_PATH) == PLIB_OK);
    CHECK(settings_api->get_number(settings, "volume") == 0.25);
    CHECK(settings_api->get_bool(settings, "fullscreen")); /* "maybe" was skipped */
    CHECK(settings_api->get_number(settings, "lives") == 9.0 && has_text(settings, "lives", "9"));
    CHECK(has_text(settings, "name", "Pete = B"));

    /* Names nobody has added are kept, but not shown. */
    CHECK(settings_api->get_count(settings) == 5 && settings_api->get_name(settings, 5) == NULL && strcmp(settings_api->get_name(settings, 3), "name") == 0);
    CHECK(settings_api->get_number(settings, "later") == 0.0 && settings_api->set_number(settings, "later", 1.0) == PLIB_ERROR_NOT_FOUND);
    CHECK(settings_api->save(settings, SETTINGS_PATH) == PLIB_OK);
    CHECK(plib_os_read_file(core, "test", SETTINGS_PATH, 10000, &file, &size) == PLIB_OK);
    CHECK(strstr((const char *)file, "later = 7\n") != NULL && strstr((const char *)file, "cheat") == NULL && strstr((const char *)file, "volume = 0.25\n") != NULL);
    core->release(file);

    CHECK(settings_api->create(core, &second) == PLIB_OK && settings_api->load(second, SETTINGS_PATH) == PLIB_OK);
    CHECK(add_number(second, "later", PLIB_SETTING_INTEGER, 1.0, 0.0, 0.0) == PLIB_OK && settings_api->get_number(second, "later") == 7.0);
    CHECK(add_number(second, "last", PLIB_SETTING_INTEGER, 5.0, 0.0, 0.0) == PLIB_OK && settings_api->get_number(second, "last") == 5.0);
    settings_api->destroy(second);

    /* Adding again, as after a reload: the value stays, new limits count. */
    CHECK(add_number(settings, "lives", PLIB_SETTING_INTEGER, 3.0, 1.0, 5.0) == PLIB_OK && settings_api->get_number(settings, "lives") == 5.0);
    CHECK(add_number(settings, "lives", PLIB_SETTING_FLOAT, 3.0, 1.0, 5.0) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(add_number(settings, "bad name", PLIB_SETTING_FLOAT, 0.0, 0.0, 0.0) == PLIB_ERROR_INVALID_ARGUMENT);

    const uint32_t changes = settings_api->get_change_count(settings);

    CHECK(settings_api->set_number(settings, "volume", 0.25) == PLIB_OK && settings_api->get_change_count(settings) == changes);
    CHECK(settings_api->set_number(settings, "volume", 7.0) == PLIB_OK && settings_api->get_number(settings, "volume") == 1.0);
    CHECK(settings_api->get_change_count(settings) != changes);
    CHECK(settings_api->set_number(settings, "volume", (double)NAN) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(settings_api->set_text(settings, "volume", "0.1") == PLIB_OK && has_text(settings, "volume", "0.1"));
    CHECK(settings_api->set_text(settings, "volume", "0.5x") == PLIB_ERROR_INVALID_ARGUMENT && settings_api->set_text(settings, "volume", "nan") == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(settings_api->set_text(settings, "name", "two\nlines") == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(settings_api->set_text(settings, "fullscreen", "OFF") == PLIB_OK && !settings_api->get_bool(settings, "fullscreen"));
    CHECK(settings_api->reset(settings, "volume") == PLIB_OK && settings_api->get_number(settings, "volume") == 0.8);
    CHECK(settings_api->reset(settings, NULL) == PLIB_OK && has_text(settings, "name", "nobody"));

    settings_api->destroy(settings);
    plib_os_remove_file(SETTINGS_PATH);
}

static void test_full_settings(void)
{
    plib_settings_t *settings = NULL;
    char name[16];
    plib_result_t result = PLIB_OK;
    int count = 0;

    CHECK(settings_api->create(core, &settings) == PLIB_OK);

    while (result == PLIB_OK && count <= PLIB_SETTINGS_MAX)
    {
        snprintf(name, sizeof(name), "n%d", count);
        result = add_number(settings, name, PLIB_SETTING_FLOAT, 1.0 / (count + 3), 0.0, 0.0);
        count += result == PLIB_OK;
    }

    CHECK(result == PLIB_ERROR_CAPACITY && count == PLIB_SETTINGS_MAX);

    /* Every number comes back exactly. */
    CHECK(settings_api->save(settings, SETTINGS_PATH) == PLIB_OK && settings_api->load(settings, SETTINGS_PATH) == PLIB_OK);
    CHECK(settings_api->get_number(settings, "n100") == 1.0 / 103.0);
    settings_api->destroy(settings);
    plib_os_remove_file(SETTINGS_PATH);
}

static void test_commands(void)
{
    const plib_console_api_t *const console_api = plib_console_get_api();
    plib_console_t *console = NULL;
    plib_settings_t *settings = NULL;

    CHECK(console_api->create(core, &console) == PLIB_OK && settings_api->create(core, &settings) == PLIB_OK);
    CHECK(add_number(settings, "speed", PLIB_SETTING_FLOAT, 1.0, 0.0, 10.0) == PLIB_OK);
    CHECK(settings_api->add_commands(settings, console_api, console) == PLIB_OK);
    CHECK(console_api->execute(console, "set speed 2.5") == PLIB_OK && settings_api->get_number(settings, "speed") == 2.5);
    CHECK(console_api->execute(console, "set speed fast") == PLIB_OK && settings_api->get_number(settings, "speed") == 2.5);
    CHECK(console_api->execute(console, "get speed") == PLIB_OK && console_api->execute(console, "settings sp") == PLIB_OK && console_api->execute(console, "set") == PLIB_OK);
    CHECK(console_api->execute(console, "reset speed") == PLIB_OK && settings_api->get_number(settings, "speed") == 1.0);
    CHECK(console_api->unregister_owner(console, PLIB_SETTINGS_API_NAME) == 4);
    settings_api->destroy(settings);
    console_api->destroy(console);
}

int main(void)
{
    const plib_core_config_t config = { .struct_size = sizeof(config), .log = count_errors };

    CHECK(plib_core_init(&config) == PLIB_OK);

    saves = plib_save_get_api();
    settings_api = plib_settings_get_api();
    core = plib_core_get_api();

    test_save();
    test_save_arguments();
    test_background();
    test_unicode();
    test_settings();
    test_full_settings();
    test_commands();

    CHECK(get_blocks() == 0);
    printf("%d/%d checks passed\n", checks_run - checks_failed, checks_run);
    return (checks_failed == 0) ? 0 : 1;
}
