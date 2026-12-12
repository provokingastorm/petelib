/*
 * petelib_hot_reload.h
 * ----------------------------------------------------------------------------
 * Loads a game's code from a shared library (.dll / .so / .dylib) and swaps
 * in a freshly built copy while the program keeps running.
 *
 * How it works
 *   - The library is never loaded from its build location.  It is copied to
 *     "<name>_hot_<n><ext>" next to it and the copy is loaded, so the linker
 *     can overwrite the original while the game runs (Windows locks loaded
 *     DLLs).
 *   - plib_hot_module_poll watches the original's modification time.  Once a
 *     change has stayed unchanged for PLIB_HOT_RELOAD_SETTLE_SECONDS (so a
 *     half written file is never loaded) the new build is copied and loaded.
 *   - If the new build cannot be loaded, the old one keeps running.
 *
 * The library exposes a single entry point, named by the host, with the
 * signature `const void *entry(void)`.  It usually returns a pointer to a
 * static table of function pointers.  That pointer, and anything else that
 * points into the library (function pointers, string literals, static data),
 * is only valid until the next reload, so game state that must survive a
 * reload has to live in memory owned by the host and must not store such
 * pointers.
 *
 * This module does not depend on raylib.
 * ----------------------------------------------------------------------------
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
#define PLIB_HOT_RELOAD_SETTLE_SECONDS 0.3

    /* Signature of the library's entry point. */
    typedef const void *(*plib_hot_module_entry_fn)(void);

    /* Optional check of a new build's entry() result before it replaces the
     * running one.  Return false to reject the build (the old one keeps
     * running, and the same file is not retried until it changes again). */
    typedef bool (*plib_hot_module_accept_fn)(const void *api, void *user);

    typedef struct plib_hot_module_s
    {
        char source_path[PLIB_HOT_RELOAD_MAX_PATH]; /* as built           */
        char loaded_path[PLIB_HOT_RELOAD_MAX_PATH]; /* the loaded copy    */
        char entry_symbol[PLIB_HOT_RELOAD_MAX_SYMBOL];
        void *handle;                 /* OS library handle  */
        const void *api;              /* entry() result     */
        long long loaded_write_time;  /* source mtime of the loaded build    */
        long long pending_write_time; /* changed mtime waiting to settle     */
        double pending_since_seconds;
        bool is_change_pending;
        int load_count;                 /* successful loads, names the copies  */
        plib_hot_module_accept_fn accept; /* NULL: accept every build            */
        void *accept_user;
    } plib_hot_module_t;

    /* Loads the library at `library_path` and calls `entry_symbol`.  Returns
     * false (and leaves the module unloaded) on failure. */
    bool plib_hot_module_load(plib_hot_module_t *module, const char *library_path,
                            const char *entry_symbol);

    /* Installs a check run on every later build before it is swapped in (the
     * first load is not checked: inspect module->api after loading instead). */
    void plib_hot_module_set_accept(plib_hot_module_t *module, plib_hot_module_accept_fn accept,
                                  void *user);

    /* Call once per frame.  Returns true on the frame a new build was loaded;
     * module->api then points at the new library's table. */
    bool plib_hot_module_poll(plib_hot_module_t *module);

    /* Unloads the library and deletes the loaded copy. */
    void plib_hot_module_unload(plib_hot_module_t *module);

    /* Last error from load / poll, for logging.  Never NULL. */
    const char *plib_hot_module_get_last_error(void);

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_HOT_RELOAD_H */
