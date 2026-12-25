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

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define ASE_HEADER_MAGIC 0xA5E0u
#define ASE_FRAME_MAGIC 0xF1FAu
#define ASE_HEADER_SIZE 128u
#define ASE_MAX_LEVELS 64
#define ASE_MAX_ATLAS_WIDTH 8192
#define ASE_ATLAS_PADDING 1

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
/* Inflate (RFC 1950 / 1951), after Mark Adler's puff.c                      */
/* ======================================================================== */

typedef struct inflate_s
{
    const unsigned char *in;
    size_t in_size;
    size_t in_pos;
    unsigned int bit_buf;
    int bit_count;
    unsigned char *out;
    size_t out_size;
    size_t out_pos;
    bool error;
} inflate_t;

typedef struct huffman_s
{
    short count[16];
    short symbol[288];
} huffman_t;

static int inflate_bits(inflate_t *const s, const int need)
{
    unsigned int value = s->bit_buf;
    while (s->bit_count < need)
    {
        if (s->in_pos >= s->in_size)
        {
            s->error = true;
            return 0;
        }
        value |= (unsigned int)s->in[s->in_pos++] << s->bit_count;
        s->bit_count += 8;
    }
    s->bit_buf = value >> need;
    s->bit_count -= need;
    return (int)(value & ((1u << need) - 1u));
}

static void inflate_put(inflate_t *const s, const unsigned char byte)
{
    if (s->out_pos >= s->out_size)
    {
        s->error = true;
        return;
    }
    s->out[s->out_pos++] = byte;
}

static void inflate_stored(inflate_t *const s)
{
    s->bit_buf = 0;
    s->bit_count = 0;
    if (s->in_pos + 4 > s->in_size)
    {
        s->error = true;
        return;
    }
    const unsigned int length = s->in[s->in_pos] | ((unsigned int)s->in[s->in_pos + 1] << 8);
    const unsigned int inverse =
        s->in[s->in_pos + 2] | ((unsigned int)s->in[s->in_pos + 3] << 8);
    s->in_pos += 4;
    if (length != (~inverse & 0xFFFFu) || s->in_pos + length > s->in_size ||
        s->out_pos + length > s->out_size)
    {
        s->error = true;
        return;
    }
    memcpy(s->out + s->out_pos, s->in + s->in_pos, length);
    s->in_pos += length;
    s->out_pos += length;
}

static int huffman_decode(inflate_t *const s, const huffman_t *const h)
{
    int code = 0;
    int first = 0;
    int index = 0;
    for (int length = 1; length < 16; ++length)
    {
        code |= inflate_bits(s, 1);
        if (s->error)
        {
            return -1;
        }
        const int count = h->count[length];
        if (code - count < first)
        {
            return h->symbol[index + (code - first)];
        }
        index += count;
        first += count;
        first <<= 1;
        code <<= 1;
    }
    s->error = true;
    return -1;
}

/**
 * @brief Builds a decoding table from code lengths.
 * @param[out] h Receives the table.
 * @param lengths Code length of each symbol.
 * @param n Number of symbols.
 * @return 0 for a complete code, > 0 incomplete, < 0 over-subscribed.
 */
static int huffman_build(huffman_t *const h, const short *const lengths, const int n)
{
    short offsets[16];
    memset(h->count, 0, sizeof(h->count));
    for (int symbol = 0; symbol < n; ++symbol)
    {
        h->count[lengths[symbol]]++;
    }
    if (h->count[0] == n)
    {
        return 0;
    }
    int left = 1;
    for (int length = 1; length < 16; ++length)
    {
        left <<= 1;
        left -= h->count[length];
        if (left < 0)
        {
            return left;
        }
    }
    offsets[1] = 0;
    for (int length = 1; length < 15; ++length)
    {
        offsets[length + 1] = (short)(offsets[length] + h->count[length]);
    }
    for (int symbol = 0; symbol < n; ++symbol)
    {
        if (lengths[symbol] != 0)
        {
            h->symbol[offsets[lengths[symbol]]++] = (short)symbol;
        }
    }
    return left;
}

static void inflate_codes(inflate_t *const s, const huffman_t *const lencode,
                          const huffman_t *const distcode)
{
    static const short length_base[29] =
    {
        3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
        35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258
    };
    static const short length_extra[29] =
    {
        0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
        3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0
    };
    static const short dist_base[30] =
    {
        1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
        257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577
    };
    static const short dist_extra[30] =
    {
        0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
        7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13
    };

    for (;;)
    {
        int symbol = huffman_decode(s, lencode);
        if (s->error)
        {
            return;
        }
        if (symbol < 256)
        {
            inflate_put(s, (unsigned char)symbol);
            if (s->error)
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
            s->error = true;
            return;
        }
        const int length = length_base[symbol] + inflate_bits(s, length_extra[symbol]);
        symbol = huffman_decode(s, distcode);
        if (s->error || symbol < 0 || symbol >= 30)
        {
            s->error = true;
            return;
        }
        const size_t distance = (size_t)(dist_base[symbol] + inflate_bits(s, dist_extra[symbol]));
        if (s->error || distance > s->out_pos || s->out_pos + (size_t)length > s->out_size)
        {
            s->error = true;
            return;
        }
        for (int i = 0; i < length; ++i)
        {
            s->out[s->out_pos] = s->out[s->out_pos - distance];
            s->out_pos += 1;
        }
    }
}

static void inflate_fixed(inflate_t *const s)
{
    static huffman_t lencode;
    static huffman_t distcode;
    static bool built = false;
    if (!built)
    {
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
        huffman_build(&lencode, lengths, 288);
        for (symbol = 0; symbol < 30; ++symbol)
        {
            lengths[symbol] = 5;
        }
        huffman_build(&distcode, lengths, 30);
        built = true;
    }
    inflate_codes(s, &lencode, &distcode);
}

static void inflate_dynamic(inflate_t *const s)
{
    static const short order[19] =
    {
        16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15
    };
    short lengths[320];
    huffman_t lencode;
    huffman_t distcode;

    const int nlen = inflate_bits(s, 5) + 257;
    const int ndist = inflate_bits(s, 5) + 1;
    const int ncode = inflate_bits(s, 4) + 4;
    if (s->error || nlen > 286 || ndist > 30)
    {
        s->error = true;
        return;
    }
    int index = 0;
    for (; index < ncode; ++index)
    {
        lengths[order[index]] = (short)inflate_bits(s, 3);
    }
    for (; index < 19; ++index)
    {
        lengths[order[index]] = 0;
    }
    if (s->error || huffman_build(&lencode, lengths, 19) != 0)
    {
        s->error = true;
        return;
    }

    index = 0;
    while (index < nlen + ndist)
    {
        int symbol = huffman_decode(s, &lencode);
        if (s->error)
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
                s->error = true;
                return;
            }
            value = lengths[index - 1];
            repeat = 3 + inflate_bits(s, 2);
        }
        else if (symbol == 17)
        {
            repeat = 3 + inflate_bits(s, 3);
        }
        else
        {
            repeat = 11 + inflate_bits(s, 7);
        }
        if (s->error || index + repeat > nlen + ndist)
        {
            s->error = true;
            return;
        }
        while (repeat-- > 0)
        {
            lengths[index++] = value;
        }
    }
    if (lengths[256] == 0)
    {
        s->error = true;
        return;
    }
    int err = huffman_build(&lencode, lengths, nlen);
    if (err < 0 || (err > 0 && nlen - lencode.count[0] != 1))
    {
        s->error = true;
        return;
    }
    err = huffman_build(&distcode, lengths + nlen, ndist);
    if (err < 0 || (err > 0 && ndist - distcode.count[0] != 1))
    {
        s->error = true;
        return;
    }
    inflate_codes(s, &lencode, &distcode);
}

/** @brief Inflates a zlib stream into exactly out_size bytes. */
static bool zlib_inflate(const unsigned char *const in, const size_t in_size,
                         unsigned char *const out, const size_t out_size)
{
    if (in_size < 2 || (in[0] & 0x0F) != 8 || (in[1] & 0x20) != 0 ||
        ((unsigned int)in[0] * 256u + in[1]) % 31u != 0)
    {
        return false;
    }
    inflate_t s;
    memset(&s, 0, sizeof(s));
    s.in = in + 2;
    s.in_size = in_size - 2;
    s.out = out;
    s.out_size = out_size;

    int last;
    do
    {
        last = inflate_bits(&s, 1);
        const int type = inflate_bits(&s, 2);
        if (s.error)
        {
            return false;
        }
        switch (type)
        {
        case 0:
            inflate_stored(&s);
            break;
        case 1:
            inflate_fixed(&s);
            break;
        case 2:
            inflate_dynamic(&s);
            break;
        default:
            s.error = true;
            break;
        }
        if (s.error)
        {
            return false;
        }
    }
    while (!last);
    if (s.out_pos != out_size)
    {
        return false;
    }

    /* Damaged streams can still decode to the right length: check the
     * Adler-32 trailer when it is there (the leftover bits are padding). */
    if (s.in_size - s.in_pos >= 4)
    {
        const unsigned char *const trailer = s.in + s.in_pos;
        const unsigned int stored = ((unsigned int)trailer[0] << 24) |
                                    ((unsigned int)trailer[1] << 16) |
                                    ((unsigned int)trailer[2] << 8) | trailer[3];
        unsigned int a = 1;
        unsigned int b = 0;
        size_t i = 0;
        while (i < out_size)
        {
            /* 5552 bytes keep the sums below 2^32 between reductions. */
            const size_t block_end = out_size - i > 5552 ? i + 5552 : out_size;
            for (; i < block_end; ++i)
            {
                a += out[i];
                b += a;
            }
            a %= 65521u;
            b %= 65521u;
        }
        if (((b << 16) | a) != stored)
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

static bool reader_need(reader_t *const r, const size_t count)
{
    if (!r->ok || count > r->size || r->pos > r->size - count)
    {
        r->ok = false;
        return false;
    }
    return true;
}

static unsigned int read_u8(reader_t *const r)
{
    if (!reader_need(r, 1))
    {
        return 0;
    }
    return r->data[r->pos++];
}

static unsigned int read_u16(reader_t *const r)
{
    if (!reader_need(r, 2))
    {
        return 0;
    }
    const unsigned int value = r->data[r->pos] | ((unsigned int)r->data[r->pos + 1] << 8);
    r->pos += 2;
    return value;
}

static int read_s16(reader_t *const r)
{
    const unsigned int value = read_u16(r);
    return value >= 0x8000u ? (int)value - 0x10000 : (int)value;
}

static unsigned int read_u32(reader_t *const r)
{
    if (!reader_need(r, 4))
    {
        return 0;
    }
    const unsigned int value = r->data[r->pos] | ((unsigned int)r->data[r->pos + 1] << 8) |
                               ((unsigned int)r->data[r->pos + 2] << 16) |
                               ((unsigned int)r->data[r->pos + 3] << 24);
    r->pos += 4;
    return value;
}

static int read_s32(reader_t *const r)
{
    const unsigned int value = read_u32(r);
    return value >= 0x80000000u ? (int)(value - 0x80000000u) - 0x7FFFFFFF - 1 : (int)value;
}

static void read_skip(reader_t *const r, const size_t count)
{
    if (reader_need(r, count))
    {
        r->pos += count;
    }
}

/** @brief A WORD length followed by UTF-8 bytes; truncated to fit `out`. */
static void read_string(reader_t *const r, char *const out, const size_t out_size)
{
    const size_t length = read_u16(r);
    if (!reader_need(r, length))
    {
        out[0] = '\0';
        return;
    }
    const size_t kept = length < out_size - 1 ? length : out_size - 1;
    memcpy(out, r->data + r->pos, kept);
    out[kept] = '\0';
    r->pos += length;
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
    const char *error;
} loader_t;

static bool grow(void **const items, int *const capacity, const int needed,
                 const size_t item_size)
{
    if (needed <= *capacity)
    {
        return true;
    }
    int next = *capacity > 0 ? *capacity * 2 : 16;
    while (next < needed)
    {
        next *= 2;
    }
    void *const resized = realloc(*items, (size_t)next * item_size);
    if (resized == NULL)
    {
        return false;
    }
    memset((unsigned char *)resized + (size_t)*capacity * item_size, 0,
           (size_t)(next - *capacity) * item_size);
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
    Color *const resized = (Color *)realloc(ase->palette, (size_t)count * sizeof(Color));
    if (resized == NULL)
    {
        return false;
    }
    for (int i = ase->palette_count; i < count; ++i)
    {
        resized[i] = (Color)
        {
            0, 0, 0, 255
        }
        ;
    }
    ase->palette = resized;
    ase->palette_count = count;
    return true;
}

static void parse_old_palette(loader_t *const l, reader_t *const r, const bool six_bit)
{
    const int packets = (int)read_u16(r);
    int index = 0;
    for (int packet = 0; packet < packets && r->ok; ++packet)
    {
        index += (int)read_u8(r);
        int count = (int)read_u8(r);
        if (count == 0)
        {
            count = 256;
        }
        if (!set_palette_size(l->ase, index + count))
        {
            l->error = "out of memory";
            return;
        }
        for (int i = 0; i < count && r->ok; ++i, ++index)
        {
            unsigned int red = read_u8(r);
            unsigned int green = read_u8(r);
            unsigned int blue = read_u8(r);
            if (six_bit)
            {
                red = (red << 2) | (red >> 4);
                green = (green << 2) | (green >> 4);
                blue = (blue << 2) | (blue >> 4);
            }
            l->ase->palette[index] = (Color)
            {
                (unsigned char)red, (unsigned char)green, (unsigned char)blue, 255
            }
            ;
        }
    }
}

static void parse_palette(loader_t *const l, reader_t *const r)
{
    const int size = (int)read_u32(r);
    const int first = (int)read_u32(r);
    const int last = (int)read_u32(r);
    read_skip(r, 8);
    if (!r->ok || size < 0 || size > 65536 || first < 0 || last < first || last >= size)
    {
        if (r->ok)
        {
            l->error = "bad palette chunk";
        }
        return;
    }
    if (!set_palette_size(l->ase, size))
    {
        l->error = "out of memory";
        return;
    }
    for (int index = first; index <= last && r->ok; ++index)
    {
        const unsigned int flags = read_u16(r);
        const unsigned char red = (unsigned char)read_u8(r);
        const unsigned char green = (unsigned char)read_u8(r);
        const unsigned char blue = (unsigned char)read_u8(r);
        const unsigned char alpha = (unsigned char)read_u8(r);
        if (flags & 1u)
        {
            read_skip(r, read_u16(r));
        }
        l->ase->palette[index] = (Color)
        {
            red, green, blue, alpha
        }
        ;
    }
}

static void parse_layer(loader_t *const l, reader_t *const r)
{
    plib_aseprite_t *const ase = l->ase;
    if (!grow((void **)&ase->layers, &l->layer_capacity, ase->layer_count + 1,
              sizeof(plib_aseprite_layer_t)))
    {
        l->error = "out of memory";
        return;
    }
    plib_aseprite_layer_t *const layer = &ase->layers[ase->layer_count];
    const unsigned int flags = read_u16(r);
    const unsigned int type = read_u16(r);
    const int child_level = (int)read_u16(r);
    read_skip(r, 4); /* default width / height, ignored */
    layer->blend_mode = (int)read_u16(r);
    const unsigned int opacity = read_u8(r);
    read_skip(r, 3);
    read_string(r, layer->name, sizeof(layer->name));
    layer->tileset = -1;
    if (type == PLIB_ASEPRITE_LAYER_TILEMAP)
    {
        layer->tileset = (int)read_u32(r);
    }
    if (!r->ok)
    {
        return;
    }

    layer->type = type <= 2 ? (plib_aseprite_layer_type_t)type : PLIB_ASEPRITE_LAYER_IMAGE;
    layer->child_level = child_level;
    layer->opacity = l->layer_opacity_valid ? (int)opacity : 255;
    layer->visible = (flags & LAYER_FLAG_VISIBLE) != 0;
    layer->background = (flags & LAYER_FLAG_BACKGROUND) != 0;
    layer->reference = (flags & LAYER_FLAG_REFERENCE) != 0;
    layer->parent = -1;
    if (child_level > 0 && child_level < ASE_MAX_LEVELS)
    {
        layer->parent = l->last_at_level[child_level - 1];
    }
    if (child_level < ASE_MAX_LEVELS)
    {
        l->last_at_level[child_level] = ase->layer_count;
    }
    ase->layer_count += 1;
}

static void parse_cel(loader_t *const l, reader_t *const r, const size_t chunk_end,
                      const int frame)
{
    plib_aseprite_t *const ase = l->ase;
    const int layer = (int)read_u16(r);
    const int x = read_s16(r);
    const int y = read_s16(r);
    const int opacity = (int)read_u8(r);
    const unsigned int type = read_u16(r);
    const int z_index = read_s16(r);
    read_skip(r, 5);
    if (!r->ok)
    {
        return;
    }
    if (layer >= ase->layer_count)
    {
        l->error = "cel references a missing layer";
        return;
    }
    if (type > CEL_TILEMAP)
    {
        return; /* unknown cel type: ignore, as Aseprite would */
    }

    const int old_capacity = l->cel_capacity;
    if (!grow((void **)&ase->cels, &l->cel_capacity, ase->cel_count + 1,
              sizeof(plib_aseprite_cel_t)))
    {
        l->error = "out of memory";
        return;
    }
    int info_capacity = old_capacity;
    if (!grow((void **)&l->cel_info, &info_capacity, l->cel_capacity, sizeof(cel_load_t)))
    {
        l->error = "out of memory";
        return;
    }

    plib_aseprite_cel_t *const cel = &ase->cels[ase->cel_count];
    cel_load_t *const info = &l->cel_info[ase->cel_count];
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
        info->linked_frame = (int)read_u16(r);
        if (r->ok)
        {
            ase->cel_count += 1;
        }
        return;
    }

    const int width = (int)read_u16(r);
    const int height = (int)read_u16(r);
    int bytes_per_pixel = l->bytes_per_pixel;
    if (type == CEL_TILEMAP)
    {
        const unsigned int bits_per_tile = read_u16(r);
        info->tile_id_mask = read_u32(r);
        info->x_flip_mask = read_u32(r);
        info->y_flip_mask = read_u32(r);
        info->diagonal_flip_mask = read_u32(r);
        read_skip(r, 10);
        if (bits_per_tile != 32)
        {
            l->error = "unsupported tilemap bits per tile";
            return;
        }
        info->tilemap = true;
        bytes_per_pixel = 4;
    }
    if (!r->ok)
    {
        return;
    }
    if (width == 0 || height == 0)
    {
        return; /* empty cel */
    }

    const size_t byte_count = (size_t)width * (size_t)height * (size_t)bytes_per_pixel;
    unsigned char *const bytes = (unsigned char *)malloc(byte_count);
    if (bytes == NULL)
    {
        l->error = "out of memory";
        return;
    }
    const size_t available = chunk_end > r->pos ? chunk_end - r->pos : 0;
    bool decoded;
    if (type == CEL_RAW)
    {
        decoded = available >= byte_count;
        if (decoded)
        {
            memcpy(bytes, r->data + r->pos, byte_count);
        }
    }
    else
    {
        decoded = zlib_inflate(r->data + r->pos, available, bytes, byte_count);
    }
    if (!decoded)
    {
        free(bytes);
        l->error = "corrupt cel image data";
        return;
    }
    cel->width = width;
    cel->height = height;
    cel->pixels = bytes;
    ase->cel_count += 1;
}

static void parse_tags(loader_t *const l, reader_t *const r)
{
    plib_aseprite_t *const ase = l->ase;
    const int count = (int)read_u16(r);
    read_skip(r, 8);
    if (!r->ok || count == 0)
    {
        return;
    }
    plib_aseprite_tag_t *const tags = (plib_aseprite_tag_t *)realloc(
        ase->tags, (size_t)(ase->tag_count + count) * sizeof(plib_aseprite_tag_t));
    if (tags == NULL)
    {
        l->error = "out of memory";
        return;
    }
    ase->tags = tags;
    for (int i = 0; i < count && r->ok; ++i)
    {
        plib_aseprite_tag_t *const tag = &ase->tags[ase->tag_count];
        memset(tag, 0, sizeof(*tag));
        tag->from = (int)read_u16(r);
        tag->to = (int)read_u16(r);
        const unsigned int direction = read_u8(r);
        tag->repeat = (int)read_u16(r);
        read_skip(r, 6);
        tag->color.r = (unsigned char)read_u8(r);
        tag->color.g = (unsigned char)read_u8(r);
        tag->color.b = (unsigned char)read_u8(r);
        tag->color.a = 255;
        read_skip(r, 1);
        read_string(r, tag->name, sizeof(tag->name));
        tag->direction = direction <= 3 ? (plib_aseprite_direction_t)direction : PLIB_ASEPRITE_FORWARD;
        if (!r->ok)
        {
            break;
        }
        if (tag->from > tag->to || tag->to >= ase->frame_count)
        {
            l->error = "tag frame range out of bounds";
            return;
        }
        ase->tag_count += 1;
    }
}

static void parse_slice(loader_t *const l, reader_t *const r)
{
    plib_aseprite_t *const ase = l->ase;
    const int key_count = (int)read_u32(r);
    const unsigned int flags = read_u32(r);
    read_skip(r, 4);
    plib_aseprite_slice_t slice;
    memset(&slice, 0, sizeof(slice));
    read_string(r, slice.name, sizeof(slice.name));
    if (!r->ok || key_count <= 0 || key_count > 65536)
    {
        return;
    }
    slice.has_center = (flags & 1u) != 0;
    slice.has_pivot = (flags & 2u) != 0;
    slice.keys = (plib_aseprite_slice_key_t *)calloc((size_t)key_count, sizeof(*slice.keys));
    plib_aseprite_slice_t *const slices = (plib_aseprite_slice_t *)realloc(
        ase->slices, (size_t)(ase->slice_count + 1) * sizeof(plib_aseprite_slice_t));
    if (slice.keys == NULL || slices == NULL)
    {
        free(slice.keys);
        if (slices != NULL)
        {
            ase->slices = slices;
        }
        l->error = "out of memory";
        return;
    }
    ase->slices = slices;
    for (int i = 0; i < key_count && r->ok; ++i)
    {
        plib_aseprite_slice_key_t *const key = &slice.keys[i];
        key->frame = (int)read_u32(r);
        key->bounds.x = (float)read_s32(r);
        key->bounds.y = (float)read_s32(r);
        key->bounds.width = (float)read_u32(r);
        key->bounds.height = (float)read_u32(r);
        if (slice.has_center)
        {
            key->center.x = (float)read_s32(r);
            key->center.y = (float)read_s32(r);
            key->center.width = (float)read_u32(r);
            key->center.height = (float)read_u32(r);
        }
        if (slice.has_pivot)
        {
            key->pivot.x = (float)read_s32(r);
            key->pivot.y = (float)read_s32(r);
        }
        slice.key_count = i + 1;
    }
    ase->slices[ase->slice_count++] = slice;
}

static void parse_tileset(loader_t *const l, reader_t *const r, const size_t chunk_end)
{
    plib_aseprite_t *const ase = l->ase;
    const int id = (int)read_u32(r);
    const unsigned int flags = read_u32(r);
    const int tile_count = (int)read_u32(r);
    const int tile_width = (int)read_u16(r);
    const int tile_height = (int)read_u16(r);
    read_skip(r, 2 + 14);
    char name[PLIB_ASEPRITE_NAME_MAX];
    read_string(r, name, sizeof(name));
    if (!r->ok || id < 0 || id > 4096)
    {
        return;
    }
    if (flags & 1u)
    {
        read_skip(r, 8); /* external tileset: not supported, tiles stay empty */
    }
    if (!grow((void **)&ase->tilesets, &l->tileset_capacity, id + 1,
              sizeof(plib_aseprite_tileset_t)))
    {
        l->error = "out of memory";
        return;
    }
    if (id >= ase->tileset_count)
    {
        ase->tileset_count = id + 1;
    }
    plib_aseprite_tileset_t *const tileset = &ase->tilesets[id];
    free(tileset->pixels);
    memset(tileset, 0, sizeof(*tileset));
    memcpy(tileset->name, name, sizeof(name));
    tileset->tile_width = tile_width;
    tileset->tile_height = tile_height;
    tileset->tile_count = tile_count;
    if ((flags & 2u) == 0 || tile_count <= 0 || tile_width <= 0 || tile_height <= 0)
    {
        return;
    }
    const size_t compressed = read_u32(r);
    if (!r->ok || compressed > chunk_end - r->pos)
    {
        l->error = "bad tileset chunk";
        return;
    }
    const size_t byte_count = (size_t)tile_width * (size_t)tile_height * (size_t)tile_count *
                              (size_t)l->bytes_per_pixel;
    tileset->pixels = (unsigned char *)malloc(byte_count);
    if (tileset->pixels == NULL)
    {
        l->error = "out of memory";
        return;
    }
    if (!zlib_inflate(r->data + r->pos, compressed, tileset->pixels, byte_count))
    {
        l->error = "corrupt tileset image data";
        return;
    }
    r->pos += compressed;
}

/** @brief Raw pixels of the file's color depth -> RGBA8. */
static unsigned char *to_rgba(const plib_aseprite_t *const ase, const unsigned char *const src,
                              const size_t pixel_count, const bool keep_index_opaque)
{
    unsigned char *const dst = (unsigned char *)malloc(pixel_count * 4);
    if (dst == NULL)
    {
        return NULL;
    }
    if (ase->color_depth == 32)
    {
        memcpy(dst, src, pixel_count * 4);
        return dst;
    }
    for (size_t i = 0; i < pixel_count; ++i)
    {
        unsigned char *const out = dst + i * 4;
        if (ase->color_depth == 16)
        {
            out[0] = out[1] = out[2] = src[i * 2];
            out[3] = src[i * 2 + 1];
            continue;
        }
        const int index = src[i];
        if ((index == ase->transparent_index && !keep_index_opaque) ||
            index >= ase->palette_count)
        {
            out[0] = out[1] = out[2] = out[3] = 0;
            continue;
        }
        const Color color = ase->palette[index];
        out[0] = color.r;
        out[1] = color.g;
        out[2] = color.b;
        out[3] = color.a;
    }
    return dst;
}

/** @brief Expands a tilemap cel (tile entries) into an RGBA image. */
static unsigned char *tilemap_to_rgba(const plib_aseprite_t *const ase,
                                      const plib_aseprite_cel_t *const cel,
                                      const cel_load_t *const info, int *const out_width,
                                      int *const out_height)
{
    const plib_aseprite_layer_t *const layer = &ase->layers[cel->layer];
    if (layer->tileset < 0 || layer->tileset >= ase->tileset_count)
    {
        return NULL;
    }
    const plib_aseprite_tileset_t *const tileset = &ase->tilesets[layer->tileset];
    const int tw = tileset->tile_width;
    const int th = tileset->tile_height;
    if (tw <= 0 || th <= 0)
    {
        return NULL;
    }
    const int width = cel->width * tw;
    const int height = cel->height * th;
    unsigned char *const dst = (unsigned char *)calloc((size_t)width * (size_t)height, 4);
    if (dst == NULL || tileset->pixels == NULL)
    {
        return dst;
    }
    for (int ty = 0; ty < cel->height; ++ty)
    {
        for (int tx = 0; tx < cel->width; ++tx)
        {
            const unsigned char *const entry = cel->pixels + ((size_t)ty * cel->width + tx) * 4;
            const unsigned int value = entry[0] | ((unsigned int)entry[1] << 8) |
                                       ((unsigned int)entry[2] << 16) |
                                       ((unsigned int)entry[3] << 24);
            const int tile = (int)(value & info->tile_id_mask);
            if (tile <= 0 || tile >= tileset->tile_count)
            {
                continue; /* tile 0 is always the empty tile */
            }
            const bool flip_x = (value & info->x_flip_mask) != 0;
            const bool flip_y = (value & info->y_flip_mask) != 0;
            const bool flip_d = (value & info->diagonal_flip_mask) != 0 && tw == th;
            for (int py = 0; py < th; ++py)
            {
                for (int px = 0; px < tw; ++px)
                {
                    int sx = flip_x ? tw - 1 - px : px;
                    int sy = flip_y ? th - 1 - py : py;
                    if (flip_d)
                    {
                        const int swap = sx;
                        sx = sy;
                        sy = swap;
                    }
                    const unsigned char *const src =
                        tileset->pixels + (((size_t)tile * th + sy) * tw + sx) * 4;
                    unsigned char *const out =
                        dst + (((size_t)ty * th + py) * width + (size_t)tx * tw + px) * 4;
                    memcpy(out, src, 4);
                }
            }
        }
    }
    *out_width = width;
    *out_height = height;
    return dst;
}

static int compare_cels(const void *const a, const void *const b)
{
    const plib_aseprite_cel_t *const ca = (const plib_aseprite_cel_t *)a;
    const plib_aseprite_cel_t *const cb = (const plib_aseprite_cel_t *)b;
    if (ca->frame != cb->frame)
    {
        return ca->frame < cb->frame ? -1 : 1;
    }
    const int order_a = ca->layer + ca->z_index;
    const int order_b = cb->layer + cb->z_index;
    if (order_a != order_b)
    {
        return order_a < order_b ? -1 : 1;
    }
    if (ca->z_index != cb->z_index)
    {
        return ca->z_index < cb->z_index ? -1 : 1;
    }
    return ca->layer < cb->layer ? -1 : (ca->layer > cb->layer ? 1 : 0);
}

/** @brief Second pass: everything to RGBA, links resolved, cels in draw order. */
static bool finish_load(loader_t *const l)
{
    plib_aseprite_t *const ase = l->ase;

    for (int i = 0; i < ase->tileset_count; ++i)
    {
        plib_aseprite_tileset_t *const tileset = &ase->tilesets[i];
        if (tileset->pixels == NULL)
        {
            continue;
        }
        const size_t pixel_count =
            (size_t)tileset->tile_width * tileset->tile_height * tileset->tile_count;
        unsigned char *const rgba = to_rgba(ase, tileset->pixels, pixel_count, false);
        if (rgba == NULL)
        {
            return false;
        }
        free(tileset->pixels);
        tileset->pixels = rgba;
    }

    for (int i = 0; i < ase->cel_count; ++i)
    {
        plib_aseprite_cel_t *const cel = &ase->cels[i];
        if (cel->linked || cel->pixels == NULL)
        {
            continue;
        }
        unsigned char *rgba;
        if (l->cel_info[i].tilemap)
        {
            int width = 0;
            int height = 0;
            rgba = tilemap_to_rgba(ase, cel, &l->cel_info[i], &width, &height);
            cel->width = width;
            cel->height = height;
            if (rgba == NULL)
            {
                cel->width = cel->height = 0;
                free(cel->pixels);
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
                return false;
            }
        }
        free(cel->pixels);
        cel->pixels = rgba;
    }

    for (int i = 0; i < ase->cel_count; ++i)
    {
        plib_aseprite_cel_t *const cel = &ase->cels[i];
        if (!cel->linked)
        {
            continue;
        }
        for (int j = 0; j < ase->cel_count; ++j)
        {
            const plib_aseprite_cel_t *const source = &ase->cels[j];
            if (!source->linked && source->layer == cel->layer &&
                source->frame == l->cel_info[i].linked_frame)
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

    qsort(ase->cels, (size_t)ase->cel_count, sizeof(plib_aseprite_cel_t), compare_cels);
    for (int i = 0; i < ase->cel_count; ++i)
    {
        plib_aseprite_frame_t *const frame = &ase->frames[ase->cels[i].frame];
        if (frame->cel_count == 0)
        {
            frame->first_cel = i;
        }
        frame->cel_count += 1;
    }
    return true;
}

bool plib_aseprite_load_from_memory(plib_aseprite_t *const ase, const void *const data,
                                  const size_t size)
{
    memset(ase, 0, sizeof(*ase));
    loader_t l;
    memset(&l, 0, sizeof(l));
    l.ase = ase;
    for (int i = 0; i < ASE_MAX_LEVELS; ++i)
    {
        l.last_at_level[i] = -1;
    }

    reader_t r;
    r.data = (const unsigned char *)data;
    r.size = size;
    r.pos = 0;
    r.ok = data != NULL;

    read_u32(&r); /* file size; trust the buffer instead */
    const unsigned int magic = read_u16(&r);
    const int frame_count = (int)read_u16(&r);
    ase->width = (int)read_u16(&r);
    ase->height = (int)read_u16(&r);
    ase->color_depth = (int)read_u16(&r);
    const unsigned int flags = read_u32(&r);
    const int default_speed = (int)read_u16(&r);
    read_skip(&r, 8);
    ase->transparent_index = (int)read_u8(&r);
    read_skip(&r, 3);
    const int color_count = (int)read_u16(&r);
    (void)color_count;

    if (!r.ok || size < ASE_HEADER_SIZE)
    {
        l.error = "file too small";
    }
    else if (magic != ASE_HEADER_MAGIC)
    {
        l.error = "not an Aseprite file";
    }
    else if (ase->color_depth != 32 && ase->color_depth != 16 && ase->color_depth != 8)
    {
        l.error = "unsupported color depth";
    }
    else if (frame_count <= 0 || ase->width <= 0 || ase->height <= 0)
    {
        l.error = "empty sprite";
    }

    if (l.error == NULL)
    {
        l.bytes_per_pixel = ase->color_depth / 8;
        l.layer_opacity_valid = (flags & 1u) != 0;
        ase->frames = (plib_aseprite_frame_t *)calloc((size_t)frame_count,
                                                    sizeof(plib_aseprite_frame_t));
        if (ase->frames == NULL)
        {
            l.error = "out of memory";
        }
        ase->frame_count = frame_count;
        r.pos = ASE_HEADER_SIZE;
    }

    for (int frame = 0; frame < ase->frame_count && l.error == NULL; ++frame)
    {
        const size_t frame_start = r.pos;
        const size_t frame_size = read_u32(&r);
        const unsigned int frame_magic = read_u16(&r);
        const unsigned int old_chunks = read_u16(&r);
        const int duration = (int)read_u16(&r);
        read_skip(&r, 2);
        const unsigned int new_chunks = read_u32(&r);
        if (!r.ok || frame_magic != ASE_FRAME_MAGIC || frame_size < 16 ||
            frame_size > size - frame_start)
        {
            l.error = "corrupt frame header";
            break;
        }
        const size_t frame_end = frame_start + frame_size;
        ase->frames[frame].duration_ms = duration > 0 ? duration : default_speed;
        if (ase->frames[frame].duration_ms <= 0)
        {
            ase->frames[frame].duration_ms = 100;
        }

        const unsigned int chunk_count =
            new_chunks != 0 ? new_chunks : (old_chunks == 0xFFFFu ? 0 : old_chunks);
        for (unsigned int c = 0; c < chunk_count && l.error == NULL; ++c)
        {
            const size_t chunk_start = r.pos;
            const size_t chunk_size = read_u32(&r);
            const unsigned int chunk_type = read_u16(&r);
            if (!r.ok || chunk_size < 6 || chunk_size > frame_end - chunk_start)
            {
                l.error = "corrupt chunk header";
                break;
            }
            const size_t chunk_end = chunk_start + chunk_size;
            reader_t chunk = r;
            chunk.size = chunk_end; /* a chunk can never read past its end */
            switch (chunk_type)
            {
            case CHUNK_OLD_PALETTE_256:
                parse_old_palette(&l, &chunk, false);
                break;
            case CHUNK_OLD_PALETTE_64:
                parse_old_palette(&l, &chunk, true);
                break;
            case CHUNK_PALETTE:
                parse_palette(&l, &chunk);
                break;
            case CHUNK_LAYER:
                parse_layer(&l, &chunk);
                break;
            case CHUNK_CEL:
                parse_cel(&l, &chunk, chunk_end, frame);
                break;
            case CHUNK_TAGS:
                parse_tags(&l, &chunk);
                break;
            case CHUNK_SLICE:
                parse_slice(&l, &chunk);
                break;
            case CHUNK_TILESET:
                parse_tileset(&l, &chunk, chunk_end);
                break;
            default:
                break; /* color profile, user data, masks... not needed */
            }
            if (!chunk.ok && l.error == NULL)
            {
                l.error = "truncated chunk";
            }
            r.pos = chunk_end;
        }
        r.pos = frame_end;
    }

    if (l.error == NULL && !finish_load(&l))
    {
        l.error = "out of memory";
    }
    free(l.cel_info);
    if (l.error != NULL)
    {
        TraceLog(LOG_WARNING, "ASEPRITE: Failed to load: %s", l.error);
        plib_aseprite_unload(ase);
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
        TraceLog(LOG_INFO, "ASEPRITE: [%s] Loaded %dx%d, %d frames, %d layers, %d tags", path,
                 ase->width, ase->height, ase->frame_count, ase->layer_count, ase->tag_count);
    }
    else
    {
        TraceLog(LOG_WARNING, "ASEPRITE: [%s] Not loaded", path);
    }
    return ok;
}

void plib_aseprite_unload(plib_aseprite_t *const ase)
{
    for (int i = 0; i < ase->cel_count; ++i)
    {
        if (!ase->cels[i].linked)
        {
            free(ase->cels[i].pixels);
        }
    }
    for (int i = 0; i < ase->slice_count; ++i)
    {
        free(ase->slices[i].keys);
    }
    for (int i = 0; i < ase->tileset_count; ++i)
    {
        free(ase->tilesets[i].pixels);
    }
    free(ase->frames);
    free(ase->layers);
    free(ase->cels);
    free(ase->tags);
    free(ase->slices);
    free(ase->tilesets);
    free(ase->palette);
    memset(ase, 0, sizeof(*ase));
}

/* ======================================================================== */
/* Queries                                                                   */
/* ======================================================================== */

int plib_aseprite_find_tag(const plib_aseprite_t *const ase, const char *const name)
{
    for (int i = 0; i < ase->tag_count; ++i)
    {
        if (strcmp(ase->tags[i].name, name) == 0)
        {
            return i;
        }
    }
    return PLIB_ASEPRITE_NO_TAG;
}

int plib_aseprite_find_layer(const plib_aseprite_t *const ase, const char *const name)
{
    for (int i = 0; i < ase->layer_count; ++i)
    {
        if (strcmp(ase->layers[i].name, name) == 0)
        {
            return i;
        }
    }
    return -1;
}

int plib_aseprite_find_slice(const plib_aseprite_t *const ase, const char *const name)
{
    for (int i = 0; i < ase->slice_count; ++i)
    {
        if (strcmp(ase->slices[i].name, name) == 0)
        {
            return i;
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
    const plib_aseprite_slice_t *const s = &ase->slices[slice];
    const plib_aseprite_slice_key_t *found = NULL;
    for (int i = 0; i < s->key_count; ++i)
    {
        if (s->keys[i].frame <= frame && (found == NULL || s->keys[i].frame >= found->frame))
        {
            found = &s->keys[i];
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

static int mul_un8(const int a, const int b)
{
    const int t = a * b + 0x80;
    return ((t >> 8) + t) >> 8;
}

/** @brief Aseprite's normal blend, straight (non-premultiplied) alpha. */
static void blend_normal(unsigned char *const dst, const unsigned char *const src,
                         const int opacity)
{
    const int src_alpha = mul_un8(src[3], opacity);
    if (src_alpha == 0)
    {
        return;
    }
    const int dst_alpha = dst[3];
    if (dst_alpha == 0)
    {
        dst[0] = src[0];
        dst[1] = src[1];
        dst[2] = src[2];
        dst[3] = (unsigned char)src_alpha;
        return;
    }
    const int out_alpha = src_alpha + dst_alpha - mul_un8(src_alpha, dst_alpha);
    for (int c = 0; c < 3; ++c)
    {
        dst[c] = (unsigned char)(dst[c] + (src[c] - dst[c]) * src_alpha / out_alpha);
    }
    dst[3] = (unsigned char)out_alpha;
}

void plib_aseprite_render_frame(const plib_aseprite_t *const ase, const int frame,
                              unsigned char *const rgba, const int stride)
{
    if (frame < 0 || frame >= ase->frame_count || rgba == NULL)
    {
        return;
    }
    const plib_aseprite_frame_t *const f = &ase->frames[frame];
    for (int i = 0; i < f->cel_count; ++i)
    {
        const plib_aseprite_cel_t *const cel = &ase->cels[f->first_cel + i];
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
        const int x0 = cel->x < 0 ? -cel->x : 0;
        const int y0 = cel->y < 0 ? -cel->y : 0;
        const int x1 = cel->x + cel->width > ase->width ? ase->width - cel->x : cel->width;
        const int y1 = cel->y + cel->height > ase->height ? ase->height - cel->y : cel->height;
        for (int y = y0; y < y1; ++y)
        {
            const unsigned char *src = cel->pixels + ((size_t)y * cel->width + x0) * 4;
            unsigned char *dst = rgba + (size_t)(cel->y + y) * stride + (size_t)(cel->x + x0) * 4;
            for (int x = x0; x < x1; ++x, src += 4, dst += 4)
            {
                blend_normal(dst, src, opacity);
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

static int pick_columns(const plib_aseprite_t *const ase, int columns)
{
    const int cell_width = ase->width + ASE_ATLAS_PADDING * 2;
    if (columns <= 0)
    {
        columns = (int)ceil(sqrt((double)ase->frame_count));
    }
    const int widest = ASE_MAX_ATLAS_WIDTH / cell_width;
    if (columns > widest)
    {
        columns = widest;
    }
    if (columns > ase->frame_count)
    {
        columns = ase->frame_count;
    }
    return columns < 1 ? 1 : columns;
}

static Rectangle atlas_rect(const plib_aseprite_t *const ase, const int columns, const int frame)
{
    const int cell_width = ase->width + ASE_ATLAS_PADDING * 2;
    const int cell_height = ase->height + ASE_ATLAS_PADDING * 2;
    return (Rectangle)
    {
        (float)((frame % columns) * cell_width + ASE_ATLAS_PADDING),
        (float)((frame / columns) * cell_height + ASE_ATLAS_PADDING),
        (float)ase->width,
        (float)ase->height
    }
    ;
}

Image plib_aseprite_atlas_image(const plib_aseprite_t *const ase, int columns)
{
    Image image;
    memset(&image, 0, sizeof(image));
    if (ase->frame_count <= 0)
    {
        return image;
    }
    columns = pick_columns(ase, columns);
    const int rows = (ase->frame_count + columns - 1) / columns;
    const int width = columns * (ase->width + ASE_ATLAS_PADDING * 2);
    const int height = rows * (ase->height + ASE_ATLAS_PADDING * 2);
    image.data = RL_CALLOC((size_t)width * height, 4);
    if (image.data == NULL)
    {
        return image;
    }
    image.width = width;
    image.height = height;
    image.mipmaps = 1;
    image.format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;
    for (int frame = 0; frame < ase->frame_count; ++frame)
    {
        const Rectangle rect = atlas_rect(ase, columns, frame);
        unsigned char *const origin =
            (unsigned char *)image.data + ((size_t)rect.y * width + (size_t)rect.x) * 4;
        plib_aseprite_render_frame(ase, frame, origin, width * 4);
    }
    return image;
}

bool plib_aseprite_sprite_from_doc(plib_aseprite_sprite_t *const sprite, plib_aseprite_t *const doc)
{
    memset(sprite, 0, sizeof(*sprite));
    sprite->doc = *doc;
    memset(doc, 0, sizeof(*doc));
    sprite->columns = pick_columns(&sprite->doc, 0);
    Image atlas = plib_aseprite_atlas_image(&sprite->doc, sprite->columns);
    if (atlas.data == NULL)
    {
        plib_aseprite_sprite_unload(sprite);
        return false;
    }
    sprite->texture = LoadTextureFromImage(atlas);
    UnloadImage(atlas);
    if (sprite->texture.id == 0)
    {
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
    if (sprite->texture.id != 0)
    {
        UnloadTexture(sprite->texture);
    }
    plib_aseprite_unload(&sprite->doc);
    memset(sprite, 0, sizeof(*sprite));
}

Rectangle plib_aseprite_sprite_frame_rect(const plib_aseprite_sprite_t *const sprite, int frame)
{
    if (sprite->columns <= 0)
    {
        return (Rectangle)
        {
            0
        }
        ;
    }
    if (frame < 0 || frame >= sprite->doc.frame_count)
    {
        frame = 0;
    }
    return atlas_rect(&sprite->doc, sprite->columns, frame);
}

void plib_aseprite_sprite_draw(const plib_aseprite_sprite_t *const sprite, const int frame,
                             const Vector2 position, const Vector2 pivot, const float scale,
                             const bool flip_x, const Color tint)
{
    if (sprite->texture.id == 0)
    {
        return;
    }
    Rectangle source = plib_aseprite_sprite_frame_rect(sprite, frame);
    const float width = source.width;
    const float height = source.height;
    Vector2 origin =
    {
        pivot.x * scale, pivot.y * scale
    }
    ;
    if (flip_x)
    {
        source.width = -source.width;
        origin.x = (width - pivot.x) * scale;
    }
    const Rectangle dest =
    {
        position.x, position.y, width * scale, height * scale
    }
    ;
    DrawTexturePro(sprite->texture, source, dest, origin, 0.0f, tint);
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
        const plib_aseprite_tag_t *const t = &ase->tags[tag];
        anim->tag = tag;
        anim->from = t->from;
        anim->to = t->to;
        anim->direction = t->direction;
        anim->repeat = t->repeat;
    }
    else
    {
        anim->tag = PLIB_ASEPRITE_NO_TAG;
        anim->from = 0;
        anim->to = ase->frame_count > 0 ? ase->frame_count - 1 : 0;
        anim->direction = PLIB_ASEPRITE_FORWARD;
        anim->repeat = 0;
    }
    const bool backwards = anim->direction == PLIB_ASEPRITE_REVERSE ||
                           anim->direction == PLIB_ASEPRITE_PING_PONG_REVERSE;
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
    const bool ping_pong = anim->direction == PLIB_ASEPRITE_PING_PONG ||
                           anim->direction == PLIB_ASEPRITE_PING_PONG_REVERSE;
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
                             const float dt)
{
    anim->looped = false;
    if (anim->finished || ase->frame_count <= 0 || dt <= 0.0f || anim->speed <= 0.0f)
    {
        return;
    }
    anim->elapsed_ms += dt * 1000.0f * anim->speed;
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
    float total = 0.0f;
    float done = anim->elapsed_ms;
    for (int frame = anim->from; frame <= anim->to; ++frame)
    {
        const float duration = (float)frame_duration(ase, frame);
        total += duration;
        const bool behind = anim->step > 0 ? frame < anim->frame : frame > anim->frame;
        if (behind)
        {
            done += duration;
        }
    }
    if (total <= 0.0f)
    {
        return 0.0f;
    }
    const float progress = done / total;
    return progress < 1.0f ? progress : 1.0f;
}
