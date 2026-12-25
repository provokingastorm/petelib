/**
 * @file petelib_hot_reload.h
 * @brief Loads a game's code from a shared library (.dll / .so / .dylib) and
 * swaps in a freshly built copy while the program keeps running.
 *
 * @par How it works
 * - The library is never loaded from its build location.  It is copied to
 *   `<name>_hot_<n><ext>` next to it and the copy is loaded, so the linker
 *   can overwrite the original while the game runs (Windows locks loaded
 *   DLLs).
 * - plib_hot_module_poll watches the original's modification time.  Once a
 *   change has stayed unchanged for #PLIB_HOT_RELOAD_SETTLE_SECONDS (so a
 *   half written file is never loaded) the new build is copied and loaded.
 * - If the new build cannot be loaded, the old one keeps running.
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
        int load_count;                 /**< successful loads, names the copies */
        plib_hot_module_accept_fn accept; /**< NULL: accept every build */
        void *accept_user;
    } plib_hot_module_t;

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
