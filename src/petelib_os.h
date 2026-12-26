/**
 * @file petelib_os.h
 * @brief Threads and files, the same on every system.  For petelib's own modules only.
 *
 * Paths are UTF-8.  Doesn't include windows.h, which clashes with raylib.h.
 */

#ifndef PETELIB_OS_H
#define PETELIB_OS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "petelib_core.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define PLIB_OS_MAX_PATH 1024
#define PLIB_OS_NO_TIME INT64_MIN /**< the file is not there */

    /** @brief Room for the system's own object, whatever it is. */
    typedef struct plib_os_mutex_s
    {
        void *storage[16];
    } plib_os_mutex_t;

    typedef struct plib_os_condition_s
    {
        void *storage[16];
    } plib_os_condition_t;

    typedef struct plib_os_thread_s
    {
        void *storage[2];
        void (*run)(void *user);
        void *user;
    } plib_os_thread_t;

    /**
     * @brief When a file last changed, and its size.
     *
     * Windows may give two writes within some 15 ms the same time.  The size tells most of those
     * apart.
     */
    typedef struct plib_os_stamp_s
    {
        int64_t write_time; /**< in the system's own units, or #PLIB_OS_NO_TIME */
        int64_t size;
    } plib_os_stamp_t;

    static inline bool plib_os_is_same_stamp(const plib_os_stamp_t left, const plib_os_stamp_t right)
    {
        return left.write_time == right.write_time && left.size == right.size;
    }

    void plib_os_mutex_init(plib_os_mutex_t *mutex);
    void plib_os_mutex_destroy(plib_os_mutex_t *mutex);
    void plib_os_mutex_lock(plib_os_mutex_t *mutex);
    void plib_os_mutex_unlock(plib_os_mutex_t *mutex);

    void plib_os_condition_init(plib_os_condition_t *condition);
    void plib_os_condition_destroy(plib_os_condition_t *condition);
    /** @brief Lets go of the mutex, sleeps until woken, and takes it again. */
    void plib_os_condition_wait(plib_os_condition_t *condition, plib_os_mutex_t *mutex);
    void plib_os_condition_wake_all(plib_os_condition_t *condition);

    /** @brief Starts a thread.  `thread` must stay where it is until plib_os_thread_join. */
    bool plib_os_thread_start(plib_os_thread_t *thread, void (*run)(void *user), void *user);
    void plib_os_thread_join(plib_os_thread_t *thread);
    int32_t plib_os_get_processor_count(void);
    /** @brief A number that no other running thread has.  A later thread may get it again. */
    uint64_t plib_os_get_thread_id(void);

    /**
     * @brief Reads a whole file into memory from the core.  One zero byte follows the contents.
     * @return PLIB_ERROR_NOT_FOUND, PLIB_ERROR_CAPACITY (over `max_size`), PLIB_ERROR_PLATFORM or
     *     PLIB_ERROR_OUT_OF_MEMORY.
     */
    plib_result_t plib_os_read_file(const plib_core_api_t *core, const char *owner, const char *path, size_t max_size, void **out_data, size_t *out_size);
    /** @brief Writes a file and waits until it is on the disk. */
    plib_result_t plib_os_write_file(const char *path, const void *data, size_t size);
    /** @brief Moves a file over another one, in one step. */
    bool plib_os_replace_file(const char *from, const char *to);
    bool plib_os_remove_file(const char *path);
    /** @brief Reads what tells one version of a file from the next, for plib_os_is_same_stamp. */
    plib_os_stamp_t plib_os_get_stamp(const char *path);
    /** @brief Creates a folder and the ones above it.  Fine if it exists; false if a file is in the way. */
    bool plib_os_make_folder(const char *path);
    /** @brief The folder where this system keeps the user's application data. */
    bool plib_os_get_data_folder(char *out_path, size_t capacity);
    /** @brief The user's language as the system writes it, such as "en-US" or "de_DE.UTF-8". */
    bool plib_os_get_language(char *out_language, size_t capacity);

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_OS_H */
