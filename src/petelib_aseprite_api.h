/**
 * @file petelib_aseprite_api.h
 * @brief Aseprite files as three function tables, without raylib.
 *
 * - "plib.aseprite": reads files into documents.  Any thread, one thread per
 *   document.
 * - "plib.animation": plays a document's tags.  An animation is a small value
 *   that the caller keeps.  Any thread, one thread per animation.
 * - "plib.sprite": a document in textures.  Main thread only.
 *
 * Load on a worker thread with "plib.aseprite", then make the textures on the
 * main thread with sprite_create.
 */

#ifndef PETELIB_ASEPRITE_API_H
#define PETELIB_ASEPRITE_API_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "petelib_core.h"
#include "petelib_plugin.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define PLIB_ASEPRITE_API_NAME "plib.aseprite"
#define PLIB_ASEPRITE_API_MAJOR 1
#define PLIB_ASEPRITE_API_MINOR 1
#define PLIB_ANIMATION_API_NAME "plib.animation"
#define PLIB_ANIMATION_API_MAJOR 1
#define PLIB_ANIMATION_API_MINOR 0
#define PLIB_SPRITE_API_NAME "plib.sprite"
#define PLIB_SPRITE_API_MAJOR 1
#define PLIB_SPRITE_API_MINOR 1

#define PLIB_ASEPRITE_NAME_MAX 64
#define PLIB_ASEPRITE_NO_TAG (-1) /**< no tag: the whole file */
#define PLIB_ASEPRITE_PANEL_PARTS 9

    typedef enum plib_aseprite_direction_e
    {
        PLIB_ASEPRITE_FORWARD = 0,
        PLIB_ASEPRITE_REVERSE = 1,
        PLIB_ASEPRITE_PING_PONG = 2,
        PLIB_ASEPRITE_PING_PONG_REVERSE = 3
    } plib_aseprite_direction_t;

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

    typedef struct plib_aseprite_document_s plib_aseprite_document_t;
    typedef struct plib_sprite_s plib_sprite_t;

    typedef struct plib_aseprite_info_s
    {
        uint32_t struct_size; /**< set it to sizeof(plib_aseprite_info_t) before the call */
        int32_t width;
        int32_t height;
        int32_t frame_count;
        int32_t layer_count;
        int32_t tag_count;
        int32_t slice_count;
    } plib_aseprite_info_t;

    typedef struct plib_aseprite_tag_info_s
    {
        uint32_t struct_size; /**< set it before the call */
        char name[PLIB_ASEPRITE_NAME_MAX];
        int32_t first_frame;
        int32_t last_frame;
        plib_aseprite_direction_t direction;
        int32_t repeat; /**< 0 for endless */
        plib_color_t color;
    } plib_aseprite_tag_info_t;

    /** @brief A rectangle in canvas pixels. */
    typedef struct plib_aseprite_rect_s
    {
        float x;
        float y;
        float width;
        float height;
    } plib_aseprite_rect_t;

    /** @brief A slice as it is in one frame. */
    typedef struct plib_aseprite_slice_info_s
    {
        uint32_t struct_size; /**< set it before the call */
        plib_aseprite_rect_t bounds;
        bool has_center;
        plib_aseprite_rect_t center; /**< nine-patch center, relative to `bounds` */
        bool has_pivot;
        plib_vec2_t pivot; /**< relative to `bounds` */
    } plib_aseprite_slice_info_t;

    /**
     * @brief A slice drawn at any size, for buttons and windows.
     *
     * In Aseprite, turn on "9-slices" in the slice's properties.  Its corners then keep their
     * size, and the edges and the middle stretch.
     */
    typedef struct plib_aseprite_panel_s
    {
        uint32_t struct_size; /**< sizeof(plib_aseprite_panel_t) */
        int32_t slice;
        int32_t frame;
        plib_aseprite_rect_t area; /**< where to draw; whole pixels look best */
        float scale;               /**< of the corners and edges; 0 means 1 */
    } plib_aseprite_panel_t;

    typedef struct plib_aseprite_panel_part_s
    {
        plib_aseprite_rect_t source; /**< in canvas pixels */
        plib_aseprite_rect_t target; /**< inside the panel's area */
    } plib_aseprite_panel_part_t;

    typedef struct plib_aseprite_panel_layout_s
    {
        uint32_t struct_size; /**< set it before the call */
        int32_t part_count;   /**< parts without a size are left out */
        plib_aseprite_panel_part_t parts[PLIB_ASEPRITE_PANEL_PARTS];
        plib_aseprite_rect_t content; /**< the area inside the edges, for text and so on */
    } plib_aseprite_panel_layout_t;

    typedef struct plib_aseprite_api_s
    {
        uint32_t struct_size;
        plib_result_t (*load_file)(const plib_core_api_t *core, const char *path, plib_aseprite_document_t **out_document);
        /** @brief Reads a file that is already in memory.  `data` is not kept. */
        plib_result_t (*load_memory)(const plib_core_api_t *core, const void *data, size_t size, plib_aseprite_document_t **out_document);
        void (*destroy)(plib_aseprite_document_t *document);
        plib_result_t (*get_info)(const plib_aseprite_document_t *document, plib_aseprite_info_t *out_info);
        int32_t (*find_tag)(const plib_aseprite_document_t *document, const char *name);   /**< -1 when missing */
        int32_t (*find_layer)(const plib_aseprite_document_t *document, const char *name); /**< -1 when missing */
        int32_t (*find_slice)(const plib_aseprite_document_t *document, const char *name); /**< -1 when missing */
        plib_result_t (*get_tag)(const plib_aseprite_document_t *document, int32_t tag, plib_aseprite_tag_info_t *out_tag);
        plib_result_t (*get_slice)(const plib_aseprite_document_t *document, int32_t slice, int32_t frame, plib_aseprite_slice_info_t *out_slice);
        int32_t (*get_frame_duration_ms)(const plib_aseprite_document_t *document, int32_t frame); /**< 0 when missing */
        /** @brief Draws a frame into width * height * 4 RGBA bytes. */
        plib_result_t (*render_frame)(const plib_aseprite_document_t *document, int32_t frame, unsigned char *out_rgba, size_t capacity);
        /**
         * @brief Works out the parts of a panel.  Since 1.1.
         *
         * An area smaller than the corners makes them smaller.  A slice without 9-slices is
         * stretched as a whole.
         * @return PLIB_ERROR_NOT_FOUND when the slice isn't there in that frame.
         */
        plib_result_t (*layout_panel)(const plib_aseprite_document_t *document, const plib_aseprite_panel_t *panel, plib_aseprite_panel_layout_t *out_layout);
    } plib_aseprite_api_t;

    typedef struct plib_animation_api_s
    {
        uint32_t struct_size;
        /** @brief Starts a tag, or every frame with #PLIB_ASEPRITE_NO_TAG. */
        plib_result_t (*play)(plib_aseprite_anim_t *animation, const plib_aseprite_document_t *document, int32_t tag);
        /** @brief Like `play`, but does nothing when the tag is already playing. */
        plib_result_t (*play_if_changed)(plib_aseprite_anim_t *animation, const plib_aseprite_document_t *document, int32_t tag);
        plib_result_t (*update)(plib_aseprite_anim_t *animation, const plib_aseprite_document_t *document, float delta_seconds);
        float (*get_progress)(const plib_aseprite_anim_t *animation, const plib_aseprite_document_t *document); /**< 0 .. 1 */
    } plib_animation_api_t;

    /** @brief How to draw one frame of a sprite. */
    typedef struct plib_sprite_draw_s
    {
        uint32_t struct_size; /**< sizeof(plib_sprite_draw_t) */
        int32_t frame;
        plib_vec2_t position; /**< where the pivot goes */
        plib_vec2_t pivot;    /**< in canvas pixels */
        float scale;          /**< 0 means 1 */
        bool is_flipped;      /**< mirrored left to right */
        plib_color_t tint;
    } plib_sprite_draw_t;

    typedef struct plib_sprite_api_s
    {
        uint32_t struct_size;
        /**
         * @brief Makes textures of every frame.
         *
         * The document belongs to the sprite from here on, and is destroyed with it.  On failure
         * it is destroyed at once.
         * @return PLIB_ERROR_CAPACITY when the frames don't fit in textures.
         */
        plib_result_t (*sprite_create)(const plib_core_api_t *core, plib_aseprite_document_t *document, plib_sprite_t **out_sprite);
        /** @brief Frees the textures and the document. */
        void (*sprite_destroy)(plib_sprite_t *sprite);
        const plib_aseprite_document_t *(*get_document)(const plib_sprite_t *sprite);
        plib_result_t (*draw)(const plib_sprite_t *sprite, const plib_sprite_draw_t *draw);
        /** @brief Draws a slice at any size.  See layout_panel in "plib.aseprite".  Since 1.1. */
        plib_result_t (*draw_panel)(const plib_sprite_t *sprite, const plib_aseprite_panel_t *panel, plib_color_t tint);
    } plib_sprite_api_t;

    /** @brief The table, for programs that don't use the plugin registry.  Never NULL. */
    const plib_aseprite_api_t *plib_aseprite_get_api(void);

    /** @brief The file reader as a plugin, for plib_plugin_add_static_v2. */
    const plib_plugin_desc_v2_t *plib_aseprite_get_plugin_desc(void);

    /** @brief The table, for programs that don't use the plugin registry.  Never NULL. */
    const plib_animation_api_t *plib_animation_get_api(void);

    /** @brief The animation player as a plugin, for plib_plugin_add_static_v2. */
    const plib_plugin_desc_v2_t *plib_animation_get_plugin_desc(void);

    /** @brief The table, for programs that don't use the plugin registry.  Never NULL. */
    const plib_sprite_api_t *plib_sprite_get_api(void);

    /** @brief Sprites; requires the file reader as a plugin, for plib_plugin_add_static_v2. */
    const plib_plugin_desc_v2_t *plib_sprite_get_plugin_desc(void);

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_ASEPRITE_API_H */
