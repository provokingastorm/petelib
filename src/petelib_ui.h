/**
 * @file petelib_ui.h
 * @brief UI drawing helpers: text with a drop shadow, plus centered and right
 * aligned variants.
 *
 * Uses raylib's default font.
 */

#ifndef PETELIB_UI_H
#define PETELIB_UI_H

#include "raylib.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /**
     * @brief Draws text with a drop shadow.
     * @param text Text to draw.
     * @param x Left edge in pixels.
     * @param y Top edge in pixels.
     * @param font_size Font size in pixels.
     * @param color Text color.
     * @param shadow_offset Shadow offset in pixels.
     * @param shadow_color Shadow color.
     */
    void plib_draw_text_shadowed(const char *text, int x, int y, int font_size, Color color,
                               int shadow_offset, Color shadow_color);

    /**
     * @brief Draws shadowed text horizontally centered on `center_x`.
     * @param text Text to draw.
     * @param center_x Horizontal center in pixels.
     * @param y Top edge in pixels.
     * @param font_size Font size in pixels.
     * @param color Text color.
     * @param shadow_offset Shadow offset in pixels.
     * @param shadow_color Shadow color.
     */
    void plib_draw_text_centered(const char *text, int center_x, int y, int font_size, Color color,
                               int shadow_offset, Color shadow_color);

    /**
     * @brief Draws shadowed text whose right edge sits at `right_x`.
     * @param text Text to draw.
     * @param right_x Right edge in pixels.
     * @param y Top edge in pixels.
     * @param font_size Font size in pixels.
     * @param color Text color.
     * @param shadow_offset Shadow offset in pixels.
     * @param shadow_color Shadow color.
     */
    void plib_draw_text_right_aligned(const char *text, int right_x, int y, int font_size,
                                    Color color, int shadow_offset, Color shadow_color);

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_UI_H */
