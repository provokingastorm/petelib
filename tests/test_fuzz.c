/**
 * @file test_fuzz.c
 * @brief Feeds damaged .ase files and packets to the readers.
 *
 * A pass means nothing crashed, so build it with PETELIB_SANITIZE to also
 * catch reads and writes that are out of bounds without crashing.
 *
 * usage: petelib_test_fuzz [seconds] [seed]
 *
 * Without arguments it makes a fixed number of runs.  The same seed always
 * makes the same files, so a failure repeats with the seed that is printed.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ase_writer.h"
#include "petelib.h"

#define DEFAULT_RUNS 200000
#define DEFAULT_SEED 12345u
#define DOC_COUNT 3
#define MAX_DAMAGE 8
#define HEADER_AREA 512         /* half of the damage lands in the first bytes */
#define MAX_PIXELS (1LL << 22)  /* larger pictures are loaded but not drawn */
#define PACKET_SIZE 64
#define PACKET_READS 30

static unsigned int random_state = DEFAULT_SEED;

static unsigned int next_random(void)
{
    random_state ^= random_state << 13;
    random_state ^= random_state >> 17;
    random_state ^= random_state << 5;
    return random_state;
}

/** @brief 0 to limit - 1. */
static int random_below(const int limit)
{
    return (int)(next_random() % (unsigned int)limit);
}

/** @brief Any int, negative ones included. */
static int random_int(void)
{
    const unsigned int bits = next_random();
    int value = 0;

    memcpy(&value, &bits, sizeof(value));
    return value;
}

static void build_tilemap_doc(buffer_t *const buffer)
{
    static const unsigned char tiles[2 * 2 * 2 * 4] = { 0, 0, 0, 0, 255, 0, 0, 255 };
    static const unsigned char map[8] = { 1, 0, 0, 0, 1, 0, 0, (unsigned char)(TILE_X_FLIP >> 24) };

    write_header(buffer, 1, 4, 2, 32, 0);
    begin_frame(buffer, 100);
    put_tileset(buffer, 2, 2, 2, tiles, sizeof(tiles));
    put_layer(buffer, "map", 1, 2, 0, 255);
    put_tilemap_cel(buffer, 2, 1, map, sizeof(map));
    end_frame(buffer);
    finish_file(buffer);
}

static void build_indexed_doc(buffer_t *const buffer)
{
    static const Color palette[3] = { { 9, 9, 9, 255 }, { 255, 255, 0, 255 }, { 0, 255, 255, 255 } };
    static const unsigned char pixels[2] = { 0, 2 };

    write_header(buffer, 1, 2, 1, 8, 0);
    begin_frame(buffer, 100);
    put_palette(buffer, palette, 3);
    put_layer(buffer, "ink", 1, 0, 0, 255);
    put_raw_cel(buffer, 0, 0, 0, 255, 0, 2, 1, pixels, sizeof(pixels));
    end_frame(buffer);
    finish_file(buffer);
}

/** @brief A damaged copy, allocated at its exact size so an overrun is noticed. */
static unsigned char *make_damaged_copy(const buffer_t *const original, size_t *const out_size)
{
    const int full_size = (int)original->size;
    const int size = (random_below(8) == 0) ? random_below(full_size) : full_size;
    unsigned char *const copy = (unsigned char *)malloc(size > 0 ? (size_t)size : 1);

    if (copy == NULL)
    {
        printf("out of memory\n");
        exit(1);
    }

    memcpy(copy, original->data, (size_t)size);

    const int damage = (size > 0) ? 1 + random_below(MAX_DAMAGE) : 0;

    for (int count = 0; count < damage; ++count)
    {
        const bool is_near_start = random_below(2) == 0 && size > HEADER_AREA;
        const int position = random_below(is_near_start ? HEADER_AREA : size);

        switch (random_below(4))
        {
            case 0:
                copy[position] = (unsigned char)random_below(256);
                break;

            case 1:
                copy[position] ^= (unsigned char)(1 << random_below(8));
                break;

            case 2:
                copy[position] = 0;
                break;

            default:
                copy[position] = 255;
                break;
        }
    }

    *out_size = (size_t)size;
    return copy;
}

/** @brief Uses everything a game would use of a document that loaded. */
static void use_document(const plib_aseprite_t *const doc)
{
    const long long pixels = (long long)doc->width * doc->height;

    if (pixels <= MAX_PIXELS)
    {
        UnloadImage(plib_aseprite_frame_image(doc, random_below(doc->frame_count)));
    }

    if (pixels * doc->frame_count <= MAX_PIXELS)
    {
        const int page_count = plib_aseprite_atlas_page_count(doc);

        if (page_count > 0)
        {
            UnloadImage(plib_aseprite_atlas_page_image(doc, random_below(page_count)));
        }

        UnloadImage(plib_aseprite_atlas_image(doc, random_below(40) - 4));
    }

    plib_aseprite_anim_t anim;

    plib_aseprite_anim_play(&anim, doc, (doc->tag_count > 0) ? random_below(doc->tag_count) : -1);

    for (int step = 0; step < 20; ++step)
    {
        plib_aseprite_anim_update(&anim, doc, 0.1f);
    }
}

static void read_packet(const unsigned char *const bytes, const int size)
{
    plib_reader_t reader;
    char text[16];

    plib_reader_init(&reader, bytes, size);

    for (int count = 0; count < PACKET_READS; ++count)
    {
        switch (random_below(6))
        {
            case 0:
                plib_read_string(&reader, text, 1 + random_below((int)sizeof(text)));
                break;

            case 1:
                plib_read_f32(&reader);
                break;

            case 2:
                plib_read_vec3(&reader);
                break;

            case 3:
                plib_read_take(&reader, random_int());
                break;

            case 4:
                plib_read_take(&reader, random_below(PACKET_SIZE));
                break;

            default:
                plib_read_u16(&reader);
                break;
        }
    }
}

int main(const int argc, char **const argv)
{
    const double seconds = (argc > 1) ? atof(argv[1]) : 0.0;
    const unsigned int seed = (argc > 2) ? (unsigned int)strtoul(argv[2], NULL, 10) : DEFAULT_SEED;
    const double end = plib_net_time_seconds() + seconds;
    buffer_t docs[DOC_COUNT];
    long runs = 0;
    long accepted = 0;

    SetTraceLogLevel(LOG_NONE);

    random_state = (seed != 0) ? seed : DEFAULT_SEED; /* 0 would stay 0 */
    printf("fuzz: seed %u\n", random_state);
    fflush(stdout);

    build_rgba_doc(&docs[0]);
    build_tilemap_doc(&docs[1]);
    build_indexed_doc(&docs[2]);

    while ((seconds > 0.0) ? plib_net_time_seconds() < end : runs < DEFAULT_RUNS)
    {
        size_t size = 0;
        unsigned char *const bytes = make_damaged_copy(&docs[random_below(DOC_COUNT)], &size);
        plib_aseprite_t doc;

        if (plib_aseprite_load_from_memory(&doc, bytes, size))
        {
            accepted += 1;
            use_document(&doc);
            plib_aseprite_unload(&doc);
        }

        read_packet(bytes, (size < PACKET_SIZE) ? (int)size : PACKET_SIZE);
        free(bytes);

        runs += 1;
    }

    for (int index = 0; index < DOC_COUNT; ++index)
    {
        free(docs[index].data);
    }

    printf("fuzz: %ld runs, %ld files accepted\n", runs, accepted);

    /* None or all accepted would mean the files are not testing anything. */
    return (accepted > 0 && accepted < runs) ? 0 : 1;
}
