/**
 * @file petelib_hot_reload.h
 * @brief Loads a game's code from a shared library (.dll / .so / .dylib) and
 * swaps in a freshly built copy while the program keeps running.
 *
 * @par How it works
 * - The library is never loaded from its build location.  It is copied to
 *   `<name>_hot_<process>_<n><ext>` next to it and the copy is loaded, so the
 *   linker can overwrite the original while the game runs (Windows locks
 *   loaded DLLs).  On Windows the debug symbols (.pdb) are copied too, because
 *   a debugger locks those.  Copies left by a crash are deleted on the next
 *   load.
 * - plib_hot_module_poll watches the original's modification time.  Once a
 *   change has stayed unchanged for #PLIB_HOT_RELOAD_SETTLE_SECONDS (so a
 *   half written file is never loaded) the new build is copied and loaded.
 * - If the new build cannot be loaded, the old one keeps running.
 * - plib_hot_module_check does the same in two steps: it loads the new build
 *   beside the old one, and nothing is swapped until plib_hot_module_commit.
 *
 * @par Entry point
 * The library exposes a single entry point, named by the host, with the
 * signature `const void *entry(void)`.  It usually returns a pointer to a
 * static table of function pointers.
 *
 * @warning That pointer, and anything else that points into the library
 * (function pointers, string literals, static data), is only valid until the
 * next reload, so game state that must survive a reload has to live in memory
 * owned by the host and must not store such pointers.
 *
 * @note This module does not depend on raylib.
 */

#ifndef PETELIB_HOT_RELOAD_H
#define PETELIB_HOT_RELOAD_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define PLIB_HOT_RELOAD_MAX_PATH 512
#define PLIB_HOT_RELOAD_MAX_SYMBOL 64
#define PLIB_HOT_RELOAD_SETTLE_SECONDS 0.3 /**< time a change must stay unchanged */

    /** @brief Signature of the library's entry point. */
    typedef const void *(*plib_hot_module_entry_fn)(void);

    /**
     * @brief Optional check of a new build's entry() result before it replaces the running one.
     * @param api The new build's entry() result.
     * @param user The pointer given to plib_hot_module_set_accept.
     * @return false to reject the build (the old one keeps running, and the same file is not
     *     retried until it changes again).
     */
    typedef bool (*plib_hot_module_accept_fn)(const void *api, void *user);

    /** @brief A hot reloadable shared library. */
    typedef struct plib_hot_module_s
    {
        char source_path[PLIB_HOT_RELOAD_MAX_PATH]; /**< as built */
        char loaded_path[PLIB_HOT_RELOAD_MAX_PATH]; /**< the loaded copy */
        char entry_symbol[PLIB_HOT_RELOAD_MAX_SYMBOL];
        void *handle;                 /**< OS library handle */
        const void *api;              /**< entry() result */
        long long loaded_write_time;  /**< source mtime of the loaded build */
        long long pending_write_time; /**< changed mtime waiting to settle */
        double pending_since_seconds;
        bool is_change_pending;
        int load_count; /**< builds dealt with: loaded, rejected or broken */
        plib_hot_module_accept_fn accept; /**< NULL: accept every build */
        void *accept_user;

        double settle_seconds; /**< starts as PLIB_HOT_RELOAD_SETTLE_SECONDS */
        int failed_attempts;   /**< at loading the pending change */

        /** @brief A new build that is loaded but not swapped in yet. */
        char next_path[PLIB_HOT_RELOAD_MAX_PATH];
        void *next_handle; /**< NULL: there is none */
        const void *next_api;
        long long next_write_time;
    } plib_hot_module_t;

    /** @brief What plib_hot_module_check found. */
    typedef enum plib_hot_module_check_e
    {
        PLIB_HOT_MODULE_UNCHANGED = 0, /**< nothing new, or it is still settling */
        PLIB_HOT_MODULE_READY,         /**< `next_api` is the new build's entry() result */
        PLIB_HOT_MODULE_FAILED         /**< the new file can't be used; reported once per change */
    } plib_hot_module_check_t;

    /**
     * @brief Loads the library at `library_path` and calls `entry_symbol`.
     * @param[out] module Module to load into.  Left unloaded on failure.
     * @param library_path Path of the library as built.
     * @param entry_symbol Name of the library's entry point.
     * @return true on success, false on failure.
     */
    bool plib_hot_module_load(plib_hot_module_t *module, const char *library_path,
                            const char *entry_symbol);

    /**
     * @brief Installs a check run on every later build before it is swapped in.
     *
     * The first load is not checked: inspect `module->api` after loading instead.
     * @param module Module to install the check on.
     * @param accept The check, or NULL to accept every build.
     * @param user Passed through to `accept`.
     */
    void plib_hot_module_set_accept(plib_hot_module_t *module, plib_hot_module_accept_fn accept,
                                  void *user);

    /**
     * @brief Checks for a new build and swaps it in.  Call once per frame.
     * @param module Module to poll.
     * @return true on the frame a new build was loaded; `module->api` then points at the new
     *     library's table.
     */
    bool plib_hot_module_poll(plib_hot_module_t *module);

    /**
     * @brief Checks for a new build and loads it beside the running one, without swapping.
     *
     * After PLIB_HOT_MODULE_READY both builds are loaded.  Finish with plib_hot_module_commit or
     * plib_hot_module_reject; until then every call returns PLIB_HOT_MODULE_READY.  The accept
     * check is not used.
     * @param module Module to check.
     * @return What was found.
     */
    plib_hot_module_check_t plib_hot_module_check(plib_hot_module_t *module);

    /**
     * @brief Like plib_hot_module_check, but loads the file at once, even when it has not changed.
     *
     * For a "reload" key, and for tests.
     * @param module Module to check.
     * @return PLIB_HOT_MODULE_READY or PLIB_HOT_MODULE_FAILED.
     */
    plib_hot_module_check_t plib_hot_module_check_now(plib_hot_module_t *module);

    /**
     * @brief Swaps the new build in and unloads the old one.
     * @param module Module with a new build ready.
     */
    void plib_hot_module_commit(plib_hot_module_t *module);

    /**
     * @brief Unloads the new build.  The same file is not tried again until it changes.
     * @param module Module with a new build ready.
     */
    void plib_hot_module_reject(plib_hot_module_t *module);

    /**
     * @brief Unloads the library and deletes the loaded copy.
     * @param module Module to unload.
     */
    void plib_hot_module_unload(plib_hot_module_t *module);

    /**
     * @brief Last error from load / poll, for logging.
     * @return The error text.  Never NULL.
     */
    const char *plib_hot_module_get_last_error(void);

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_HOT_RELOAD_H */
