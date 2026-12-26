/**
 * @file petelib_ui_api.c
 * @brief Text drawing as a plugin (see petelib_ui_api.h).
 */

#include "petelib_internal.h"
#include "petelib_ui.h"
#include "petelib_ui_api.h"

static Color to_raylib_color(const plib_color_t color)
{
    return (Color){ color.r, color.g, color.b, color.a };
}

static int32_t measure_text(const char *const text, const int32_t font_size)
{
    return (text != NULL) ? MeasureText(text, font_size) : 0;
}

static plib_result_t draw_text(const plib_ui_text_t *const text)
{
    if (text == NULL || text->struct_size < sizeof(*text) || text->text == NULL || text->font_size <= 0)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    int32_t x = text->x;

    if (text->align == PLIB_UI_ALIGN_CENTER)
    {
        x -= measure_text(text->text, text->font_size) / 2;
    }
    else if (text->align == PLIB_UI_ALIGN_RIGHT)
    {
        x -= measure_text(text->text, text->font_size);
    }

    if (text->shadow_offset != 0)
    {
        plib_draw_text_shadowed(text->text, x, text->y, text->font_size, to_raylib_color(text->color), text->shadow_offset, to_raylib_color(text->shadow_color));
    }
    else
    {
        DrawText(text->text, x, text->y, text->font_size, to_raylib_color(text->color));
    }

    return PLIB_OK;
}

static const plib_ui_api_t ui_api = {
    .struct_size = sizeof(plib_ui_api_t),
    .draw_text = draw_text,
    .measure_text = measure_text,
};

PLIB_INTERNAL_DEFINE_PLUGIN(ui, UI, ui_api, NULL, 0)
