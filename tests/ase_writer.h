/**
 * @file ase_writer.h
 * @brief Writes small .ase files in memory, for test_aseprite.c and test_fuzz.c.
 */

#ifndef ASE_WRITER_H
#define ASE_WRITER_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "petelib.h"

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

static void put_bytes(buffer_t *const buffer, const void *const bytes, const size_t count)
{
    if (buffer->size + count > buffer->capacity)
    {
        buffer->capacity = (buffer->size + count) * 2 + 256;
        buffer->data = (unsigned char *)realloc(buffer->data, buffer->capacity);
    }

    memcpy(buffer->data + buffer->size, bytes, count);

    buffer->size += count;
}

static void put8(buffer_t *const buffer, const unsigned int value)
{
    const unsigned char byte = (unsigned char)value;

    put_bytes(buffer, &byte, 1);
}

static void put16(buffer_t *const buffer, const unsigned int value)
{
    put8(buffer, value & 0xFF);
    put8(buffer, (value >> 8) & 0xFF);
}

static void put32(buffer_t *const buffer, const unsigned int value)
{
    put16(buffer, value & 0xFFFF);
    put16(buffer, (value >> 16) & 0xFFFF);
}

static void put_zeros(buffer_t *const buffer, int count)
{
    while (count-- > 0)
    {
        put8(buffer, 0);
    }
}

static void put_string(buffer_t *const buffer, const char *const text)
{
    put16(buffer, (unsigned int)strlen(text));
    put_bytes(buffer, text, strlen(text));
}

static void patch32(buffer_t *const buffer, const size_t offset, const unsigned int value)
{
    buffer->data[offset] = (unsigned char)(value & 0xFF);
    buffer->data[offset + 1] = (unsigned char)((value >> 8) & 0xFF);
    buffer->data[offset + 2] = (unsigned char)((value >> 16) & 0xFF);
    buffer->data[offset + 3] = (unsigned char)((value >> 24) & 0xFF);
}

static void write_header(buffer_t *const buffer, const int frames, const int width, const int height,
                         const int depth, const int transparent_index)
{
    memset(buffer, 0, sizeof(*buffer));
    put32(buffer, 0); /* patched by finish_file */
    put16(buffer, 0xA5E0);
    put16(buffer, (unsigned int)frames);
    put16(buffer, (unsigned int)width);
    put16(buffer, (unsigned int)height);
    put16(buffer, (unsigned int)depth);
    put32(buffer, 1); /* layer opacity is valid */
    put16(buffer, 100);
    put_zeros(buffer, 8);
    put8(buffer, (unsigned int)transparent_index);
    put_zeros(buffer, 3);
    put16(buffer, 0);
    put8(buffer, 1);
    put8(buffer, 1);
    put_zeros(buffer, 8);
    put_zeros(buffer, 84);
}

static void begin_frame(buffer_t *const buffer, const int duration)
{
    buffer->frame_start = buffer->size;
    buffer->frame_chunks = 0;

    put32(buffer, 0);
    put16(buffer, 0xF1FA);
    put16(buffer, 0);
    put16(buffer, (unsigned int)duration);
    put_zeros(buffer, 2);
    put32(buffer, 0);
}

static void end_frame(buffer_t *const buffer)
{
    patch32(buffer, buffer->frame_start, (unsigned int)(buffer->size - buffer->frame_start));

    buffer->data[buffer->frame_start + 6] = (unsigned char)buffer->frame_chunks;

    patch32(buffer, buffer->frame_start + 12, (unsigned int)buffer->frame_chunks);
}

static size_t begin_chunk(buffer_t *const buffer, const unsigned int type)
{
    const size_t chunk_start = buffer->size;

    put32(buffer, 0);
    put16(buffer, type);

    buffer->frame_chunks += 1;
    return chunk_start;
}

static void end_chunk(buffer_t *const buffer, const size_t chunk_start)
{
    patch32(buffer, chunk_start, (unsigned int)(buffer->size - chunk_start));
}

static void finish_file(buffer_t *const buffer)
{
    patch32(buffer, 0, (unsigned int)buffer->size);
}

static void put_layer(buffer_t *const buffer, const char *const name, const unsigned int flags,
                      const unsigned int type, const unsigned int child_level,
                      const unsigned int opacity)
{
    const size_t chunk_start = begin_chunk(buffer, 0x2004);

    put16(buffer, flags);
    put16(buffer, type);
    put16(buffer, child_level);
    put16(buffer, 0);
    put16(buffer, 0);
    put16(buffer, 0);
    put8(buffer, opacity);
    put_zeros(buffer, 3);
    put_string(buffer, name);

    if (type == 2)
    {
        put32(buffer, 0); /* tileset 0 */
    }

    end_chunk(buffer, chunk_start);
}

static void put_cel_header(buffer_t *const buffer, const int layer, const int x, const int y,
                           const int opacity, const int type, const int z_index)
{
    put16(buffer, (unsigned int)layer);
    put16(buffer, (unsigned int)(x & 0xFFFF));
    put16(buffer, (unsigned int)(y & 0xFFFF));
    put8(buffer, (unsigned int)opacity);
    put16(buffer, (unsigned int)type);
    put16(buffer, (unsigned int)(z_index & 0xFFFF));
    put_zeros(buffer, 5);
}

static void put_raw_cel(buffer_t *const buffer, const int layer, const int x, const int y,
                        const int opacity, const int z_index, const int width, const int height,
                        const unsigned char *const pixels, const size_t pixel_bytes)
{
    const size_t chunk_start = begin_chunk(buffer, 0x2005);

    put_cel_header(buffer, layer, x, y, opacity, 0, z_index);
    put16(buffer, (unsigned int)width);
    put16(buffer, (unsigned int)height);
    put_bytes(buffer, pixels, pixel_bytes);
    end_chunk(buffer, chunk_start);
}

static unsigned int adler32(const unsigned char *const data, const size_t size)
{
    unsigned int low_sum = 1;
    unsigned int high_sum = 0;

    for (size_t index = 0; index < size; ++index)
    {
        low_sum = (low_sum + data[index]) % 65521u;
        high_sum = (high_sum + low_sum) % 65521u;
    }

    return (high_sum << 16) | low_sum;
}

/** @brief A zlib stream made of one stored block (no compression). */
static void put_zlib_stored(buffer_t *const buffer, const unsigned char *const data, const size_t size)
{
    put8(buffer, 0x78);
    put8(buffer, 0x01);
    put8(buffer, 0x01); /* final block, stored */
    put16(buffer, (unsigned int)size);
    put16(buffer, (unsigned int)(~size & 0xFFFF));
    put_bytes(buffer, data, size);

    const unsigned int check = adler32(data, size);

    put8(buffer, (check >> 24) & 0xFF);
    put8(buffer, (check >> 16) & 0xFF);
    put8(buffer, (check >> 8) & 0xFF);
    put8(buffer, check & 0xFF);
}

static void put_linked_cel(buffer_t *const buffer, const int layer, const int frame)
{
    const size_t chunk_start = begin_chunk(buffer, 0x2005);

    put_cel_header(buffer, layer, 0, 0, 255, 1, 0);
    put16(buffer, (unsigned int)frame);
    end_chunk(buffer, chunk_start);
}

/** @brief Tileset 0.  `pixels` may be NULL: the tiles are then only described, not stored. */
static inline void put_tileset(buffer_t *const buffer, const unsigned int tile_count,
                        const unsigned int tile_width, const unsigned int tile_height,
                        const unsigned char *const pixels, const size_t pixel_bytes)
{
    const size_t chunk_start = begin_chunk(buffer, 0x2023);

    put32(buffer, 0);
    put32(buffer, pixels != NULL ? 2 : 0);
    put32(buffer, tile_count);
    put16(buffer, tile_width);
    put16(buffer, tile_height);
    put16(buffer, 1);
    put_zeros(buffer, 14);
    put_string(buffer, "tiles");

    if (pixels != NULL)
    {
        buffer_t compressed;
        memset(&compressed, 0, sizeof(compressed));
        put_zlib_stored(&compressed, pixels, pixel_bytes);
        put32(buffer, (unsigned int)compressed.size);
        put_bytes(buffer, compressed.data, compressed.size);
        free(compressed.data);
    }

    end_chunk(buffer, chunk_start);
}

#define TILE_X_FLIP 0x20000000u

/** @brief A tilemap cel on layer 0.  `map` holds 4 bytes per tile. */
static inline void put_tilemap_cel(buffer_t *const buffer, const int width, const int height,
                            const unsigned char *const map, const size_t map_bytes)
{
    const size_t chunk_start = begin_chunk(buffer, 0x2005);

    put_cel_header(buffer, 0, 0, 0, 255, 3, 0);
    put16(buffer, (unsigned int)width);
    put16(buffer, (unsigned int)height);
    put16(buffer, 32);
    put32(buffer, 0x1FFFFFFFu);
    put32(buffer, TILE_X_FLIP);
    put32(buffer, 0x40000000u);
    put32(buffer, 0x80000000u);
    put_zeros(buffer, 10);
    put_zlib_stored(buffer, map, map_bytes);
    end_chunk(buffer, chunk_start);
}

typedef struct test_tag_s
{
    const char *name;
    int from, to, direction, repeat;
} test_tag_t;

static void put_tags(buffer_t *const buffer, const test_tag_t *const tags, const int count)
{
    const size_t chunk_start = begin_chunk(buffer, 0x2018);

    put16(buffer, (unsigned int)count);
    put_zeros(buffer, 8);

    for (int index = 0; index < count; ++index)
    {
        put16(buffer, (unsigned int)tags[index].from);
        put16(buffer, (unsigned int)tags[index].to);
        put8(buffer, (unsigned int)tags[index].direction);
        put16(buffer, (unsigned int)tags[index].repeat);
        put_zeros(buffer, 6);
        put8(buffer, 10);
        put8(buffer, 20);
        put8(buffer, 30);
        put8(buffer, 0);
        put_string(buffer, tags[index].name);
    }

    end_chunk(buffer, chunk_start);
}

static inline void put_palette(buffer_t *const buffer, const Color *const colors, const int count)
{
    const size_t chunk_start = begin_chunk(buffer, 0x2019);

    put32(buffer, (unsigned int)count);
    put32(buffer, 0);
    put32(buffer, (unsigned int)(count - 1));
    put_zeros(buffer, 8);

    for (int index = 0; index < count; ++index)
    {
        put16(buffer, 0);
        put8(buffer, colors[index].r);
        put8(buffer, colors[index].g);
        put8(buffer, colors[index].b);
        put8(buffer, colors[index].a);
    }

    end_chunk(buffer, chunk_start);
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
static inline void build_rgba_doc(buffer_t *const buffer)
{
    static const unsigned char fixed_huffman_blue_green[] = { 0x78, 0xda, 0x63, 0x60, 0xf8, 0xff, 0x9f, 0xe1, 0x3f, 0xc3, 0x7f, 0x00, 0x0e, 0xf9, 0x03, 0xfd };
    static const unsigned char blue_green[8] = { 0, 0, 255, 255, 0, 255, 0, 255 };
    unsigned char red[4 * 2 * 4];
    unsigned char white[4 * 2 * 4];

    for (int pixel_index = 0; pixel_index < 8; ++pixel_index)
    {
        red[pixel_index * 4 + 0] = 255;
        red[pixel_index * 4 + 1] = 0;
        red[pixel_index * 4 + 2] = 0;
        red[pixel_index * 4 + 3] = 255;
    }

    memset(white, 255, sizeof(white));

    static const test_tag_t tags[] = { { "all", 0, 2, 0, 0 }, { "back", 0, 2, 1, 0 }, { "bounce", 0, 2, 2, 2 }, { "once", 1, 1, 0, 1 }, { "bounce_back", 0, 2, 3, 0 } };

    write_header(buffer, 3, 4, 2, 32, 0);

    begin_frame(buffer, 100);
    put_layer(buffer, "bg", 1, 0, 0, 255);
    put_layer(buffer, "top", 1, 0, 0, 128);
    put_layer(buffer, "hidden", 0, 0, 0, 255);
    put_layer(buffer, "grp", 0, 1, 0, 255);
    put_layer(buffer, "inside", 1, 0, 1, 255);
    put_tags(buffer, tags, (int)(sizeof(tags) / sizeof(tags[0])));
    put_raw_cel(buffer, 0, 0, 0, 255, 0, 4, 2, red, sizeof(red));
    {
        const size_t chunk_start = begin_chunk(buffer, 0x2005);

        put_cel_header(buffer, 1, 1, 0, 255, 2, 0);
        put16(buffer, 2);
        put16(buffer, 1);
        put_bytes(buffer, fixed_huffman_blue_green, sizeof(fixed_huffman_blue_green));
        end_chunk(buffer, chunk_start);
    }
    put_raw_cel(buffer, 2, 0, 0, 255, 0, 4, 2, white, sizeof(white));
    put_raw_cel(buffer, 4, 0, 0, 255, 0, 4, 2, white, sizeof(white));
    {
        /* slice "feet": bounds (1,1,2,1), pivot (1,0) */
        const size_t chunk_start = begin_chunk(buffer, 0x2022);

        put32(buffer, 1);
        put32(buffer, 2);
        put32(buffer, 0);
        put_string(buffer, "feet");
        put32(buffer, 0);
        put32(buffer, 1);
        put32(buffer, 1);
        put32(buffer, 2);
        put32(buffer, 1);
        put32(buffer, 1);
        put32(buffer, 0);
        end_chunk(buffer, chunk_start);
    }
    end_frame(buffer);

    begin_frame(buffer, 200);
    put_linked_cel(buffer, 0, 0);
    {
        const size_t chunk_start = begin_chunk(buffer, 0x2005);

        put_cel_header(buffer, 1, -1, 1, 255, 2, 0);
        put16(buffer, 2);
        put16(buffer, 1);
        put_zlib_stored(buffer, blue_green, sizeof(blue_green));
        end_chunk(buffer, chunk_start);
    }
    end_frame(buffer);

    begin_frame(buffer, 50);
    put_linked_cel(buffer, 0, 0);
    put_raw_cel(buffer, 1, 0, 0, 255, -1, 2, 1, blue_green, sizeof(blue_green));
    end_frame(buffer);

    finish_file(buffer);
}

#endif /* ASE_WRITER_H */
