/*
 * petelib_aseprite.h
 * ----------------------------------------------------------------------------
 * Loads Aseprite documents (.ase / .aseprite) straight from disk: no export
 * step, no JSON sidecar.  Three layers, each usable on its own:
 *
 *   plib_aseprite_t         the parsed document: frames, layers, cels, tags,
 *                         slices and the palette.  Plain data, no GPU.
 *   plib_aseprite_sprite_t  the document plus one texture atlas holding every
 *                         frame, composited from the visible layers.
 *   plib_aseprite_anim_t    a tag player: advances through a tag's frames using
 *                         the per-frame durations, honouring the tag's
 *                         direction (forward, reverse, ping-pong) and repeat.
 *
 * Typical use:
 *
 *     plib_aseprite_sprite_t hero;
 *     if (!plib_aseprite_sprite_load(&hero, "hero.aseprite")) { ...error... }
 *
 *     plib_aseprite_anim_t anim;
 *     plib_aseprite_anim_play(&anim, &hero.doc, plib_aseprite_find_tag(&hero.doc, "run"));
 *
 *     every frame:
 *         plib_aseprite_anim_update(&anim, &hero.doc, GetFrameTime());
 *         plib_aseprite_sprite_draw(&hero, anim.frame, position, pivot, 3.0f,
 *                                 facing_left, WHITE);
 *
 *     plib_aseprite_sprite_unload(&hero);
 *
 * What is supported
 *   - RGBA, grayscale and indexed color depths (converted to RGBA8 on load).
 *   - Raw, compressed (zlib) and linked cels; compressed tilemap cels with
 *     their tilesets, including tile flips.
 *   - Layer and cel opacity, hidden layers and hidden groups, cel z-index.
 *   - Tags (forward / reverse / ping-pong / ping-pong reverse, repeat count),
 *     slices (bounds, nine-patch center, pivot), new and old palettes.
 *   - Every blend mode is composited as Normal, which is what sprites use in
 *     practice.  Reference layers and external tilesets are skipped.
 *
 * The decoder includes its own small inflate, so nothing beyond raylib is
 * needed and loading a big file does not allocate raylib's 64 MB scratch.
 * ----------------------------------------------------------------------------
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
#define PLIB_ASEPRITE_NO_TAG (-1)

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

    typedef struct plib_aseprite_layer_s
    {
        char name[PLIB_ASEPRITE_NAME_MAX];
        plib_aseprite_layer_type_t type;
        int child_level; /* nesting depth; a group owns the deeper layers after it */
        int parent;      /* index of the owning group, or -1                       */
        int opacity;     /* 0..255                                                 */
        int blend_mode;  /* as stored; composited as Normal                        */
        bool visible;    /* the layer's own eye.  Edit before rendering to hide    */
                         /*   or show a layer                                      */
        bool background;
        bool reference;  /* reference layers never render                          */
        int tileset;     /* tilemap layers: index into tilesets                    */
    } plib_aseprite_layer_t;

    /* One layer's image on one frame, already converted to RGBA8. */
    typedef struct plib_aseprite_cel_s
    {
        int layer;
        int frame;
        int x, y;          /* top-left in canvas pixels, may be negative     */
        int width, height;
        int opacity;       /* 0..255                                         */
        int z_index;       /* draw order offset relative to the layer order  */
        unsigned char *pixels; /* width * height * 4, straight alpha.  Linked */
                               /*   cels share their source's pixels         */
        bool linked;
    } plib_aseprite_cel_t;

    typedef struct plib_aseprite_frame_s
    {
        int duration_ms;
        int first_cel; /* cels of this frame, in draw order (back to front) */
        int cel_count;
    } plib_aseprite_frame_t;

    typedef struct plib_aseprite_tag_s
    {
        char name[PLIB_ASEPRITE_NAME_MAX];
        int from, to; /* inclusive frame range */
        plib_aseprite_direction_t direction;
        int repeat;   /* 0: forever.  N: play N times (a ping-pong bounce */
                      /*   counts as one pass each way)                   */
        Color color;
    } plib_aseprite_tag_t;

    /* A slice's bounds on and after `frame` (until the next key). */
    typedef struct plib_aseprite_slice_key_s
    {
        int frame;
        Rectangle bounds;
        Rectangle center; /* nine-patch, relative to bounds; 0 size if unset */
        Vector2 pivot;    /* relative to bounds; (0,0) if unset             */
    } plib_aseprite_slice_key_t;

    typedef struct plib_aseprite_slice_s
    {
        char name[PLIB_ASEPRITE_NAME_MAX];
        bool has_center;
        bool has_pivot;
        int key_count;
        plib_aseprite_slice_key_t *keys;
    } plib_aseprite_slice_t;

    typedef struct plib_aseprite_tileset_s
    {
        char name[PLIB_ASEPRITE_NAME_MAX];
        int tile_width, tile_height;
        int tile_count;
        unsigned char *pixels; /* RGBA8, tiles stacked vertically */
    } plib_aseprite_tileset_t;

    /* A parsed document.  Everything is owned and released by
     * plib_aseprite_unload. */
    typedef struct plib_aseprite_s
    {
        int width, height;
        int color_depth; /* 32, 16 or 8 bits per pixel in the file */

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
        int transparent_index; /* indexed sprites only */
    } plib_aseprite_t;

    /* --- Document ---------------------------------------------------------- */

    /* Parses a file.  On failure logs a warning through raylib's TraceLog,
     * leaves *ase zeroed and returns false. */
    bool plib_aseprite_load(plib_aseprite_t *ase, const char *path);

    /* Parses a file already in memory.  `data` is not kept. */
    bool plib_aseprite_load_from_memory(plib_aseprite_t *ase, const void *data, size_t size);

    /* Releases everything and zeroes *ase.  Safe on a zeroed struct. */
    void plib_aseprite_unload(plib_aseprite_t *ase);

    /* Index of the tag with this exact name, or PLIB_ASEPRITE_NO_TAG. */
    int plib_aseprite_find_tag(const plib_aseprite_t *ase, const char *name);

    /* Index of the layer / slice with this exact name, or -1. */
    int plib_aseprite_find_layer(const plib_aseprite_t *ase, const char *name);
    int plib_aseprite_find_slice(const plib_aseprite_t *ase, const char *name);

    /* The slice key in effect on `frame`, or NULL when the slice does not
     * exist yet on that frame. */
    const plib_aseprite_slice_key_t *plib_aseprite_slice_at(const plib_aseprite_t *ase, int slice,
                                                        int frame);

    /* Is the layer drawn?  Its own eye and every enclosing group's eye. */
    bool plib_aseprite_layer_shown(const plib_aseprite_t *ase, int layer);

    /* Composites the shown layers of `frame` over whatever is already in
     * `rgba` (clear it first for a fresh frame).  `rgba` points at the
     * canvas' top-left pixel; `stride` is the bytes between rows, so a frame
     * can be rendered straight into an atlas. */
    void plib_aseprite_render_frame(const plib_aseprite_t *ase, int frame, unsigned char *rgba,
                                  int stride);

    /* One frame as a new raylib Image (RGBA8).  Free with UnloadImage. */
    Image plib_aseprite_frame_image(const plib_aseprite_t *ase, int frame);

    /* --- Sprite: document + texture atlas --------------------------------- */

    typedef struct plib_aseprite_sprite_s
    {
        plib_aseprite_t doc;
        Texture2D texture; /* every frame, row by row, `columns` per row */
        int columns;
    } plib_aseprite_sprite_t;

    /* Loads a document and uploads its frames.  Needs a window (GL context). */
    bool plib_aseprite_sprite_load(plib_aseprite_sprite_t *sprite, const char *path);

    /* Builds the atlas from an already parsed document, taking ownership of
     * it (*doc is zeroed). */
    bool plib_aseprite_sprite_from_doc(plib_aseprite_sprite_t *sprite, plib_aseprite_t *doc);

    /* The atlas as an Image, without touching the GPU.  The layout matches
     * plib_aseprite_sprite_frame_rect for `columns` (<= 0 picks one).  Free
     * with UnloadImage. */
    Image plib_aseprite_atlas_image(const plib_aseprite_t *ase, int columns);

    void plib_aseprite_sprite_unload(plib_aseprite_sprite_t *sprite);

    /* Where `frame` lives in the atlas. */
    Rectangle plib_aseprite_sprite_frame_rect(const plib_aseprite_sprite_t *sprite, int frame);

    /* Draws a frame with its `pivot` (canvas pixels, e.g. the feet) placed on
     * `position`.  flip_x mirrors around the pivot. */
    void plib_aseprite_sprite_draw(const plib_aseprite_sprite_t *sprite, int frame,
                                 Vector2 position, Vector2 pivot, float scale, bool flip_x,
                                 Color tint);

    /* --- Animation player -------------------------------------------------- */

    /* Plain data; one per animated thing.  Several players can share one
     * document. */
    typedef struct plib_aseprite_anim_s
    {
        int tag;       /* PLIB_ASEPRITE_NO_TAG plays every frame of the file  */
        int frame;     /* the frame to draw (absolute frame index)          */
        int from, to;  /* the range being played                            */
        plib_aseprite_direction_t direction;
        int repeat;    /* copied from the tag by play; 0 loops forever.     */
                       /*   Overwrite after play to force e.g. a one-shot   */
        int step;      /* +1 or -1; 0 before the first play                */
        int pass;      /* passes completed so far                           */
        float elapsed_ms; /* time spent on the current frame                */
        float speed;      /* playback rate, 1 = as authored                 */
        bool finished;    /* a non-looping tag reached its end; frame holds */
        bool looped;      /* a pass completed during the last update        */
    } plib_aseprite_anim_t;

    /* Starts `tag` from its first frame (restarts if already playing). */
    void plib_aseprite_anim_play(plib_aseprite_anim_t *anim, const plib_aseprite_t *ase, int tag);

    /* Starts `tag` unless it is already the current tag.  Use this for state
     * driven animation (idle / run) so the loop is not restarted every frame.
     * Returns true when it (re)started. */
    bool plib_aseprite_anim_set(plib_aseprite_anim_t *anim, const plib_aseprite_t *ase, int tag);

    /* Advances by dt seconds.  Large steps skip frames correctly. */
    void plib_aseprite_anim_update(plib_aseprite_anim_t *anim, const plib_aseprite_t *ase, float dt);

    /* 0..1 progress through the current pass (by time), handy for syncing
     * effects.  1 once finished. */
    float plib_aseprite_anim_progress(const plib_aseprite_anim_t *anim, const plib_aseprite_t *ase);

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_ASEPRITE_H */
