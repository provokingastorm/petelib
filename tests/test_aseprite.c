/**
 * @file test_aseprite.c
 * @brief Checks for petelib's Aseprite loader and tag player.
 *
 * Build with -DPETELIB_BUILD_TESTS=ON, then run petelib_test_aseprite. Exits
 * with 0 when every check passes.
 *
 * Most checks build small .ase files in memory, so every feature is covered
 * without fixture files: color depths, raw / compressed / linked / tilemap
 * cels, layer and cel opacity, hidden groups, z-index, tags, slices and
 * corrupt input.
 *
 * Pass the folder holding battle_mercia.ase and map_mercia.ase (Wargroove's
 * modpacker_bin/original_assets/image/units/commanders/mercia) as the first
 * argument to also check the real files; without it those checks are skipped.
 * No GPU is needed: everything here stays on the CPU.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "petelib.h"

static int checks_run = 0;
static int checks_failed = 0;

/* ======================================================================== */
/* A tiny .ase writer                                                        */
/* ======================================================================== */

typedef struct buffer_s
{
    unsigned char *data;
    size_t size;
    size_t capacity;
    size_t frame_start;
    int frame_chunks;
} buffer_t;

static void put_bytes(buffer_t *const b, const void *const bytes, const size_t count)
{
    if (b->size + count > b->capacity)
    {
        b->capacity = (b->size + count) * 2 + 256;
        b->data = (unsigned char *)realloc(b->data, b->capacity);
    }
    memcpy(b->data + b->size, bytes, count);
    b->size += count;
}

static void put8(buffer_t *const b, const unsigned int v)
{
    const unsigned char byte = (unsigned char)v;
    put_bytes(b, &byte, 1);
}

static void put16(buffer_t *const b, const unsigned int v)
{
    put8(b, v & 0xFF);
    put8(b, (v >> 8) & 0xFF);
}

static void put32(buffer_t *const b, const unsigned int v)
{
    put16(b, v & 0xFFFF);
    put16(b, (v >> 16) & 0xFFFF);
}

static void put_zeros(buffer_t *const b, int count)
{
    while (count-- > 0)
    {
        put8(b, 0);
    }
}

static void put_string(buffer_t *const b, const char *const s)
{
    put16(b, (unsigned int)strlen(s));
    put_bytes(b, s, strlen(s));
}

static void patch32(buffer_t *const b, const size_t at, const unsigned int v)
{
    b->data[at] = (unsigned char)(v & 0xFF);
    b->data[at + 1] = (unsigned char)((v >> 8) & 0xFF);
    b->data[at + 2] = (unsigned char)((v >> 16) & 0xFF);
    b->data[at + 3] = (unsigned char)((v >> 24) & 0xFF);
}

static void write_header(buffer_t *const b, const int frames, const int width, const int height,
                         const int depth, const int transparent_index)
{
    memset(b, 0, sizeof(*b));
    put32(b, 0); /* patched by finish_file */
    put16(b, 0xA5E0);
    put16(b, (unsigned int)frames);
    put16(b, (unsigned int)width);
    put16(b, (unsigned int)height);
    put16(b, (unsigned int)depth);
    put32(b, 1); /* layer opacity is valid */
    put16(b, 100);
    put_zeros(b, 8);
    put8(b, (unsigned int)transparent_index);
    put_zeros(b, 3);
    put16(b, 0);
    put8(b, 1);
    put8(b, 1);
    put_zeros(b, 8);
    put_zeros(b, 84);
}

static void begin_frame(buffer_t *const b, const int duration)
{
    b->frame_start = b->size;
    b->frame_chunks = 0;
    put32(b, 0);
    put16(b, 0xF1FA);
    put16(b, 0);
    put16(b, (unsigned int)duration);
    put_zeros(b, 2);
    put32(b, 0);
}

static void end_frame(buffer_t *const b)
{
    patch32(b, b->frame_start, (unsigned int)(b->size - b->frame_start));
    b->data[b->frame_start + 6] = (unsigned char)b->frame_chunks;
    patch32(b, b->frame_start + 12, (unsigned int)b->frame_chunks);
}

static size_t begin_chunk(buffer_t *const b, const unsigned int type)
{
    const size_t at = b->size;
    put32(b, 0);
    put16(b, type);
    b->frame_chunks += 1;
    return at;
}

static void end_chunk(buffer_t *const b, const size_t at)
{
    patch32(b, at, (unsigned int)(b->size - at));
}

static void finish_file(buffer_t *const b)
{
    patch32(b, 0, (unsigned int)b->size);
}

static void put_layer(buffer_t *const b, const char *const name, const unsigned int flags,
                      const unsigned int type, const unsigned int child_level,
                      const unsigned int opacity)
{
    const size_t at = begin_chunk(b, 0x2004);
    put16(b, flags);
    put16(b, type);
    put16(b, child_level);
    put16(b, 0);
    put16(b, 0);
    put16(b, 0);
    put8(b, opacity);
    put_zeros(b, 3);
    put_string(b, name);
    if (type == 2)
    {
        put32(b, 0); /* tileset 0 */
    }
    end_chunk(b, at);
}

static void put_cel_header(buffer_t *const b, const int layer, const int x, const int y,
                           const int opacity, const int type, const int z_index)
{
    put16(b, (unsigned int)layer);
    put16(b, (unsigned int)(x & 0xFFFF));
    put16(b, (unsigned int)(y & 0xFFFF));
    put8(b, (unsigned int)opacity);
    put16(b, (unsigned int)type);
    put16(b, (unsigned int)(z_index & 0xFFFF));
    put_zeros(b, 5);
}

static void put_raw_cel(buffer_t *const b, const int layer, const int x, const int y,
                        const int opacity, const int z_index, const int width, const int height,
                        const unsigned char *const pixels, const size_t pixel_bytes)
{
    const size_t at = begin_chunk(b, 0x2005);
    put_cel_header(b, layer, x, y, opacity, 0, z_index);
    put16(b, (unsigned int)width);
    put16(b, (unsigned int)height);
    put_bytes(b, pixels, pixel_bytes);
    end_chunk(b, at);
}

static unsigned int adler32(const unsigned char *const data, const size_t size)
{
    unsigned int a = 1;
    unsigned int s = 0;
    for (size_t i = 0; i < size; ++i)
    {
        a = (a + data[i]) % 65521u;
        s = (s + a) % 65521u;
    }
    return (s << 16) | a;
}

/** @brief A zlib stream made of one stored block (no compression). */
static void put_zlib_stored(buffer_t *const b, const unsigned char *const data, const size_t size)
{
    put8(b, 0x78);
    put8(b, 0x01);
    put8(b, 0x01); /* final block, stored */
    put16(b, (unsigned int)size);
    put16(b, (unsigned int)(~size & 0xFFFF));
    put_bytes(b, data, size);
    const unsigned int check = adler32(data, size);
    put8(b, (check >> 24) & 0xFF);
    put8(b, (check >> 16) & 0xFF);
    put8(b, (check >> 8) & 0xFF);
    put8(b, check & 0xFF);
}

static void put_linked_cel(buffer_t *const b, const int layer, const int frame)
{
    const size_t at = begin_chunk(b, 0x2005);
    put_cel_header(b, layer, 0, 0, 255, 1, 0);
    put16(b, (unsigned int)frame);
    end_chunk(b, at);
}

typedef struct test_tag_s
{
    const char *name;
    int from, to, direction, repeat;
} test_tag_t;

static void put_tags(buffer_t *const b, const test_tag_t *const tags, const int count)
{
    const size_t at = begin_chunk(b, 0x2018);
    put16(b, (unsigned int)count);
    put_zeros(b, 8);
    for (int i = 0; i < count; ++i)
    {
        put16(b, (unsigned int)tags[i].from);
        put16(b, (unsigned int)tags[i].to);
        put8(b, (unsigned int)tags[i].direction);
        put16(b, (unsigned int)tags[i].repeat);
        put_zeros(b, 6);
        put8(b, 10);
        put8(b, 20);
        put8(b, 30);
        put8(b, 0);
        put_string(b, tags[i].name);
    }
    end_chunk(b, at);
}

static void put_palette(buffer_t *const b, const Color *const colors, const int count)
{
    const size_t at = begin_chunk(b, 0x2019);
    put32(b, (unsigned int)count);
    put32(b, 0);
    put32(b, (unsigned int)(count - 1));
    put_zeros(b, 8);
    for (int i = 0; i < count; ++i)
    {
        put16(b, 0);
        put8(b, colors[i].r);
        put8(b, colors[i].g);
        put8(b, colors[i].b);
        put8(b, colors[i].a);
    }
    end_chunk(b, at);
}

/* ======================================================================== */
/* Helpers                                                                   */
/* ======================================================================== */

static const unsigned char *pixel_at(const Image image, const int x, const int y)
{
    return (const unsigned char *)image.data + ((size_t)y * image.width + x) * 4;
}

static bool near(const int a, const int b)
{
    return a - b <= 1 && b - a <= 1;
}

static bool pixel_is(const Image image, const int x, const int y, const int r, const int g,
                     const int b, const int a)
{
    const unsigned char *const p = pixel_at(image, x, y);
    const bool ok = near(p[0], r) && near(p[1], g) && near(p[2], b) && near(p[3], a);
    if (!ok)
    {
        printf("  pixel (%d,%d) is %d,%d,%d,%d, expected %d,%d,%d,%d\n", x, y, p[0], p[1], p[2],
               p[3], r, g, b, a);
    }
    return ok;
}

/* ======================================================================== */
/* Synthetic documents                                                       */
/* ======================================================================== */

/**
 * @brief Builds a 4x2 RGBA document with 3 frames (100, 200, 50 ms).
 *
 * Layers:
 * @verbatim
 * 0 bg      opaque red everywhere (raw cel; frames 1 and 2 link to frame 0)
 * 1 top     layer opacity 128.  Frame 0: blue, green at (1,0) - a fixed
 *           Huffman zlib stream.  Frame 1: the same pair at x = -1 (clipped)
 *           as a stored zlib stream.  Frame 2: z-index -1 so bg covers it.
 * 2 hidden  invisible layer, white
 * 3 grp     invisible group
 * 4 inside  visible child of the hidden group, white
 * @endverbatim
 */
static void build_rgba_doc(buffer_t *const b)
{
    static const unsigned char fixed_huffman_blue_green[] =
    {
        0x78, 0xda, 0x63, 0x60, 0xf8, 0xff, 0x9f, 0xe1, 0x3f, 0xc3, 0x7f, 0x00, 0x0e, 0xf9, 0x03, 0xfd
    };
    static const unsigned char blue_green[8] =
    {
        0, 0, 255, 255, 0, 255, 0, 255
    };
    unsigned char red[4 * 2 * 4];
    unsigned char white[4 * 2 * 4];
    for (int i = 0; i < 8; ++i)
    {
        red[i * 4 + 0] = 255;
        red[i * 4 + 1] = 0;
        red[i * 4 + 2] = 0;
        red[i * 4 + 3] = 255;
    }
    memset(white, 255, sizeof(white));
    static const test_tag_t tags[] =
    {
        { "all", 0, 2, 0, 0 },
        { "back", 0, 2, 1, 0 },
        { "bounce", 0, 2, 2, 2 },
        { "once", 1, 1, 0, 1 },
        { "bounce_back", 0, 2, 3, 0 },
    };

    write_header(b, 3, 4, 2, 32, 0);

    begin_frame(b, 100);
    put_layer(b, "bg", 1, 0, 0, 255);
    put_layer(b, "top", 1, 0, 0, 128);
    put_layer(b, "hidden", 0, 0, 0, 255);
    put_layer(b, "grp", 0, 1, 0, 255);
    put_layer(b, "inside", 1, 0, 1, 255);
    put_tags(b, tags, (int)(sizeof(tags) / sizeof(tags[0])));
    put_raw_cel(b, 0, 0, 0, 255, 0, 4, 2, red, sizeof(red));
    {
        const size_t at = begin_chunk(b, 0x2005);
        put_cel_header(b, 1, 1, 0, 255, 2, 0);
        put16(b, 2);
        put16(b, 1);
        put_bytes(b, fixed_huffman_blue_green, sizeof(fixed_huffman_blue_green));
        end_chunk(b, at);
    }
    put_raw_cel(b, 2, 0, 0, 255, 0, 4, 2, white, sizeof(white));
    put_raw_cel(b, 4, 0, 0, 255, 0, 4, 2, white, sizeof(white));
    {
        /* slice "feet": bounds (1,1,2,1), pivot (1,0) */
        const size_t at = begin_chunk(b, 0x2022);
        put32(b, 1);
        put32(b, 2);
        put32(b, 0);
        put_string(b, "feet");
        put32(b, 0);
        put32(b, 1);
        put32(b, 1);
        put32(b, 2);
        put32(b, 1);
        put32(b, 1);
        put32(b, 0);
        end_chunk(b, at);
    }
    end_frame(b);

    begin_frame(b, 200);
    put_linked_cel(b, 0, 0);
    {
        const size_t at = begin_chunk(b, 0x2005);
        put_cel_header(b, 1, -1, 1, 255, 2, 0);
        put16(b, 2);
        put16(b, 1);
        put_zlib_stored(b, blue_green, sizeof(blue_green));
        end_chunk(b, at);
    }
    end_frame(b);

    begin_frame(b, 50);
    put_linked_cel(b, 0, 0);
    put_raw_cel(b, 1, 0, 0, 255, -1, 2, 1, blue_green, sizeof(blue_green));
    end_frame(b);

    finish_file(b);
}

static void test_rgba_document(void)
{
    printf("rgba document\n");
    buffer_t b;
    build_rgba_doc(&b);
    plib_aseprite_t ase;
    CHECK(plib_aseprite_load_from_memory(&ase, b.data, b.size));

    CHECK(ase.width == 4 && ase.height == 2 && ase.color_depth == 32);
    CHECK(ase.frame_count == 3);
    CHECK(ase.frames[0].duration_ms == 100);
    CHECK(ase.frames[1].duration_ms == 200);
    CHECK(ase.frames[2].duration_ms == 50);
    CHECK(ase.layer_count == 5);
    CHECK(plib_aseprite_find_layer(&ase, "top") == 1);
    CHECK(ase.layers[1].opacity == 128);
    CHECK(ase.layers[4].parent == 3);
    CHECK(ase.layers[3].type == PLIB_ASEPRITE_LAYER_GROUP);
    CHECK(plib_aseprite_layer_shown(&ase, 0));
    CHECK(!plib_aseprite_layer_shown(&ase, 2));
    CHECK(!plib_aseprite_layer_shown(&ase, 4)); /* its group is hidden */

    CHECK(ase.tag_count == 5);
    CHECK(plib_aseprite_find_tag(&ase, "bounce") == 2);
    CHECK(plib_aseprite_find_tag(&ase, "nope") == PLIB_ASEPRITE_NO_TAG);
    CHECK(ase.tags[2].direction == PLIB_ASEPRITE_PING_PONG && ase.tags[2].repeat == 2);
    CHECK(ase.tags[0].color.r == 10 && ase.tags[0].color.b == 30);

    const int feet = plib_aseprite_find_slice(&ase, "feet");
    CHECK(feet == 0);
    const plib_aseprite_slice_key_t *const key = plib_aseprite_slice_at(&ase, feet, 2);
    CHECK(key != NULL && key->bounds.x == 1.0f && key->bounds.width == 2.0f);
    CHECK(key != NULL && ase.slices[0].has_pivot && key->pivot.x == 1.0f);

    /* Frame 0: red, then blue / green at half opacity on (1,0) and (2,0). */
    Image image = plib_aseprite_frame_image(&ase, 0);
    CHECK(image.width == 4 && image.height == 2);
    CHECK(pixel_is(image, 0, 0, 255, 0, 0, 255));
    CHECK(pixel_is(image, 1, 0, 127, 0, 128, 255));
    CHECK(pixel_is(image, 2, 0, 127, 128, 0, 255));
    CHECK(pixel_is(image, 3, 1, 255, 0, 0, 255));
    UnloadImage(image);

    /* Frame 1: bg is linked; top is clipped on the left, so only green
     * lands, at (0,1). */
    CHECK(ase.frames[1].cel_count == 2);
    image = plib_aseprite_frame_image(&ase, 1);
    CHECK(pixel_is(image, 0, 1, 127, 128, 0, 255));
    CHECK(pixel_is(image, 1, 1, 255, 0, 0, 255));
    CHECK(pixel_is(image, 0, 0, 255, 0, 0, 255));
    UnloadImage(image);

    /* Frame 2: z-index -1 puts top under the opaque bg. */
    image = plib_aseprite_frame_image(&ase, 2);
    CHECK(pixel_is(image, 0, 0, 255, 0, 0, 255));
    CHECK(pixel_is(image, 1, 0, 255, 0, 0, 255));
    UnloadImage(image);

    /* Toggling a layer's eye changes what renders. */
    ase.layers[2].visible = true;
    image = plib_aseprite_frame_image(&ase, 0);
    CHECK(pixel_is(image, 0, 0, 255, 255, 255, 255));
    UnloadImage(image);
    ase.layers[2].visible = false;

    /* The atlas holds the same pixels as the single frames. */
    Image atlas = plib_aseprite_atlas_image(&ase, 2);
    CHECK(atlas.width == 2 * (4 + 2) && atlas.height == 2 * (2 + 2));
    for (int frame = 0; frame < ase.frame_count; ++frame)
    {
        image = plib_aseprite_frame_image(&ase, frame);
        const int ox = (frame % 2) * 6 + 1;
        const int oy = (frame / 2) * 4 + 1;
        bool same = true;
        for (int y = 0; y < 2; ++y)
        {
            same = same && memcmp(pixel_at(atlas, ox, oy + y), pixel_at(image, 0, y), 16) == 0;
        }
        CHECK(same);
        UnloadImage(image);
    }
    CHECK(pixel_at(atlas, 0, 0)[3] == 0); /* padding stays transparent */
    UnloadImage(atlas);

    plib_aseprite_unload(&ase);
    CHECK(ase.frame_count == 0 && ase.cels == NULL);
    plib_aseprite_unload(&ase); /* twice is fine */
    free(b.data);
}

static void test_indexed_and_grayscale(void)
{
    printf("indexed and grayscale\n");
    static const Color palette[3] =
    {
        { 9, 9, 9, 255 }, { 255, 255, 0, 255 }, { 0, 255, 255, 255 }
    };
    buffer_t b;
    write_header(&b, 1, 2, 1, 8, 0);
    begin_frame(&b, 0); /* 0 falls back to the header speed */
    put_palette(&b, palette, 3);
    put_layer(&b, "background", 1 | 8, 0, 0, 255);
    put_layer(&b, "ink", 1, 0, 0, 255);
    {
        static const unsigned char back[2] = { 0, 2 };
        static const unsigned char ink[2] = { 1, 0 };
        put_raw_cel(&b, 0, 0, 0, 255, 0, 2, 1, back, 2);
        put_raw_cel(&b, 1, 0, 0, 255, 0, 2, 1, ink, 2);
    }
    end_frame(&b);
    finish_file(&b);

    plib_aseprite_t ase;
    CHECK(plib_aseprite_load_from_memory(&ase, b.data, b.size));
    CHECK(ase.color_depth == 8 && ase.palette_count == 3);
    CHECK(ase.frames[0].duration_ms == 100);
    Image image = plib_aseprite_frame_image(&ase, 0);
    CHECK(pixel_is(image, 0, 0, 255, 255, 0, 255)); /* ink index 1             */
    CHECK(pixel_is(image, 1, 0, 0, 255, 255, 255)); /* ink index 0: see-through */
    UnloadImage(image);
    ase.layers[1].visible = false;
    image = plib_aseprite_frame_image(&ase, 0);
    CHECK(pixel_is(image, 0, 0, 9, 9, 9, 255)); /* index 0 opaque on background */
    UnloadImage(image);
    plib_aseprite_unload(&ase);
    free(b.data);

    write_header(&b, 1, 1, 1, 16, 0);
    begin_frame(&b, 100);
    put_layer(&b, "gray", 1, 0, 0, 255);
    {
        static const unsigned char value_alpha[2] = { 200, 255 };
        put_raw_cel(&b, 0, 0, 0, 255, 0, 1, 1, value_alpha, 2);
    }
    end_frame(&b);
    finish_file(&b);
    CHECK(plib_aseprite_load_from_memory(&ase, b.data, b.size));
    image = plib_aseprite_frame_image(&ase, 0);
    CHECK(pixel_is(image, 0, 0, 200, 200, 200, 255));
    UnloadImage(image);
    plib_aseprite_unload(&ase);
    free(b.data);
}

static void test_tilemap(void)
{
    printf("tilemap\n");
    /* Two 2x2 tiles: 0 empty, 1 = red green / blue white. */
    unsigned char tiles[2 * 2 * 2 * 4];
    memset(tiles, 0, sizeof(tiles));
    static const unsigned char tile1[16] =
    {
        255, 0, 0, 255, 0, 255, 0, 255,
        0, 0, 255, 255, 255, 255, 255, 255
    };
    memcpy(tiles + 16, tile1, 16);
    const unsigned int x_flip = 0x20000000u;
    const unsigned char map[8] =
    {
        1, 0, 0, 0,
        1, 0, 0, (unsigned char)(x_flip >> 24)
    };

    buffer_t b;
    write_header(&b, 1, 4, 2, 32, 0);
    begin_frame(&b, 100);
    {
        const size_t at = begin_chunk(&b, 0x2023);
        put32(&b, 0);
        put32(&b, 2);
        put32(&b, 2);
        put16(&b, 2);
        put16(&b, 2);
        put16(&b, 1);
        put_zeros(&b, 14);
        put_string(&b, "tiles");
        buffer_t z;
        memset(&z, 0, sizeof(z));
        put_zlib_stored(&z, tiles, sizeof(tiles));
        put32(&b, (unsigned int)z.size);
        put_bytes(&b, z.data, z.size);
        free(z.data);
        end_chunk(&b, at);
    }
    put_layer(&b, "map", 1, 2, 0, 255);
    {
        const size_t at = begin_chunk(&b, 0x2005);
        put_cel_header(&b, 0, 0, 0, 255, 3, 0);
        put16(&b, 2);
        put16(&b, 1);
        put16(&b, 32);
        put32(&b, 0x1FFFFFFFu);
        put32(&b, x_flip);
        put32(&b, 0x40000000u);
        put32(&b, 0x80000000u);
        put_zeros(&b, 10);
        put_zlib_stored(&b, map, sizeof(map));
        end_chunk(&b, at);
    }
    end_frame(&b);
    finish_file(&b);

    plib_aseprite_t ase;
    CHECK(plib_aseprite_load_from_memory(&ase, b.data, b.size));
    CHECK(ase.tileset_count == 1 && ase.tilesets[0].tile_count == 2);
    CHECK(ase.layers[0].type == PLIB_ASEPRITE_LAYER_TILEMAP);
    Image image = plib_aseprite_frame_image(&ase, 0);
    CHECK(pixel_is(image, 0, 0, 255, 0, 0, 255));
    CHECK(pixel_is(image, 1, 0, 0, 255, 0, 255));
    CHECK(pixel_is(image, 1, 1, 255, 255, 255, 255));
    CHECK(pixel_is(image, 2, 0, 0, 255, 0, 255)); /* mirrored tile */
    CHECK(pixel_is(image, 3, 0, 255, 0, 0, 255));
    CHECK(pixel_is(image, 2, 1, 255, 255, 255, 255));
    UnloadImage(image);
    plib_aseprite_unload(&ase);
    free(b.data);
}

static void test_corrupt_input(void)
{
    printf("corrupt input\n");
    buffer_t b;
    build_rgba_doc(&b);
    plib_aseprite_t ase;

    CHECK(!plib_aseprite_load_from_memory(&ase, b.data, 100));
    CHECK(ase.frame_count == 0 && ase.frames == NULL);

    CHECK(!plib_aseprite_load_from_memory(&ase, b.data, b.size - 7));
    CHECK(ase.cels == NULL);

    CHECK(!plib_aseprite_load_from_memory(&ase, NULL, 0));

    unsigned char *const copy = (unsigned char *)malloc(b.size);
    memcpy(copy, b.data, b.size);
    copy[4] ^= 0xFF; /* header magic */
    CHECK(!plib_aseprite_load_from_memory(&ase, copy, b.size));

    /* Damage the fixed Huffman stream of frame 0's "top" cel. */
    memcpy(copy, b.data, b.size);
    static const unsigned char needle[4] = { 0x78, 0xda, 0x63, 0x60 };
    for (size_t i = 0; i + 4 < b.size; ++i)
    {
        if (memcmp(copy + i, needle, 4) == 0)
        {
            copy[i + 5] ^= 0x5A;
            copy[i + 6] ^= 0xA5;
            break;
        }
    }
    CHECK(!plib_aseprite_load_from_memory(&ase, copy, b.size));
    CHECK(ase.layers == NULL);

    free(copy);
    free(b.data);
}

/* ======================================================================== */
/* Tag player                                                                */
/* ======================================================================== */

static void test_player(void)
{
    printf("tag player\n");
    buffer_t b;
    build_rgba_doc(&b);
    plib_aseprite_t ase;
    CHECK(plib_aseprite_load_from_memory(&ase, b.data, b.size));
    free(b.data);
    /* Frame durations: 100, 200, 50 ms. */

    plib_aseprite_anim_t anim;
    plib_aseprite_anim_play(&anim, &ase, plib_aseprite_find_tag(&ase, "all"));
    CHECK(anim.frame == 0 && !anim.finished);
    plib_aseprite_anim_update(&anim, &ase, 0.099f);
    CHECK(anim.frame == 0);
    plib_aseprite_anim_update(&anim, &ase, 0.002f);
    CHECK(anim.frame == 1);
    plib_aseprite_anim_update(&anim, &ase, 0.200f);
    CHECK(anim.frame == 2);
    plib_aseprite_anim_update(&anim, &ase, 0.050f);
    CHECK(anim.frame == 0 && anim.looped && anim.pass == 1 && !anim.finished);
    plib_aseprite_anim_update(&anim, &ase, 0.001f);
    CHECK(!anim.looped);

    /* A big step skips whole loops: 3.5 loops of 350 ms + 120 ms. */
    plib_aseprite_anim_play(&anim, &ase, 0);
    plib_aseprite_anim_update(&anim, &ase, 0.350f * 3.0f + 0.120f);
    CHECK(anim.frame == 1 && anim.pass == 3);

    /* Speed scales time. */
    plib_aseprite_anim_play(&anim, &ase, 0);
    anim.speed = 2.0f;
    plib_aseprite_anim_update(&anim, &ase, 0.051f);
    CHECK(anim.frame == 1);

    /* Reverse starts at the end. */
    plib_aseprite_anim_play(&anim, &ase, plib_aseprite_find_tag(&ase, "back"));
    CHECK(anim.frame == 2);
    plib_aseprite_anim_update(&anim, &ase, 0.051f);
    CHECK(anim.frame == 1);
    plib_aseprite_anim_update(&anim, &ase, 0.200f + 0.100f);
    CHECK(anim.frame == 2 && anim.pass == 1);

    /* Ping-pong, repeat 2: 0 1 2 1 0 then stop on 0. */
    plib_aseprite_anim_play(&anim, &ase, plib_aseprite_find_tag(&ase, "bounce"));
    const int expected[] = { 0, 1, 2, 1, 0 };
    bool sequence_ok = true;
    for (int i = 0; i < 5; ++i)
    {
        sequence_ok = sequence_ok && anim.frame == expected[i] && !anim.finished;
        plib_aseprite_anim_update(&anim, &ase,
                                (float)ase.frames[anim.frame].duration_ms / 1000.0f + 0.0001f);
    }
    CHECK(sequence_ok);
    CHECK(anim.finished && anim.frame == 0);
    plib_aseprite_anim_update(&anim, &ase, 10.0f);
    CHECK(anim.frame == 0 && anim.finished);
    CHECK(plib_aseprite_anim_progress(&anim, &ase) == 1.0f);

    /* Ping-pong reverse loops forever: 2 1 0 1 2 1 ... */
    plib_aseprite_anim_play(&anim, &ase, plib_aseprite_find_tag(&ase, "bounce_back"));
    CHECK(anim.frame == 2);
    plib_aseprite_anim_update(&anim, &ase, 0.0501f);
    CHECK(anim.frame == 1);
    plib_aseprite_anim_update(&anim, &ase, 0.2001f);
    CHECK(anim.frame == 0);
    plib_aseprite_anim_update(&anim, &ase, 0.1001f);
    CHECK(anim.frame == 1 && anim.pass == 1);

    /* Single-frame one-shot. */
    plib_aseprite_anim_play(&anim, &ase, plib_aseprite_find_tag(&ase, "once"));
    CHECK(anim.frame == 1);
    plib_aseprite_anim_update(&anim, &ase, 0.199f);
    CHECK(!anim.finished);
    plib_aseprite_anim_update(&anim, &ase, 0.002f);
    CHECK(anim.finished && anim.frame == 1);

    /* Forcing a looping tag to play once. */
    plib_aseprite_anim_play(&anim, &ase, 0);
    anim.repeat = 1;
    plib_aseprite_anim_update(&anim, &ase, 1.0f);
    CHECK(anim.finished && anim.frame == 2);

    /* set does not restart the running tag, play does. */
    memset(&anim, 0, sizeof(anim));
    CHECK(plib_aseprite_anim_set(&anim, &ase, 0)); /* zeroed: starts */
    plib_aseprite_anim_update(&anim, &ase, 0.150f);
    CHECK(!plib_aseprite_anim_set(&anim, &ase, 0));
    CHECK(anim.frame == 1);
    CHECK(plib_aseprite_anim_set(&anim, &ase, 1));
    CHECK(anim.frame == 2);

    /* No tag plays the whole file. */
    plib_aseprite_anim_play(&anim, &ase, PLIB_ASEPRITE_NO_TAG);
    CHECK(anim.from == 0 && anim.to == 2 && anim.repeat == 0);

    /* Progress by time: 100 ms of 350 done after frame 0. */
    plib_aseprite_anim_play(&anim, &ase, 0);
    plib_aseprite_anim_update(&anim, &ase, 0.175f);
    const float progress = plib_aseprite_anim_progress(&anim, &ase);
    CHECK(progress > 0.49f && progress < 0.51f);

    plib_aseprite_unload(&ase);
}

/* ======================================================================== */
/* The real Mercia files                                                     */
/* ======================================================================== */

/** @brief Bounding box of the opaque pixels. */
static Rectangle opaque_bounds(const Image image)
{
    int min_x = image.width, min_y = image.height, max_x = -1, max_y = -1;
    for (int y = 0; y < image.height; ++y)
    {
        for (int x = 0; x < image.width; ++x)
        {
            if (pixel_at(image, x, y)[3] != 0)
            {
                min_x = x < min_x ? x : min_x;
                min_y = y < min_y ? y : min_y;
                max_x = x > max_x ? x : max_x;
                max_y = y > max_y ? y : max_y;
            }
        }
    }
    if (max_x < 0)
    {
        return (Rectangle)
        {
            0, 0, 0, 0
        }
        ;
    }
    return (Rectangle)
    {
        (float)min_x, (float)min_y, (float)(max_x - min_x + 1), (float)(max_y - min_y + 1)
    }
    ;
}

static void check_every_frame_drawn(const plib_aseprite_t *const ase)
{
    int empty = 0;
    for (int frame = 0; frame < ase->frame_count; ++frame)
    {
        Image image = plib_aseprite_frame_image(ase, frame);
        if (opaque_bounds(image).width == 0)
        {
            empty += 1;
        }
        UnloadImage(image);
    }
    CHECK(empty == 0);
}

static int tag_length_ms(const plib_aseprite_t *const ase, const int tag)
{
    int total = 0;
    for (int frame = ase->tags[tag].from; frame <= ase->tags[tag].to; ++frame)
    {
        total += ase->frames[frame].duration_ms;
    }
    return total;
}

static void test_mercia(const char *const folder)
{
    char path[1024];
    plib_aseprite_t ase;

    printf("map_mercia.ase\n");
    snprintf(path, sizeof(path), "%s/map_mercia.ase", folder);
    CHECK(plib_aseprite_load(&ase, path));
    CHECK(ase.width == 80 && ase.height == 80 && ase.frame_count == 81);
    CHECK(ase.layer_count == 1 && ase.tag_count == 7);
    static const char *const map_tags[] =
    {
        "idle", "run", "run_down", "run_up", "hit", "groove", "death"
    };
    for (int i = 0; i < 7; ++i)
    {
        CHECK(plib_aseprite_find_tag(&ase, map_tags[i]) == i);
    }
    const int run_up = plib_aseprite_find_tag(&ase, "run_up");
    CHECK(run_up >= 0 && ase.tags[run_up].from == 18 && ase.tags[run_up].to == 23);
    check_every_frame_drawn(&ase);
    {
        /* Feet near the Wargroove pivot (47, 71) on the idle frame. */
        Image image = plib_aseprite_frame_image(&ase, 0);
        const Rectangle box = opaque_bounds(image);
        CHECK(box.x <= 47.0f && box.x + box.width >= 47.0f);
        CHECK(box.y + box.height >= 66.0f && box.y + box.height <= 76.0f);
        UnloadImage(image);
    }
    {
        /* Playing "death" once lasts exactly its frames' durations. */
        const int death = plib_aseprite_find_tag(&ase, "death");
        plib_aseprite_anim_t anim;
        plib_aseprite_anim_play(&anim, &ase, death);
        anim.repeat = 1;
        int elapsed = 0;
        while (!anim.finished && elapsed < 100000)
        {
            plib_aseprite_anim_update(&anim, &ase, 0.010f);
            elapsed += 10;
        }
        CHECK(anim.finished && anim.frame == ase.tags[death].to);
        CHECK(elapsed == tag_length_ms(&ase, death));
    }
    plib_aseprite_unload(&ase);

    printf("battle_mercia.ase\n");
    snprintf(path, sizeof(path), "%s/battle_mercia.ase", folder);
    CHECK(plib_aseprite_load(&ase, path));
    CHECK(ase.width == 151 && ase.height == 95 && ase.frame_count == 319);
    CHECK(ase.layer_count == 3 && ase.tag_count == 38);
    const int attack = plib_aseprite_find_tag(&ase, "attack");
    CHECK(attack >= 0 && ase.tags[attack].from == 181 && ase.tags[attack].to == 200);
    const int dance = plib_aseprite_find_tag(&ase, "emote_dance");
    CHECK(dance >= 0 && ase.tags[dance].to == 318);
    CHECK(plib_aseprite_find_tag(&ase, "run_crown") >= 0);
    check_every_frame_drawn(&ase);
    {
        Image atlas = plib_aseprite_atlas_image(&ase, 0);
        CHECK(atlas.data != NULL && atlas.width <= 8192);
        CHECK(atlas.width >= 151 && atlas.height >= 95);
        UnloadImage(atlas);
    }
    plib_aseprite_unload(&ase);
}

int main(int argc, char **argv)
{
    SetTraceLogLevel(LOG_ERROR);

    test_rgba_document();
    test_indexed_and_grayscale();
    test_tilemap();
    test_corrupt_input();
    test_player();
    if (argc > 1 && argv[1][0] != '\0')
    {
        test_mercia(argv[1]);
    }
    else
    {
        printf("mercia checks skipped (pass the folder with the .ase files)\n");
    }

    printf("%d checks, %d failed\n", checks_run, checks_failed);
    return checks_failed == 0 ? 0 : 1;
}
