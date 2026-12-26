/**
 * @file petelib_assets_api.h
 * @brief Loads files in the background, as a function table.
 *
 * Ask for files with `request`, call `update` once a frame, and use each file
 * when it is ready.  Reading and decoding run in jobs; only what needs the
 * graphics card happens in `update`, for as long as you allow.
 *
 * While the game runs, a changed file is loaded again and replaces the old
 * one, so you can save in Aseprite and see the result.  A file that can't be
 * loaded leaves the old one in place.
 *
 * Main thread only.
 *
 * @par Pointers
 * What get_file, get_document, get_sprite and get_sound return is valid until
 * the next `update` or `release`.  Ask again each frame; it is cheap.
 */

#ifndef PETELIB_ASSETS_API_H
#define PETELIB_ASSETS_API_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "petelib_core.h"
#include "petelib_plugin.h"

#include "petelib_aseprite_api.h"
#include "petelib_audio_api.h"
#include "petelib_jobs_api.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define PLIB_ASSETS_API_NAME "plib.assets"
#define PLIB_ASSETS_API_MAJOR 1
#define PLIB_ASSETS_API_MINOR 0

#define PLIB_ASSETS_MAX 512
#define PLIB_ASSETS_NONE 0u /**< not an asset; its state is #PLIB_ASSET_FAILED */

    typedef enum plib_asset_kind_e
    {
        PLIB_ASSET_FILE = 0, /**< the bytes as they are */
        PLIB_ASSET_DOCUMENT, /**< an Aseprite file, without textures */
        PLIB_ASSET_SPRITE,   /**< an Aseprite file in textures; needs a window */
        PLIB_ASSET_SOUND     /**< .wav, .ogg and so on; needs a mixer */
    } plib_asset_kind_t;

    typedef enum plib_asset_state_e
    {
        PLIB_ASSET_LOADING = 0,
        PLIB_ASSET_READY,
        PLIB_ASSET_FAILED /**< the reason is in the log, and from get_result */
    } plib_asset_state_t;

    typedef struct plib_assets_s plib_assets_t;
    typedef uint32_t plib_asset_t;

    typedef struct plib_assets_config_s
    {
        uint32_t struct_size; /**< sizeof(plib_assets_config_t) */
        plib_jobs_t *pool;    /**< must outlive the assets */
        plib_audio_t *mixer;  /**< for sounds; may be NULL; must outlive the assets */
        const char *folder;   /**< put in front of every path; NULL for none */
        bool is_watching;     /**< load changed files again; leave it off in shipped games */
    } plib_assets_config_t;

    typedef struct plib_assets_progress_s
    {
        uint32_t struct_size; /**< set it before the call */
        int32_t total;
        int32_t finished; /**< ready or failed */
        int32_t failed;
    } plib_assets_progress_t;

    typedef struct plib_assets_api_s
    {
        uint32_t struct_size;
        plib_result_t (*create)(const plib_core_api_t *core, const plib_assets_config_t *config, plib_assets_t **out_assets);
        /** @brief Waits for running jobs, then frees everything. */
        void (*destroy)(plib_assets_t *assets);
        /**
         * @brief Asks for a file.  Asking again for the same file gives the same asset.
         *
         * Call `release` once for each request.
         */
        plib_result_t (*request)(plib_assets_t *assets, plib_asset_kind_t kind, const char *path, plib_asset_t *out_asset);
        void (*release)(plib_assets_t *assets, plib_asset_t asset);
        /**
         * @brief Finishes what the jobs have loaded, and looks for changed files.
         *
         * Stops after `budget_seconds`, but always finishes at least one asset.
         */
        void (*update)(plib_assets_t *assets, float budget_seconds);
        /** @brief Waits until an asset is ready or has failed. */
        plib_asset_state_t (*wait)(plib_assets_t *assets, plib_asset_t asset);

        plib_asset_state_t (*get_state)(const plib_assets_t *assets, plib_asset_t asset);
        plib_result_t (*get_result)(const plib_assets_t *assets, plib_asset_t asset); /**< why it failed */
        plib_result_t (*get_progress)(const plib_assets_t *assets, plib_assets_progress_t *out_progress);
        /** @brief 1 for the first load, one more after each reload, 0 before. */
        uint32_t (*get_version)(const plib_assets_t *assets, plib_asset_t asset);

        /* NULL until ready, or when the asset is of another kind. */
        const void *(*get_file)(const plib_assets_t *assets, plib_asset_t asset, size_t *out_size); /**< a zero byte follows */
        const plib_aseprite_document_t *(*get_document)(const plib_assets_t *assets, plib_asset_t asset); /**< also of sprites */
        const plib_sprite_t *(*get_sprite)(const plib_assets_t *assets, plib_asset_t asset);
        const plib_audio_sound_t *(*get_sound)(const plib_assets_t *assets, plib_asset_t asset);
    } plib_assets_api_t;

    /** @brief The table, for programs that don't use the plugin registry.  Never NULL. */
    const plib_assets_api_t *plib_assets_get_api(void);

    /** @brief Background loading; requires jobs, aseprite, sprite and audio as a plugin, for plib_plugin_add_static_v2. */
    const plib_plugin_desc_v2_t *plib_assets_get_plugin_desc(void);

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_ASSETS_API_H */
