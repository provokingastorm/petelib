/**
 * @file test_fuzz.c
 * @brief Feeds damaged .ase files, packets, saves, settings and key bindings to the readers.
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
#include "petelib_os.h"

#define DEFAULT_RUNS 200000
#define DEFAULT_SEED 12345u
#define DOC_COUNT 3
#define MAX_DAMAGE 8
#define HEADER_AREA 512         /* half of the damage lands in the first bytes */
#define MAX_PIXELS (1LL << 22)  /* larger pictures are loaded but not drawn */
#define PACKET_SIZE 64
#define PACKET_READS 30
#define FILE_RUNS 500 /* one run in so many also goes through a file, which is slow */
#define SAVE_PATH "petelib_fuzz.sav"
#define SETTINGS_PATH "petelib_fuzz.txt"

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

/** @brief Text that is almost right: pieces of valid lines in any order, and some noise. */
static size_t make_text(char *const text, const size_t capacity)
{
    static const char *const pieces[] = { "volume", "name", " = ", "=", "\n", "\r\n", "#", "0.5", "-1e999", "nan", "on", "key:", "pad:", "axis:", "65", "7", "5:0.5", " ", "99999999999999999999", "\xEF\xBB\xBF", "a.b-c_d" };
    const int count = random_below(24);
    size_t length = 0;

    for (int index = 0; index < count; ++index)
    {
        const char *const piece = pieces[random_below((int)(sizeof(pieces) / sizeof(pieces[0])))];
        const size_t size = strlen(piece);

        if (length + size + 2 < capacity)
        {
            memcpy(text + length, piece, size);
            length += size;
        }

        if (random_below(8) == 0 && length + 1 < capacity)
        {
            text[length++] = (char)random_below(256);
        }
    }

    text[length] = '\0';
    return length;
}

static void read_binding(void)
{
    const plib_input_api_t *const input = plib_input_get_api();
    plib_input_binding_t binding;
    plib_input_binding_t again;
    char text[PLIB_INPUT_MAX_BINDING_TEXT];

    make_text(text, sizeof(text));

    /* Whatever is accepted can be written and read again. */
    if (input->parse_binding(text, &binding) == PLIB_OK && (input->format_binding(&binding, text, sizeof(text)) != PLIB_OK || input->parse_binding(text, &again) != PLIB_OK || memcmp(again.keys, binding.keys, sizeof(binding.keys)) != 0))
    {
        printf("fuzz: the binding \"%s\" changed\n", text);
        exit(1);
    }
}

static void read_settings(void)
{
    const plib_settings_api_t *const api = plib_settings_get_api();
    const plib_setting_config_t volume = { .struct_size = sizeof(volume), .name = "volume", .type = PLIB_SETTING_FLOAT, .maximum = 1.0 };
    const plib_setting_config_t name = { .struct_size = sizeof(name), .name = "name", .type = PLIB_SETTING_TEXT };
    plib_settings_t *settings = NULL;
    char text[512];
    const size_t size = make_text(text, sizeof(text));

    if (api->create(plib_core_get_api(), &settings) != PLIB_OK)
    {
        return;
    }

    plib_os_write_file(SETTINGS_PATH, text, size);
    api->add(settings, &volume);
    api->load(settings, SETTINGS_PATH);
    api->add(settings, &name);

    const double value = api->get_number(settings, "volume");

    if (!(value >= 0.0 && value <= 1.0) || api->save(settings, SETTINGS_PATH) != PLIB_OK || api->load(settings, SETTINGS_PATH) != PLIB_OK || api->get_number(settings, "volume") != value)
    {
        printf("fuzz: the settings came back changed\n");
        exit(1);
    }

    api->destroy(settings);
}

/** @brief A damaged save must be refused, or be the same save. */
static void read_save(const buffer_t *const good)
{
    const plib_save_api_t *const api = plib_save_get_api();
    plib_save_data_t save = { .struct_size = sizeof(save) };
    size_t size = 0;
    unsigned char *const bytes = make_damaged_copy(good, &size);
    const bool is_same = size == good->size && memcmp(bytes, good->data, size) == 0;

    plib_os_write_file(SAVE_PATH, bytes, size);

    if ((api->read(plib_core_get_api(), SAVE_PATH, "fuzz", &save) == PLIB_OK) != is_same)
    {
        printf("fuzz: a damaged save was accepted, or a good one refused\n");
        exit(1);
    }

    api->release(plib_core_get_api(), &save);
    free(bytes);
}

/** @brief The bytes of a valid save file. */
static bool build_save(buffer_t *const buffer)
{
    static const char contents[] = "level 7, 1200 coins, a sword and a cheese";
    const plib_save_write_t save = { .struct_size = sizeof(save), .path = SAVE_PATH, .kind = "fuzz", .version = 3, .data = contents, .size = sizeof(contents) };
    void *data = NULL;

    memset(buffer, 0, sizeof(*buffer));
    return plib_save_get_api()->write(plib_core_get_api(), &save) == PLIB_OK && plib_os_read_file(plib_core_get_api(), "fuzz", SAVE_PATH, 1000, &data, &buffer->size) == PLIB_OK && (buffer->data = data) != NULL && plib_os_remove_file(SAVE_PATH);
}

static void log_nothing(void *const user, const plib_log_level_t level, const char *const module, const char *const message)
{
    (void)user;
    (void)level;
    (void)module;
    (void)message;
}

int main(const int argc, char **const argv)
{
    const double seconds = (argc > 1) ? atof(argv[1]) : 0.0;
    const unsigned int seed = (argc > 2) ? (unsigned int)strtoul(argv[2], NULL, 10) : DEFAULT_SEED;
    const double end = plib_net_time_seconds() + seconds;
    const plib_core_config_t core_config = { .struct_size = sizeof(core_config), .log = log_nothing };
    buffer_t docs[DOC_COUNT];
    buffer_t good_save;
    long runs = 0;
    long accepted = 0;

    SetTraceLogLevel(LOG_NONE);

    random_state = (seed != 0) ? seed : DEFAULT_SEED; /* 0 would stay 0 */
    printf("fuzz: seed %u\n", random_state);
    fflush(stdout);

    if (plib_core_init(&core_config) != PLIB_OK || !build_save(&good_save))
    {
        printf("fuzz: the save could not be made\n");
        return 1;
    }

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
        read_binding();

        if (runs % FILE_RUNS == 0)
        {
            read_settings();
            read_save(&good_save);
        }

        runs += 1;
    }

    for (int index = 0; index < DOC_COUNT; ++index)
    {
        free(docs[index].data);
    }

    plib_core_get_api()->release(good_save.data);
    plib_save_get_api()->remove(SAVE_PATH);
    plib_os_remove_file(SETTINGS_PATH);
    printf("fuzz: %ld runs, %ld files accepted\n", runs, accepted);

    /* None or all accepted would mean the files are not testing anything. */
    return (accepted > 0 && accepted < runs) ? 0 : 1;
}
