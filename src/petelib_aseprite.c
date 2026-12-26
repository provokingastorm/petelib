/**
 * @file petelib_aseprite.c
 * @brief Aseprite document loader, atlas and tag player (see
 * petelib_aseprite.h).
 *
 * Loading runs in two passes.  The first walks the chunks and keeps every
 * cel's bytes exactly as stored (indexed, grayscale or RGBA; tile ids for
 * tilemaps).  The second, once the palette and tilesets are known, converts
 * all of them to RGBA8, resolves linked cels and sorts each frame's cels
 * into draw order.
 *
 * @see File format reference:
 * https://github.com/aseprite/aseprite/blob/main/docs/ase-file-specs.md
 */

#include "petelib_aseprite.h"

#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define ASE_HEADER_MAGIC 0xA5E0u
#define ASE_FRAME_MAGIC 0xF1FAu
#define ASE_HEADER_SIZE 128u
#define ASE_OWNER "plib.aseprite"
#define ASE_MAX_LEVELS 64
#define ASE_ATLAS_PAGE_SIZE 8192 /* wide support, old and mobile GPUs included */
#define ASE_MAX_TEXTURE_SIZE 16384
#define ASE_ATLAS_PADDING 1
#define ASE_RGBA_BYTES 4
#define ASE_MAX_DEFLATE_RATIO 1032 /* 258 bytes from 2 bits */

enum
{
    CHUNK_OLD_PALETTE_256 = 0x0004,
    CHUNK_OLD_PALETTE_64 = 0x0011,
    CHUNK_LAYER = 0x2004,
    CHUNK_CEL = 0x2005,
    CHUNK_TAGS = 0x2018,
    CHUNK_PALETTE = 0x2019,
    CHUNK_SLICE = 0x2022,
    CHUNK_TILESET = 0x2023
};

enum
{
    CEL_RAW = 0,
    CEL_LINKED = 1,
    CEL_COMPRESSED = 2,
    CEL_TILEMAP = 3
};

enum
{
    LAYER_FLAG_VISIBLE = 1,
    LAYER_FLAG_BACKGROUND = 8,
    LAYER_FLAG_REFERENCE = 64
};

/* ======================================================================== */
/* Inflate (RFC 1950 / 1951)                                                */
/* ======================================================================== */

/*
 * This part, up to zlib_inflate, is an altered version of puff.c by Mark Adler.
 * It is not the original: names, types, limits and error handling are petelib's.
 * The notice of the original, which must stay here:
 *
 * Copyright (C) 2002-2013 Mark Adler, all rights reserved
 * version 2.3, 21 Jan 2013
 *
 * This software is provided 'as-is', without any express or implied
 * warranty.  In no event will the author be held liable for any damages
 * arising from the use of this software.
 *
 * Permission is granted to anyone to use this software for any purpose,
 * including commercial applications, and to alter it and redistribute it
 * freely, subject to the following restrictions:
 *
 * 1. The origin of this software must not be misrepresented; you must not
 *    claim that you wrote the original software. If you use this software
 *    in a product, an acknowledgment in the product documentation would be
 *    appreciated but is not required.
 * 2. Altered source versions must be plainly marked as such, and must not be
 *    misrepresented as being the original software.
 * 3. This notice may not be removed or altered from any source distribution.
 *
 * Mark Adler    madler@alumni.caltech.edu
 */

typedef struct inflate_s
{
    const unsigned char *input;
    size_t input_size;
    size_t input_pos;
    unsigned int bit_buffer;
    int bit_count;
    unsigned char *output;
    size_t output_size;
    size_t output_pos;
    bool error;
} inflate_t;

typedef struct huffman_s
{
    short count[16];
    short symbol[288];
} huffman_t;

static int inflate_bits(inflate_t *const state, const int needed)
{
    unsigned int value = state->bit_buffer;

    while (state->bit_count < needed)
    {
        if (state->input_pos >= state->input_size)
        {
            state->error = true;
            return 0;
        }

        value |= (unsigned int)state->input[state->input_pos++] << state->bit_count;
        state->bit_count += 8;
    }

    state->bit_buffer = value >> needed;
    state->bit_count -= needed;
    return (int)(value & ((1u << needed) - 1u));
}

static void inflate_put(inflate_t *const state, const unsigned char byte)
{
    if (state->output_pos >= state->output_size)
    {
        state->error = true;
        return;
    }

    state->output[state->output_pos++] = byte;
}

static void inflate_stored(inflate_t *const state)
{
    state->bit_buffer = 0;
    state->bit_count = 0;

    if (state->input_pos + 4 > state->input_size)
    {
        state->error = true;
        return;
    }

    const unsigned int length = state->input[state->input_pos] | ((unsigned int)state->input[state->input_pos + 1] << 8);
    const unsigned int inverse = state->input[state->input_pos + 2] | ((unsigned int)state->input[state->input_pos + 3] << 8);
    state->input_pos += 4;

    if (length != (~inverse & 0xFFFFu) || state->input_pos + length > state->input_size ||
        state->output_pos + length > state->output_size)
    {
        state->error = true;
        return;
    }

    memcpy(state->output + state->output_pos, state->input + state->input_pos, length);

    state->input_pos += length;
    state->output_pos += length;
}

static int huffman_decode(inflate_t *const state, const huffman_t *const table)
{
    int code = 0;
    int first = 0;
    int index = 0;

    for (int length = 1; length < 16; ++length)
    {
        code |= inflate_bits(state, 1);

        if (state->error)
        {
            return -1;
        }

        const int count = table->count[length];

        if (code - count < first)
        {
            return table->symbol[index + (code - first)];
        }

        index += count;
        first += count;
        first <<= 1;
        code <<= 1;
    }

    state->error = true;
    return -1;
}

/**
 * @brief Builds a decoding table from code lengths.
 * @param[out] table Receives the table.
 * @param lengths Code length of each symbol.
 * @param symbol_count Number of symbols.
 * @return 0 for a complete code, > 0 incomplete, < 0 over-subscribed.
 */
static int huffman_build(huffman_t *const table, const short *const lengths, const int symbol_count)
{
    short offsets[16];
    memset(table->count, 0, sizeof(table->count));

    for (int symbol = 0; symbol < symbol_count; ++symbol)
    {
        table->count[lengths[symbol]]++;
    }

    if (table->count[0] == symbol_count)
    {
        return 0;
    }

    int codes_left = 1;

    for (int length = 1; length < 16; ++length)
    {
        codes_left <<= 1;
        codes_left -= table->count[length];

        if (codes_left < 0)
        {
            return codes_left;
        }
    }

    offsets[1] = 0;

    for (int length = 1; length < 15; ++length)
    {
        offsets[length + 1] = (short)(offsets[length] + table->count[length]);
    }

    for (int symbol = 0; symbol < symbol_count; ++symbol)
    {
        if (lengths[symbol] != 0)
        {
            table->symbol[offsets[lengths[symbol]]++] = (short)symbol;
        }
    }

    return codes_left;
}

static void inflate_codes(inflate_t *const state, const huffman_t *const length_table,
                          const huffman_t *const distance_table)
{
    static const short length_base[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
    static const short length_extra[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
    static const short distance_base[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
    static const short distance_extra[30] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };

    for (;;)
    {
        int symbol = huffman_decode(state, length_table);

        if (state->error)
        {
            return;
        }

        if (symbol < 256)
        {
            inflate_put(state, (unsigned char)symbol);

            if (state->error)
            {
                return;
            }

            continue;
        }

        if (symbol == 256)
        {
            return;
        }

        symbol -= 257;

        if (symbol >= 29)
        {
            state->error = true;
            return;
        }

        const int length = length_base[symbol] + inflate_bits(state, length_extra[symbol]);
        symbol = huffman_decode(state, distance_table);

        if (state->error || symbol < 0 || symbol >= 30)
        {
            state->error = true;
            return;
        }

        const size_t distance = (size_t)(distance_base[symbol] + inflate_bits(state, distance_extra[symbol]));

        if (state->error || distance > state->output_pos || state->output_pos + (size_t)length > state->output_size)
        {
            state->error = true;
            return;
        }

        for (int copied = 0; copied < length; ++copied)
        {
            state->output[state->output_pos] = state->output[state->output_pos - distance];
            state->output_pos += 1;
        }
    }
}

static void inflate_fixed(inflate_t *const state)
{
    huffman_t length_table;
    huffman_t distance_table;
    short lengths[288];
    int symbol = 0;

    for (; symbol < 144; ++symbol)
    {
        lengths[symbol] = 8;
    }

    for (; symbol < 256; ++symbol)
    {
        lengths[symbol] = 9;
    }

    for (; symbol < 280; ++symbol)
    {
        lengths[symbol] = 7;
    }

    for (; symbol < 288; ++symbol)
    {
        lengths[symbol] = 8;
    }

    huffman_build(&length_table, lengths, 288);

    for (symbol = 0; symbol < 30; ++symbol)
    {
        lengths[symbol] = 5;
    }

    huffman_build(&distance_table, lengths, 30);

    inflate_codes(state, &length_table, &distance_table);
}

static void inflate_dynamic(inflate_t *const state)
{
    static const short order[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
    short lengths[320];
    huffman_t length_table;
    huffman_t distance_table;

    const int length_count = inflate_bits(state, 5) + 257;
    const int distance_count = inflate_bits(state, 5) + 1;
    const int code_length_count = inflate_bits(state, 4) + 4;

    if (state->error || length_count > 286 || distance_count > 30)
    {
        state->error = true;
        return;
    }

    int index = 0;

    for (; index < code_length_count; ++index)
    {
        lengths[order[index]] = (short)inflate_bits(state, 3);
    }

    for (; index < 19; ++index)
    {
        lengths[order[index]] = 0;
    }

    if (state->error || huffman_build(&length_table, lengths, 19) != 0)
    {
        state->error = true;
        return;
    }

    index = 0;

    while (index < length_count + distance_count)
    {
        int symbol = huffman_decode(state, &length_table);

        if (state->error)
        {
            return;
        }

        if (symbol < 16)
        {
            lengths[index++] = (short)symbol;
            continue;
        }

        short value = 0;
        int repeat;

        if (symbol == 16)
        {
            if (index == 0)
            {
                state->error = true;
                return;
            }

            value = lengths[index - 1];
            repeat = 3 + inflate_bits(state, 2);
        }
        else if (symbol == 17)
        {
            repeat = 3 + inflate_bits(state, 3);
        }
        else
        {
            repeat = 11 + inflate_bits(state, 7);
        }

        if (state->error || index + repeat > length_count + distance_count)
        {
            state->error = true;
            return;
        }

        while (repeat-- > 0)
        {
            lengths[index++] = value;
        }
    }

    if (lengths[256] == 0)
    {
        state->error = true;
        return;
    }

    int build_result = huffman_build(&length_table, lengths, length_count);

    if (build_result < 0 || (build_result > 0 && length_count - length_table.count[0] != 1))
    {
        state->error = true;
        return;
    }

    build_result = huffman_build(&distance_table, lengths + length_count, distance_count);

    if (build_result < 0 || (build_result > 0 && distance_count - distance_table.count[0] != 1))
    {
        state->error = true;
        return;
    }

    inflate_codes(state, &length_table, &distance_table);
}

/** @brief Inflates a zlib stream into exactly output_size bytes. */
static bool zlib_inflate(const unsigned char *const input, const size_t input_size,
                         unsigned char *const output, const size_t output_size)
{
    if (input_size < 2 || (input[0] & 0x0F) != 8 || (input[1] & 0x20) != 0 ||
        ((unsigned int)input[0] * 256u + input[1]) % 31u != 0)
    {
        return false;
    }

    inflate_t state;
    memset(&state, 0, sizeof(state));

    state.input = input + 2;
    state.input_size = input_size - 2;
    state.output = output;
    state.output_size = output_size;

    int is_last_block;

    do
    {
        is_last_block = inflate_bits(&state, 1);
        const int type = inflate_bits(&state, 2);

        if (state.error)
        {
            return false;
        }

        switch (type)
        {
        case 0:
            inflate_stored(&state);
            break;

        case 1:
            inflate_fixed(&state);
            break;

        case 2:
            inflate_dynamic(&state);
            break;

        default:
            state.error = true;
            break;
        }

        if (state.error)
        {
            return false;
        }
    }
    while (!is_last_block);

    if (state.output_pos != output_size)
    {
        return false;
    }

    /* Damaged streams can still decode to the right length: check the
     * Adler-32 trailer when it is there (the leftover bits are padding). */
    if (state.input_size - state.input_pos >= 4)
    {
        const unsigned char *const trailer = state.input + state.input_pos;
        const unsigned int stored = ((unsigned int)trailer[0] << 24) | ((unsigned int)trailer[1] << 16) | ((unsigned int)trailer[2] << 8) | trailer[3];
        unsigned int low_sum = 1;
        unsigned int high_sum = 0;
        size_t index = 0;

        while (index < output_size)
        {
            /* 5552 bytes keep the sums below 2^32 between reductions. */
            const size_t block_end = output_size - index > 5552 ? index + 5552 : output_size;

            for (; index < block_end; ++index)
            {
                low_sum += output[index];
                high_sum += low_sum;
            }

            low_sum %= 65521u;
            high_sum %= 65521u;
        }

        if (((high_sum << 16) | low_sum) != stored)
        {
            return false;
        }
    }

    return true;
}

/* ======================================================================== */
/* Little-endian reader                                                      */
/* ======================================================================== */

typedef struct reader_s
{
    const unsigned char *data;
    size_t size;
    size_t pos;
    bool ok;
} reader_t;

static bool reader_need(reader_t *const reader, const size_t count)
{
    if (!reader->ok || count > reader->size || reader->pos > reader->size - count)
    {
        reader->ok = false;
        return false;
    }

    return true;
}

static unsigned int read_u8(reader_t *const reader)
{
    if (!reader_need(reader, 1))
    {
        return 0;
    }

    return reader->data[reader->pos++];
}

static unsigned int read_u16(reader_t *const reader)
{
    if (!reader_need(reader, 2))
    {
        return 0;
    }

    const unsigned int value = reader->data[reader->pos] | ((unsigned int)reader->data[reader->pos + 1] << 8);
    reader->pos += 2;
    return value;
}

static int read_s16(reader_t *const reader)
{
    const unsigned int value = read_u16(reader);
    return value >= 0x8000u ? (int)value - 0x10000 : (int)value;
}

static unsigned int read_u32(reader_t *const reader)
{
    if (!reader_need(reader, 4))
    {
        return 0;
    }

    const unsigned char *const bytes = reader->data + reader->pos;
    const unsigned int value = bytes[0] | ((unsigned int)bytes[1] << 8) | ((unsigned int)bytes[2] << 16) | ((unsigned int)bytes[3] << 24);
    reader->pos += 4;
    return value;
}

static int read_s32(reader_t *const reader)
{
    const unsigned int value = read_u32(reader);
    return value >= 0x80000000u ? (int)(value - 0x80000000u) - 0x7FFFFFFF - 1 : (int)value;
}

static void read_skip(reader_t *const reader, const size_t count)
{
    if (reader_need(reader, count))
    {
        reader->pos += count;
    }
}

/** @brief A WORD length followed by UTF-8 bytes; truncated to fit `out`. */
static void read_string(reader_t *const reader, char *const out, const size_t out_size)
{
    const size_t length = read_u16(reader);

    if (!reader_need(reader, length))
    {
        out[0] = '\0';
        return;
    }

    const size_t kept = length < out_size - 1 ? length : out_size - 1;

    memcpy(out, reader->data + reader->pos, kept);

    out[kept] = '\0';
    reader->pos += length;
}

/* ======================================================================== */
/* Loading                                                                   */
/* ======================================================================== */

/** @brief Extra per-cel state that only exists while loading. */
typedef struct cel_load_s
{
    int linked_frame; /**< CEL_LINKED: the frame whose cel this one reuses */
    unsigned int tile_id_mask;
    unsigned int x_flip_mask;
    unsigned int y_flip_mask;
    unsigned int diagonal_flip_mask;
    bool tilemap; /**< pixels hold 32-bit tile entries, width/height in tiles */
} cel_load_t;

typedef struct loader_s
{
    plib_aseprite_t *ase;
    cel_load_t *cel_info;
    int cel_capacity;
    int layer_capacity;
    int tileset_capacity;
    bool layer_opacity_valid;
    int bytes_per_pixel;
    int last_at_level[ASE_MAX_LEVELS];
    size_t image_bytes; /**< RGBA bytes promised so far, see reserve_pixels */
    const char *error;
} loader_t;

/**
 * @brief Counts an image against PLIB_ASEPRITE_MAX_BYTES.  Call before allocating it.
 *
 * Once this succeeds, the image's size in bytes fits in a size_t, 32-bit builds included.
 * @return false, with `error` set, when the document would need too much memory.
 */
static bool reserve_pixels(loader_t *const loader, const unsigned long long pixel_count)
{
    if (pixel_count > (PLIB_ASEPRITE_MAX_BYTES - loader->image_bytes) / ASE_RGBA_BYTES)
    {
        loader->error = "images are too large";
        return false;
    }

    loader->image_bytes += (size_t)pixel_count * ASE_RGBA_BYTES;
    return true;
}

/** @brief Could `input_size` compressed bytes hold `output_size` bytes?  Checked before allocating. */
static bool can_inflate_to(const size_t input_size, const size_t output_size)
{
    return output_size / ASE_MAX_DEFLATE_RATIO <= input_size;
}

/** @brief Memory from the document's core, not cleared. */
static void *ase_allocate(const plib_aseprite_t *const ase, const size_t size)
{
    return ase->core->allocate(size, 0, ASE_OWNER);
}

static void *ase_allocate_cleared(const plib_aseprite_t *const ase, const size_t size)
{
    void *const memory = ase_allocate(ase, size);

    if (memory != NULL)
    {
        memset(memory, 0, size);
    }

    return memory;
}

/** @brief Moves an array to a larger block.  @return NULL when out of memory; `items` is then untouched. */
static void *ase_resize(const plib_aseprite_t *const ase, void *const items, const size_t old_size, const size_t new_size)
{
    void *const resized = ase_allocate(ase, new_size);

    if (resized != NULL && old_size > 0)
    {
        memcpy(resized, items, old_size);
    }

    if (resized != NULL)
    {
        ase->core->release(items);
    }

    return resized;
}

static bool grow(const plib_aseprite_t *const ase, void **const items, int *const capacity, const int needed,
                 const size_t item_size)
{
    if (needed <= *capacity)
    {
        return true;
    }

    if (needed > INT_MAX / 2)
    {
        return false;
    }

    int next = *capacity > 0 ? *capacity * 2 : 16;

    while (next < needed)
    {
        next *= 2;
    }

    if ((size_t)next > (size_t)-1 / item_size)
    {
        return false;
    }

    void *const resized = ase_resize(ase, *items, (size_t)*capacity * item_size, (size_t)next * item_size);

    if (resized == NULL)
    {
        return false;
    }

    memset((unsigned char *)resized + (size_t)*capacity * item_size, 0, (size_t)(next - *capacity) * item_size);

    *items = resized;
    *capacity = next;
    return true;
}

static bool set_palette_size(plib_aseprite_t *const ase, const int count)
{
    if (count <= ase->palette_count)
    {
        return true;
    }

    Color *const resized = (Color *)ase_resize(ase, ase->palette, (size_t)ase->palette_count * sizeof(Color), (size_t)count * sizeof(Color));

    if (resized == NULL)
    {
        return false;
    }

    for (int index = ase->palette_count; index < count; ++index)
    {
        resized[index] = (Color){ 0, 0, 0, 255 };
    }

    ase->palette = resized;
    ase->palette_count = count;
    return true;
}

static void parse_old_palette(loader_t *const loader, reader_t *const reader, const bool six_bit)
{
    const int packets = (int)read_u16(reader);
    int index = 0;

    for (int packet = 0; packet < packets && reader->ok; ++packet)
    {
        index += (int)read_u8(reader);
        int count = (int)read_u8(reader);

        if (count == 0)
        {
            count = 256;
        }

        if (!set_palette_size(loader->ase, index + count))
        {
            loader->error = "out of memory";
            return;
        }

        for (int entry = 0; entry < count && reader->ok; ++entry, ++index)
        {
            unsigned int red = read_u8(reader);
            unsigned int green = read_u8(reader);
            unsigned int blue = read_u8(reader);

            if (six_bit)
            {
                red = (red << 2) | (red >> 4);
                green = (green << 2) | (green >> 4);
                blue = (blue << 2) | (blue >> 4);
            }

            loader->ase->palette[index] = (Color){ (unsigned char)red, (unsigned char)green, (unsigned char)blue, 255 };
        }
    }
}

static void parse_palette(loader_t *const loader, reader_t *const reader)
{
    const int size = (int)read_u32(reader);
    const int first = (int)read_u32(reader);
    const int last = (int)read_u32(reader);

    read_skip(reader, 8);

    if (!reader->ok || size < 0 || size > 65536 || first < 0 || last < first || last >= size)
    {
        if (reader->ok)
        {
            loader->error = "bad palette chunk";
        }

        return;
    }

    if (!set_palette_size(loader->ase, size))
    {
        loader->error = "out of memory";
        return;
    }

    for (int index = first; index <= last && reader->ok; ++index)
    {
        const unsigned int flags = read_u16(reader);
        const unsigned char red = (unsigned char)read_u8(reader);
        const unsigned char green = (unsigned char)read_u8(reader);
        const unsigned char blue = (unsigned char)read_u8(reader);
        const unsigned char alpha = (unsigned char)read_u8(reader);

        if (flags & 1u)
        {
            read_skip(reader, read_u16(reader));
        }

        loader->ase->palette[index] = (Color){ red, green, blue, alpha };
    }
}

static void parse_layer(loader_t *const loader, reader_t *const reader)
{
    plib_aseprite_t *const ase = loader->ase;

    if (!grow(ase, (void **)&ase->layers, &loader->layer_capacity, ase->layer_count + 1, sizeof(plib_aseprite_layer_t)))
    {
        loader->error = "out of memory";
        return;
    }

    plib_aseprite_layer_t *const layer = &ase->layers[ase->layer_count];
    const unsigned int flags = read_u16(reader);
    const unsigned int type = read_u16(reader);
    const int child_level = (int)read_u16(reader);

    read_skip(reader, 4); /* default width / height, ignored */

    layer->blend_mode = (int)read_u16(reader);
    const unsigned int opacity = read_u8(reader);

    read_skip(reader, 3);
    read_string(reader, layer->name, sizeof(layer->name));

    layer->tileset = -1;

    if (type == PLIB_ASEPRITE_LAYER_TILEMAP)
    {
        layer->tileset = (int)read_u32(reader);
    }

    if (!reader->ok)
    {
        return;
    }

    layer->type = type <= 2 ? (plib_aseprite_layer_type_t)type : PLIB_ASEPRITE_LAYER_IMAGE;
    layer->child_level = child_level;
    layer->opacity = loader->layer_opacity_valid ? (int)opacity : 255;
    layer->visible = (flags & LAYER_FLAG_VISIBLE) != 0;
    layer->background = (flags & LAYER_FLAG_BACKGROUND) != 0;
    layer->reference = (flags & LAYER_FLAG_REFERENCE) != 0;
    layer->parent = -1;

    if (child_level > 0 && child_level < ASE_MAX_LEVELS)
    {
        layer->parent = loader->last_at_level[child_level - 1];
    }

    if (child_level < ASE_MAX_LEVELS)
    {
        loader->last_at_level[child_level] = ase->layer_count;
    }

    ase->layer_count += 1;
}

static void parse_cel(loader_t *const loader, reader_t *const reader, const size_t chunk_end,
                      const int frame)
{
    plib_aseprite_t *const ase = loader->ase;
    const int layer = (int)read_u16(reader);
    const int x = read_s16(reader);
    const int y = read_s16(reader);
    const int opacity = (int)read_u8(reader);
    const unsigned int type = read_u16(reader);
    const int z_index = read_s16(reader);

    read_skip(reader, 5);

    if (!reader->ok)
    {
        return;
    }

    if (layer >= ase->layer_count)
    {
        loader->error = "cel references a missing layer";
        return;
    }

    if (type > CEL_TILEMAP)
    {
        return; /* unknown cel type: ignore, as Aseprite would */
    }

    const int old_capacity = loader->cel_capacity;

    if (!grow(ase, (void **)&ase->cels, &loader->cel_capacity, ase->cel_count + 1, sizeof(plib_aseprite_cel_t)))
    {
        loader->error = "out of memory";
        return;
    }

    int info_capacity = old_capacity;

    if (!grow(ase, (void **)&loader->cel_info, &info_capacity, loader->cel_capacity, sizeof(cel_load_t)))
    {
        loader->error = "out of memory";
        return;
    }

    plib_aseprite_cel_t *const cel = &ase->cels[ase->cel_count];
    cel_load_t *const info = &loader->cel_info[ase->cel_count];

    memset(cel, 0, sizeof(*cel));
    memset(info, 0, sizeof(*info));

    cel->layer = layer;
    cel->frame = frame;
    cel->x = x;
    cel->y = y;
    cel->opacity = opacity;
    cel->z_index = z_index;

    if (type == CEL_LINKED)
    {
        cel->linked = true;
        info->linked_frame = (int)read_u16(reader);

        if (reader->ok)
        {
            ase->cel_count += 1;
        }

        return;
    }

    const int width = (int)read_u16(reader);
    const int height = (int)read_u16(reader);
    int bytes_per_pixel = loader->bytes_per_pixel;

    if (type == CEL_TILEMAP)
    {
        const unsigned int bits_per_tile = read_u16(reader);
        info->tile_id_mask = read_u32(reader);
        info->x_flip_mask = read_u32(reader);
        info->y_flip_mask = read_u32(reader);
        info->diagonal_flip_mask = read_u32(reader);

        read_skip(reader, 10);

        if (bits_per_tile != 32)
        {
            loader->error = "unsupported tilemap bits per tile";
            return;
        }

        info->tilemap = true;
        bytes_per_pixel = 4;
    }

    if (!reader->ok)
    {
        return;
    }

    if (width == 0 || height == 0)
    {
        return; /* empty cel */
    }

    if (!reserve_pixels(loader, (unsigned long long)width * (unsigned long long)height))
    {
        return;
    }

    const size_t byte_count = (size_t)width * (size_t)height * (size_t)bytes_per_pixel;
    const size_t available = chunk_end > reader->pos ? chunk_end - reader->pos : 0;

    if (type == CEL_RAW ? available < byte_count : !can_inflate_to(available, byte_count))
    {
        loader->error = "corrupt cel image data";
        return;
    }

    unsigned char *const bytes = (unsigned char *)ase_allocate(ase, byte_count);

    if (bytes == NULL)
    {
        loader->error = "out of memory";
        return;
    }

    bool decoded = true;

    if (type == CEL_RAW)
    {
        memcpy(bytes, reader->data + reader->pos, byte_count);
    }
    else
    {
        decoded = zlib_inflate(reader->data + reader->pos, available, bytes, byte_count);
    }

    if (!decoded)
    {
        ase->core->release(bytes);

        loader->error = "corrupt cel image data";
        return;
    }

    cel->width = width;
    cel->height = height;
    cel->pixels = bytes;
    ase->cel_count += 1;
}

static void parse_tags(loader_t *const loader, reader_t *const reader)
{
    plib_aseprite_t *const ase = loader->ase;
    const int count = (int)read_u16(reader);

    read_skip(reader, 8);

    if (!reader->ok || count == 0)
    {
        return;
    }

    plib_aseprite_tag_t *const tags = (plib_aseprite_tag_t *)ase_resize(ase, ase->tags, (size_t)ase->tag_count * sizeof(plib_aseprite_tag_t), (size_t)(ase->tag_count + count) * sizeof(plib_aseprite_tag_t));

    if (tags == NULL)
    {
        loader->error = "out of memory";
        return;
    }

    ase->tags = tags;

    for (int tag_index = 0; tag_index < count && reader->ok; ++tag_index)
    {
        plib_aseprite_tag_t *const tag = &ase->tags[ase->tag_count];

        memset(tag, 0, sizeof(*tag));

        tag->from = (int)read_u16(reader);
        tag->to = (int)read_u16(reader);
        const unsigned int direction = read_u8(reader);
        tag->repeat = (int)read_u16(reader);

        read_skip(reader, 6);

        tag->color.r = (unsigned char)read_u8(reader);
        tag->color.g = (unsigned char)read_u8(reader);
        tag->color.b = (unsigned char)read_u8(reader);
        tag->color.a = 255;

        read_skip(reader, 1);
        read_string(reader, tag->name, sizeof(tag->name));

        tag->direction = direction <= 3 ? (plib_aseprite_direction_t)direction : PLIB_ASEPRITE_FORWARD;

        if (!reader->ok)
        {
            break;
        }

        if (tag->from > tag->to || tag->to >= ase->frame_count)
        {
            loader->error = "tag frame range out of bounds";
            return;
        }

        ase->tag_count += 1;
    }
}

static void parse_slice(loader_t *const loader, reader_t *const reader)
{
    plib_aseprite_t *const ase = loader->ase;
    const int key_count = (int)read_u32(reader);
    const unsigned int flags = read_u32(reader);

    read_skip(reader, 4);
    plib_aseprite_slice_t slice;
    memset(&slice, 0, sizeof(slice));
    read_string(reader, slice.name, sizeof(slice.name));

    if (!reader->ok || key_count <= 0 || key_count > 65536)
    {
        return;
    }

    slice.has_center = (flags & 1u) != 0;
    slice.has_pivot = (flags & 2u) != 0;
    slice.keys = (plib_aseprite_slice_key_t *)ase_allocate_cleared(ase, (size_t)key_count * sizeof(*slice.keys));
    plib_aseprite_slice_t *const slices = (plib_aseprite_slice_t *)ase_resize(ase, ase->slices, (size_t)ase->slice_count * sizeof(plib_aseprite_slice_t), (size_t)(ase->slice_count + 1) * sizeof(plib_aseprite_slice_t));

    if (slice.keys == NULL || slices == NULL)
    {
        ase->core->release(slice.keys);

        if (slices != NULL)
        {
            ase->slices = slices;
        }

        loader->error = "out of memory";
        return;
    }

    ase->slices = slices;

    for (int key_index = 0; key_index < key_count && reader->ok; ++key_index)
    {
        plib_aseprite_slice_key_t *const key = &slice.keys[key_index];
        key->frame = (int)read_u32(reader);
        key->bounds.x = (float)read_s32(reader);
        key->bounds.y = (float)read_s32(reader);
        key->bounds.width = (float)read_u32(reader);
        key->bounds.height = (float)read_u32(reader);

        if (slice.has_center)
        {
            key->center.x = (float)read_s32(reader);
            key->center.y = (float)read_s32(reader);
            key->center.width = (float)read_u32(reader);
            key->center.height = (float)read_u32(reader);
        }

        if (slice.has_pivot)
        {
            key->pivot.x = (float)read_s32(reader);
            key->pivot.y = (float)read_s32(reader);
        }

        slice.key_count = key_index + 1;
    }

    ase->slices[ase->slice_count++] = slice;
}

static void parse_tileset(loader_t *const loader, reader_t *const reader, const size_t chunk_end)
{
    plib_aseprite_t *const ase = loader->ase;
    const int tileset_id = (int)read_u32(reader);
    const unsigned int flags = read_u32(reader);
    const int tile_count = (int)read_u32(reader);
    const int tile_width = (int)read_u16(reader);
    const int tile_height = (int)read_u16(reader);

    read_skip(reader, 2 + 14);
    char name[PLIB_ASEPRITE_NAME_MAX];
    read_string(reader, name, sizeof(name));

    if (!reader->ok || tileset_id < 0 || tileset_id > 4096)
    {
        return;
    }

    if (flags & 1u)
    {
        read_skip(reader, 8); /* external tileset: not supported, tiles stay empty */
    }

    if (!grow(ase, (void **)&ase->tilesets, &loader->tileset_capacity, tileset_id + 1, sizeof(plib_aseprite_tileset_t)))
    {
        loader->error = "out of memory";
        return;
    }

    if (tileset_id >= ase->tileset_count)
    {
        ase->tileset_count = tileset_id + 1;
    }

    plib_aseprite_tileset_t *const tileset = &ase->tilesets[tileset_id];

    ase->core->release(tileset->pixels);
    memset(tileset, 0, sizeof(*tileset));
    memcpy(tileset->name, name, sizeof(name));

    tileset->tile_width = tile_width;
    tileset->tile_height = tile_height;
    tileset->tile_count = tile_count;

    if ((flags & 2u) == 0 || tile_count <= 0 || tile_width <= 0 || tile_height <= 0)
    {
        return;
    }

    const size_t compressed = read_u32(reader);

    if (!reader->ok || compressed > chunk_end - reader->pos)
    {
        loader->error = "bad tileset chunk";
        return;
    }

    /* Below 2^63: two 16-bit sizes and a 31-bit count. */
    if (!reserve_pixels(loader, (unsigned long long)tile_width * (unsigned long long)tile_height * (unsigned long long)tile_count))
    {
        return;
    }

    const size_t byte_count = (size_t)tile_width * (size_t)tile_height * (size_t)tile_count * (size_t)loader->bytes_per_pixel;

    if (!can_inflate_to(compressed, byte_count))
    {
        loader->error = "corrupt tileset image data";
        return;
    }

    tileset->pixels = (unsigned char *)ase_allocate(ase, byte_count);

    if (tileset->pixels == NULL)
    {
        loader->error = "out of memory";
        return;
    }

    if (!zlib_inflate(reader->data + reader->pos, compressed, tileset->pixels, byte_count))
    {
        loader->error = "corrupt tileset image data";
        return;
    }

    reader->pos += compressed;
}

/** @brief Raw pixels of the file's color depth -> RGBA8. */
static unsigned char *to_rgba(const plib_aseprite_t *const ase, const unsigned char *const source,
                              const size_t pixel_count, const bool keep_index_opaque)
{
    unsigned char *const rgba = (unsigned char *)ase_allocate(ase, pixel_count * 4);

    if (rgba == NULL)
    {
        return NULL;
    }

    if (ase->color_depth == 32)
    {
        memcpy(rgba, source, pixel_count * 4);
        return rgba;
    }

    for (size_t pixel_index = 0; pixel_index < pixel_count; ++pixel_index)
    {
        unsigned char *const rgba_pixel = rgba + pixel_index * 4;

        if (ase->color_depth == 16)
        {
            rgba_pixel[0] = rgba_pixel[1] = rgba_pixel[2] = source[pixel_index * 2];
            rgba_pixel[3] = source[pixel_index * 2 + 1];
            continue;
        }

        const int index = source[pixel_index];

        if ((index == ase->transparent_index && !keep_index_opaque) ||
            index >= ase->palette_count)
        {
            rgba_pixel[0] = rgba_pixel[1] = rgba_pixel[2] = rgba_pixel[3] = 0;
            continue;
        }

        const Color color = ase->palette[index];
        rgba_pixel[0] = color.r;
        rgba_pixel[1] = color.g;
        rgba_pixel[2] = color.b;
        rgba_pixel[3] = color.a;
    }

    return rgba;
}

/**
 * @brief Expands a tilemap cel (tile entries) into an RGBA image.
 * @return The image; NULL when the cel has no tileset to draw with, or with `error` set when the
 *     image is too large.
 */
static unsigned char *tilemap_to_rgba(loader_t *const loader, const plib_aseprite_cel_t *const cel,
                                      const cel_load_t *const info, int *const out_width,
                                      int *const out_height)
{
    const plib_aseprite_t *const ase = loader->ase;
    const plib_aseprite_layer_t *const layer = &ase->layers[cel->layer];

    if (layer->tileset < 0 || layer->tileset >= ase->tileset_count)
    {
        return NULL;
    }

    const plib_aseprite_tileset_t *const tileset = &ase->tilesets[layer->tileset];
    const int tile_width = tileset->tile_width;
    const int tile_height = tileset->tile_height;

    if (tile_width <= 0 || tile_height <= 0)
    {
        return NULL;
    }

    /* Each side is below 2^32, so the product fits. */
    const unsigned long long full_width = (unsigned long long)cel->width * (unsigned long long)tile_width;
    const unsigned long long full_height = (unsigned long long)cel->height * (unsigned long long)tile_height;

    if (!reserve_pixels(loader, full_width * full_height))
    {
        return NULL;
    }

    const int width = (int)full_width;
    const int height = (int)full_height;
    unsigned char *const rgba = (unsigned char *)ase_allocate_cleared(ase, (size_t)width * (size_t)height * ASE_RGBA_BYTES);

    if (rgba == NULL)
    {
        loader->error = "out of memory";
        return NULL;
    }

    if (tileset->pixels == NULL)
    {
        *out_width = width;
        *out_height = height;
        return rgba;
    }

    for (int tile_y = 0; tile_y < cel->height; ++tile_y)
    {
        for (int tile_x = 0; tile_x < cel->width; ++tile_x)
        {
            const unsigned char *const entry = cel->pixels + ((size_t)tile_y * cel->width + tile_x) * 4;
            const unsigned int value = entry[0] | ((unsigned int)entry[1] << 8) | ((unsigned int)entry[2] << 16) | ((unsigned int)entry[3] << 24);
            const int tile = (int)(value & info->tile_id_mask);

            if (tile <= 0 || tile >= tileset->tile_count)
            {
                continue; /* tile 0 is always the empty tile */
            }

            const bool flip_x = (value & info->x_flip_mask) != 0;
            const bool flip_y = (value & info->y_flip_mask) != 0;
            const bool flip_diagonal = (value & info->diagonal_flip_mask) != 0 && tile_width == tile_height;

            for (int pixel_y = 0; pixel_y < tile_height; ++pixel_y)
            {
                for (int pixel_x = 0; pixel_x < tile_width; ++pixel_x)
                {
                    int source_x = flip_x ? tile_width - 1 - pixel_x : pixel_x;
                    int source_y = flip_y ? tile_height - 1 - pixel_y : pixel_y;

                    if (flip_diagonal)
                    {
                        const int swap = source_x;
                        source_x = source_y;
                        source_y = swap;
                    }

                    const unsigned char *const source_pixel = tileset->pixels + (((size_t)tile * tile_height + source_y) * tile_width + source_x) * 4;
                    unsigned char *const rgba_pixel = rgba + (((size_t)tile_y * tile_height + pixel_y) * width + (size_t)tile_x * tile_width + pixel_x) * 4;

                    memcpy(rgba_pixel, source_pixel, 4);
                }
            }
        }
    }

    *out_width = width;
    *out_height = height;
    return rgba;
}

static int compare_cels(const void *const left, const void *const right)
{
    const plib_aseprite_cel_t *const left_cel = (const plib_aseprite_cel_t *)left;
    const plib_aseprite_cel_t *const right_cel = (const plib_aseprite_cel_t *)right;

    if (left_cel->frame != right_cel->frame)
    {
        return left_cel->frame < right_cel->frame ? -1 : 1;
    }

    const int left_order = left_cel->layer + left_cel->z_index;
    const int right_order = right_cel->layer + right_cel->z_index;

    if (left_order != right_order)
    {
        return left_order < right_order ? -1 : 1;
    }

    if (left_cel->z_index != right_cel->z_index)
    {
        return left_cel->z_index < right_cel->z_index ? -1 : 1;
    }

    return left_cel->layer < right_cel->layer ? -1 : (left_cel->layer > right_cel->layer ? 1 : 0);
}

/**
 * @brief Second pass: everything to RGBA, links resolved, cels in draw order.
 *
 * Sets `error` on failure.
 */
static void finish_load(loader_t *const loader)
{
    plib_aseprite_t *const ase = loader->ase;

    for (int tileset_index = 0; tileset_index < ase->tileset_count; ++tileset_index)
    {
        plib_aseprite_tileset_t *const tileset = &ase->tilesets[tileset_index];

        if (tileset->pixels == NULL)
        {
            continue;
        }

        const size_t pixel_count = (size_t)tileset->tile_width * tileset->tile_height * tileset->tile_count;
        unsigned char *const rgba = to_rgba(ase, tileset->pixels, pixel_count, false);

        if (rgba == NULL)
        {
            loader->error = "out of memory";
            return;
        }

        ase->core->release(tileset->pixels);

        tileset->pixels = rgba;
    }

    for (int cel_index = 0; cel_index < ase->cel_count; ++cel_index)
    {
        plib_aseprite_cel_t *const cel = &ase->cels[cel_index];

        if (cel->linked || cel->pixels == NULL)
        {
            continue;
        }

        unsigned char *rgba;

        if (loader->cel_info[cel_index].tilemap)
        {
            int width = 0;
            int height = 0;
            rgba = tilemap_to_rgba(loader, cel, &loader->cel_info[cel_index], &width, &height);

            if (loader->error != NULL)
            {
                return;
            }

            cel->width = width;
            cel->height = height;

            if (rgba == NULL)
            {
                ase->core->release(cel->pixels);

                cel->pixels = NULL;
                continue;
            }
        }
        else
        {
            const bool opaque_index = ase->layers[cel->layer].background;
            rgba = to_rgba(ase, cel->pixels, (size_t)cel->width * cel->height, opaque_index);

            if (rgba == NULL)
            {
                loader->error = "out of memory";
                return;
            }
        }

        ase->core->release(cel->pixels);

        cel->pixels = rgba;
    }

    for (int cel_index = 0; cel_index < ase->cel_count; ++cel_index)
    {
        plib_aseprite_cel_t *const cel = &ase->cels[cel_index];

        if (!cel->linked)
        {
            continue;
        }

        for (int source_index = 0; source_index < ase->cel_count; ++source_index)
        {
            const plib_aseprite_cel_t *const source = &ase->cels[source_index];

            if (!source->linked && source->layer == cel->layer &&
                source->frame == loader->cel_info[cel_index].linked_frame)
            {
                cel->x = source->x;
                cel->y = source->y;
                cel->width = source->width;
                cel->height = source->height;
                cel->opacity = source->opacity;
                cel->pixels = source->pixels;
                break;
            }
        }
    }

    /* A file without cels has no array to sort. */
    if (ase->cel_count > 0)
    {
        qsort(ase->cels, (size_t)ase->cel_count, sizeof(plib_aseprite_cel_t), compare_cels);
    }

    for (int cel_index = 0; cel_index < ase->cel_count; ++cel_index)
    {
        plib_aseprite_frame_t *const frame = &ase->frames[ase->cels[cel_index].frame];

        if (frame->cel_count == 0)
        {
            frame->first_cel = cel_index;
        }

        frame->cel_count += 1;
    }
}

/** @brief Sorts the loader's messages into result codes. */
static plib_result_t get_load_result(const char *const error)
{
    if (error == NULL)
    {
        return PLIB_OK;
    }

    if (strcmp(error, "out of memory") == 0)
    {
        return PLIB_ERROR_OUT_OF_MEMORY;
    }

    if (strstr(error, "too large") != NULL)
    {
        return PLIB_ERROR_CAPACITY;
    }

    return (strncmp(error, "unsupported", 11) == 0) ? PLIB_ERROR_UNSUPPORTED : PLIB_ERROR_CORRUPT_DATA;
}

plib_result_t plib_aseprite_load_with_core(plib_aseprite_t *const ase, const plib_core_api_t *const core, const void *const data, const size_t size, const char **const out_error)
{
    memset(ase, 0, sizeof(*ase));

    ase->core = core;

    loader_t loader;
    memset(&loader, 0, sizeof(loader));

    loader.ase = ase;

    for (int level = 0; level < ASE_MAX_LEVELS; ++level)
    {
        loader.last_at_level[level] = -1;
    }

    reader_t reader;
    reader.data = (const unsigned char *)data;
    reader.size = size;
    reader.pos = 0;
    reader.ok = data != NULL;

    read_u32(&reader); /* file size; trust the buffer instead */

    const unsigned int magic = read_u16(&reader);
    const int frame_count = (int)read_u16(&reader);
    ase->width = (int)read_u16(&reader);
    ase->height = (int)read_u16(&reader);
    ase->color_depth = (int)read_u16(&reader);
    const unsigned int flags = read_u32(&reader);
    const int default_speed = (int)read_u16(&reader);

    read_skip(&reader, 8);

    ase->transparent_index = (int)read_u8(&reader);

    read_skip(&reader, 3);

    const int color_count = (int)read_u16(&reader);
    (void)color_count;

    if (!reader.ok || size < ASE_HEADER_SIZE)
    {
        loader.error = "file too small";
    }
    else if (magic != ASE_HEADER_MAGIC)
    {
        loader.error = "not an Aseprite file";
    }
    else if (ase->color_depth != 32 && ase->color_depth != 16 && ase->color_depth != 8)
    {
        loader.error = "unsupported color depth";
    }
    else if (frame_count <= 0 || ase->width <= 0 || ase->height <= 0)
    {
        loader.error = "empty sprite";
    }
    else if ((unsigned long long)ase->width * (unsigned long long)ase->height > PLIB_ASEPRITE_MAX_BYTES / ASE_RGBA_BYTES)
    {
        loader.error = "canvas is too large";
    }

    if (loader.error == NULL)
    {
        loader.bytes_per_pixel = ase->color_depth / 8;
        loader.layer_opacity_valid = (flags & 1u) != 0;
        ase->frames = (plib_aseprite_frame_t *)ase_allocate_cleared(ase, (size_t)frame_count * sizeof(plib_aseprite_frame_t));

        if (ase->frames == NULL)
        {
            loader.error = "out of memory";
        }

        ase->frame_count = frame_count;
        reader.pos = ASE_HEADER_SIZE;
    }

    for (int frame = 0; frame < ase->frame_count && loader.error == NULL; ++frame)
    {
        const size_t frame_start = reader.pos;
        const size_t frame_size = read_u32(&reader);
        const unsigned int frame_magic = read_u16(&reader);
        const unsigned int old_chunks = read_u16(&reader);
        const int duration = (int)read_u16(&reader);

        read_skip(&reader, 2);

        const unsigned int new_chunks = read_u32(&reader);

        if (!reader.ok || frame_magic != ASE_FRAME_MAGIC || frame_size < 16 ||
            frame_size > size - frame_start)
        {
            loader.error = "corrupt frame header";
            break;
        }

        const size_t frame_end = frame_start + frame_size;
        ase->frames[frame].duration_ms = duration > 0 ? duration : default_speed;

        if (ase->frames[frame].duration_ms <= 0)
        {
            ase->frames[frame].duration_ms = 100;
        }

        const unsigned int chunk_count = new_chunks != 0 ? new_chunks : (old_chunks == 0xFFFFu ? 0 : old_chunks);

        for (unsigned int chunk_index = 0; chunk_index < chunk_count && loader.error == NULL; ++chunk_index)
        {
            const size_t chunk_start = reader.pos;
            const size_t chunk_size = read_u32(&reader);
            const unsigned int chunk_type = read_u16(&reader);

            if (!reader.ok || chunk_size < 6 || chunk_size > frame_end - chunk_start)
            {
                loader.error = "corrupt chunk header";
                break;
            }

            const size_t chunk_end = chunk_start + chunk_size;
            reader_t chunk = reader;
            chunk.size = chunk_end; /* a chunk can never read past its end */

            switch (chunk_type)
            {
            case CHUNK_OLD_PALETTE_256:
                parse_old_palette(&loader, &chunk, false);
                break;

            case CHUNK_OLD_PALETTE_64:
                parse_old_palette(&loader, &chunk, true);
                break;

            case CHUNK_PALETTE:
                parse_palette(&loader, &chunk);
                break;

            case CHUNK_LAYER:
                parse_layer(&loader, &chunk);
                break;

            case CHUNK_CEL:
                parse_cel(&loader, &chunk, chunk_end, frame);
                break;

            case CHUNK_TAGS:
                parse_tags(&loader, &chunk);
                break;

            case CHUNK_SLICE:
                parse_slice(&loader, &chunk);
                break;

            case CHUNK_TILESET:
                parse_tileset(&loader, &chunk, chunk_end);
                break;

            default:
                break; /* color profile, user data, masks... not needed */
            }

            if (!chunk.ok && loader.error == NULL)
            {
                loader.error = "truncated chunk";
            }

            reader.pos = chunk_end;
        }

        reader.pos = frame_end;
    }

    if (loader.error == NULL)
    {
        finish_load(&loader);
    }

    core->release(loader.cel_info);

    if (loader.error != NULL)
    {
        plib_aseprite_unload(ase);
    }

    if (out_error != NULL)
    {
        *out_error = loader.error;
    }

    return get_load_result(loader.error);
}

bool plib_aseprite_load_from_memory(plib_aseprite_t *const ase, const void *const data, const size_t size)
{
    const char *error = NULL;

    if (plib_aseprite_load_with_core(ase, plib_core_get_api(), data, size, &error) != PLIB_OK)
    {
        TraceLog(LOG_WARNING, "ASEPRITE: Failed to load: %s", error);
        return false;
    }

    return true;
}

bool plib_aseprite_load(plib_aseprite_t *const ase, const char *const path)
{
    int size = 0;
    unsigned char *const data = LoadFileData(path, &size);

    if (data == NULL)
    {
        memset(ase, 0, sizeof(*ase));
        TraceLog(LOG_WARNING, "ASEPRITE: [%s] Could not read file", path);
        return false;
    }

    const bool ok = plib_aseprite_load_from_memory(ase, data, (size_t)size);

    UnloadFileData(data);

    if (ok)
    {
        TraceLog(LOG_INFO, "ASEPRITE: [%s] Loaded %dx%d, %d frames, %d layers, %d tags", path, ase->width, ase->height, ase->frame_count, ase->layer_count, ase->tag_count);
    }
    else
    {
        TraceLog(LOG_WARNING, "ASEPRITE: [%s] Not loaded", path);
    }

    return ok;
}

void plib_aseprite_unload(plib_aseprite_t *const ase)
{
    /* A zeroed document owns nothing. */
    if (ase == NULL || ase->core == NULL)
    {
        return;
    }

    const plib_core_api_t *const core = ase->core;

    for (int cel_index = 0; cel_index < ase->cel_count; ++cel_index)
    {
        if (!ase->cels[cel_index].linked)
        {
            core->release(ase->cels[cel_index].pixels);
        }
    }

    for (int slice_index = 0; slice_index < ase->slice_count; ++slice_index)
    {
        core->release(ase->slices[slice_index].keys);
    }

    for (int tileset_index = 0; tileset_index < ase->tileset_count; ++tileset_index)
    {
        core->release(ase->tilesets[tileset_index].pixels);
    }

    core->release(ase->frames);
    core->release(ase->layers);
    core->release(ase->cels);
    core->release(ase->tags);
    core->release(ase->slices);
    core->release(ase->tilesets);
    core->release(ase->palette);
    memset(ase, 0, sizeof(*ase));
}

/* ======================================================================== */
/* Queries                                                                   */
/* ======================================================================== */

int plib_aseprite_find_tag(const plib_aseprite_t *const ase, const char *const name)
{
    for (int index = 0; index < ase->tag_count; ++index)
    {
        if (strcmp(ase->tags[index].name, name) == 0)
        {
            return index;
        }
    }

    return PLIB_ASEPRITE_NO_TAG;
}

int plib_aseprite_find_layer(const plib_aseprite_t *const ase, const char *const name)
{
    for (int index = 0; index < ase->layer_count; ++index)
    {
        if (strcmp(ase->layers[index].name, name) == 0)
        {
            return index;
        }
    }

    return -1;
}

int plib_aseprite_find_slice(const plib_aseprite_t *const ase, const char *const name)
{
    for (int index = 0; index < ase->slice_count; ++index)
    {
        if (strcmp(ase->slices[index].name, name) == 0)
        {
            return index;
        }
    }

    return -1;
}

const plib_aseprite_slice_key_t *plib_aseprite_slice_at(const plib_aseprite_t *const ase,
                                                    const int slice, const int frame)
{
    if (slice < 0 || slice >= ase->slice_count)
    {
        return NULL;
    }

    const plib_aseprite_slice_t *const slice_info = &ase->slices[slice];
    const plib_aseprite_slice_key_t *found = NULL;

    for (int key_index = 0; key_index < slice_info->key_count; ++key_index)
    {
        if (slice_info->keys[key_index].frame <= frame && (found == NULL || slice_info->keys[key_index].frame >= found->frame))
        {
            found = &slice_info->keys[key_index];
        }
    }

    /* A key with zero size marks the slice as gone from that frame on. */
    if (found != NULL && (found->bounds.width <= 0.0f || found->bounds.height <= 0.0f))
    {
        return NULL;
    }

    return found;
}

bool plib_aseprite_layer_shown(const plib_aseprite_t *const ase, int layer)
{
    if (layer < 0 || layer >= ase->layer_count || ase->layers[layer].reference)
    {
        return false;
    }

    int guard = 0;

    while (layer >= 0 && guard++ < ASE_MAX_LEVELS)
    {
        if (!ase->layers[layer].visible)
        {
            return false;
        }

        layer = ase->layers[layer].parent;
    }

    return true;
}

/* ======================================================================== */
/* Compositing                                                               */
/* ======================================================================== */

static int mul_un8(const int left, const int right)
{
    const int product = left * right + 0x80;
    return ((product >> 8) + product) >> 8;
}

/** @brief Aseprite's normal blend, straight (non-premultiplied) alpha. */
static void blend_normal(unsigned char *const destination, const unsigned char *const source,
                         const int opacity)
{
    const int source_alpha = mul_un8(source[3], opacity);

    if (source_alpha == 0)
    {
        return;
    }

    const int destination_alpha = destination[3];

    if (destination_alpha == 0)
    {
        destination[0] = source[0];
        destination[1] = source[1];
        destination[2] = source[2];
        destination[3] = (unsigned char)source_alpha;
        return;
    }

    const int out_alpha = source_alpha + destination_alpha - mul_un8(source_alpha, destination_alpha);

    for (int channel = 0; channel < 3; ++channel)
    {
        destination[channel] = (unsigned char)(destination[channel] + (source[channel] - destination[channel]) * source_alpha / out_alpha);
    }

    destination[3] = (unsigned char)out_alpha;
}

void plib_aseprite_render_frame(const plib_aseprite_t *const ase, const int frame,
                              unsigned char *const rgba, const int stride)
{
    if (frame < 0 || frame >= ase->frame_count || rgba == NULL)
    {
        return;
    }

    const plib_aseprite_frame_t *const frame_info = &ase->frames[frame];

    for (int cel_offset = 0; cel_offset < frame_info->cel_count; ++cel_offset)
    {
        const plib_aseprite_cel_t *const cel = &ase->cels[frame_info->first_cel + cel_offset];
        const plib_aseprite_layer_t *const layer = &ase->layers[cel->layer];

        if (cel->pixels == NULL || layer->type == PLIB_ASEPRITE_LAYER_GROUP ||
            !plib_aseprite_layer_shown(ase, cel->layer))
        {
            continue;
        }

        const int opacity = mul_un8(cel->opacity, layer->opacity);

        if (opacity == 0)
        {
            continue;
        }

        const int first_x = cel->x < 0 ? -cel->x : 0;
        const int first_y = cel->y < 0 ? -cel->y : 0;
        const int end_x = cel->x + cel->width > ase->width ? ase->width - cel->x : cel->width;
        const int end_y = cel->y + cel->height > ase->height ? ase->height - cel->y : cel->height;

        for (int y = first_y; y < end_y; ++y)
        {
            const unsigned char *source = cel->pixels + ((size_t)y * cel->width + first_x) * 4;
            unsigned char *destination = rgba + (size_t)(cel->y + y) * stride + (size_t)(cel->x + first_x) * 4;

            for (int x = first_x; x < end_x; ++x, source += 4, destination += 4)
            {
                blend_normal(destination, source, opacity);
            }
        }
    }
}

Image plib_aseprite_frame_image(const plib_aseprite_t *const ase, const int frame)
{
    Image image;
    memset(&image, 0, sizeof(image));

    if (frame < 0 || frame >= ase->frame_count)
    {
        return image;
    }

    image.data = RL_CALLOC((size_t)ase->width * ase->height, 4);

    if (image.data == NULL)
    {
        return image;
    }

    image.width = ase->width;
    image.height = ase->height;
    image.mipmaps = 1;
    image.format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;

    plib_aseprite_render_frame(ase, frame, (unsigned char *)image.data, ase->width * 4);
    return image;
}

/* ======================================================================== */
/* Sprite atlas                                                              */
/* ======================================================================== */

/** @brief How the frames are spread over atlas pages. */
typedef struct atlas_layout_s
{
    int columns;
    int rows; /**< per page */
    int page_count;
} atlas_layout_t;

static int divide_up(const int value, const int divisor)
{
    return (value + divisor - 1) / divisor;
}

static int clamp_int(const int value, const int low, const int high)
{
    return value < low ? low : (value > high ? high : value);
}

/** @brief How many cells fit along one side of a page?  A huge frame gets a page to itself. */
static int cells_per_page(const int frame_size)
{
    return clamp_int(ASE_ATLAS_PAGE_SIZE / (frame_size + ASE_ATLAS_PADDING * 2), 1, ASE_ATLAS_PAGE_SIZE);
}

/** @brief A square-ish grid, made wider when it would be too tall for one page. */
static atlas_layout_t pick_layout(const plib_aseprite_t *const ase)
{
    const int widest = cells_per_page(ase->width);
    const int tallest = cells_per_page(ase->height);
    const int square_columns = (int)ceil(sqrt((double)ase->frame_count));
    const int needed_columns = divide_up(ase->frame_count, tallest);
    atlas_layout_t layout;
    layout.columns = clamp_int(square_columns > needed_columns ? square_columns : needed_columns, 1, widest);
    layout.rows = clamp_int(divide_up(ase->frame_count, layout.columns), 1, tallest);
    layout.page_count = divide_up(ase->frame_count, layout.columns * layout.rows);
    return layout;
}

/** @brief Would every frame together stay within PLIB_ASEPRITE_MAX_BYTES? */
static bool atlas_fits(const plib_aseprite_t *const ase)
{
    const unsigned long long cell_width = (unsigned long long)ase->width + ASE_ATLAS_PADDING * 2;
    const unsigned long long cell_height = (unsigned long long)ase->height + ASE_ATLAS_PADDING * 2;
    return cell_width * cell_height * (unsigned long long)ase->frame_count <= PLIB_ASEPRITE_MAX_BYTES / ASE_RGBA_BYTES;
}

/** @brief Where the frame in grid position `cell` goes. */
static Rectangle atlas_rect(const plib_aseprite_t *const ase, const int columns, const int cell)
{
    const int cell_width = ase->width + ASE_ATLAS_PADDING * 2;
    const int cell_height = ase->height + ASE_ATLAS_PADDING * 2;
    return (Rectangle){ (float)((cell % columns) * cell_width + ASE_ATLAS_PADDING), (float)((cell / columns) * cell_height + ASE_ATLAS_PADDING), (float)ase->width, (float)ase->height };
}

/** @brief Renders `frame_count` frames into a new image, `columns` per row. */
static Image render_grid(const plib_aseprite_t *const ase, const int first_frame,
                         const int frame_count, const int columns)
{
    Image image;
    memset(&image, 0, sizeof(image));

    if (frame_count <= 0 || !atlas_fits(ase))
    {
        return image;
    }

    const int width = columns * (ase->width + ASE_ATLAS_PADDING * 2);
    const int height = divide_up(frame_count, columns) * (ase->height + ASE_ATLAS_PADDING * 2);
    image.data = RL_CALLOC((size_t)width * height, ASE_RGBA_BYTES);

    if (image.data == NULL)
    {
        return image;
    }

    image.width = width;
    image.height = height;
    image.mipmaps = 1;
    image.format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;

    for (int cell = 0; cell < frame_count; ++cell)
    {
        const Rectangle rect = atlas_rect(ase, columns, cell);
        unsigned char *const origin = (unsigned char *)image.data + ((size_t)rect.y * width + (size_t)rect.x) * ASE_RGBA_BYTES;

        plib_aseprite_render_frame(ase, first_frame + cell, origin, width * ASE_RGBA_BYTES);
    }

    return image;
}

Image plib_aseprite_atlas_image(const plib_aseprite_t *const ase, int columns)
{
    if (columns <= 0)
    {
        columns = pick_layout(ase).columns;
    }

    const int widest = cells_per_page(ase->width);
    columns = clamp_int(columns, 1, widest < ase->frame_count ? widest : ase->frame_count);
    return render_grid(ase, 0, ase->frame_count, columns);
}

int plib_aseprite_atlas_page_count(const plib_aseprite_t *const ase)
{
    return pick_layout(ase).page_count;
}

Image plib_aseprite_atlas_page_image(const plib_aseprite_t *const ase, const int page)
{
    const atlas_layout_t layout = pick_layout(ase);

    if (page < 0 || page >= layout.page_count)
    {
        return (Image){ 0 };
    }

    const int frames_per_page = layout.columns * layout.rows;
    const int first_frame = page * frames_per_page;
    const int frames_left = ase->frame_count - first_frame;
    return render_grid(ase, first_frame, frames_left < frames_per_page ? frames_left : frames_per_page, layout.columns);
}

bool plib_aseprite_sprite_from_doc(plib_aseprite_sprite_t *const sprite, plib_aseprite_t *const doc)
{
    memset(sprite, 0, sizeof(*sprite));

    sprite->doc = *doc;

    memset(doc, 0, sizeof(*doc));

    if (!atlas_fits(&sprite->doc) || sprite->doc.width + ASE_ATLAS_PADDING * 2 > ASE_MAX_TEXTURE_SIZE ||
        sprite->doc.height + ASE_ATLAS_PADDING * 2 > ASE_MAX_TEXTURE_SIZE)
    {
        TraceLog(LOG_WARNING, "ASEPRITE: %d frames of %dx%d are too large for textures", sprite->doc.frame_count, sprite->doc.width, sprite->doc.height);
        plib_aseprite_sprite_unload(sprite);
        return false;
    }

    const atlas_layout_t layout = pick_layout(&sprite->doc);
    sprite->columns = layout.columns;
    sprite->rows = layout.rows;
    sprite->pages = (Texture2D *)ase_allocate_cleared(&sprite->doc, (size_t)layout.page_count * sizeof(*sprite->pages));

    for (int page = 0; sprite->pages != NULL && page < layout.page_count; ++page)
    {
        Image image = plib_aseprite_atlas_page_image(&sprite->doc, page);

        if (image.data == NULL)
        {
            break;
        }

        sprite->pages[page] = LoadTextureFromImage(image);

        UnloadImage(image);

        if (sprite->pages[page].id == 0)
        {
            break;
        }

        sprite->page_count += 1;
    }

    if (sprite->page_count == 0 || sprite->page_count != layout.page_count)
    {
        TraceLog(LOG_WARNING, "ASEPRITE: Could not create the sprite's textures");
        plib_aseprite_sprite_unload(sprite);
        return false;
    }

    return true;
}

bool plib_aseprite_sprite_load(plib_aseprite_sprite_t *const sprite, const char *const path)
{
    plib_aseprite_t doc;

    if (!plib_aseprite_load(&doc, path))
    {
        memset(sprite, 0, sizeof(*sprite));
        return false;
    }

    return plib_aseprite_sprite_from_doc(sprite, &doc);
}

void plib_aseprite_sprite_unload(plib_aseprite_sprite_t *const sprite)
{
    for (int page = 0; page < sprite->page_count; ++page)
    {
        UnloadTexture(sprite->pages[page]);
    }

    if (sprite->pages != NULL)
    {
        sprite->doc.core->release(sprite->pages);
    }

    plib_aseprite_unload(&sprite->doc);
    memset(sprite, 0, sizeof(*sprite));
}

/** @brief `frame`, or 0 when the sprite has no such frame. */
static int valid_frame(const plib_aseprite_sprite_t *const sprite, const int frame)
{
    return frame < 0 || frame >= sprite->doc.frame_count ? 0 : frame;
}

Texture2D plib_aseprite_sprite_frame_texture(const plib_aseprite_sprite_t *const sprite, const int frame)
{
    if (sprite->page_count <= 0)
    {
        return (Texture2D){ 0 };
    }

    return sprite->pages[valid_frame(sprite, frame) / (sprite->columns * sprite->rows)];
}

Rectangle plib_aseprite_sprite_frame_rect(const plib_aseprite_sprite_t *const sprite, const int frame)
{
    if (sprite->page_count <= 0)
    {
        return (Rectangle){ 0 };
    }

    return atlas_rect(&sprite->doc, sprite->columns, valid_frame(sprite, frame) % (sprite->columns * sprite->rows));
}

void plib_aseprite_sprite_draw(const plib_aseprite_sprite_t *const sprite, const int frame,
                             const Vector2 position, const Vector2 pivot, const float scale,
                             const bool flip_x, const Color tint)
{
    if (sprite->page_count <= 0)
    {
        return;
    }

    Rectangle source = plib_aseprite_sprite_frame_rect(sprite, frame);
    const float width = source.width;
    const float height = source.height;
    Vector2 origin = { pivot.x * scale, pivot.y * scale };

    if (flip_x)
    {
        source.width = -source.width;
        origin.x = (width - pivot.x) * scale;
    }

    const Rectangle dest = { position.x, position.y, width * scale, height * scale };

    DrawTexturePro(plib_aseprite_sprite_frame_texture(sprite, frame), source, dest, origin, 0.0f, tint);
}

/* ======================================================================== */
/* Animation player                                                          */
/* ======================================================================== */

static int frame_duration(const plib_aseprite_t *const ase, const int frame)
{
    if (frame < 0 || frame >= ase->frame_count)
    {
        return 100;
    }

    const int duration = ase->frames[frame].duration_ms;
    return duration > 0 ? duration : 1;
}

void plib_aseprite_anim_play(plib_aseprite_anim_t *const anim, const plib_aseprite_t *const ase,
                           const int tag)
{
    memset(anim, 0, sizeof(*anim));

    anim->speed = 1.0f;

    if (tag >= 0 && tag < ase->tag_count)
    {
        const plib_aseprite_tag_t *const tag_info = &ase->tags[tag];
        anim->tag = tag;
        anim->from = tag_info->from;
        anim->to = tag_info->to;
        anim->direction = tag_info->direction;
        anim->repeat = tag_info->repeat;
    }
    else
    {
        anim->tag = PLIB_ASEPRITE_NO_TAG;
        anim->from = 0;
        anim->to = ase->frame_count > 0 ? ase->frame_count - 1 : 0;
        anim->direction = PLIB_ASEPRITE_FORWARD;
        anim->repeat = 0;
    }

    const bool backwards = anim->direction == PLIB_ASEPRITE_REVERSE || anim->direction == PLIB_ASEPRITE_PING_PONG_REVERSE;
    anim->step = backwards ? -1 : 1;
    anim->frame = backwards ? anim->to : anim->from;
}

bool plib_aseprite_anim_set(plib_aseprite_anim_t *const anim, const plib_aseprite_t *const ase,
                          const int tag)
{
    const int wanted = (tag >= 0 && tag < ase->tag_count) ? tag : PLIB_ASEPRITE_NO_TAG;

    /* play always leaves step at +-1, so 0 means a never-played (zeroed) anim. */
    if (anim->step != 0 && anim->tag == wanted)
    {
        return false;
    }

    plib_aseprite_anim_play(anim, ase, tag);
    return true;
}

/**
 * @brief Moves to the next frame.
 * @param anim Player to advance.
 * @return false when a finite animation ends.
 */
static bool anim_advance(plib_aseprite_anim_t *const anim)
{
    const bool ping_pong = anim->direction == PLIB_ASEPRITE_PING_PONG || anim->direction == PLIB_ASEPRITE_PING_PONG_REVERSE;
    int next = anim->frame + anim->step;

    if (next >= anim->from && next <= anim->to)
    {
        anim->frame = next;
        return true;
    }

    anim->pass += 1;
    anim->looped = true;

    if (anim->repeat > 0 && anim->pass >= anim->repeat)
    {
        return false;
    }

    if (anim->from == anim->to)
    {
        return true;
    }

    if (ping_pong)
    {
        anim->step = -anim->step;
        next = anim->frame + anim->step;
    }
    else
    {
        next = anim->step > 0 ? anim->from : anim->to;
    }

    anim->frame = next;
    return true;
}

void plib_aseprite_anim_update(plib_aseprite_anim_t *const anim, const plib_aseprite_t *const ase,
                             const float delta_seconds)
{
    anim->looped = false;

    if (anim->finished || ase->frame_count <= 0 || delta_seconds <= 0.0f || anim->speed <= 0.0f)
    {
        return;
    }

    anim->elapsed_ms += delta_seconds * 1000.0f * anim->speed;
    int duration = frame_duration(ase, anim->frame);

    while (anim->elapsed_ms >= (float)duration)
    {
        anim->elapsed_ms -= (float)duration;

        if (!anim_advance(anim))
        {
            anim->finished = true;
            anim->elapsed_ms = 0.0f;
            return;
        }

        duration = frame_duration(ase, anim->frame);
    }
}

float plib_aseprite_anim_progress(const plib_aseprite_anim_t *const anim,
                                const plib_aseprite_t *const ase)
{
    if (anim->finished)
    {
        return 1.0f;
    }

    float total_ms = 0.0f;
    float elapsed_ms = anim->elapsed_ms;

    for (int frame = anim->from; frame <= anim->to; ++frame)
    {
        const float duration = (float)frame_duration(ase, frame);
        total_ms += duration;
        const bool behind = anim->step > 0 ? frame < anim->frame : frame > anim->frame;

        if (behind)
        {
            elapsed_ms += duration;
        }
    }

    if (total_ms <= 0.0f)
    {
        return 0.0f;
    }

    const float progress = elapsed_ms / total_ms;
    return progress < 1.0f ? progress : 1.0f;
}
