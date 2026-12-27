/**
 * @file test_fuzz.c
 * @brief Feeds damaged .ase files, packets, saves, settings, key bindings, behavior trees,
 * translated texts and archives to the readers.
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
#define TEXT_RUNS 20
#define ARCHIVE_FORMATS 4
#define ARCHIVE_NODES 6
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

static plib_behavior_status_t run_nothing(void *const context, const float delta_seconds)
{
    (void)context;
    (void)delta_seconds;
    return PLIB_BEHAVIOR_STATUS_SUCCEEDED;
}

/** @brief Copies a text with some of its bytes swapped, repeated or replaced.  @return Its size. */
static size_t damage_text(const char *const text, char *const out_text, const size_t capacity)
{
    static const char useful[] = " \t\n=#,.{}\\\xC3\xA9";
    size_t size = 0;

    for (size_t index = 0; text[index] != '\0' && size + 2 < capacity; ++index)
    {
        const int roll = random_below(60);

        if (roll == 0)
        {
            continue;
        }

        out_text[size] = (roll == 1) ? useful[random_below((int)sizeof(useful) - 1)] : (roll == 2) ? (char)random_below(256) : text[index];
        size += 1;

        if (roll == 3)
        {
            index -= (index < 20) ? index : (size_t)random_below(20);
        }
    }

    return size;
}

/** @brief Behavior trees and translated texts, from memory. */
static void read_texts(void)
{
    static const char tree_text[] = "priority\n  impulse panic target=flee stimuli=noise\n  action shoot tags=armed cooldown=2.5\n  random idle\n    action look weight=3 limit=4\n    use flee\n  use patrol\naction flee uninterruptible\nloop patrol\n  action walk\n  once\n    action wait limit=2\n    use idle\n";
    static const char language_text[] = "# en\nplay = Play\ngreeting = Hello {player}!\\nReady?\nstars.one = {count} st\xC3\xA9r\nstars.other = {count} \xE3\x81\x82\n";
    static const plib_behavior_binding_t bindings[] = { { .name = "flee", .update = run_nothing }, { .name = "shoot", .update = run_nothing }, { .name = "look", .update = run_nothing }, { .name = "walk", .update = run_nothing }, { .name = "wait", .update = run_nothing } };
    static const char *const names[] = { "armed", "noise" };
    const plib_behavior_text_config_t config = { .struct_size = sizeof(config), .bindings = bindings, .binding_count = 5, .tag_names = names, .tag_count = 2, .stimulus_names = names, .stimulus_count = 2 };
    const plib_core_api_t *const core = plib_core_get_api();
    const plib_behavior_api_t *const behavior = plib_behavior_get_api();
    const plib_text_api_t *const texts_api = plib_text_get_api();
    const plib_text_argument_t argument = { .name = "count", .number = random_int() };
    char text[512];
    char formatted[24];
    plib_behavior_graph_t *tree = NULL;
    plib_text_t *texts = NULL;
    int32_t count = 0;
    size_t size = damage_text(tree_text, text, sizeof(text));

    if (behavior->tree_parse(core, text, size, "fuzz", &config, &tree) == PLIB_OK)
    {
        plib_behavior_agent_t *actor = NULL;

        behavior->actor_create(core, tree, NULL, NULL, &actor);
        behavior->actor_set_tags(actor, 1);
        behavior->actor_post_stimulus(actor, 1, 0.5f);

        for (int step = 0; step < 20; ++step)
        {
            behavior->actor_tick(actor, 0.2f);
        }

        behavior->actor_destroy(actor);
        behavior->tree_destroy(tree);
    }

    size = damage_text(language_text, text, sizeof(text));
    texts_api->create(core, &texts);
    texts_api->load_memory(texts, "en", text, size);
    texts_api->format(texts_api->get_plural(texts, "stars", random_int()), &argument, 1, formatted, sizeof(formatted));
    texts_api->get_codepoints(texts, NULL, NULL, 0, &count);
    texts_api->destroy(texts);
}

/* ========================================================================== */
/* Archives                                                                   */
/* ========================================================================== */

/** @brief In front of all memory that an archive takes, so that whatever a damaged file leaves is found. */
typedef struct tracked_s
{
    struct tracked_s *next;
    struct tracked_s *previous;
    double alignment[2];
} tracked_t;

static tracked_t tracked_list = { .next = &tracked_list, .previous = &tracked_list };

static void *tracked_allocate(const size_t size, const size_t alignment, const char *const owner)
{
    tracked_t *const block = (size < SIZE_MAX - sizeof(*block)) ? (tracked_t *)malloc(sizeof(*block) + size) : NULL;

    (void)alignment;
    (void)owner;

    if (block == NULL)
    {
        return NULL;
    }

    block->next = tracked_list.next;
    block->previous = &tracked_list;
    block->next->previous = block;
    tracked_list.next = block;
    return block + 1;
}

static void tracked_release(void *const memory)
{
    if (memory != NULL)
    {
        tracked_t *const block = (tracked_t *)memory - 1;

        block->next->previous = block->previous;
        block->previous->next = block->next;
        free(block);
    }
}

typedef struct archive_node_s
{
    int32_t kind;
    char name[8];
    char *text;
    void *bytes;
    size_t byte_count;
    double *numbers;
    int32_t number_count;
    struct archive_node_s *owned;
    struct archive_node_s *shared;
    void *other;
    const plib_archive_type_t *other_type;
} archive_node_t;

static plib_result_t visit_archive_node(const plib_archive_api_t *api, plib_archive_t *archive, const char *name, void *value);

static const plib_archive_type_t archive_node_type = { sizeof(plib_archive_type_t), "node", sizeof(archive_node_t), visit_archive_node };
static const plib_archive_type_t *const archive_types[] = { &archive_node_type };

static plib_result_t visit_archive_node(const plib_archive_api_t *const api, plib_archive_t *const archive, const char *const name, void *const value)
{
    archive_node_t *const node = (archive_node_t *)value;
    uint32_t version = 0;

    api->begin_object(archive, name);
    api->visit_version(archive, "node", 1, &version);
    api->visit_enum(archive, "kind", &node->kind, sizeof(node->kind));
    api->visit_string(archive, "name", node->name, sizeof(node->name));
    api->visit_string_allocated(archive, "text", &node->text);
    api->visit_bytes_allocated(archive, "bytes", &node->bytes, &node->byte_count);
    api->visit_array_allocated(archive, "numbers", api->get_basic_type(PLIB_ARCHIVE_F64), (void **)&node->numbers, &node->number_count);
    api->visit_owned(archive, "owned", &archive_node_type, (void **)&node->owned);
    api->visit_shared(archive, "shared", &archive_node_type, (void **)&node->shared);
    api->visit_polymorphic(archive, "other", true, &node->other, &node->other_type);
    return api->end_object(archive);
}

static bool build_archives(buffer_t *const out_files)
{
    const plib_core_api_t *const core = plib_core_get_api();
    const plib_archive_api_t *const api = plib_archive_get_api();
    static char text[] = "a <b> & \"c\"";
    static double numbers[] = { 0.1, 2.0, -3e30 };
    archive_node_t nodes[ARCHIVE_NODES] = { { 0 } };
    unsigned char pixels[4 * 4 * 4] = { 0 };
    Image image = { .data = pixels, .width = 4, .height = 4, .mipmaps = 1, .format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 };

    for (int index = 0; index < ARCHIVE_NODES; ++index)
    {
        archive_node_t *const next = (index + 1 < ARCHIVE_NODES) ? &nodes[index + 1] : NULL;

        nodes[index] = (archive_node_t){
            .kind = index,
            .name = "node",
            .text = text,
            .bytes = numbers,
            .byte_count = sizeof(numbers),
            .numbers = numbers,
            .number_count = 3,
            .owned = (index % 2 == 0) ? next : NULL,
            .shared = &nodes[0],
            .other = (index % 2 == 1) ? next : NULL,
            .other_type = &archive_node_type,
        };
    }

    for (int format = 0; format < ARCHIVE_FORMATS; ++format)
    {
        const plib_archive_config_t config = { .struct_size = sizeof(config), .format = (plib_archive_format_t)format, .types = archive_types, .type_count = 1 };
        plib_archive_t *archive = NULL;
        const void *data = NULL;

        out_files[format] = (buffer_t){ 0 };
        api->create_writer(core, &config, &archive);
        visit_archive_node(api, archive, "root", &nodes[0]);
        plib_archive_visit_image(api, archive, "image", &image);

        if (api->finish(archive, &data, &out_files[format].size) == PLIB_OK)
        {
            out_files[format].data = (unsigned char *)malloc(out_files[format].size);
        }

        if (out_files[format].data != NULL)
        {
            memcpy(out_files[format].data, data, out_files[format].size);
        }

        api->destroy(archive);

        if (out_files[format].data == NULL)
        {
            return false;
        }
    }

    return true;
}

static void read_archive(const buffer_t *const good_files)
{
    const plib_archive_api_t *const api = plib_archive_get_api();
    const plib_archive_format_t format = (plib_archive_format_t)random_below(ARCHIVE_FORMATS);
    const plib_archive_config_t config = { .struct_size = sizeof(config), .format = format, .types = archive_types, .type_count = 1 };
    plib_core_api_t core = *plib_core_get_api();
    plib_archive_t *archive = NULL;
    archive_node_t node = { 0 };
    Image image = { 0 };
    size_t size = 0;
    unsigned char *const bytes = make_damaged_copy(&good_files[format], &size);

    core.allocate = tracked_allocate;
    core.release = tracked_release;

    if (api->create_reader(&core, &config, bytes, size, &archive) == PLIB_OK)
    {
        visit_archive_node(api, archive, "root", &node);
        plib_archive_visit_image(api, archive, "image", &image);
        UnloadImage(image);
        api->destroy(archive);
    }

    free(bytes);

    while (tracked_list.next != &tracked_list)
    {
        tracked_release(tracked_list.next + 1);
    }
}

int main(const int argc, char **const argv)
{
    const double seconds = (argc > 1) ? atof(argv[1]) : 0.0;
    const unsigned int seed = (argc > 2) ? (unsigned int)strtoul(argv[2], NULL, 10) : DEFAULT_SEED;
    const double end = plib_net_time_seconds() + seconds;
    const plib_core_config_t core_config = { .struct_size = sizeof(core_config), .log = log_nothing };
    buffer_t docs[DOC_COUNT];
    buffer_t good_save;
    buffer_t good_archives[ARCHIVE_FORMATS];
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

    if (!build_archives(good_archives))
    {
        printf("fuzz: the archives could not be made\n");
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

        if (runs % TEXT_RUNS == 0)
        {
            read_texts();
            read_archive(good_archives);
        }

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

    for (int index = 0; index < ARCHIVE_FORMATS; ++index)
    {
        free(good_archives[index].data);
    }

    plib_core_get_api()->release(good_save.data);
    plib_save_get_api()->remove(SAVE_PATH);
    plib_os_remove_file(SETTINGS_PATH);
    printf("fuzz: %ld runs, %ld files accepted\n", runs, accepted);

    /* None or all accepted would mean the files are not testing anything. */
    return (accepted > 0 && accepted < runs) ? 0 : 1;
}
