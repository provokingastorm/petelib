/**
 * @file test_archive.c
 * @brief Tests of petelib_archive_api.h and petelib_archive_raylib.h.
 */

#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "petelib_archive_api.h"
#include "petelib_archive_raylib.h"
#include "petelib_core.h"

#define TEXT_SIZE 64
#define FIXED_COUNT 4
#define MONSTER_CAPACITY 8
#define BLOB_SIZE 7
#define MANY 5000
#define FORMAT_COUNT 4

static int checks_run = 0;
static int checks_failed = 0;

static const plib_core_api_t *core = NULL;
static const plib_archive_api_t *archives = NULL;

/** @brief Counts what the core logs, and can run out of memory. */
typedef struct host_s
{
    int allowed; /**< allocations left; negative for no limit */
    int errors;
    int warnings;
} host_t;

static host_t host = { .allowed = -1 };

static void *host_allocate(void *const user, const size_t size)
{
    host_t *const self = (host_t *)user;

    if (self->allowed == 0)
    {
        return NULL;
    }

    self->allowed -= (self->allowed > 0) ? 1 : 0;
    return malloc(size);
}

static void host_release(void *const user, void *const memory)
{
    (void)user;
    free(memory);
}

static void host_log(void *const user, const plib_log_level_t level, const char *const module, const char *const message)
{
    (void)module;
    (void)message;
    ((host_t *)user)->errors += level == PLIB_LOG_ERROR;
    ((host_t *)user)->warnings += level == PLIB_LOG_WARNING;
}

static size_t get_blocks(void)
{
    plib_core_memory_stats_t stats;

    plib_core_get_memory_stats(&stats, NULL);
    return stats.blocks;
}

static plib_archive_config_t make_config(const plib_archive_format_t format)
{
    const plib_archive_config_t config = { .struct_size = sizeof(config), .format = format };

    return config;
}

/** @brief Starts loading a text that the test wrote by hand. */
static plib_archive_t *read_text(const plib_archive_format_t format, const char *const text)
{
    const plib_archive_config_t config = make_config(format);
    plib_archive_t *archive = NULL;

    CHECK(archives->create_reader(core, &config, text, strlen(text), &archive) == PLIB_OK);
    return archive;
}

/* ========================================================================== */
/* The types of a game                                                        */
/* ========================================================================== */

typedef enum weapon_e
{
    WEAPON_NONE = 0,
    WEAPON_SWORD = 3,
    WEAPON_BOW = 7
} weapon_t;

typedef struct monster_s
{
    char name[TEXT_SIZE];
    int32_t health;
    plib_vec2_t position;
} monster_t;

typedef struct shape_s
{
    int kind;
} shape_t;

typedef struct circle_s
{
    shape_t base;
    float radius;
} circle_t;

typedef struct box_s
{
    shape_t base;
    float width;
    float height;
} box_t;

typedef struct node_s
{
    int32_t value;
    struct node_s *next;
} node_t;

typedef struct everything_s
{
    bool flag;
    int8_t i8;
    int16_t i16;
    int32_t i32;
    int64_t i64;
    uint8_t u8;
    uint16_t u16;
    uint32_t u32;
    uint64_t u64;
    float f32;
    double f64;
    float f32_nan;
    float f32_inf;
    float f32_negative_zero;
    double f64_tiny;
    int32_t plain_int;
    size_t plain_size;
    weapon_t weapon;
    char title[TEXT_SIZE];
    char *motto;
    unsigned char blob[BLOB_SIZE];
    void *heap_blob;
    size_t heap_blob_size;
    int32_t fixed[FIXED_COUNT];
    monster_t monsters[MONSTER_CAPACITY];
    int32_t monster_count;
    double *samples;
    int32_t sample_count;
    plib_vec2_t *owned;
    plib_vec2_t *owned_null;
    plib_vec2_t *shared_a;
    plib_vec2_t *shared_b;
    plib_vec2_t *shared_null;
    void *poly_first;
    void *poly_second;
    void *poly_again;
    void *poly_null;
    const plib_archive_type_t *poly_first_type;
    const plib_archive_type_t *poly_second_type;
    const plib_archive_type_t *poly_again_type;
    const plib_archive_type_t *poly_null_type;
} everything_t;

static plib_result_t visit_monster(const plib_archive_api_t *const api, plib_archive_t *const archive, const char *const name, void *const value)
{
    monster_t *const monster = (monster_t *)value;

    api->begin_object(archive, name);
    api->visit_string(archive, "name", monster->name, sizeof(monster->name));
    api->visit_i32(archive, "health", &monster->health);
    api->visit_vec2(archive, "position", &monster->position);
    return api->end_object(archive);
}

static plib_result_t visit_circle(const plib_archive_api_t *const api, plib_archive_t *const archive, const char *const name, void *const value)
{
    circle_t *const circle = (circle_t *)value;
    uint32_t version = 0;

    api->begin_object(archive, name);
    api->visit_version(archive, "circle", 1, &version);
    api->visit_f32(archive, "radius", &circle->radius);
    circle->base.kind = 1;
    return api->end_object(archive);
}

static plib_result_t visit_box(const plib_archive_api_t *const api, plib_archive_t *const archive, const char *const name, void *const value)
{
    box_t *const box = (box_t *)value;

    api->begin_object(archive, name);
    api->visit_f32(archive, "width", &box->width);
    api->visit_f32(archive, "height", &box->height);
    box->base.kind = 2;
    return api->end_object(archive);
}

static plib_result_t visit_node(const plib_archive_api_t *api, plib_archive_t *archive, const char *name, void *value);

static const plib_archive_type_t monster_type = { sizeof(plib_archive_type_t), "monster", sizeof(monster_t), visit_monster };
static const plib_archive_type_t circle_type = { sizeof(plib_archive_type_t), "circle", sizeof(circle_t), visit_circle };
static const plib_archive_type_t box_type = { sizeof(plib_archive_type_t), "box", sizeof(box_t), visit_box };
static const plib_archive_type_t node_type = { sizeof(plib_archive_type_t), "node", sizeof(node_t), visit_node };
static const plib_archive_type_t *const shape_types[] = { &circle_type, &box_type };

static plib_result_t visit_node(const plib_archive_api_t *const api, plib_archive_t *const archive, const char *const name, void *const value)
{
    node_t *const node = (node_t *)value;

    api->begin_object(archive, name);
    api->visit_i32(archive, "value", &node->value);
    api->visit_shared(archive, "next", &node_type, (void **)&node->next);
    return api->end_object(archive);
}

static plib_result_t visit_everything(const plib_archive_api_t *const api, plib_archive_t *const archive, const char *const name, void *const value)
{
    everything_t *const all = (everything_t *)value;
    const plib_archive_type_t *const vec2_type = api->get_basic_type(PLIB_ARCHIVE_VEC2);
    uint32_t version = 0;

    api->begin_object(archive, name);
    api->visit_version(archive, "everything", 2, &version);
    CHECK(version == 2);
    api->visit_bool(archive, "flag", &all->flag);
    api->visit_i8(archive, "i8", &all->i8);
    api->visit_i16(archive, "i16", &all->i16);
    api->visit_i32(archive, "i32", &all->i32);
    api->visit_i64(archive, "i64", &all->i64);
    api->visit_u8(archive, "u8", &all->u8);
    api->visit_u16(archive, "u16", &all->u16);
    api->visit_u32(archive, "u32", &all->u32);
    api->visit_u64(archive, "u64", &all->u64);
    api->visit_f32(archive, "f32", &all->f32);
    api->visit_f64(archive, "f64", &all->f64);
    api->visit_f32(archive, "f32_nan", &all->f32_nan);
    api->visit_f32(archive, "f32_inf", &all->f32_inf);
    api->visit_f32(archive, "f32_negative_zero", &all->f32_negative_zero);
    api->visit_f64(archive, "f64_tiny", &all->f64_tiny);
    api->visit_i32(archive, "plain_int", &all->plain_int);
    api->visit_size(archive, "plain_size", &all->plain_size);
    api->visit_enum(archive, "weapon", &all->weapon, sizeof(all->weapon));
    api->visit_string(archive, "title", all->title, sizeof(all->title));
    api->visit_string_allocated(archive, "motto", &all->motto);
    api->visit_bytes(archive, "blob", all->blob, sizeof(all->blob));
    api->visit_bytes_allocated(archive, "heap_blob", &all->heap_blob, &all->heap_blob_size);
    api->visit_fixed_array(archive, "fixed", api->get_basic_type(PLIB_ARCHIVE_I32), all->fixed, FIXED_COUNT);
    api->visit_array(archive, "monsters", &monster_type, all->monsters, MONSTER_CAPACITY, &all->monster_count);
    api->visit_array_allocated(archive, "samples", api->get_basic_type(PLIB_ARCHIVE_F64), (void **)&all->samples, &all->sample_count);
    api->visit_owned(archive, "owned", vec2_type, (void **)&all->owned);
    api->visit_owned(archive, "owned_null", vec2_type, (void **)&all->owned_null);
    api->visit_shared(archive, "shared_a", vec2_type, (void **)&all->shared_a);
    api->visit_shared(archive, "shared_b", vec2_type, (void **)&all->shared_b);
    api->visit_shared(archive, "shared_null", vec2_type, (void **)&all->shared_null);
    api->visit_polymorphic(archive, "poly_first", true, &all->poly_first, &all->poly_first_type);
    api->visit_polymorphic(archive, "poly_second", false, &all->poly_second, &all->poly_second_type);
    api->visit_polymorphic(archive, "poly_again", true, &all->poly_again, &all->poly_again_type);
    api->visit_polymorphic(archive, "poly_null", false, &all->poly_null, &all->poly_null_type);
    return api->end_object(archive);
}

static const plib_archive_type_t everything_type = { sizeof(plib_archive_type_t), "everything", sizeof(everything_t), visit_everything };

static void make_everything(everything_t *const all)
{
    static const unsigned char blob[BLOB_SIZE] = { 0, 1, 2, 0xFE, 0xFF, 0x80, 0x7F };
    static char heap_blob[] = "hello\0world";
    static char motto[] = "ad astra";
    static double samples[] = { 0.1, -2.5e-300, 1.7976931348623157e308, 3.0 };
    static plib_vec2_t owned = { 1.5f, -2.25f };
    static plib_vec2_t shared = { 3.0f, 4.0f };
    static circle_t circle = { { 1 }, 2.5f };
    static box_t box = { { 2 }, 3.0f, 4.0f };

    memset(all, 0, sizeof(*all));
    all->flag = true;
    all->i8 = INT8_MIN;
    all->i16 = INT16_MIN;
    all->i32 = INT32_MIN;
    all->i64 = INT64_MIN;
    all->u8 = UINT8_MAX;
    all->u16 = UINT16_MAX;
    all->u32 = UINT32_MAX;
    all->u64 = UINT64_MAX;
    all->f32 = 0.1f;
    all->f64 = 1.0 / 3.0;
    all->f32_nan = (float)NAN;
    all->f32_inf = -(float)INFINITY;
    all->f32_negative_zero = -0.0f;
    all->f64_tiny = DBL_MIN / 4.0;
    all->plain_int = -42;
    all->plain_size = 123456789;
    all->weapon = WEAPON_BOW;
    snprintf(all->title, sizeof(all->title), "%s", "  Quote \" back\\slash <xml> & tab\t nl\n \xC3\xA9\xF0\x9F\x8E\xAE ");
    all->motto = motto;
    memcpy(all->blob, blob, sizeof(blob));
    all->heap_blob = heap_blob;
    all->heap_blob_size = sizeof(heap_blob);
    all->fixed[0] = 1;
    all->fixed[1] = -1;
    all->fixed[2] = 1000000;
    all->monster_count = 3;
    all->monsters[0] = (monster_t){ "goblin", 7, { 1.0f, 0.0f } };
    all->monsters[1] = (monster_t){ "", -1, { 0.0f, -0.5f } };
    all->monsters[2] = (monster_t){ "orc chief", 120, { 0.0f, 0.0f } };
    all->samples = samples;
    all->sample_count = 4;
    all->owned = &owned;
    all->shared_a = &shared;
    all->shared_b = &shared;
    all->poly_first = &circle;
    all->poly_first_type = &circle_type;
    all->poly_second = &box;
    all->poly_second_type = &box_type;
    all->poly_again = &circle;
    all->poly_again_type = &circle_type;
}

/** @brief Releases what only this copy has, and with `with_shared` the shared objects too. */
static void release_everything(everything_t *const all, const bool with_shared)
{
    core->release(all->motto);
    core->release(all->heap_blob);
    core->release(all->samples);
    core->release(all->owned);
    core->release(all->poly_second);

    if (with_shared)
    {
        core->release(all->shared_a);
        core->release(all->poly_first);
    }
}

static void compare_everything(const everything_t *const saved, const everything_t *const loaded)
{
    CHECK(loaded->flag);
    CHECK(saved->i8 == loaded->i8 && saved->i16 == loaded->i16 && saved->i32 == loaded->i32 && saved->i64 == loaded->i64);
    CHECK(saved->u8 == loaded->u8 && saved->u16 == loaded->u16 && saved->u32 == loaded->u32 && saved->u64 == loaded->u64);
    CHECK(saved->f32 == loaded->f32 && saved->f64 == loaded->f64);
    CHECK(loaded->f32_nan != loaded->f32_nan);
    CHECK(saved->f32_inf == loaded->f32_inf);
    CHECK(memcmp(&saved->f32_negative_zero, &loaded->f32_negative_zero, sizeof(float)) == 0);
    CHECK(saved->f64_tiny == loaded->f64_tiny);
    CHECK(saved->plain_int == loaded->plain_int && saved->plain_size == loaded->plain_size && saved->weapon == loaded->weapon);
    CHECK(strcmp(saved->title, loaded->title) == 0);
    CHECK(loaded->motto != NULL && strcmp(saved->motto, loaded->motto) == 0);
    CHECK(memcmp(saved->blob, loaded->blob, BLOB_SIZE) == 0);
    CHECK(saved->heap_blob_size == loaded->heap_blob_size && loaded->heap_blob != NULL && memcmp(saved->heap_blob, loaded->heap_blob, saved->heap_blob_size) == 0);
    CHECK(memcmp(saved->fixed, loaded->fixed, sizeof(saved->fixed)) == 0);
    CHECK(saved->monster_count == loaded->monster_count);

    for (int32_t index = 0; index < saved->monster_count; ++index)
    {
        const monster_t *const left = &saved->monsters[index];
        const monster_t *const right = &loaded->monsters[index];

        CHECK(strcmp(left->name, right->name) == 0 && left->health == right->health);
        CHECK(left->position.x == right->position.x && left->position.y == right->position.y);
    }

    CHECK(saved->sample_count == loaded->sample_count && loaded->samples != NULL && memcmp(saved->samples, loaded->samples, (size_t)saved->sample_count * sizeof(double)) == 0);
    CHECK(loaded->owned != NULL && loaded->owned->x == 1.5f && loaded->owned->y == -2.25f);
    CHECK(loaded->owned_null == NULL && loaded->shared_null == NULL);
    CHECK(loaded->shared_a != NULL && loaded->shared_a == loaded->shared_b && loaded->shared_a->y == 4.0f);
    CHECK(loaded->poly_first_type == &circle_type && loaded->poly_first != NULL && ((circle_t *)loaded->poly_first)->radius == 2.5f);
    CHECK(loaded->poly_second_type == &box_type && loaded->poly_second != NULL && ((box_t *)loaded->poly_second)->height == 4.0f);
    CHECK(loaded->poly_again == loaded->poly_first && loaded->poly_again_type == &circle_type);
    CHECK(loaded->poly_null == NULL && loaded->poly_null_type == NULL);
}

/* ========================================================================== */
/* Saving and loading                                                         */
/* ========================================================================== */

static void test_round_trip(plib_archive_config_t config)
{
    everything_t saved;
    everything_t loaded = { 0 };
    everything_t again = { 0 };
    plib_archive_t *writer = NULL;
    plib_archive_t *reader = NULL;
    const void *data = NULL;
    size_t size = 0;

    config.types = shape_types;
    config.type_count = 2;
    make_everything(&saved);

    CHECK(archives->create_writer(core, &config, &writer) == PLIB_OK);
    CHECK(!archives->is_loading(writer) && archives->get_format(writer) == config.format);
    CHECK(visit_everything(archives, writer, "everything", &saved) == PLIB_OK);
    CHECK(visit_everything(archives, writer, "again", &saved) == PLIB_OK);
    CHECK(archives->finish(writer, &data, &size) == PLIB_OK && data != NULL && size > 0);

    CHECK(archives->create_reader(core, &config, data, size, &reader) == PLIB_OK);
    CHECK(archives->is_loading(reader));
    CHECK(visit_everything(archives, reader, "everything", &loaded) == PLIB_OK);
    compare_everything(&saved, &loaded);

    /* Shared objects are the same ones everywhere in an archive, others are copies. */
    CHECK(visit_everything(archives, reader, "again", &again) == PLIB_OK);
    CHECK(again.shared_a == loaded.shared_a && again.poly_first == loaded.poly_first && again.owned != loaded.owned);

    archives->destroy(reader);
    archives->destroy(writer);
    release_everything(&again, false);
    release_everything(&loaded, true);
}

static void test_round_trips(void)
{
    for (int format = 0; format < FORMAT_COUNT; ++format)
    {
        plib_archive_config_t config = make_config((plib_archive_format_t)format);

        test_round_trip(config);
        config.is_big_endian = true;
        config.is_compact = true;
        config.has_no_xml_sizes = true;
        test_round_trip(config);
    }
}

/** @brief Saves a few values and compares the whole text. */
static void check_text(const plib_archive_format_t format, const char *const expected)
{
    const plib_archive_config_t config = make_config(format);
    const plib_archive_type_t *const i32_type = archives->get_basic_type(PLIB_ARCHIVE_I32);
    plib_archive_t *archive = NULL;
    int32_t five = 5;
    int32_t numbers[2] = { 1, 2 };
    int32_t *list = numbers;
    int32_t *empty = NULL;
    int32_t count = 2;
    int32_t empty_count = 0;
    plib_vec2_t position = { 1.5f, 2.0f };
    char text[] = " a<b&c ";
    bool flag = true;
    const void *data = NULL;
    size_t size = 0;

    CHECK(archives->create_writer(core, &config, &archive) == PLIB_OK);
    archives->visit_i32(archive, NULL, &five);
    archives->visit_vec2(archive, "position", &position);
    archives->visit_array_allocated(archive, "list", i32_type, (void **)&list, &count);
    archives->visit_array_allocated(archive, "empty", i32_type, (void **)&empty, &empty_count);
    archives->visit_string(archive, "text", text, sizeof(text));
    archives->visit_bool(archive, "flag", &flag);
    archives->begin_object(archive, "nothing");
    archives->end_object(archive);
    CHECK(archives->finish(archive, &data, &size) == PLIB_OK);
    CHECK(size == strlen(expected) && memcmp(data, expected, size) == 0);
    archives->destroy(archive);
}

static void test_texts(void)
{
    check_text(PLIB_ARCHIVE_JSON,
        "{\n"
        "    \"value0\": 5,\n"
        "    \"position\": {\n"
        "        \"x\": 1.5,\n"
        "        \"y\": 2.0\n"
        "    },\n"
        "    \"list\": [\n"
        "        1,\n"
        "        2\n"
        "    ],\n"
        "    \"empty\": [],\n"
        "    \"text\": \" a<b&c \",\n"
        "    \"flag\": true,\n"
        "    \"nothing\": {}\n"
        "}\n");
    check_text(PLIB_ARCHIVE_XML,
        "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
        "<cereal>\n"
        "\t<value0>5</value0>\n"
        "\t<position>\n"
        "\t\t<x>1.5</x>\n"
        "\t\t<y>2</y>\n"
        "\t</position>\n"
        "\t<list size=\"dynamic\">\n"
        "\t\t<value0>1</value0>\n"
        "\t\t<value1>2</value1>\n"
        "\t</list>\n"
        "\t<empty size=\"dynamic\"/>\n"
        "\t<text xml:space=\"preserve\"> a&lt;b&amp;c </text>\n"
        "\t<flag>true</flag>\n"
        "\t<nothing/>\n"
        "</cereal>\n");
}

static void test_edited_files(void)
{
    monster_t monster = { 0 };
    int32_t *numbers = NULL;
    int32_t count = 0;
    char empty[4] = "xyz";

    /* Another order, more members, and characters written as numbers. */
    plib_archive_t *archive = read_text(PLIB_ARCHIVE_JSON,
        "\xEF\xBB\xBF{ \"m\": { \"position\": {\"y\": 2, \"x\": 1e0, \"ignored\": [1,2,{}]},"
        "  \"health\": 3.0, \"name\": \"\\u00e9\\ud83c\\udfae\\/\" }, \"extra\": null }");

    CHECK(visit_monster(archives, archive, "m", &monster) == PLIB_OK);
    CHECK(monster.health == 3 && monster.position.x == 1.0f && monster.position.y == 2.0f);
    CHECK(strcmp(monster.name, "\xC3\xA9\xF0\x9F\x8E\xAE/") == 0);
    archives->destroy(archive);

    archive = read_text(PLIB_ARCHIVE_XML,
        "<?xml version=\"1.0\"?>\n<!-- by hand -->\n<!DOCTYPE cereal>\n"
        "<cereal>\n  <m type=\"monster\">\n    <health>  12 </health>\n"
        "    <name><![CDATA[<b>]]>&amp;&#65;&#x42;</name>\n"
        "    <position><y>-1</y><!-- c --><x>0.25</x></position>\n  </m>\n"
        "  <list size=\"dynamic\"><a>1</a> <b>2</b>\n<c>3</c></list>\n"
        "  <empty/>\n</cereal>\n");
    memset(&monster, 0, sizeof(monster));
    visit_monster(archives, archive, "m", &monster);
    archives->visit_array_allocated(archive, "list", archives->get_basic_type(PLIB_ARCHIVE_I32), (void **)&numbers, &count);
    CHECK(archives->visit_string(archive, "empty", empty, sizeof(empty)) == PLIB_OK);
    CHECK(monster.health == 12 && monster.position.x == 0.25f && monster.position.y == -1.0f);
    CHECK(strcmp(monster.name, "<b>&AB") == 0);
    CHECK(count == 3 && numbers != NULL && numbers[0] == 1 && numbers[2] == 3);
    CHECK(empty[0] == '\0');
    archives->destroy(archive);
    core->release(numbers);
}

/** @brief Every float comes back exactly, from as few digits as possible. */
static void test_numbers(void)
{
    static const struct
    {
        double value;
        const char *text;
    } samples[] = { { 0.1, "0.1" }, { 30.0, "30.0" }, { 0.00001, "0.00001" }, { 1e-7, "1e-07" }, { 1e300, "1e+300" }, { -0.0, "-0.0" }, { 9999999.5, "9999999.5" }, { 123456789012.0, "123456789012.0" } };

    for (size_t index = 0; index < sizeof(samples) / sizeof(samples[0]); ++index)
    {
        plib_archive_config_t config = make_config(PLIB_ARCHIVE_JSON);
        plib_archive_t *archive = NULL;
        double value = samples[index].value;
        char expected[TEXT_SIZE];
        const void *data = NULL;
        size_t size = 0;

        config.is_compact = true;
        CHECK(archives->create_writer(core, &config, &archive) == PLIB_OK);
        archives->visit_f64(archive, "v", &value);
        CHECK(archives->finish(archive, &data, &size) == PLIB_OK);
        snprintf(expected, sizeof(expected), "{\"v\":%s}", samples[index].text);
        CHECK(size == strlen(expected) && memcmp(data, expected, size) == 0);
        archives->destroy(archive);
    }

    uint32_t bits = 1;

    for (int run = 0; run < 2000; ++run)
    {
        plib_archive_config_t config = make_config((run % 2 == 0) ? PLIB_ARCHIVE_JSON : PLIB_ARCHIVE_XML);
        plib_archive_t *archive = NULL;
        float value = 0.0f;
        float loaded = 0.0f;
        const void *data = NULL;
        size_t size = 0;

        bits = bits * 1664525u + 1013904223u;
        memcpy(&value, &bits, sizeof(value));

        if (value != value)
        {
            continue;
        }

        archives->create_writer(core, &config, &archive);
        archives->visit_f32(archive, NULL, &value);
        archives->finish(archive, &data, &size);

        plib_archive_t *reader = NULL;

        archives->create_reader(core, &config, data, size, &reader);
        CHECK(archives->visit_f32(reader, NULL, &loaded) == PLIB_OK && memcmp(&loaded, &value, sizeof(value)) == 0);
        archives->destroy(reader);
        archives->destroy(archive);
    }
}

static void test_byte_order(void)
{
    plib_archive_config_t config = make_config(PLIB_ARCHIVE_PORTABLE_BINARY);
    plib_archive_t *archive = NULL;
    plib_archive_t *reader = NULL;
    uint32_t value = 0x01020304u;
    uint32_t loaded = 0;
    const void *data = NULL;
    size_t size = 0;

    config.is_big_endian = true;
    archives->create_writer(core, &config, &archive);
    archives->visit_u32(archive, NULL, &value);
    CHECK(archives->finish(archive, &data, &size) == PLIB_OK);
    CHECK(size == 5 && memcmp(data, "\0\1\2\3\4", 5) == 0);

    config.is_big_endian = false; /* the file says which it is */
    CHECK(archives->create_reader(core, &config, data, size, &reader) == PLIB_OK);
    CHECK(archives->visit_u32(reader, NULL, &loaded) == PLIB_OK && loaded == value);
    archives->destroy(reader);
    archives->destroy(archive);
}

/* ========================================================================== */
/* Versions, enumerations, pointers and long arrays                           */
/* ========================================================================== */

typedef struct settings_s
{
    int32_t volume;
    float gamma;
} settings_t;

static plib_result_t visit_settings(const plib_archive_api_t *const api, plib_archive_t *const archive, const char *const name, void *const value)
{
    settings_t *const settings = (settings_t *)value;
    uint32_t version = 0;

    api->begin_object(archive, name);
    api->visit_version(archive, "settings", 2, &version);
    api->visit_i32(archive, "volume", &settings->volume);

    if (version >= 2)
    {
        api->visit_f32(archive, "gamma", &settings->gamma);
    }
    else
    {
        settings->gamma = 2.2f;
    }

    return api->end_object(archive);
}

static void test_versions(void)
{
    settings_t settings = { 0, 0.0f };
    settings_t first = { 10, 1.8f };
    settings_t second = { 20, 2.0f };
    plib_archive_t *archive = read_text(PLIB_ARCHIVE_JSON, "{\"settings\": {\"cereal_class_version\": 1, \"volume\": 80}}");
    plib_archive_t *reader = NULL;
    const void *data = NULL;
    size_t size = 0;

    CHECK(visit_settings(archives, archive, "settings", &settings) == PLIB_OK);
    CHECK(settings.volume == 80 && settings.gamma == 2.2f);
    archives->destroy(archive);

    /* The version is there once. */
    CHECK(archives->create_writer(core, NULL, &archive) == PLIB_OK);
    visit_settings(archives, archive, NULL, &first);
    visit_settings(archives, archive, NULL, &second);
    CHECK(archives->finish(archive, &data, &size) == PLIB_OK && size == 4 + 8 + 8);
    CHECK(archives->create_reader(core, NULL, data, size, &reader) == PLIB_OK);
    visit_settings(archives, reader, NULL, &settings);
    CHECK(settings.volume == 10);
    CHECK(visit_settings(archives, reader, NULL, &settings) == PLIB_OK && settings.volume == 20 && settings.gamma == 2.0f);
    archives->destroy(reader);
    archives->destroy(archive);
}

static void test_enums(void)
{
    uint8_t byte = 200;
    uint16_t half = 60000;
    plib_archive_t *archive = NULL;
    plib_archive_t *reader = NULL;
    const void *data = NULL;
    size_t size = 0;

    archives->create_writer(core, NULL, &archive);
    archives->visit_enum(archive, "a", &byte, sizeof(byte));
    archives->visit_enum(archive, "b", &half, sizeof(half));
    CHECK(archives->finish(archive, &data, &size) == PLIB_OK && size == 8);
    byte = 0;
    half = 0;
    archives->create_reader(core, NULL, data, size, &reader);
    archives->visit_enum(reader, "a", &byte, sizeof(byte));
    CHECK(archives->visit_enum(reader, "b", &half, sizeof(half)) == PLIB_OK && byte == 200 && half == 60000);
    archives->destroy(reader);

    archives->create_reader(core, NULL, data, size, &reader);
    archives->visit_enum(reader, "a", &byte, sizeof(byte));
    CHECK(archives->visit_enum(reader, "b", &byte, sizeof(byte)) == PLIB_ERROR_CORRUPT_DATA && byte == 200);
    archives->destroy(reader);
    archives->destroy(archive);
}

/** @brief Two objects that point to each other, and thousands of shared ones. */
static void test_shared(void)
{
    static node_t nodes[MANY];

    for (int format = 0; format < FORMAT_COUNT; ++format)
    {
        const plib_archive_config_t config = make_config((plib_archive_format_t)format);
        plib_archive_t *writer = NULL;
        plib_archive_t *reader = NULL;
        node_t first = { 1, NULL };
        node_t second = { 2, &first };
        node_t *root = &first;
        node_t *loaded = NULL;
        node_t *previous = NULL;
        const void *data = NULL;
        size_t size = 0;

        first.next = &second;
        archives->create_writer(core, &config, &writer);
        archives->visit_shared(writer, "root", &node_type, (void **)&root);

        for (int32_t index = 0; index < MANY; ++index)
        {
            node_t *const saved = &nodes[index];

            nodes[index] = (node_t){ index, (index > 0) ? &nodes[index - 1] : NULL };
            archives->visit_shared(writer, NULL, &node_type, (void **)&saved);
        }

        CHECK(archives->finish(writer, &data, &size) == PLIB_OK);
        CHECK(archives->create_reader(core, &config, data, size, &reader) == PLIB_OK);
        CHECK(archives->visit_shared(reader, "root", &node_type, (void **)&loaded) == PLIB_OK);
        CHECK(loaded != NULL && loaded->value == 1 && loaded->next->value == 2 && loaded->next->next == loaded);
        core->release(loaded->next);
        core->release(loaded);

        for (int32_t index = 0; index < MANY; ++index)
        {
            archives->visit_shared(reader, NULL, &node_type, (void **)&loaded);

            if (loaded == NULL || loaded->value != index || loaded->next != previous)
            {
                CHECK(!"a shared object is wrong");
                break;
            }

            core->release(previous);
            previous = loaded;
        }

        core->release(previous);
        CHECK(archives->get_result(reader) == PLIB_OK);
        archives->destroy(reader);
        archives->destroy(writer);
    }
}

static void test_long_arrays(void)
{
    static int32_t saved[MANY];
    int32_t *pointer = saved;
    int32_t *loaded = NULL;
    int32_t count = MANY;
    int32_t loaded_count = 0;

    for (int32_t index = 0; index < MANY; ++index)
    {
        saved[index] = index * 7;
    }

    for (int format = 0; format < FORMAT_COUNT; ++format)
    {
        const plib_archive_config_t config = make_config((plib_archive_format_t)format);
        plib_archive_t *writer = NULL;
        plib_archive_t *reader = NULL;
        const void *data = NULL;
        size_t size = 0;

        archives->create_writer(core, &config, &writer);
        archives->visit_array_allocated(writer, "list", archives->get_basic_type(PLIB_ARCHIVE_I32), (void **)&pointer, &count);
        CHECK(archives->finish(writer, &data, &size) == PLIB_OK);
        archives->create_reader(core, &config, data, size, &reader);
        CHECK(archives->visit_array_allocated(reader, "list", archives->get_basic_type(PLIB_ARCHIVE_I32), (void **)&loaded, &loaded_count) == PLIB_OK);
        CHECK(loaded_count == MANY && loaded != NULL && memcmp(loaded, saved, sizeof(saved)) == 0);
        core->release(loaded);
        archives->destroy(reader);

        /* A container of one's own. */
        int64_t sum = 0;

        archives->create_reader(core, &config, data, size, &reader);
        archives->begin_array(reader, "list", &loaded_count);

        for (int32_t index = 0; index < loaded_count; ++index)
        {
            int32_t number = 0;

            archives->visit_i32(reader, NULL, &number);
            sum += number;
        }

        CHECK(archives->end_array(reader) == PLIB_OK && sum == (int64_t)7 * MANY * (MANY - 1) / 2);
        archives->destroy(reader);
        archives->destroy(writer);
    }
}

/* ========================================================================== */
/* Damage and mistakes                                                        */
/* ========================================================================== */

static void test_damaged_texts(void)
{
    static const struct
    {
        plib_archive_format_t format;
        const char *text;
    } samples[] = {
        { PLIB_ARCHIVE_JSON, "" },
        { PLIB_ARCHIVE_JSON, "{" },
        { PLIB_ARCHIVE_JSON, "[1]" },
        { PLIB_ARCHIVE_JSON, "{\"a\": [1, 2,]}" },
        { PLIB_ARCHIVE_JSON, "{\"a\" 1}" },
        { PLIB_ARCHIVE_JSON, "{\"a\": 1} x" },
        { PLIB_ARCHIVE_JSON, "{\"a\": \"b" },
        { PLIB_ARCHIVE_JSON, "{\"a\": \"b\\" },
        { PLIB_ARCHIVE_JSON, "{\"a\": \"\\ud83c\"}" },
        { PLIB_ARCHIVE_JSON, "{\"a\": \"\\u12\"}" },
        { PLIB_ARCHIVE_JSON, "{\"a\": trie}" },
        { PLIB_ARCHIVE_XML, "" },
        { PLIB_ARCHIVE_XML, "<cereal>" },
        { PLIB_ARCHIVE_XML, "<cereal><a>1</b></cereal>" },
        { PLIB_ARCHIVE_XML, "<other/>" },
        { PLIB_ARCHIVE_XML, "<cereal><a>&what;</a></cereal>" },
        { PLIB_ARCHIVE_XML, "<cereal><a>&#x110000;</a></cereal>" },
        { PLIB_ARCHIVE_XML, "<cereal><a>x<b/></a></cereal>" },
        { PLIB_ARCHIVE_XML, "<cereal><a b=1/></cereal>" },
        { PLIB_ARCHIVE_XML, "<cereal><!-- </cereal>" },
        { PLIB_ARCHIVE_XML, "<cereal/><cereal/>" },
    };

    for (size_t index = 0; index < sizeof(samples) / sizeof(samples[0]); ++index)
    {
        const plib_archive_config_t config = make_config(samples[index].format);
        plib_archive_t *archive = NULL;

        CHECK(archives->create_reader(core, &config, samples[index].text, strlen(samples[index].text), &archive) == PLIB_ERROR_CORRUPT_DATA);
        CHECK(archive == NULL);
    }
}

static void test_wrong_values(void)
{
    static const char *const not_an_i32[] = { "{\"a\": \"12\"}", "{\"a\": 1.5}", "{\"a\": true}", "{\"a\": null}", "{\"a\": {}}", "{\"a\": 3000000000}", "{\"a\": 1e99}", "{\"a\": 99999999999999999999}", "{\"a\": --1}" };
    int32_t number = 7;
    uint8_t small = 7;
    char tiny[4] = "";

    for (size_t index = 0; index < sizeof(not_an_i32) / sizeof(not_an_i32[0]); ++index)
    {
        plib_archive_t *const archive = read_text(PLIB_ARCHIVE_JSON, not_an_i32[index]);

        CHECK(archives->visit_i32(archive, "a", &number) == PLIB_ERROR_CORRUPT_DATA && number == 7);
        archives->destroy(archive);
    }

    plib_archive_t *archive = read_text(PLIB_ARCHIVE_JSON, "{\"a\": 1}");

    CHECK(archives->visit_i32(archive, "b", &number) == PLIB_ERROR_NOT_FOUND);
    CHECK(strstr(archives->get_message(archive), "'b'") != NULL);
    CHECK(archives->visit_i32(archive, "a", &number) == PLIB_ERROR_NOT_FOUND && number == 7); /* the first error stays */
    archives->destroy(archive);

    archive = read_text(PLIB_ARCHIVE_JSON, "{\"a\": 300}");
    CHECK(archives->visit_u8(archive, "a", &small) == PLIB_ERROR_CORRUPT_DATA && small == 7);
    archives->destroy(archive);

    archive = read_text(PLIB_ARCHIVE_JSON, "{\"a\": -1}");
    CHECK(archives->visit_u8(archive, "a", &small) == PLIB_ERROR_CORRUPT_DATA && small == 7);
    archives->destroy(archive);

    archive = read_text(PLIB_ARCHIVE_JSON, "{\"a\": \"too long\"}");
    CHECK(archives->visit_string(archive, "a", tiny, sizeof(tiny)) == PLIB_ERROR_CAPACITY);
    archives->destroy(archive);

    archive = read_text(PLIB_ARCHIVE_JSON, "{\"a\": [1, 2, 3]}");
    int32_t few[2] = { 0, 0 };
    int32_t count = 0;

    CHECK(archives->visit_array(archive, "a", archives->get_basic_type(PLIB_ARCHIVE_I32), few, 2, &count) == PLIB_ERROR_CAPACITY && count == 0);
    archives->destroy(archive);

    archive = read_text(PLIB_ARCHIVE_JSON, "{\"p\": {\"polymorphic_id\": 2147483649, \"polymorphic_name\": \"dragon\", \"ptr_wrapper\": {\"valid\": 1, \"data\": {}}}}");
    void *pointer = NULL;
    const plib_archive_type_t *type = NULL;

    CHECK(archives->visit_polymorphic(archive, "p", false, &pointer, &type) == PLIB_ERROR_UNSUPPORTED && pointer == NULL);
    archives->destroy(archive);

    /* C++ cereal leaves out the name of a pointer's own type. */
    archive = read_text(PLIB_ARCHIVE_JSON, "{\"p\": {\"polymorphic_id\": 1073741824, \"ptr_wrapper\": {\"valid\": 1, \"data\": {\"width\": 2, \"height\": 3}}}}");
    type = &box_type;
    CHECK(archives->visit_polymorphic(archive, "p", false, &pointer, &type) == PLIB_OK && pointer != NULL && ((box_t *)pointer)->height == 3.0f);
    archives->destroy(archive);
    core->release(pointer);

    archive = read_text(PLIB_ARCHIVE_JSON, "{\"s\": {\"ptr_wrapper\": {\"id\": 5}}}");
    CHECK(archives->visit_shared(archive, "s", &box_type, &pointer) == PLIB_ERROR_CORRUPT_DATA && pointer == NULL);
    archives->destroy(archive);
}

static void test_damaged_binary(void)
{
    static const unsigned char huge[9] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x7F, 0 };
    plib_archive_t *archive = NULL;
    int32_t number = 0;
    int32_t count = 5;
    char *text = NULL;
    void *elements = NULL;

    archives->create_reader(core, NULL, huge, 2, &archive);
    CHECK(archives->visit_i32(archive, NULL, &number) == PLIB_ERROR_CORRUPT_DATA);
    archives->destroy(archive);

    archives->create_reader(core, NULL, huge, sizeof(huge), &archive);
    CHECK(archives->visit_string_allocated(archive, NULL, &text) == PLIB_ERROR_CORRUPT_DATA && text == NULL);
    archives->destroy(archive);

    archives->create_reader(core, NULL, huge, sizeof(huge), &archive);
    CHECK(archives->visit_array_allocated(archive, NULL, &monster_type, &elements, &count) == PLIB_ERROR_CORRUPT_DATA && elements == NULL);
    archives->destroy(archive);

    archives->create_reader(core, NULL, huge, sizeof(huge), &archive);
    CHECK(archives->begin_array(archive, NULL, &count) == PLIB_ERROR_CORRUPT_DATA && count == 0);
    archives->destroy(archive);
}

typedef struct link_s
{
    struct link_s *next;
} link_t;

static plib_result_t visit_link(const plib_archive_api_t *api, plib_archive_t *archive, const char *name, void *value);

static const plib_archive_type_t link_type = { sizeof(plib_archive_type_t), "link", sizeof(link_t), visit_link };

static plib_result_t visit_link(const plib_archive_api_t *const api, plib_archive_t *const archive, const char *const name, void *const value)
{
    api->begin_object(archive, name);
    api->visit_owned(archive, "next", &link_type, (void **)&((link_t *)value)->next);
    return api->end_object(archive);
}

static void release_links(link_t *link)
{
    while (link != NULL)
    {
        link_t *const next = link->next;

        core->release(link);
        link = next;
    }
}

/** @brief A file can't make loading go so deep that the stack ends, and saving stops at the same depth. */
static void test_depth(void)
{
    static unsigned char ones[MANY];
    static char text[MANY];
    static link_t links[MANY];

    memset(ones, 1, sizeof(ones));
    memset(text, '[', sizeof(text));
    memcpy(text, "{\"a\":", 5);

    for (int32_t index = 0; index + 1 < MANY; ++index)
    {
        links[index].next = &links[index + 1];
    }

    for (int format = 0; format < FORMAT_COUNT; ++format)
    {
        const plib_archive_config_t config = make_config((plib_archive_format_t)format);
        plib_archive_t *archive = NULL;
        plib_archive_t *reader = NULL;
        const void *data = NULL;
        size_t size = 0;
        link_t *loaded = NULL;
        link_t *const saved = links;

        archives->create_writer(core, &config, &archive);
        CHECK(archives->visit_owned(archive, "root", &link_type, (void **)&saved) == PLIB_ERROR_CAPACITY);
        archives->destroy(archive);

        /* What can be saved can be loaded: each link takes 3 of the depth. */
        link_t *const allowed = &links[MANY - PLIB_ARCHIVE_MAX_DEPTH / 3];

        archives->create_writer(core, &config, &archive);
        archives->visit_owned(archive, "root", &link_type, (void **)&allowed);
        CHECK(archives->finish(archive, &data, &size) == PLIB_OK);
        CHECK(archives->create_reader(core, &config, data, size, &reader) == PLIB_OK);
        CHECK(archives->visit_owned(reader, "root", &link_type, (void **)&loaded) == PLIB_OK);
        release_links(loaded);
        archives->destroy(reader);
        archives->destroy(archive);
    }

    plib_archive_config_t config = make_config(PLIB_ARCHIVE_BINARY);
    plib_archive_t *archive = NULL;
    link_t *loaded = NULL;

    archives->create_reader(core, &config, ones, sizeof(ones), &archive);
    CHECK(archives->visit_owned(archive, NULL, &link_type, (void **)&loaded) == PLIB_ERROR_CORRUPT_DATA);
    archives->destroy(archive);
    release_links(loaded);

    config.format = PLIB_ARCHIVE_JSON;
    CHECK(archives->create_reader(core, &config, text, sizeof(text), &archive) == PLIB_ERROR_CORRUPT_DATA);
}

static plib_result_t visit_refused(const plib_archive_api_t *const api, plib_archive_t *const archive, const char *const name, void *const value)
{
    (void)api;
    (void)archive;
    (void)name;
    (void)value;
    return PLIB_ERROR_VERSION_MISMATCH;
}

static void test_mistakes(void)
{
    static const plib_archive_type_t refused_type = { sizeof(plib_archive_type_t), "refused", 4, visit_refused };
    static const plib_archive_type_t *const twice[] = { &box_type, &box_type };
    plib_archive_config_t config = make_config(PLIB_ARCHIVE_JSON);
    plib_archive_t *archive = NULL;
    const void *data = &config;
    size_t size = 5;
    int32_t number = 1;
    const int errors = host.errors;

    CHECK(archives->create_writer(NULL, NULL, &archive) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(archives->create_writer(core, NULL, NULL) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(archives->create_reader(core, NULL, NULL, 3, &archive) == PLIB_ERROR_INVALID_ARGUMENT && archive == NULL);
    config.types = twice;
    config.type_count = 2;
    CHECK(archives->create_writer(core, &config, &archive) == PLIB_ERROR_INVALID_ARGUMENT);
    config = make_config((plib_archive_format_t)9);
    CHECK(archives->create_writer(core, &config, &archive) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(host.errors > errors);

    archives->destroy(NULL);
    CHECK(archives->visit_i32(NULL, "a", &number) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(archives->visit_vec2(NULL, "a", NULL) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(archives->begin_array(NULL, "a", NULL) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(archives->visit_polymorphic(NULL, "a", false, NULL, NULL) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(archives->finish(NULL, &data, &size) == PLIB_ERROR_INVALID_ARGUMENT && data == NULL && size == 0);
    CHECK(archives->get_result(NULL) == PLIB_ERROR_INVALID_ARGUMENT && archives->get_message(NULL) != NULL);
    CHECK(!archives->is_loading(NULL) && archives->get_user(NULL) == NULL);
    CHECK(archives->get_basic_type((plib_archive_basic_t)99) == NULL);

    config = make_config(PLIB_ARCHIVE_JSON);
    archives->create_writer(core, &config, &archive);
    archives->begin_object(archive, "open");
    CHECK(archives->finish(archive, &data, &size) == PLIB_ERROR_INVALID_ARGUMENT && data == NULL);
    archives->destroy(archive);

    archives->create_writer(core, &config, &archive);
    CHECK(archives->end_object(archive) == PLIB_ERROR_INVALID_ARGUMENT);
    archives->destroy(archive);

    archives->create_writer(core, &config, &archive);
    CHECK(archives->finish(archive, NULL, NULL) == PLIB_OK && archives->finish(archive, &data, &size) == PLIB_OK && size == 3);
    CHECK(archives->visit_i32(archive, "late", &number) == PLIB_ERROR_INVALID_ARGUMENT);
    archives->destroy(archive);

    archives->create_writer(core, &config, &archive);
    CHECK(archives->visit_i32(archive, "a", NULL) == PLIB_ERROR_INVALID_ARGUMENT);
    archives->destroy(archive);

    archives->create_writer(core, &config, &archive);
    CHECK(archives->fail(archive, PLIB_ERROR_CORRUPT_DATA, "health must be positive") == PLIB_ERROR_CORRUPT_DATA);
    CHECK(strcmp(archives->get_message(archive), "health must be positive") == 0);
    archives->destroy(archive);

    /* An error that only the visit function returns counts too. */
    archives->create_writer(core, &config, &archive);
    CHECK(archives->visit_fixed_array(archive, "a", &refused_type, &number, 1) == PLIB_ERROR_VERSION_MISMATCH);
    archives->destroy(archive);

    config.format = PLIB_ARCHIVE_XML;
    archives->create_writer(core, &config, &archive);
    CHECK(archives->visit_i32(archive, "two words", &number) == PLIB_ERROR_INVALID_ARGUMENT);
    archives->destroy(archive);
}

/* ========================================================================== */
/* Files, pieces and memory                                                   */
/* ========================================================================== */

typedef struct pieces_s
{
    size_t size;
    bool is_full;
} pieces_t;

static bool take_piece(void *const user, const void *const data, const size_t size)
{
    pieces_t *const pieces = (pieces_t *)user;

    (void)data;
    pieces->size += size;
    return !pieces->is_full;
}

static void test_files(void)
{
    static const char path[] = "test_archive.tmp";
    everything_t saved;

    make_everything(&saved);

    for (int format = 0; format < FORMAT_COUNT; ++format)
    {
        plib_archive_config_t config = make_config((plib_archive_format_t)format);
        everything_t loaded = { 0 };
        plib_archive_t *whole = NULL;
        plib_archive_t *in_pieces = NULL;
        pieces_t pieces = { 0, false };
        size_t size = 0;

        config.types = shape_types;
        config.type_count = 2;
        CHECK(archives->write_file(core, &config, path, &everything_type, &saved) == PLIB_OK);
        CHECK(archives->write_file(core, &config, path, &everything_type, &saved) == PLIB_OK); /* over the old one */
        CHECK(archives->read_file(core, &config, path, &everything_type, &loaded) == PLIB_OK);
        compare_everything(&saved, &loaded);
        release_everything(&loaded, true);
        CHECK(remove(path) == 0);

        archives->create_writer(core, &config, &whole);
        visit_everything(archives, whole, "data", &saved);
        CHECK(archives->finish(whole, NULL, &size) == PLIB_OK);
        config.write = take_piece;
        config.user = &pieces;
        archives->create_writer(core, &config, &in_pieces);
        CHECK(archives->get_user(in_pieces) == &pieces);
        visit_everything(archives, in_pieces, "data", &saved);
        CHECK(archives->finish(in_pieces, NULL, NULL) == PLIB_OK && pieces.size == size && size > 0);
        archives->destroy(in_pieces);
        archives->destroy(whole);

        pieces.is_full = true;
        archives->create_writer(core, &config, &in_pieces);
        visit_everything(archives, in_pieces, "data", &saved);
        CHECK(archives->finish(in_pieces, NULL, NULL) == PLIB_ERROR_PLATFORM);
        archives->destroy(in_pieces);
    }

    CHECK(archives->read_file(core, NULL, "does/not/exist.bin", &monster_type, &saved.monsters[0]) == PLIB_ERROR_NOT_FOUND);
    CHECK(archives->write_file(core, NULL, "does/not/exist.bin", &monster_type, &saved.monsters[0]) == PLIB_ERROR_PLATFORM);
    CHECK(archives->write_file(core, NULL, NULL, &monster_type, &saved.monsters[0]) == PLIB_ERROR_INVALID_ARGUMENT);
}

/** @brief Running out of memory at any point is reported, and nothing stays behind. */
static void test_out_of_memory(void)
{
    everything_t saved;

    make_everything(&saved);

    for (int format = 0; format < FORMAT_COUNT; ++format)
    {
        plib_archive_config_t config = make_config((plib_archive_format_t)format);
        plib_result_t result = PLIB_ERROR_OUT_OF_MEMORY;
        const size_t blocks = get_blocks();
        int allowed = 0;

        config.types = shape_types;
        config.type_count = 2;

        for (; result != PLIB_OK && allowed < 1000; ++allowed)
        {
            everything_t loaded = { 0 };
            plib_archive_t *writer = NULL;
            plib_archive_t *reader = NULL;
            const void *data = NULL;
            size_t size = 0;

            host.allowed = allowed;
            result = archives->create_writer(core, &config, &writer);

            if (result == PLIB_OK)
            {
                visit_everything(archives, writer, "all", &saved);
                result = archives->finish(writer, &data, &size);
            }

            if (result == PLIB_OK)
            {
                result = archives->create_reader(core, &config, data, size, &reader);
            }

            if (result == PLIB_OK)
            {
                result = visit_everything(archives, reader, "all", &loaded);
            }

            host.allowed = -1;
            archives->destroy(reader);
            archives->destroy(writer);
            release_everything(&loaded, true);
            CHECK(result == PLIB_OK || result == PLIB_ERROR_OUT_OF_MEMORY);
            CHECK(get_blocks() == blocks);
        }

        CHECK(result == PLIB_OK && allowed > 10);
    }
}

/* ========================================================================== */
/* raylib's types                                                             */
/* ========================================================================== */

typedef struct scene_s
{
    Vector2 vector2;
    Vector3 vector3;
    Vector4 vector4;
    Matrix matrix;
    Color tint;
    Rectangle bounds;
    Camera2D camera2d;
    Camera3D camera3d;
    Ray ray;
    BoundingBox box;
    Transform transform;
    Image image;
    Image empty_image;
    Color palette[3];
} scene_t;

static plib_result_t visit_scene(const plib_archive_api_t *const api, plib_archive_t *const archive, const char *const name, void *const value)
{
    scene_t *const scene = (scene_t *)value;

    api->begin_object(archive, name);
    plib_archive_visit_vector2(api, archive, "vector2", &scene->vector2);
    plib_archive_visit_vector3(api, archive, "vector3", &scene->vector3);
    plib_archive_visit_vector4(api, archive, "vector4", &scene->vector4);
    plib_archive_visit_matrix(api, archive, "matrix", &scene->matrix);
    plib_archive_visit_color(api, archive, "tint", &scene->tint);
    plib_archive_visit_rectangle(api, archive, "bounds", &scene->bounds);
    plib_archive_visit_camera2d(api, archive, "camera2d", &scene->camera2d);
    plib_archive_visit_camera3d(api, archive, "camera3d", &scene->camera3d);
    plib_archive_visit_ray(api, archive, "ray", &scene->ray);
    plib_archive_visit_bounding_box(api, archive, "box", &scene->box);
    plib_archive_visit_transform(api, archive, "transform", &scene->transform);
    plib_archive_visit_image(api, archive, "image", &scene->image);
    plib_archive_visit_image(api, archive, "empty_image", &scene->empty_image);
    api->visit_fixed_array(archive, "palette", plib_archive_raylib_get_type(PLIB_ARCHIVE_RAYLIB_COLOR), scene->palette, 3);
    return api->end_object(archive);
}

static const plib_archive_type_t scene_type = { sizeof(plib_archive_type_t), "scene", sizeof(scene_t), visit_scene };

static scene_t make_scene(void)
{
    scene_t scene = {
        .vector2 = { 1.5f, -2.0f },
        .vector3 = { 0.1f, 0.2f, 0.3f },
        .vector4 = { 1.0f, 2.0f, 3.0f, 4.0f },
        .matrix = { 0.1f, 1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 7.0f, 8.0f, 9.0f, 10.0f, 11.0f, 12.0f, 13.0f, 14.0f, 15.0f },
        .tint = { 102, 191, 255, 255 },
        .bounds = { 10.0f, 20.0f, 300.0f, 400.0f },
        .camera2d = { { 400.0f, 225.0f }, { 1.0f, 2.0f }, 45.0f, 1.5f },
        .camera3d = { { 10.0f, 11.0f, 12.0f }, { 1.0f, 2.0f, 3.0f }, { 0.0f, 1.0f, 0.0f }, 45.0f, CAMERA_ORTHOGRAPHIC },
        .ray = { { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, -1.0f } },
        .box = { { -1.0f, -2.0f, -3.0f }, { 1.0f, 2.0f, 3.0f } },
        .transform = { { 1.0f, 2.0f, 3.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 1.0f, 2.0f, 1.0f } },
        .palette = { { 1, 0, 0, 255 }, { 0, 1, 0, 255 }, { 1, 2, 3, 4 } },
    };

    scene.image = GenImageGradientLinear(16, 8, 0, RED, BLUE);
    ImageMipmaps(&scene.image);
    return scene;
}

static void test_raylib_types(void)
{
    static const char path[] = "test_archive_raylib.tmp";
    scene_t saved = make_scene();
    int pixel_bytes = 0;

    CHECK(saved.image.mipmaps > 1);

    for (int level = 0, width = 16, height = 8; level < saved.image.mipmaps; ++level)
    {
        pixel_bytes += GetPixelDataSize(width, height, saved.image.format);
        width = (width > 1) ? width / 2 : 1;
        height = (height > 1) ? height / 2 : 1;
    }

    for (int format = 0; format < FORMAT_COUNT; ++format)
    {
        const plib_archive_config_t config = make_config((plib_archive_format_t)format);
        scene_t loaded = { 0 };

        CHECK(archives->write_file(core, &config, path, &scene_type, &saved) == PLIB_OK);
        CHECK(archives->read_file(core, &config, path, &scene_type, &loaded) == PLIB_OK);
        CHECK(memcmp(&saved, &loaded, offsetof(scene_t, image)) == 0);
        CHECK(memcmp(saved.palette, loaded.palette, sizeof(saved.palette)) == 0);
        CHECK(loaded.image.width == 16 && loaded.image.height == 8 && loaded.image.mipmaps == saved.image.mipmaps && loaded.image.format == saved.image.format);
        CHECK(loaded.image.data != NULL && memcmp(saved.image.data, loaded.image.data, (size_t)pixel_bytes) == 0);
        CHECK(loaded.empty_image.data == NULL && loaded.empty_image.width == 0);
        UnloadImage(loaded.image);
        remove(path);
    }

    UnloadImage(saved.image);
}

/** @brief Sizes from a damaged file must not overflow, loop for long, or leave pixels behind. */
static void test_damaged_images(void)
{
    static const char *const images[] = {
        "{\"i\":{\"width\":65536,\"height\":65536,\"mipmaps\":1,\"format\":7,\"data\":\"\"}}",
        "{\"i\":{\"width\":2147483647,\"height\":2147483647,\"mipmaps\":1,\"format\":7,\"data\":\"\"}}",
        "{\"i\":{\"width\":-1,\"height\":4,\"mipmaps\":1,\"format\":7,\"data\":\"\"}}",
        "{\"i\":{\"width\":4,\"height\":4,\"mipmaps\":2147483647,\"format\":7,\"data\":\"\"}}",
        "{\"i\":{\"width\":4,\"height\":4,\"mipmaps\":1,\"format\":99,\"data\":\"\"}}",
        "{\"i\":{\"width\":4,\"height\":4,\"mipmaps\":1,\"format\":7,\"data\":\"AAAA\"}}",
    };

    for (size_t index = 0; index < sizeof(images) / sizeof(images[0]); ++index)
    {
        plib_archive_t *const archive = read_text(PLIB_ARCHIVE_JSON, images[index]);
        Image image = { 0 };

        CHECK(plib_archive_visit_image(archives, archive, "i", &image) == PLIB_ERROR_CORRUPT_DATA);
        CHECK(image.data == NULL && image.width == 0);
        archives->destroy(archive);
    }

    CHECK(plib_archive_visit_image(NULL, NULL, "i", NULL) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(plib_archive_raylib_get_type((plib_archive_raylib_t)99) == NULL);
}

int main(void)
{
    const plib_core_config_t config = {
        .struct_size = sizeof(config),
        .user = &host,
        .allocate = host_allocate,
        .release = host_release,
        .log = host_log,
    };

    CHECK(plib_core_init(&config) == PLIB_OK);
    SetTraceLogLevel(LOG_NONE);
    core = plib_core_get_api();
    archives = plib_archive_get_api();

    test_round_trips();
    test_texts();
    test_edited_files();
    test_numbers();
    test_byte_order();
    test_versions();
    test_shared();
    test_long_arrays();
    CHECK(host.errors == 0 && host.warnings == 0); /* so far nothing went wrong */

    test_enums();
    test_damaged_texts();
    test_wrong_values();
    test_damaged_binary();
    test_depth();
    CHECK(host.warnings > 0);
    test_mistakes();
    test_files();
    test_out_of_memory();
    test_raylib_types();
    test_damaged_images();

    CHECK(plib_core_shutdown() == 0);
    printf("%d/%d checks passed\n", checks_run - checks_failed, checks_run);
    return checks_failed == 0 ? 0 : 1;
}
