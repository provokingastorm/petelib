/**
 * @file petelib_ui.c
 * @brief UI drawing helpers: shadowed and aligned text.
 */

#include "petelib_ui.h"

void plib_draw_text_shadowed(const char *const text, const int x, const int y, const int font_size,
                           const Color color, const int shadow_offset, const Color shadow_color)
{
    DrawText(text, x + shadow_offset, y + shadow_offset, font_size, shadow_color);
    DrawText(text, x, y, font_size, color);
}

void plib_draw_text_centered(const char *const text, const int center_x, const int y,
                           const int font_size, const Color color, const int shadow_offset,
                           const Color shadow_color)
{
    const int text_width = MeasureText(text, font_size);
    plib_draw_text_shadowed(text, center_x - text_width / 2, y, font_size, color, shadow_offset,
                          shadow_color);
}

void plib_draw_text_right_aligned(const char *const text, const int right_x, const int y,
                                const int font_size, const Color color, const int shadow_offset,
                                const Color shadow_color)
{
    const int text_width = MeasureText(text, font_size);
    plib_draw_text_shadowed(text, right_x - text_width, y, font_size, color, shadow_offset,
                          shadow_color);
}
