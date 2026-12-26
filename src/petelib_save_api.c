/**
 * @file petelib_save_api.c
 * @brief Save files (see petelib_save_api.h).
 *
 * The file: "PLSV", format, kind (16 bytes), version, size (8 bytes), checksum
 * of all the rest, then the data.  Numbers are little-endian.
 */

#include <stdio.h>

#include "petelib_internal.h"
#include "petelib_os.h"
#include "petelib_save_api.h"

#define FORMAT 1
#define KIND_OFFSET 8
#define VERSION_OFFSET 24
#define SIZE_OFFSET 28
#define CHECKSUM_OFFSET 36
#define HEADER_SIZE 40
#define NEW_EXTENSION ".new"
#define BACKUP_EXTENSION ".bak"

static const char magic[4] = { 'P', 'L', 'S', 'V' };

static void put_number(unsigned char *const bytes, const uint64_t value, const int count)
{
    for (int index = 0; index < count; ++index)
    {
        bytes[index] = (unsigned char)(value >> (8 * index));
    }
}

static uint64_t take_number(const unsigned char *const bytes, const int count)
{
    uint64_t value = 0;

    for (int index = 0; index < count; ++index)
    {
        value |= (uint64_t)bytes[index] << (8 * index);
    }

    return value;
}

/** @brief CRC-32, the one zip and PNG use. */
static uint32_t add_to_checksum(uint32_t checksum, const unsigned char *const bytes, const size_t size)
{
    for (size_t index = 0; index < size; ++index)
    {
        checksum ^= bytes[index];

        for (int bit = 0; bit < 8; ++bit)
        {
            checksum = (checksum >> 1) ^ (0xEDB88320u & (0u - (checksum & 1u)));
        }
    }

    return checksum;
}

static uint32_t get_checksum(const unsigned char *const file, const size_t data_size)
{
    const uint32_t header = add_to_checksum(UINT32_MAX, file, CHECKSUM_OFFSET);

    return ~add_to_checksum(header, file + HEADER_SIZE, data_size);
}

static bool make_path(char *const out_path, const char *const path, const char *const extension)
{
    const int length = snprintf(out_path, PLIB_OS_MAX_PATH, "%s%s", path, extension);

    return length > 0 && length < PLIB_OS_MAX_PATH;
}

static bool is_kind(const char *const kind)
{
    return kind != NULL && kind[0] != '\0' && strlen(kind) < PLIB_SAVE_MAX_KIND;
}

static plib_result_t get_folder(const char *const application, char *const out_path, const size_t capacity)
{
    char base[PLIB_OS_MAX_PATH];

    if (out_path == NULL || capacity == 0)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    out_path[0] = '\0';

    if (application == NULL || application[0] == '\0' || application[0] == '.' || strpbrk(application, "/\\:*?\"<>|") != NULL)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    if (!plib_os_get_data_folder(base, sizeof(base)))
    {
        return PLIB_ERROR_PLATFORM;
    }

    const int length = snprintf(out_path, capacity, "%s/%s", base, application);

    if (length < 0 || (size_t)length >= capacity)
    {
        out_path[0] = '\0';
        return PLIB_ERROR_CAPACITY;
    }

    if (!plib_os_make_folder(out_path))
    {
        out_path[0] = '\0';
        return PLIB_ERROR_PLATFORM;
    }

    return PLIB_OK;
}

/** @brief A finished file that waits to be written. */
typedef struct pending_save_s
{
    const plib_core_api_t *core;
    char path[PLIB_OS_MAX_PATH];
    size_t file_size;
    unsigned char file[1]; /**< the header and the data */
} pending_save_t;

/** @brief Checks a save and puts its file together in memory. */
static plib_result_t prepare_save(const plib_core_api_t *const core, const plib_save_write_t *const save, pending_save_t **const out_pending)
{
    char test_path[PLIB_OS_MAX_PATH];

    if (core == NULL || save == NULL || save->struct_size < sizeof(*save) || save->path == NULL || !is_kind(save->kind) || (save->data == NULL && save->size > 0) || !make_path(test_path, save->path, NEW_EXTENSION) || !make_path(test_path, save->path, BACKUP_EXTENSION))
    {
        return plib_internal_bad_call(core, PLIB_SAVE_API_NAME, "write: a field is missing or too long");
    }

    if (save->size > PLIB_SAVE_MAX_BYTES)
    {
        return PLIB_ERROR_CAPACITY;
    }

    pending_save_t *const pending = (pending_save_t *)plib_internal_allocate(core, PLIB_SAVE_API_NAME, sizeof(*pending) + HEADER_SIZE + save->size);

    if (pending == NULL)
    {
        return PLIB_ERROR_OUT_OF_MEMORY;
    }

    unsigned char *const file = pending->file;

    memcpy(file, magic, sizeof(magic));
    put_number(file + sizeof(magic), FORMAT, 4);
    memcpy(file + KIND_OFFSET, save->kind, strlen(save->kind));
    put_number(file + VERSION_OFFSET, save->version, 4);
    put_number(file + SIZE_OFFSET, save->size, 8);

    if (save->size > 0)
    {
        memcpy(file + HEADER_SIZE, save->data, save->size);
    }

    put_number(file + CHECKSUM_OFFSET, get_checksum(file, save->size), 4);

    pending->core = core;
    pending->file_size = HEADER_SIZE + save->size;
    memcpy(pending->path, save->path, strlen(save->path) + 1);

    *out_pending = pending;
    return PLIB_OK;
}

/** @brief Writes the file and frees `pending`. */
static plib_result_t finish_save(pending_save_t *const pending)
{
    const plib_core_api_t *const core = pending->core;
    char new_path[PLIB_OS_MAX_PATH];
    char backup_path[PLIB_OS_MAX_PATH];

    make_path(new_path, pending->path, NEW_EXTENSION);
    make_path(backup_path, pending->path, BACKUP_EXTENSION);

    plib_result_t result = plib_os_write_file(new_path, pending->file, pending->file_size);

    if (result == PLIB_OK)
    {
        /* At any moment, one of the three files is complete and `read` finds it. */
        plib_os_replace_file(pending->path, backup_path);

        result = plib_os_replace_file(new_path, pending->path) ? PLIB_OK : PLIB_ERROR_PLATFORM;
    }
    else
    {
        plib_os_remove_file(new_path);
    }

    if (result != PLIB_OK)
    {
        core->log(PLIB_LOG_ERROR, PLIB_SAVE_API_NAME, "the save could not be written");
    }

    core->release(pending);
    return result;
}

static plib_result_t write_save(const plib_core_api_t *const core, const plib_save_write_t *const save)
{
    pending_save_t *pending = NULL;
    const plib_result_t result = prepare_save(core, save, &pending);

    return (result == PLIB_OK) ? finish_save(pending) : result;
}

static void run_save(void *const user)
{
    finish_save((pending_save_t *)user);
}

static plib_result_t write_in_background(const plib_core_api_t *const core, const plib_save_write_t *const save, const plib_jobs_api_t *const jobs_api, plib_jobs_t *const pool)
{
    pending_save_t *pending = NULL;

    if (jobs_api == NULL || pool == NULL)
    {
        return plib_internal_bad_call(core, PLIB_SAVE_API_NAME, "write_in_background: there is no pool");
    }

    const plib_result_t result = prepare_save(core, save, &pending);

    if (result != PLIB_OK)
    {
        return result;
    }

    jobs_api->wait_for_owner(pool, PLIB_SAVE_API_NAME);

    /* With a full queue the save still matters more than the frame. */
    return (jobs_api->submit(pool, PLIB_SAVE_API_NAME, run_save, pending, NULL) == PLIB_OK) ? PLIB_OK : finish_save(pending);
}

/** @brief Reads and checks one of the files. */
static plib_result_t read_one(const plib_core_api_t *const core, const char *const path, const char *const kind, plib_save_data_t *const out_save)
{
    char stored_kind[PLIB_SAVE_MAX_KIND];
    void *contents = NULL;
    size_t size = 0;
    const plib_result_t result = plib_os_read_file(core, PLIB_SAVE_API_NAME, path, (size_t)PLIB_SAVE_MAX_BYTES + HEADER_SIZE, &contents, &size);

    if (result != PLIB_OK)
    {
        return (result == PLIB_ERROR_CAPACITY) ? PLIB_ERROR_CORRUPT_DATA : result;
    }

    unsigned char *const file = (unsigned char *)contents;

    if (size < HEADER_SIZE || memcmp(file, magic, sizeof(magic)) != 0 || take_number(file + sizeof(magic), 4) != FORMAT || take_number(file + SIZE_OFFSET, 8) != size - HEADER_SIZE || take_number(file + CHECKSUM_OFFSET, 4) != get_checksum(file, size - HEADER_SIZE))
    {
        core->release(file);
        return PLIB_ERROR_CORRUPT_DATA;
    }

    memset(stored_kind, 0, sizeof(stored_kind));
    memcpy(stored_kind, kind, strlen(kind));

    if (memcmp(file + KIND_OFFSET, stored_kind, sizeof(stored_kind)) != 0)
    {
        core->release(file);
        return PLIB_ERROR_UNSUPPORTED;
    }

    out_save->version = (uint32_t)take_number(file + VERSION_OFFSET, 4);
    out_save->size = size - HEADER_SIZE;
    out_save->data = file;

    /* The data goes to the front, where it is aligned for any type; the closing zero comes along. */
    memmove(file, file + HEADER_SIZE, out_save->size + 1);
    return PLIB_OK;
}

static plib_result_t read_save(const plib_core_api_t *const core, const char *const path, const char *const kind, plib_save_data_t *const out_save)
{
    static const char *const extensions[] = { "", NEW_EXTENSION, BACKUP_EXTENSION };
    plib_result_t answer = PLIB_ERROR_NOT_FOUND;

    if (core == NULL || path == NULL || !is_kind(kind) || out_save == NULL || out_save->struct_size < sizeof(*out_save))
    {
        return plib_internal_bad_call(core, PLIB_SAVE_API_NAME, "read: an argument is missing or too long");
    }

    out_save->version = 0;
    out_save->data = NULL;
    out_save->size = 0;
    out_save->is_recovered = false;

    for (size_t index = 0; index < sizeof(extensions) / sizeof(extensions[0]); ++index)
    {
        char full_path[PLIB_OS_MAX_PATH];

        if (!make_path(full_path, path, extensions[index]))
        {
            return PLIB_ERROR_INVALID_ARGUMENT;
        }

        const plib_result_t result = read_one(core, full_path, kind, out_save);

        if (result == PLIB_OK)
        {
            out_save->is_recovered = index > 0;

            if (index > 0)
            {
                core->log(PLIB_LOG_WARNING, PLIB_SAVE_API_NAME, "the newest save is damaged or missing; using another copy");
            }

            return PLIB_OK;
        }

        /* Running out of memory says nothing about the file, so don't go on to an older one. */
        if (result == PLIB_ERROR_OUT_OF_MEMORY)
        {
            return result;
        }

        answer = (answer == PLIB_ERROR_NOT_FOUND) ? result : answer;
    }

    return answer;
}

static void release_save(const plib_core_api_t *const core, plib_save_data_t *const save)
{
    if (core != NULL && save != NULL)
    {
        core->release(save->data);

        save->data = NULL;
        save->size = 0;
    }
}

static plib_result_t remove_save(const char *const path)
{
    char new_path[PLIB_OS_MAX_PATH];
    char backup_path[PLIB_OS_MAX_PATH];

    if (path == NULL || !make_path(new_path, path, NEW_EXTENSION) || !make_path(backup_path, path, BACKUP_EXTENSION))
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    const bool is_new_removed = plib_os_remove_file(new_path);
    const bool is_backup_removed = plib_os_remove_file(backup_path);
    const bool is_removed = plib_os_remove_file(path);

    return (is_removed || is_backup_removed || is_new_removed) ? PLIB_OK : PLIB_ERROR_NOT_FOUND;
}

static const plib_save_api_t save_api = {
    .struct_size = sizeof(plib_save_api_t),
    .get_folder = get_folder,
    .write = write_save,
    .read = read_save,
    .release = release_save,
    .remove = remove_save,
    .write_in_background = write_in_background,
};

PLIB_INTERNAL_DEFINE_PLUGIN(save, SAVE, save_api, NULL, 0)
