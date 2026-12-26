/**
 * @file test_assets.c
 * @brief Loads, reloads and releases files in the background.
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "petelib.h"
#include "petelib_os.h"

#include "ase_writer.h"

#include "check.h"

static int checks_run = 0;
static int checks_failed = 0;

static size_t get_blocks(void)
{
    plib_core_memory_stats_t stats;

    plib_core_get_memory_stats(&stats, NULL);
    return stats.blocks;
}

#define FOLDER "petelib_assets_files" /* not the name of this program */
#define GIVE_UP_SECONDS 10.0

static const plib_assets_api_t *assets_api = NULL;
static const plib_jobs_api_t *jobs = NULL;
static const plib_core_api_t *core = NULL;
static plib_assets_t *assets = NULL;

static void write_text(const char *const name, const char *const text)
{
    char path[128];

    snprintf(path, sizeof(path), FOLDER "/%s", name);
    CHECK(plib_os_write_file(path, text, strlen(text)) == PLIB_OK);
}

static bool has_file(const plib_asset_t asset, const char *const expected)
{
    size_t size = 0;
    const char *const text = (const char *)assets_api->get_file(assets, asset, &size);

    return text != NULL && size == strlen(expected) && strcmp(text, expected) == 0;
}

/** @brief Runs frames until the asset has been loaded this many times. */
static bool run_until_version(const plib_asset_t asset, const uint32_t version)
{
    const double give_up = plib_net_time_seconds() + GIVE_UP_SECONDS;

    while (assets_api->get_version(assets, asset) < version && plib_net_time_seconds() < give_up)
    {
        assets_api->update(assets, 0.001f);
        plib_net_sleep_seconds(0.002);
    }

    return assets_api->get_version(assets, asset) == version;
}

/** @brief Long enough to notice a change and load it. */
static void run_for_a_while(void)
{
    const double end = plib_net_time_seconds() + 0.9;

    while (plib_net_time_seconds() < end)
    {
        assets_api->update(assets, 0.001f);
        plib_net_sleep_seconds(0.002);
    }
}

static void test_files(void)
{
    plib_asset_t first = PLIB_ASSETS_NONE;
    plib_asset_t same = PLIB_ASSETS_NONE;
    plib_asset_t missing = PLIB_ASSETS_NONE;
    plib_assets_progress_t progress = { .struct_size = sizeof(progress) };

    write_text("a.txt", "first");
    CHECK(assets_api->request(assets, PLIB_ASSET_FILE, "a.txt", &first) == PLIB_OK);
    CHECK(assets_api->request(assets, PLIB_ASSET_FILE, "a.txt", &same) == PLIB_OK && same == first);
    CHECK(assets_api->request(assets, PLIB_ASSET_FILE, "missing.txt", &missing) == PLIB_OK);
    CHECK(assets_api->get_state(assets, first) == PLIB_ASSET_LOADING && assets_api->get_file(assets, first, NULL) == NULL);
    CHECK(assets_api->get_result(assets, first) == PLIB_ERROR_WOULD_BLOCK);
    CHECK(assets_api->wait(assets, first) == PLIB_ASSET_READY && has_file(first, "first"));
    CHECK(assets_api->wait(assets, missing) == PLIB_ASSET_FAILED && assets_api->get_result(assets, missing) == PLIB_ERROR_NOT_FOUND);
    CHECK(assets_api->get_progress(assets, &progress) == PLIB_OK && progress.total == 2 && progress.finished == 2 && progress.failed == 1);

    /* A changed file is loaded again.  One that vanished or was locked leaves the old contents. */
    write_text("a.txt", "second one");
    CHECK(run_until_version(first, 2) && has_file(first, "second one"));
    CHECK(plib_os_remove_file(FOLDER "/a.txt"));

    run_for_a_while();

    CHECK(has_file(first, "second one") && assets_api->get_state(assets, first) == PLIB_ASSET_READY);
    write_text("a.txt", "third");
    CHECK(run_until_version(first, 3) && has_file(first, "third"));

    /* A file that was missing may appear later. */
    write_text("missing.txt", "here");
    CHECK(run_until_version(missing, 1) && assets_api->get_state(assets, missing) == PLIB_ASSET_READY);

    assets_api->release(assets, first);
    CHECK(assets_api->get_state(assets, first) == PLIB_ASSET_READY); /* asked for twice */
    assets_api->release(assets, first);
    CHECK(assets_api->get_state(assets, first) == PLIB_ASSET_FAILED && assets_api->get_file(assets, first, NULL) == NULL);
    assets_api->release(assets, first);
    assets_api->release(assets, missing);
}

static void test_kinds(void)
{
    const plib_aseprite_api_t *const aseprite = plib_aseprite_get_api();
    static const unsigned char wave[44 + 8] = "RIFF\x2C\0\0\0WAVEfmt \x10\0\0\0\1\0\1\0\x80\xBB\0\0\0\x77\1\0\2\0\x10\0data\x08\0\0";
    plib_aseprite_info_t info = { .struct_size = sizeof(info) };
    plib_asset_t document = PLIB_ASSETS_NONE;
    plib_asset_t sprite = PLIB_ASSETS_NONE;
    plib_asset_t sound = PLIB_ASSETS_NONE;
    plib_asset_t broken = PLIB_ASSETS_NONE;
    buffer_t file;

    build_rgba_doc(&file);
    CHECK(plib_os_write_file(FOLDER "/hero.ase", file.data, file.size) == PLIB_OK);
    CHECK(plib_os_write_file(FOLDER "/beep.wav", wave, sizeof(wave)) == PLIB_OK);
    write_text("broken.ase", "this is not a picture");

    CHECK(assets_api->request(assets, PLIB_ASSET_DOCUMENT, "hero.ase", &document) == PLIB_OK);
    CHECK(assets_api->request(assets, PLIB_ASSET_SPRITE, "hero.ase", &sprite) == PLIB_OK && sprite != document);
    CHECK(assets_api->request(assets, PLIB_ASSET_SOUND, "beep.wav", &sound) == PLIB_OK);
    CHECK(assets_api->request(assets, PLIB_ASSET_DOCUMENT, "broken.ase", &broken) == PLIB_OK);
    CHECK(assets_api->wait(assets, document) == PLIB_ASSET_READY);
    CHECK(aseprite->get_info(assets_api->get_document(assets, document), &info) == PLIB_OK && info.frame_count > 0);
    CHECK(assets_api->get_sound(assets, document) == NULL && assets_api->get_file(assets, document, NULL) == NULL);
    CHECK(assets_api->wait(assets, sound) == PLIB_ASSET_READY && assets_api->get_sound(assets, sound) != NULL);
    CHECK(assets_api->wait(assets, broken) == PLIB_ASSET_FAILED && assets_api->get_result(assets, broken) == PLIB_ERROR_CORRUPT_DATA);

    /* Textures need a window. */
    CHECK(assets_api->wait(assets, sprite) == PLIB_ASSET_FAILED && assets_api->get_result(assets, sprite) == PLIB_ERROR_WOULD_BLOCK);

    /* A broken save in the art program keeps the good picture; the next one replaces it. */
    write_text("hero.ase", "half written");
    run_for_a_while();

    CHECK(assets_api->get_version(assets, document) == 1 && assets_api->get_document(assets, document) != NULL);
    CHECK(plib_os_write_file(FOLDER "/hero.ase", file.data, file.size) == PLIB_OK && run_until_version(document, 2));
    free(file.data);
}

/** @brief As in a shipped game: nothing is watched, and `update` alone gets every file. */
static void test_without_watching(plib_jobs_t *const pool)
{
    const plib_assets_config_t config = { .struct_size = sizeof(config), .pool = pool, .folder = FOLDER };
    const double give_up = plib_net_time_seconds() + GIVE_UP_SECONDS;
    plib_assets_progress_t progress = { .struct_size = sizeof(progress) };
    plib_assets_t *shipped = NULL;
    plib_asset_t asset = PLIB_ASSETS_NONE;
    char name[32];

    CHECK(assets_api->create(core, &config, &shipped) == PLIB_OK);
    CHECK(assets_api->request(shipped, PLIB_ASSET_SOUND, "beep.wav", &asset) == PLIB_ERROR_INVALID_ARGUMENT); /* no mixer */

    for (int index = 0; index < 100; ++index)
    {
        snprintf(name, sizeof(name), "missing%d.txt", index);
        CHECK(assets_api->request(shipped, PLIB_ASSET_FILE, (index == 0) ? "a.txt" : name, &asset) == PLIB_OK);
    }

    do
    {
        assets_api->update(shipped, 0.001f);
        assets_api->get_progress(shipped, &progress);
    } while (progress.finished < progress.total && plib_net_time_seconds() < give_up);

    CHECK(progress.total == 100 && progress.finished == 100 && progress.failed == 99);
    assets_api->destroy(shipped);
}

/** @brief Many at once, more than the queue holds, some released before they are loaded. */
static void test_many(void)
{
    static plib_asset_t ids[200];
    char name[32];
    int right = 0;

    for (int index = 0; index < 200; ++index)
    {
        snprintf(name, sizeof(name), "many%d.txt", index);
        write_text(name, name);
        CHECK(assets_api->request(assets, PLIB_ASSET_FILE, name, &ids[index]) == PLIB_OK);
    }

    for (int index = 0; index < 200; index += 3)
    {
        assets_api->release(assets, ids[index]);
    }

    for (int index = 0; index < 200; ++index)
    {
        snprintf(name, sizeof(name), "many%d.txt", index);

        if (index % 3 != 0)
        {
            right += assets_api->wait(assets, ids[index]) == PLIB_ASSET_READY && has_file(ids[index], name);
        }
    }

    CHECK(right == 133);

    for (int index = 0; index < 200; ++index)
    {
        snprintf(name, sizeof(name), FOLDER "/many%d.txt", index);
        plib_os_remove_file(name);
    }

    CHECK(assets_api->request(assets, PLIB_ASSET_FILE, "", &ids[0]) == PLIB_ERROR_INVALID_ARGUMENT && ids[0] == PLIB_ASSETS_NONE);
}

static void run_all(const int32_t worker_count)
{
    const plib_audio_api_t *const audio = plib_audio_get_api();
    const plib_jobs_config_t jobs_config = { .struct_size = sizeof(jobs_config), .worker_count = worker_count, .capacity = 16 };
    const plib_audio_config_t audio_config = { .struct_size = sizeof(audio_config) };
    plib_jobs_t *pool = NULL;
    plib_audio_t *mixer = NULL;

    CHECK(jobs->create(core, &jobs_config, &pool) == PLIB_OK && audio->create(core, &audio_config, &mixer) == PLIB_OK);

    const plib_assets_config_t config = { .struct_size = sizeof(config), .pool = pool, .mixer = mixer, .folder = FOLDER, .is_watching = true };

    CHECK(assets_api->create(core, &config, &assets) == PLIB_OK);
    test_files();
    test_kinds();
    test_many();
    test_without_watching(pool);

    plib_asset_t asset = PLIB_ASSETS_NONE;

    CHECK(assets_api->request(assets, PLIB_ASSET_FILE, "beep.wav", &asset) == PLIB_OK);
    assets_api->destroy(assets); /* with a job still running */
    audio->destroy(mixer);
    jobs->destroy(pool);
    plib_os_remove_file(FOLDER "/a.txt");
    plib_os_remove_file(FOLDER "/missing.txt");
    CHECK(get_blocks() == 0);
}

int main(void)
{
    SetTraceLogLevel(LOG_NONE);

    assets_api = plib_assets_get_api();
    jobs = plib_jobs_get_api();
    core = plib_core_get_api();

    CHECK(plib_os_make_folder(FOLDER));
    run_all(3);
    run_all(PLIB_JOBS_NO_WORKERS);

    CHECK(get_blocks() == 0);
    printf("%d/%d checks passed\n", checks_run - checks_failed, checks_run);
    return (checks_failed == 0) ? 0 : 1;
}
