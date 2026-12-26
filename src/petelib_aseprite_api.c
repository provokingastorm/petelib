/**
 * @file petelib_aseprite_api.c
 * @brief Aseprite files, animations and sprites as plugins (see petelib_aseprite_api.h).
 */

#include <stdio.h>

#include "petelib_aseprite.h"
#include "petelib_internal.h"

#define MESSAGE_SIZE 256
#define NOT_FOUND (-1)

struct plib_aseprite_document_s
{
    plib_aseprite_t ase;
};

struct plib_sprite_s
{
    const plib_core_api_t *core;
    plib_aseprite_document_t *document; /**< the caller's, emptied into `sprite` and filled again */
    plib_aseprite_sprite_t sprite;
};

/* ========================================================================== */
/* Documents                                                                  */
/* ========================================================================== */

static plib_result_t load_document(const plib_core_api_t *const core, const void *const data, const size_t size, const char *const name, plib_aseprite_document_t **const out_document)
{
    plib_aseprite_document_t *const document = (plib_aseprite_document_t *)plib_internal_allocate(core, PLIB_ASEPRITE_API_NAME, sizeof(*document));
    const char *error = NULL;

    if (document == NULL)
    {
        return PLIB_ERROR_OUT_OF_MEMORY;
    }

    const plib_result_t result = plib_aseprite_load_with_core(&document->ase, core, data, size, &error);

    if (result != PLIB_OK)
    {
        char message[MESSAGE_SIZE];

        snprintf(message, sizeof(message), "%s: %s", name, error);
        core->log(PLIB_LOG_WARNING, PLIB_ASEPRITE_API_NAME, message);
        core->release(document);
        return result;
    }

    *out_document = document;
    return PLIB_OK;
}

static plib_result_t load_memory(const plib_core_api_t *const core, const void *const data, const size_t size, plib_aseprite_document_t **const out_document)
{
    if (out_document != NULL)
    {
        *out_document = NULL;
    }

    if (core == NULL || data == NULL || out_document == NULL)
    {
        return plib_internal_bad_call(core, PLIB_ASEPRITE_API_NAME, "load_memory: a pointer is NULL");
    }

    return load_document(core, data, size, "memory", out_document);
}

static plib_result_t load_file(const plib_core_api_t *const core, const char *const path, plib_aseprite_document_t **const out_document)
{
    int size = 0;

    if (out_document != NULL)
    {
        *out_document = NULL;
    }

    if (core == NULL || path == NULL || out_document == NULL)
    {
        return plib_internal_bad_call(core, PLIB_ASEPRITE_API_NAME, "load_file: a pointer is NULL");
    }

    unsigned char *const data = LoadFileData(path, &size);

    if (data == NULL)
    {
        return PLIB_ERROR_NOT_FOUND;
    }

    const plib_result_t result = load_document(core, data, (size_t)size, path, out_document);

    UnloadFileData(data);
    return result;
}

static void destroy(plib_aseprite_document_t *const document)
{
    if (document != NULL)
    {
        const plib_core_api_t *const core = document->ase.core;

        plib_aseprite_unload(&document->ase);
        core->release(document);
    }
}

static plib_result_t get_info(const plib_aseprite_document_t *const document, plib_aseprite_info_t *const out_info)
{
    if (document == NULL || out_info == NULL || out_info->struct_size < sizeof(*out_info))
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    out_info->width = document->ase.width;
    out_info->height = document->ase.height;
    out_info->frame_count = document->ase.frame_count;
    out_info->layer_count = document->ase.layer_count;
    out_info->tag_count = document->ase.tag_count;
    out_info->slice_count = document->ase.slice_count;
    return PLIB_OK;
}

static int32_t find_tag(const plib_aseprite_document_t *const document, const char *const name)
{
    return (document != NULL && name != NULL) ? plib_aseprite_find_tag(&document->ase, name) : NOT_FOUND;
}

static int32_t find_layer(const plib_aseprite_document_t *const document, const char *const name)
{
    return (document != NULL && name != NULL) ? plib_aseprite_find_layer(&document->ase, name) : NOT_FOUND;
}

static int32_t find_slice(const plib_aseprite_document_t *const document, const char *const name)
{
    return (document != NULL && name != NULL) ? plib_aseprite_find_slice(&document->ase, name) : NOT_FOUND;
}

static plib_result_t get_tag(const plib_aseprite_document_t *const document, const int32_t tag, plib_aseprite_tag_info_t *const out_tag)
{
    if (document == NULL || out_tag == NULL || out_tag->struct_size < sizeof(*out_tag) || tag < 0 || tag >= document->ase.tag_count)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    const plib_aseprite_tag_t *const source = &document->ase.tags[tag];

    memcpy(out_tag->name, source->name, sizeof(out_tag->name));

    out_tag->first_frame = source->from;
    out_tag->last_frame = source->to;
    out_tag->direction = source->direction;
    out_tag->repeat = source->repeat;
    out_tag->color = (plib_color_t){ source->color.r, source->color.g, source->color.b, source->color.a };
    return PLIB_OK;
}

static plib_aseprite_rect_t from_raylib_rectangle(const Rectangle rectangle)
{
    return (plib_aseprite_rect_t){ rectangle.x, rectangle.y, rectangle.width, rectangle.height };
}

static plib_result_t get_slice(const plib_aseprite_document_t *const document, const int32_t slice, const int32_t frame, plib_aseprite_slice_info_t *const out_slice)
{
    if (document == NULL || out_slice == NULL || out_slice->struct_size < sizeof(*out_slice) || slice < 0 || slice >= document->ase.slice_count)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    const plib_aseprite_slice_key_t *const key = plib_aseprite_slice_at(&document->ase, slice, frame);

    if (key == NULL)
    {
        return PLIB_ERROR_NOT_FOUND;
    }

    out_slice->bounds = from_raylib_rectangle(key->bounds);
    out_slice->has_center = document->ase.slices[slice].has_center;
    out_slice->center = from_raylib_rectangle(key->center);
    out_slice->has_pivot = document->ase.slices[slice].has_pivot;
    out_slice->pivot = (plib_vec2_t){ key->pivot.x, key->pivot.y };
    return PLIB_OK;
}

static bool is_frame(const plib_aseprite_document_t *const document, const int32_t frame)
{
    return document != NULL && frame >= 0 && frame < document->ase.frame_count;
}

static int32_t get_frame_duration_ms(const plib_aseprite_document_t *const document, const int32_t frame)
{
    return is_frame(document, frame) ? document->ase.frames[frame].duration_ms : 0;
}

static plib_result_t render_frame(const plib_aseprite_document_t *const document, const int32_t frame, unsigned char *const out_rgba, const size_t capacity)
{
    if (!is_frame(document, frame) || out_rgba == NULL)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    const int stride = document->ase.width * 4;

    if (capacity < (size_t)stride * (size_t)document->ase.height)
    {
        return PLIB_ERROR_CAPACITY;
    }

    plib_aseprite_render_frame(&document->ase, frame, out_rgba, stride);
    return PLIB_OK;
}

static const plib_aseprite_api_t aseprite_api = {
    .struct_size = sizeof(plib_aseprite_api_t),
    .load_file = load_file,
    .load_memory = load_memory,
    .destroy = destroy,
    .get_info = get_info,
    .find_tag = find_tag,
    .find_layer = find_layer,
    .find_slice = find_slice,
    .get_tag = get_tag,
    .get_slice = get_slice,
    .get_frame_duration_ms = get_frame_duration_ms,
    .render_frame = render_frame,
};

/* ========================================================================== */
/* Animations                                                                 */
/* ========================================================================== */

static bool can_play(const plib_aseprite_anim_t *const animation, const plib_aseprite_document_t *const document, const int32_t tag)
{
    return animation != NULL && document != NULL && tag >= PLIB_ASEPRITE_NO_TAG && tag < document->ase.tag_count;
}

static plib_result_t play(plib_aseprite_anim_t *const animation, const plib_aseprite_document_t *const document, const int32_t tag)
{
    if (!can_play(animation, document, tag))
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    plib_aseprite_anim_play(animation, &document->ase, tag);
    return PLIB_OK;
}

static plib_result_t play_if_changed(plib_aseprite_anim_t *const animation, const plib_aseprite_document_t *const document, const int32_t tag)
{
    if (!can_play(animation, document, tag))
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    plib_aseprite_anim_set(animation, &document->ase, tag);
    return PLIB_OK;
}

static plib_result_t update(plib_aseprite_anim_t *const animation, const plib_aseprite_document_t *const document, const float delta_seconds)
{
    if (animation == NULL || document == NULL)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    plib_aseprite_anim_update(animation, &document->ase, delta_seconds);
    return PLIB_OK;
}

static float get_progress(const plib_aseprite_anim_t *const animation, const plib_aseprite_document_t *const document)
{
    return (animation != NULL && document != NULL) ? plib_aseprite_anim_progress(animation, &document->ase) : 0.0f;
}

static const plib_animation_api_t animation_api = {
    .struct_size = sizeof(plib_animation_api_t),
    .play = play,
    .play_if_changed = play_if_changed,
    .update = update,
    .get_progress = get_progress,
};

/* ========================================================================== */
/* Sprites                                                                    */
/* ========================================================================== */

static void sprite_destroy(plib_sprite_t *const sprite)
{
    if (sprite != NULL)
    {
        const plib_core_api_t *const core = sprite->core;
        const plib_core_api_t *const document_core = sprite->document->ase.core;

        plib_aseprite_sprite_unload(&sprite->sprite); /* the document's contents too */
        document_core->release(sprite->document);
        core->release(sprite);
    }
}

static plib_result_t sprite_create(const plib_core_api_t *const core, plib_aseprite_document_t *const document, plib_sprite_t **const out_sprite)
{
    if (out_sprite != NULL)
    {
        *out_sprite = NULL;
    }

    if (core == NULL || document == NULL || out_sprite == NULL)
    {
        destroy(document);
        return plib_internal_bad_call(core, PLIB_SPRITE_API_NAME, "sprite_create: a pointer is NULL");
    }

    if (!IsWindowReady())
    {
        destroy(document);
        core->log(PLIB_LOG_ERROR, PLIB_SPRITE_API_NAME, "sprite_create: textures need an open window");
        return PLIB_ERROR_WOULD_BLOCK;
    }

    plib_sprite_t *const sprite = (plib_sprite_t *)plib_internal_allocate(core, PLIB_SPRITE_API_NAME, sizeof(*sprite));

    if (sprite == NULL)
    {
        destroy(document);
        return PLIB_ERROR_OUT_OF_MEMORY;
    }

    const plib_core_api_t *const document_core = document->ase.core;

    if (!plib_aseprite_sprite_from_doc(&sprite->sprite, &document->ase))
    {
        /* It emptied the document. */
        document_core->release(document);
        core->release(sprite);
        return PLIB_ERROR_CAPACITY;
    }

    /* Two views of one document: only `sprite` frees the contents. */
    document->ase = sprite->sprite.doc;
    sprite->core = core;
    sprite->document = document;
    *out_sprite = sprite;
    return PLIB_OK;
}

static const plib_aseprite_document_t *get_document(const plib_sprite_t *const sprite)
{
    return (sprite != NULL) ? sprite->document : NULL;
}

static plib_result_t draw_sprite(const plib_sprite_t *const sprite, const plib_sprite_draw_t *const draw)
{
    if (sprite == NULL || draw == NULL || draw->struct_size < sizeof(*draw) || !is_frame(sprite->document, draw->frame))
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    const Vector2 position = { draw->position.x, draw->position.y };
    const Vector2 pivot = { draw->pivot.x, draw->pivot.y };
    const Color tint = { draw->tint.r, draw->tint.g, draw->tint.b, draw->tint.a };

    plib_aseprite_sprite_draw(&sprite->sprite, draw->frame, position, pivot, (draw->scale != 0.0f) ? draw->scale : 1.0f, draw->is_flipped, tint);
    return PLIB_OK;
}

static const plib_sprite_api_t sprite_api = {
    .struct_size = sizeof(plib_sprite_api_t),
    .sprite_create = sprite_create,
    .sprite_destroy = sprite_destroy,
    .get_document = get_document,
    .draw = draw_sprite,
};

static const plib_plugin_requirement_v2_t needs_documents[] = {
    { PLIB_ASEPRITE_API_NAME, PLIB_ASEPRITE_API_MAJOR, 0 },
};

PLIB_INTERNAL_DEFINE_PLUGIN(aseprite, ASEPRITE, aseprite_api, NULL, 0)
PLIB_INTERNAL_DEFINE_PLUGIN(animation, ANIMATION, animation_api, needs_documents, 1)
PLIB_INTERNAL_DEFINE_PLUGIN(sprite, SPRITE, sprite_api, needs_documents, 1)
