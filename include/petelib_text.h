/*
 * petelib_text.h
 * ----------------------------------------------------------------------------
 * Text drawing with a drop shadow, plus centered and right aligned variants.
 * Uses raylib's default font.
 * ----------------------------------------------------------------------------
 */

#ifndef PETELIB_TEXT_H
#define PETELIB_TEXT_H

#include "raylib.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /* Draws text with a drop shadow offset by shadow_offset pixels. */
    void pl_draw_text_shadowed(const char *text, int x, int y, int font_size, Color color,
                               int shadow_offset, Color shadow_color);

    /* Draws shadowed text horizontally centered on center_x. */
    void pl_draw_text_centered(const char *text, int center_x, int y, int font_size, Color color,
                               int shadow_offset, Color shadow_color);

    /* Draws shadowed text whose right edge sits at right_x. */
    void pl_draw_text_right_aligned(const char *text, int right_x, int y, int font_size,
                                    Color color, int shadow_offset, Color shadow_color);

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_TEXT_H */
