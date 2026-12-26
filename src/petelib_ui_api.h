/**
 * @file petelib_ui_api.h
 * @brief Text drawing as a function table, without raylib.
 *
 * Main thread only, while a frame is being drawn.
 */

#ifndef PETELIB_UI_API_H
#define PETELIB_UI_API_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "petelib_core.h"
#include "petelib_plugin.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define PLIB_UI_API_NAME "plib.ui"
#define PLIB_UI_API_MAJOR 1
#define PLIB_UI_API_MINOR 0

    typedef enum plib_ui_align_e
    {
        PLIB_UI_ALIGN_LEFT = 0,
        PLIB_UI_ALIGN_CENTER,
        PLIB_UI_ALIGN_RIGHT
    } plib_ui_align_t;

    /** @brief One line of text. */
    typedef struct plib_ui_text_s
    {
        uint32_t struct_size; /**< sizeof(plib_ui_text_t) */
        const char *text;
        int32_t x; /**< the left edge, middle or right edge, see `align` */
        int32_t y; /**< the top */
        int32_t font_size;
        plib_ui_align_t align;
        plib_color_t color;
        int32_t shadow_offset; /**< 0 for no shadow */
        plib_color_t shadow_color;
    } plib_ui_text_t;

    typedef struct plib_ui_api_s
    {
        uint32_t struct_size;
        plib_result_t (*draw_text)(const plib_ui_text_t *text);
        /** @brief Width in pixels; 0 when `text` is NULL. */
        int32_t (*measure_text)(const char *text, int32_t font_size);
    } plib_ui_api_t;

    /** @brief The table, for programs that don't use the plugin registry.  Never NULL. */
    const plib_ui_api_t *plib_ui_get_api(void);

    /** @brief Text drawing as a plugin, for plib_plugin_add_static_v2. */
    const plib_plugin_desc_v2_t *plib_ui_get_plugin_desc(void);

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_UI_API_H */
