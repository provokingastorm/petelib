/**
 * @file petelib_aseprite.h
 * @brief Loads Aseprite documents (.ase / .aseprite) straight from disk: no
 * export step, no JSON sidecar.
 *
 * Three layers, each usable on its own:
 *
 * - plib_aseprite_t: the parsed document: frames, layers, cels, tags, slices
 *   and the palette.  Plain data, no GPU.
 * - plib_aseprite_sprite_t: the document plus a texture atlas holding every
 *   frame, composited from the visible layers.  The atlas is one texture, or
 *   several when the frames don't fit on one.
 * - plib_aseprite_anim_t: a tag player: advances through a tag's frames using
 *   the per-frame durations, honouring the tag's direction (forward, reverse,
 *   ping-pong) and repeat.
 *
 * @par Typical use
 * @code{.c}
 * plib_aseprite_sprite_t hero;
 * if (!plib_aseprite_sprite_load(&hero, "hero.aseprite")) { ...error... }
 *
 * plib_aseprite_anim_t anim;
 * plib_aseprite_anim_play(&anim, &hero.doc, plib_aseprite_find_tag(&hero.doc, "run"));
 *
 * // every frame:
 * plib_aseprite_anim_update(&anim, &hero.doc, GetFrameTime());
 * plib_aseprite_sprite_draw(&hero, anim.frame, position, pivot, 3.0f,
 *                           facing_left, WHITE);
 *
 * plib_aseprite_sprite_unload(&hero);
 * @endcode
 *
 * @par What is supported
 * - RGBA, grayscale and indexed color depths (converted to RGBA8 on load).
 * - Raw, compressed (zlib) and linked cels; compressed tilemap cels with
 *   their tilesets, including tile flips.
 * - Layer and cel opacity, hidden layers and hidden groups, cel z-index.
 * - Tags (forward / reverse / ping-pong / ping-pong reverse, repeat count),
 *   slices (bounds, nine-patch center, pivot), new and old palettes.
 * - Every blend mode is composited as Normal, which is what sprites use in
 *   practice.  Reference layers and external tilesets are skipped.
 *
 * The decoder includes its own small inflate, so nothing beyond raylib is
 * needed and loading a big file does not allocate raylib's 64 MB scratch.
 */

#ifndef PETELIB_ASEPRITE_H
#define PETELIB_ASEPRITE_H

#include <stdbool.h>
#include <stddef.h>

#include "raylib.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define PLIB_ASEPRITE_NAME_MAX 64
#define PLIB_ASEPRITE_NO_TAG (-1) /**< no tag: the whole file */
/** @brief Most RGBA image data one document, or its atlas, may take (1 GiB).  Damaged or hostile
 * files that claim more are rejected before anything that large is allocated. */
#define PLIB_ASEPRITE_MAX_BYTES (1024 * 1024 * 1024)

    typedef enum plib_aseprite_direction_e
    {
        PLIB_ASEPRITE_FORWARD = 0,
        PLIB_ASEPRITE_REVERSE = 1,
        PLIB_ASEPRITE_PING_PONG = 2,
        PLIB_ASEPRITE_PING_PONG_REVERSE = 3
    } plib_aseprite_direction_t;

    typedef enum plib_aseprite_layer_type_e
    {
        PLIB_ASEPRITE_LAYER_IMAGE = 0,
        PLIB_ASEPRITE_LAYER_GROUP = 1,
        PLIB_ASEPRITE_LAYER_TILEMAP = 2
    } plib_aseprite_layer_type_t;

    /** @brief One layer of the document. */
    typedef struct plib_aseprite_layer_s
    {
        char name[PLIB_ASEPRITE_NAME_MAX];
        plib_aseprite_layer_type_t type;
        int child_level; /**< nesting depth; a group owns the deeper layers after it */
        int parent;      /**< index of the owning group, or -1 */
        int opacity;     /**< 0..255 */
        int blend_mode;  /**< as stored; composited as Normal */
        /** @brief The layer's own eye.  Edit before rendering to hide or show a layer. */
        bool visible;
        bool background;
        bool reference;  /**< reference layers never render */
        int tileset;     /**< tilemap layers: index into tilesets */
    } plib_aseprite_layer_t;

    /** @brief One layer's image on one frame, already converted to RGBA8. */
    typedef struct plib_aseprite_cel_s
    {
        int layer;
        int frame;
        int x, y;          /**< top-left in canvas pixels, may be negative */
        int width, height;
        int opacity;       /**< 0..255 */
        int z_index;       /**< draw order offset relative to the layer order */
        /** @brief width * height * 4, straight alpha.  Linked cels share their source's pixels. */
        unsigned char *pixels;
        bool linked;
    } plib_aseprite_cel_t;

    /** @brief One frame of the document. */
    typedef struct plib_aseprite_frame_s
    {
        int duration_ms;
        int first_cel; /**< cels of this frame, in draw order (back to front) */
        int cel_count;
    } plib_aseprite_frame_t;

    /** @brief A named frame range. */
    typedef struct plib_aseprite_tag_s
    {
        char name[PLIB_ASEPRITE_NAME_MAX];
        int from, to; /**< inclusive frame range */
        plib_aseprite_direction_t direction;
        /** @brief 0: forever.  N: play N times (a ping-pong bounce counts as one pass each way). */
        int repeat;
        Color color;
    } plib_aseprite_tag_t;

    /** @brief A slice's bounds on and after `frame` (until the next key). */
    typedef struct plib_aseprite_slice_key_s
    {
        int frame;
        Rectangle bounds;
        Rectangle center; /**< nine-patch, relative to bounds; 0 size if unset */
        Vector2 pivot;    /**< relative to bounds; (0,0) if unset */
    } plib_aseprite_slice_key_t;

    typedef struct plib_aseprite_slice_s
    {
        char name[PLIB_ASEPRITE_NAME_MAX];
        bool has_center;
        bool has_pivot;
        int key_count;
        plib_aseprite_slice_key_t *keys;
    } plib_aseprite_slice_t;

    /** @brief The tiles used by tilemap layers. */
    typedef struct plib_aseprite_tileset_s
    {
        char name[PLIB_ASEPRITE_NAME_MAX];
        int tile_width, tile_height;
        int tile_count;
        unsigned char *pixels; /**< RGBA8, tiles stacked vertically */
    } plib_aseprite_tileset_t;

    /**
     * @brief A parsed document.
     *
     * Everything is owned and released by plib_aseprite_unload.
     */
    typedef struct plib_aseprite_s
    {
        int width, height;
        int color_depth; /**< 32, 16 or 8 bits per pixel in the file */

        int frame_count;
        plib_aseprite_frame_t *frames;

        int layer_count;
        plib_aseprite_layer_t *layers;

        int cel_count;
        plib_aseprite_cel_t *cels;

        int tag_count;
        plib_aseprite_tag_t *tags;

        int slice_count;
        plib_aseprite_slice_t *slices;

        int tileset_count;
        plib_aseprite_tileset_t *tilesets;

        int palette_count;
        Color *palette;
        int transparent_index; /**< indexed sprites only */
    } plib_aseprite_t;

    /** @name Document
     * @{ */

    /**
     * @brief Parses a file.
     *
     * On failure logs a warning through raylib's TraceLog and leaves `*ase` zeroed.  Files that
     * need more than #PLIB_ASEPRITE_MAX_BYTES of image data are rejected.
     * @param[out] ase Receives the parsed document.
     * @param path Path of the .ase / .aseprite file.
     * @return true on success, false on failure.
     */
    bool plib_aseprite_load(plib_aseprite_t *ase, const char *path);

    /**
     * @brief Parses a file already in memory.
     * @param[out] ase Receives the parsed document.
     * @param data The file's bytes.  Not kept.
     * @param size Size of `data` in bytes.
     * @return true on success, false on failure.
     */
    bool plib_aseprite_load_from_memory(plib_aseprite_t *ase, const void *data, size_t size);

    /**
     * @brief Releases everything and zeroes `*ase`.  Safe on a zeroed struct.
     * @param ase Document to release.
     */
    void plib_aseprite_unload(plib_aseprite_t *ase);

    /**
     * @brief Finds a tag by its exact name.
     * @param ase Document to search.
     * @param name Tag name.
     * @return Index of the tag, or #PLIB_ASEPRITE_NO_TAG.
     */
    int plib_aseprite_find_tag(const plib_aseprite_t *ase, const char *name);

    /**
     * @brief Finds a layer by its exact name.
     * @param ase Document to search.
     * @param name Layer name.
     * @return Index of the layer, or -1.
     */
    int plib_aseprite_find_layer(const plib_aseprite_t *ase, const char *name);

    /**
     * @brief Finds a slice by its exact name.
     * @param ase Document to search.
     * @param name Slice name.
     * @return Index of the slice, or -1.
     */
    int plib_aseprite_find_slice(const plib_aseprite_t *ase, const char *name);

    /**
     * @brief The slice key in effect on `frame`.
     * @param ase Document holding the slice.
     * @param slice Slice index.
     * @param frame Frame index.
     * @return The key, or NULL when the slice does not exist yet on that frame.
     */
    const plib_aseprite_slice_key_t *plib_aseprite_slice_at(const plib_aseprite_t *ase, int slice,
                                                        int frame);

    /**
     * @brief Is the layer drawn?  Checks its own eye and every enclosing group's eye.
     * @param ase Document holding the layer.
     * @param layer Layer index.
     * @return true if the layer is drawn.
     */
    bool plib_aseprite_layer_shown(const plib_aseprite_t *ase, int layer);

    /**
     * @brief Composites the shown layers of `frame` over whatever is already in `rgba`.
     *
     * Clear `rgba` first for a fresh frame.
     * @param ase Document to render.
     * @param frame Frame index.
     * @param[in,out] rgba The canvas' top-left pixel.
     * @param stride Bytes between rows, so a frame can be rendered straight into an atlas.
     */
    void plib_aseprite_render_frame(const plib_aseprite_t *ase, int frame, unsigned char *rgba,
                                  int stride);

    /**
     * @brief One frame as a new raylib Image (RGBA8).
     * @param ase Document to render.
     * @param frame Frame index.
     * @return The image.  Free with UnloadImage.
     */
    Image plib_aseprite_frame_image(const plib_aseprite_t *ase, int frame);

    /** @} */

    /* --- Sprite: document + texture atlas --------------------------------- */

    /**
     * @brief A document plus its texture atlas.
     *
     * Pages stay within 8192 x 8192 pixels, which nearly every graphics card accepts, unless a
     * single frame is larger.  Most sprites need only one page.
     */
    typedef struct plib_aseprite_sprite_s
    {
        plib_aseprite_t doc;
        int page_count;
        Texture2D *pages; /**< the frames in order, row by row */
        int columns;      /**< frames per row */
        int rows;         /**< rows per full page */
    } plib_aseprite_sprite_t;

    /** @name Sprite: document + texture atlas
     * @{ */

    /**
     * @brief Loads a document and uploads its frames.  Needs a window (GL context).
     * @param[out] sprite Receives the document and its atlas.
     * @param path Path of the .ase / .aseprite file.
     * @return true on success, false on failure.
     */
    bool plib_aseprite_sprite_load(plib_aseprite_sprite_t *sprite, const char *path);

    /**
     * @brief Builds the atlas from an already parsed document, taking ownership of it.
     * @param[out] sprite Receives the document and its atlas.
     * @param doc Parsed document.  `*doc` is zeroed.
     * @return true on success, false on failure.
     */
    bool plib_aseprite_sprite_from_doc(plib_aseprite_sprite_t *sprite, plib_aseprite_t *doc);

    /**
     * @brief Every frame in one Image, without touching the GPU.
     *
     * Can be taller than a texture may be; plib_aseprite_atlas_page_image never is.
     * @param ase Document to render.
     * @param columns Frames per row.  <= 0 picks the sprite's own layout.
     * @return The image, without data when it would need more than #PLIB_ASEPRITE_MAX_BYTES.  Free
     *     with UnloadImage.
     */
    Image plib_aseprite_atlas_image(const plib_aseprite_t *ase, int columns);

    /**
     * @brief How many textures a sprite made from this document needs.
     * @param ase Document to measure.
     * @return The number of atlas pages.
     */
    int plib_aseprite_atlas_page_count(const plib_aseprite_t *ase);

    /**
     * @brief One atlas page as an Image, exactly as the sprite uploads it.
     * @param ase Document to render.
     * @param page Page index.
     * @return The image, without data when there is no such page.  Free with UnloadImage.
     */
    Image plib_aseprite_atlas_page_image(const plib_aseprite_t *ase, int page);

    /**
     * @brief Unloads the atlas textures and the document, and zeroes `*sprite`.
     * @param sprite Sprite to unload.
     */
    void plib_aseprite_sprite_unload(plib_aseprite_sprite_t *sprite);

    /**
     * @brief The atlas page that holds `frame`.
     * @param sprite Sprite that owns the atlas.
     * @param frame Frame index.
     * @return The texture to draw from.  The sprite keeps owning it.
     */
    Texture2D plib_aseprite_sprite_frame_texture(const plib_aseprite_sprite_t *sprite, int frame);

    /**
     * @brief Where `frame` lives on its atlas page (see plib_aseprite_sprite_frame_texture).
     * @param sprite Sprite that owns the atlas.
     * @param frame Frame index.
     * @return The frame's rectangle on that page.
     */
    Rectangle plib_aseprite_sprite_frame_rect(const plib_aseprite_sprite_t *sprite, int frame);

    /**
     * @brief Draws a frame with its `pivot` placed on `position`.
     * @param sprite Sprite to draw.
     * @param frame Frame index.
     * @param position Where the pivot lands.
     * @param pivot Pivot in canvas pixels, e.g. the feet.
     * @param scale Drawing scale.
     * @param flip_x Mirrors around the pivot.
     * @param tint Color tint.
     */
    void plib_aseprite_sprite_draw(const plib_aseprite_sprite_t *sprite, int frame,
                                 Vector2 position, Vector2 pivot, float scale, bool flip_x,
                                 Color tint);

    /** @} */

    /* --- Animation player -------------------------------------------------- */

    /**
     * @brief A tag player.
     *
     * Plain data; one per animated thing.  Several players can share one document.
     */
    typedef struct plib_aseprite_anim_s
    {
        int tag;       /**< PLIB_ASEPRITE_NO_TAG plays every frame of the file */
        int frame;     /**< the frame to draw (absolute frame index) */
        int from, to;  /**< the range being played */
        plib_aseprite_direction_t direction;
        /** @brief Copied from the tag by play; 0 loops forever.  Overwrite after play to force
         * e.g. a one-shot. */
        int repeat;
        int step;      /**< +1 or -1; 0 before the first play */
        int pass;      /**< passes completed so far */
        float elapsed_ms; /**< time spent on the current frame */
        float speed;      /**< playback rate, 1 = as authored */
        bool finished;    /**< a non-looping tag reached its end; frame holds */
        bool looped;      /**< a pass completed during the last update */
    } plib_aseprite_anim_t;

    /** @name Animation player
     * @{ */

    /**
     * @brief Starts `tag` from its first frame (restarts if already playing).
     * @param anim Player to start.
     * @param ase Document holding the tag.
     * @param tag Tag index, or #PLIB_ASEPRITE_NO_TAG for every frame of the file.
     */
    void plib_aseprite_anim_play(plib_aseprite_anim_t *anim, const plib_aseprite_t *ase, int tag);

    /**
     * @brief Starts `tag` unless it is already the current tag.
     *
     * Use this for state driven animation (idle / run) so the loop is not restarted every frame.
     * @param anim Player to start.
     * @param ase Document holding the tag.
     * @param tag Tag index, or #PLIB_ASEPRITE_NO_TAG for every frame of the file.
     * @return true when it (re)started.
     */
    bool plib_aseprite_anim_set(plib_aseprite_anim_t *anim, const plib_aseprite_t *ase, int tag);

    /**
     * @brief Advances the player.  Large steps skip frames correctly.
     * @param anim Player to advance.
     * @param ase Document being played.
     * @param delta_seconds Time step in seconds.
     */
    void plib_aseprite_anim_update(plib_aseprite_anim_t *anim, const plib_aseprite_t *ase, float delta_seconds);

    /**
     * @brief Progress through the current pass (by time), handy for syncing effects.
     * @param anim Player to query.
     * @param ase Document being played.
     * @return 0..1; 1 once finished.
     */
    float plib_aseprite_anim_progress(const plib_aseprite_anim_t *anim, const plib_aseprite_t *ase);

    /** @} */

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_ASEPRITE_H */
