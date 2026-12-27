/**
 * @file petelib_archive_api.c
 * @brief Archives: binary formats, values, arrays and pointers (see petelib_archive_api.h).
 *
 * JSON and XML are in petelib_archive_text.c.
 *
 * Based on cereal, Copyright (c) 2014 Randolph Voorhies, Shane Grant, and its C version,
 * Copyright (c) 2026 the cereal C99 port contributors.  BSD 3-Clause licence: see
 * THIRD_PARTY_NOTICES.md.
 */

#include <errno.h>
#include <float.h>
#include <locale.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

#include "petelib_archive_internal.h"
#include "petelib_internal.h"
#include "petelib_os.h"

#define FIRST_CAPACITY 64
#define FIRST_ELEMENTS 256               /* an array's first allocation; it grows as elements arrive */
#define WRITE_SIZE ((size_t)(64 * 1024)) /* the pieces for `write` in the config */
#define NUMBER_SIZE 64
#define FLOAT_DIGITS 9 /* enough for every float, and below for every double */
#define DOUBLE_DIGITS 17
#define FIRST_PLAIN_EXPONENT (-5) /* smaller numbers are written like 1e-7 */
#define LARGEST_I64 9.2e18        /* doubles that surely fit */
#define LARGEST_U64 1.8e19
#define NEW_EXTENSION ".new"

/* What cereal calls things in its files. */
#define VERSION_NAME "cereal_class_version"
#define WRAPPER_NAME "ptr_wrapper"
#define VALID_NAME "valid"
#define ID_NAME "id"
#define DATA_NAME "data"
#define TYPE_ID_NAME "polymorphic_id"
#define TYPE_NAME_NAME "polymorphic_name"
#define IS_NEW 0x80000000u           /* with an id: the object or the type's name follows */
#define IS_DECLARED_TYPE 0x40000000u /* C++ cereal leaves out the name of the pointer's own type */

/* ========================================================================== */
/* Errors and memory                                                          */
/* ========================================================================== */

bool plib_archive_set_error(plib_archive_t *const archive, const plib_result_t result, const char *const format, ...)
{
    if (archive->result == PLIB_OK)
    {
        va_list arguments;

        archive->result = result;
        va_start(arguments, format);
        vsnprintf(archive->message, sizeof(archive->message), format, arguments);
        va_end(arguments);
        archive->core->log((result == PLIB_ERROR_INVALID_ARGUMENT) ? PLIB_LOG_ERROR : PLIB_LOG_WARNING, PLIB_ARCHIVE_API_NAME, archive->message);
    }

    return false;
}

const char *plib_archive_show_name(const char *const name)
{
    return (name != NULL) ? name : "a value without a name";
}

static void *allocate(plib_archive_t *const archive, const size_t size)
{
    void *const memory = plib_internal_allocate(archive->core, PLIB_ARCHIVE_API_NAME, size);

    if (memory == NULL)
    {
        plib_archive_set_error(archive, PLIB_ERROR_OUT_OF_MEMORY, "out of memory");
    }

    return memory;
}

bool plib_archive_reserve(plib_archive_t *const archive, void **const items, size_t *const capacity, const size_t needed, const size_t item_size)
{
    size_t new_capacity = (*capacity > 0) ? *capacity : FIRST_CAPACITY;

    if (needed <= *capacity)
    {
        return true;
    }

    while (new_capacity < needed && new_capacity <= SIZE_MAX / 2)
    {
        new_capacity *= 2;
    }

    void *const new_items = (new_capacity >= needed && new_capacity <= SIZE_MAX / item_size) ? archive->core->allocate(new_capacity * item_size, 0, PLIB_ARCHIVE_API_NAME) : NULL;

    if (new_items == NULL)
    {
        return plib_archive_set_error(archive, PLIB_ERROR_OUT_OF_MEMORY, "out of memory");
    }

    if (*items != NULL)
    {
        memcpy(new_items, *items, *capacity * item_size);
        archive->core->release(*items);
    }

    *items = new_items;
    *capacity = new_capacity;
    return true;
}

bool plib_archive_append(plib_archive_t *const archive, plib_archive_buffer_t *const buffer, const void *const data, const size_t size)
{
    void *bytes = buffer->data;

    if (size == 0)
    {
        return true;
    }

    if (size > SIZE_MAX - buffer->size)
    {
        return plib_archive_set_error(archive, PLIB_ERROR_OUT_OF_MEMORY, "out of memory");
    }

    if (!plib_archive_reserve(archive, &bytes, &buffer->capacity, buffer->size + size, 1))
    {
        return false;
    }

    buffer->data = (unsigned char *)bytes;
    memcpy(buffer->data + buffer->size, data, size);
    buffer->size += size;
    return true;
}

/** @brief Hands the output to `write` in the config, if there is one. */
static bool flush(plib_archive_t *const archive)
{
    if (archive->config.write == NULL || archive->out.size == 0)
    {
        return true;
    }

    const size_t size = archive->out.size;

    archive->out.size = 0;
    return archive->config.write(archive->config.user, archive->out.data, size) || plib_archive_set_error(archive, PLIB_ERROR_PLATFORM, "the bytes could not be written");
}

bool plib_archive_write(plib_archive_t *const archive, const void *const data, const size_t size)
{
    return plib_archive_append(archive, &archive->out, data, size) && (archive->out.size < WRITE_SIZE || flush(archive));
}

/* ========================================================================== */
/* Archives                                                                   */
/* ========================================================================== */

static bool is_text(const plib_archive_t *const archive)
{
    return archive->config.format == PLIB_ARCHIVE_JSON || archive->config.format == PLIB_ARCHIVE_XML;
}

static bool is_little_endian(void)
{
    const uint16_t probe = 1;

    return *(const unsigned char *)&probe == 1;
}

static bool is_type(const plib_archive_type_t *const type)
{
    return type != NULL && type->struct_size >= sizeof(*type) && type->name != NULL && type->size > 0 && type->visit != NULL;
}

/** @brief A type can have several descriptions, for example one in each library. */
static bool is_same_type(const plib_archive_type_t *const left, const plib_archive_type_t *const right)
{
    return left == right || (left->size == right->size && strcmp(left->name, right->name) == 0);
}

static bool is_config(const plib_archive_config_t *const config)
{
    if (config->struct_size < sizeof(*config) || (int)config->format < (int)PLIB_ARCHIVE_BINARY || (int)config->format > (int)PLIB_ARCHIVE_XML || config->indent_size < 0 || config->float_digits < 0 || config->float_digits > DOUBLE_DIGITS || config->type_count < 0 || (config->type_count > 0 && config->types == NULL))
    {
        return false;
    }

    if (config->indent_character != '\0' && config->indent_character != ' ' && config->indent_character != '\t')
    {
        return false;
    }

    for (int32_t index = 0; index < config->type_count; ++index)
    {
        if (!is_type(config->types[index]))
        {
            return false;
        }

        for (int32_t other = 0; other < index; ++other)
        {
            if (strcmp(config->types[index]->name, config->types[other]->name) == 0)
            {
                return false;
            }
        }
    }

    return true;
}

static plib_result_t create(const plib_core_api_t *const core, const plib_archive_config_t *const config, const bool is_loading, plib_archive_t **const out_archive)
{
    static const plib_archive_config_t defaults = { .struct_size = sizeof(defaults) };
    const plib_archive_config_t *const wanted = (config != NULL) ? config : &defaults;

    if (out_archive != NULL)
    {
        *out_archive = NULL;
    }

    if (core == NULL || out_archive == NULL || !is_config(wanted))
    {
        return plib_internal_bad_call(core, PLIB_ARCHIVE_API_NAME, "create: a pointer is NULL, a setting is out of range, or two types have the same name");
    }

    plib_archive_t *const archive = (plib_archive_t *)plib_internal_allocate(core, PLIB_ARCHIVE_API_NAME, sizeof(*archive));

    if (archive == NULL)
    {
        return PLIB_ERROR_OUT_OF_MEMORY;
    }

    const bool is_xml = wanted->format == PLIB_ARCHIVE_XML;

    archive->core = core;
    archive->config = *wanted;
    archive->is_loading = is_loading;

    if (archive->config.indent_size == 0)
    {
        archive->config.indent_size = is_xml ? 1 : 4;
    }

    if (archive->config.indent_character == '\0')
    {
        archive->config.indent_character = is_xml ? '\t' : ' ';
    }

    *out_archive = archive;
    return PLIB_OK;
}

static void destroy(plib_archive_t *const archive)
{
    if (archive == NULL)
    {
        return;
    }

    const plib_core_api_t *const core = archive->core;

    while (archive->node_blocks != NULL)
    {
        plib_archive_node_block_t *const next = archive->node_blocks->next;

        core->release(archive->node_blocks);
        archive->node_blocks = next;
    }

    for (size_t index = 0; index < archive->version_count; ++index)
    {
        core->release(archive->versions[index].type_name);
    }

    core->release(archive->versions);
    core->release(archive->out.data);
    core->release(archive->out_frames);
    core->release(archive->open_names.data);
    core->release(archive->in_data);
    core->release(archive->in_frames);
    core->release(archive->shared);
    core->release(archive->shared_slots);
    core->release((void *)archive->met_types);
    core->release(archive);
}

/** @brief Ends a `create`: returns the archive, or destroys it after an error. */
static plib_result_t finish_create(plib_archive_t *const archive, plib_archive_t **const out_archive)
{
    const plib_result_t result = archive->result;

    if (result != PLIB_OK)
    {
        destroy(archive);
        *out_archive = NULL;
    }

    return result;
}

static plib_result_t create_writer(const plib_core_api_t *const core, const plib_archive_config_t *const config, plib_archive_t **const out_archive)
{
    const plib_result_t result = create(core, config, false, out_archive);

    if (result != PLIB_OK)
    {
        return result;
    }

    plib_archive_t *const archive = *out_archive;

    if (is_text(archive))
    {
        plib_archive_text_begin(archive);
    }
    else if (archive->config.format == PLIB_ARCHIVE_PORTABLE_BINARY)
    {
        const unsigned char is_little = archive->config.is_big_endian ? 0 : 1;

        archive->is_swapped = is_little_endian() == archive->config.is_big_endian;
        plib_archive_write(archive, &is_little, 1);
    }

    return finish_create(archive, out_archive);
}

/** @brief Takes bytes out of a binary file. */
static bool read_bytes(plib_archive_t *const archive, const char *const name, void *const out_data, const size_t size)
{
    const size_t left = archive->in_size - archive->in_position;

    if (size > left)
    {
        return plib_archive_set_error(archive, PLIB_ERROR_CORRUPT_DATA, "'%s' needs %zu bytes, but only %zu are left", plib_archive_show_name(name), size, left);
    }

    if (size > 0)
    {
        memcpy(out_data, archive->in_data + archive->in_position, size);
        archive->in_position += size;
    }

    return true;
}

/** @brief create_reader for bytes from the core, which the archive now owns.  A zero byte follows them. */
static plib_result_t create_reader_owning(const plib_core_api_t *const core, const plib_archive_config_t *const config, void *const data, const size_t size, plib_archive_t **const out_archive)
{
    const plib_result_t result = create(core, config, true, out_archive);

    if (result != PLIB_OK)
    {
        core->release(data);
        return result;
    }

    plib_archive_t *const archive = *out_archive;
    unsigned char is_little = 0;

    archive->in_data = (unsigned char *)data;
    archive->in_size = size;

    if (is_text(archive))
    {
        plib_archive_text_parse(archive);
    }
    else if (archive->config.format == PLIB_ARCHIVE_PORTABLE_BINARY && read_bytes(archive, "byte order", &is_little, 1))
    {
        archive->is_swapped = is_little_endian() != (is_little != 0);
    }

    return finish_create(archive, out_archive);
}

static plib_result_t create_reader(const plib_core_api_t *const core, const plib_archive_config_t *const config, const void *const data, const size_t size, plib_archive_t **const out_archive)
{
    if (out_archive != NULL)
    {
        *out_archive = NULL;
    }

    if (core == NULL || out_archive == NULL || (data == NULL && size > 0))
    {
        return plib_internal_bad_call(core, PLIB_ARCHIVE_API_NAME, "create_reader: a pointer is NULL");
    }

    unsigned char *const copy = (size < SIZE_MAX) ? (unsigned char *)core->allocate(size + 1, 0, PLIB_ARCHIVE_API_NAME) : NULL;

    if (copy == NULL)
    {
        return PLIB_ERROR_OUT_OF_MEMORY;
    }

    if (size > 0)
    {
        memcpy(copy, data, size);
    }

    copy[size] = '\0';
    return create_reader_owning(core, config, copy, size, out_archive);
}

static plib_result_t finish(plib_archive_t *const archive, const void **const out_data, size_t *const out_size)
{
    if (out_data != NULL)
    {
        *out_data = NULL;
    }

    if (out_size != NULL)
    {
        *out_size = 0;
    }

    if (archive == NULL)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    if (archive->is_loading)
    {
        plib_archive_set_error(archive, PLIB_ERROR_INVALID_ARGUMENT, "finish: this archive loads");
    }
    else if (archive->depth > 0)
    {
        plib_archive_set_error(archive, PLIB_ERROR_INVALID_ARGUMENT, "finish: end_object is missing");
    }

    if (archive->result == PLIB_OK && !archive->is_finished)
    {
        archive->is_finished = true;

        if (!is_text(archive) || plib_archive_text_finish(archive))
        {
            flush(archive);
        }
    }

    if (archive->result == PLIB_OK && archive->config.write == NULL)
    {
        if (out_data != NULL)
        {
            *out_data = (archive->out.data != NULL) ? (const void *)archive->out.data : "";
        }

        if (out_size != NULL)
        {
            *out_size = archive->out.size;
        }
    }

    return archive->result;
}

/* ========================================================================== */
/* State                                                                      */
/* ========================================================================== */

static bool is_loading(const plib_archive_t *const archive)
{
    return archive != NULL && archive->is_loading;
}

static plib_archive_format_t get_format(const plib_archive_t *const archive)
{
    return (archive != NULL) ? archive->config.format : PLIB_ARCHIVE_BINARY;
}

static void *get_user(const plib_archive_t *const archive)
{
    return (archive != NULL) ? archive->config.user : NULL;
}

static plib_result_t get_result(const plib_archive_t *const archive)
{
    return (archive != NULL) ? archive->result : PLIB_ERROR_INVALID_ARGUMENT;
}

static const char *get_message(const plib_archive_t *const archive)
{
    return (archive != NULL) ? archive->message : "the archive is NULL";
}

static plib_result_t fail(plib_archive_t *const archive, const plib_result_t result, const char *const message)
{
    if (archive == NULL)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    const plib_result_t error = (result != PLIB_OK) ? result : PLIB_ERROR_INVALID_ARGUMENT;

    plib_archive_set_error(archive, error, "%s", (message != NULL) ? message : plib_result_get_text(error));
    return archive->result;
}

/** @brief Begins every call that saves or loads.  false when it should do nothing. */
static bool is_ready(plib_archive_t *const archive, const bool are_arguments_good, const char *const name)
{
    if (archive == NULL || archive->result != PLIB_OK)
    {
        return false;
    }

    if (archive->is_finished)
    {
        return plib_archive_set_error(archive, PLIB_ERROR_INVALID_ARGUMENT, "'%s' comes after finish", plib_archive_show_name(name));
    }

    return are_arguments_good || plib_archive_set_error(archive, PLIB_ERROR_INVALID_ARGUMENT, "'%s': a pointer is NULL, or an argument is out of range", plib_archive_show_name(name));
}

/* ========================================================================== */
/* Numbers as text                                                            */
/* ========================================================================== */

/**
 * @brief Writes a number with as few digits as give the same number when read.
 *
 * Common sizes look like 30.0 or 0.001, others like 3e+10.
 */
static void format_real(char *const out_text, const double value, const bool is_float, const int32_t wanted_digits, const bool needs_point)
{
    if (wanted_digits > 0)
    {
        snprintf(out_text, NUMBER_SIZE, "%.*g", (int)wanted_digits, value);
    }
    else
    {
        const int most_digits = is_float ? FLOAT_DIGITS : DOUBLE_DIGITS;
        char scientific[NUMBER_SIZE];
        int digits = 0;
        bool is_exact = false;

        while (!is_exact && digits < most_digits)
        {
            digits += 1;
            snprintf(out_text, NUMBER_SIZE, "%.*g", digits, value);
            is_exact = is_float ? (strtof(out_text, NULL) == (float)value) : (strtod(out_text, NULL) == value);
        }

        /* Read the exponent back, because rounding can change it. */
        snprintf(scientific, sizeof(scientific), "%.*e", digits - 1, value);

        const int exponent = atoi(strchr(scientific, 'e') + 1);

        if (value != 0.0 && exponent >= FIRST_PLAIN_EXPONENT && exponent < most_digits)
        {
            const int decimals = digits - 1 - exponent;

            snprintf(out_text, NUMBER_SIZE, "%.*f", (decimals > 0) ? decimals : 0, value);
        }
    }

    /* Some languages write a comma. */
    char *const comma = strchr(out_text, ',');

    if (comma != NULL)
    {
        *comma = '.';
    }

    if (needs_point && strpbrk(out_text, ".eE") == NULL)
    {
        const size_t length = strlen(out_text);

        snprintf(out_text + length, NUMBER_SIZE - length, ".0");
    }
}

static bool parse_real_exactly(const char *const text, const bool is_float, double *const out_value)
{
    char *end = NULL;

    *out_value = is_float ? (double)strtof(text, &end) : strtod(text, &end);
    return end != text && *end == '\0';
}

/** @brief Reads a number with a point, also where the C locale has a comma. */
static bool parse_real(const char *const text, const bool is_float, double *const out_value)
{
    char local[NUMBER_SIZE];

    if (parse_real_exactly(text, is_float, out_value))
    {
        return true;
    }

    snprintf(local, sizeof(local), "%s", text);

    char *const point = strchr(local, '.');

    if (point == NULL)
    {
        return false;
    }

    *point = localeconv()->decimal_point[0];
    return parse_real_exactly(local, is_float, out_value);
}

static bool is_word(const char *const text, const char *const word)
{
    size_t index = 0;

    for (; text[index] != '\0' && word[index] != '\0'; ++index)
    {
        const char letter = (text[index] >= 'A' && text[index] <= 'Z') ? (char)(text[index] - 'A' + 'a') : text[index];

        if (letter != word[index])
        {
            return false;
        }
    }

    return text[index] == word[index];
}

/** @brief Reads "nan", "inf", "Infinity" and so on. */
static bool parse_special_real(const char *const text, double *const out_value)
{
    const bool is_negative = text[0] == '-';
    const char *const word = text + ((is_negative || text[0] == '+') ? 1 : 0);

    if (is_word(text, "nan"))
    {
        *out_value = (double)NAN;
        return true;
    }

    if (is_word(word, "inf") || is_word(word, "infinity"))
    {
        *out_value = is_negative ? -(double)INFINITY : (double)INFINITY;
        return true;
    }

    return false;
}

/* ========================================================================== */
/* Single values                                                              */
/* ========================================================================== */

static const size_t basic_sizes[] = {
    [PLIB_ARCHIVE_BOOL] = sizeof(bool),
    [PLIB_ARCHIVE_I8] = sizeof(int8_t),
    [PLIB_ARCHIVE_I16] = sizeof(int16_t),
    [PLIB_ARCHIVE_I32] = sizeof(int32_t),
    [PLIB_ARCHIVE_I64] = sizeof(int64_t),
    [PLIB_ARCHIVE_U8] = sizeof(uint8_t),
    [PLIB_ARCHIVE_U16] = sizeof(uint16_t),
    [PLIB_ARCHIVE_U32] = sizeof(uint32_t),
    [PLIB_ARCHIVE_U64] = sizeof(uint64_t),
    [PLIB_ARCHIVE_F32] = sizeof(float),
    [PLIB_ARCHIVE_F64] = sizeof(double),
};

static bool is_real(const plib_archive_basic_t kind)
{
    return kind == PLIB_ARCHIVE_F32 || kind == PLIB_ARCHIVE_F64;
}

static bool is_signed(const plib_archive_basic_t kind)
{
    return kind >= PLIB_ARCHIVE_I8 && kind <= PLIB_ARCHIVE_I64;
}

static int64_t get_signed(const plib_archive_basic_t kind, const void *const value)
{
    switch (kind)
    {
        case PLIB_ARCHIVE_I8:
            return *(const int8_t *)value;

        case PLIB_ARCHIVE_I16:
            return *(const int16_t *)value;

        case PLIB_ARCHIVE_I32:
            return *(const int32_t *)value;

        default:
            return *(const int64_t *)value;
    }
}

static uint64_t get_unsigned(const plib_archive_basic_t kind, const void *const value)
{
    switch (kind)
    {
        case PLIB_ARCHIVE_U8:
            return *(const uint8_t *)value;

        case PLIB_ARCHIVE_U16:
            return *(const uint16_t *)value;

        case PLIB_ARCHIVE_U32:
            return *(const uint32_t *)value;

        default:
            return *(const uint64_t *)value;
    }
}

/** @return false when the number doesn't fit. */
static bool set_signed(const plib_archive_basic_t kind, const int64_t number, void *const out_value)
{
    switch (kind)
    {
        case PLIB_ARCHIVE_I8:
            *(int8_t *)out_value = (number >= INT8_MIN && number <= INT8_MAX) ? (int8_t)number : *(int8_t *)out_value;
            return number >= INT8_MIN && number <= INT8_MAX;

        case PLIB_ARCHIVE_I16:
            *(int16_t *)out_value = (number >= INT16_MIN && number <= INT16_MAX) ? (int16_t)number : *(int16_t *)out_value;
            return number >= INT16_MIN && number <= INT16_MAX;

        case PLIB_ARCHIVE_I32:
            *(int32_t *)out_value = (number >= INT32_MIN && number <= INT32_MAX) ? (int32_t)number : *(int32_t *)out_value;
            return number >= INT32_MIN && number <= INT32_MAX;

        default:
            *(int64_t *)out_value = number;
            return true;
    }
}

/** @return false when the number doesn't fit. */
static bool set_unsigned(const plib_archive_basic_t kind, const uint64_t number, void *const out_value)
{
    switch (kind)
    {
        case PLIB_ARCHIVE_U8:
            *(uint8_t *)out_value = (number <= UINT8_MAX) ? (uint8_t)number : *(uint8_t *)out_value;
            return number <= UINT8_MAX;

        case PLIB_ARCHIVE_U16:
            *(uint16_t *)out_value = (number <= UINT16_MAX) ? (uint16_t)number : *(uint16_t *)out_value;
            return number <= UINT16_MAX;

        case PLIB_ARCHIVE_U32:
            *(uint32_t *)out_value = (number <= UINT32_MAX) ? (uint32_t)number : *(uint32_t *)out_value;
            return number <= UINT32_MAX;

        default:
            *(uint64_t *)out_value = number;
            return true;
    }
}

static bool save_text_value(plib_archive_t *const archive, const char *const name, const plib_archive_basic_t kind, const void *const value)
{
    const bool is_json = archive->config.format == PLIB_ARCHIVE_JSON;
    char text[NUMBER_SIZE];
    bool is_string = false;

    if (kind == PLIB_ARCHIVE_BOOL)
    {
        snprintf(text, sizeof(text), "%s", *(const bool *)value ? "true" : "false");
    }
    else if (is_real(kind))
    {
        const bool is_float = kind == PLIB_ARCHIVE_F32;
        const double number = is_float ? (double)*(const float *)value : *(const double *)value;

        if (number != number)
        {
            snprintf(text, sizeof(text), "%s", is_json ? "NaN" : "nan");
            is_string = true; /* JSON has no word for it */
        }
        else if (number > DBL_MAX || number < -DBL_MAX)
        {
            snprintf(text, sizeof(text), "%s%s", (number < 0.0) ? "-" : "", is_json ? "Infinity" : "inf");
            is_string = true;
        }
        else
        {
            format_real(text, number, is_float, archive->config.float_digits, is_json);
        }
    }
    else if (is_signed(kind))
    {
        snprintf(text, sizeof(text), "%lld", (long long)get_signed(kind, value));
    }
    else
    {
        snprintf(text, sizeof(text), "%llu", (unsigned long long)get_unsigned(kind, value));
    }

    return plib_archive_text_write(archive, name, text, strlen(text), is_string);
}

/** @brief Reads a whole number.  3.0 and 1e3 count too, since other programs write them. */
static bool parse_integer(plib_archive_t *const archive, const char *const name, const plib_archive_basic_t kind, const char *const text, void *const out_value)
{
    const bool is_negative = text[0] == '-';
    char *end = NULL;
    double real = 0.0;
    int64_t signed_number = 0;
    uint64_t unsigned_number = 0;

    errno = 0;

    if (is_signed(kind))
    {
        signed_number = strtoll(text, &end, 10);
    }
    else
    {
        unsigned_number = strtoull(text, &end, 10);
    }

    if (end == text)
    {
        return plib_archive_set_error(archive, PLIB_ERROR_CORRUPT_DATA, "'%s': \"%s\" is not a whole number", plib_archive_show_name(name), text);
    }

    if (*end != '\0')
    {
        if (!parse_real(text, false, &real) || real != floor(real))
        {
            return plib_archive_set_error(archive, PLIB_ERROR_CORRUPT_DATA, "'%s': \"%s\" is not a whole number", plib_archive_show_name(name), text);
        }

        const bool fits = is_signed(kind) ? (real >= -LARGEST_I64 && real <= LARGEST_I64) : (real >= 0.0 && real <= LARGEST_U64);

        errno = fits ? 0 : ERANGE;
        signed_number = (fits && is_signed(kind)) ? (int64_t)real : 0;
        unsigned_number = (fits && !is_signed(kind)) ? (uint64_t)real : 0;
    }

    const bool is_in_range = errno != ERANGE && (is_signed(kind) || !is_negative || unsigned_number == 0);

    if (!is_in_range || !(is_signed(kind) ? set_signed(kind, signed_number, out_value) : set_unsigned(kind, unsigned_number, out_value)))
    {
        return plib_archive_set_error(archive, PLIB_ERROR_CORRUPT_DATA, "'%s': %s is out of range", plib_archive_show_name(name), text);
    }

    return true;
}

static bool load_text_value(plib_archive_t *const archive, const char *const name, const plib_archive_basic_t kind, void *const out_value)
{
    const plib_archive_node_t *const node = plib_archive_text_find(archive, name);
    const char *const shown = plib_archive_show_name(name);
    char text[NUMBER_SIZE];
    double real = 0.0;

    if (node == NULL)
    {
        return false;
    }

    /* In JSON the kinds must match.  Only NaN and infinity are numbers in quotes. */
    if (node->kind == PLIB_ARCHIVE_NODE_NULL || (node->kind == PLIB_ARCHIVE_NODE_BOOL && kind != PLIB_ARCHIVE_BOOL) || (node->kind == PLIB_ARCHIVE_NODE_STRING && !is_real(kind)))
    {
        return plib_archive_set_error(archive, PLIB_ERROR_CORRUPT_DATA, "'%s' is not %s", shown, (kind == PLIB_ARCHIVE_BOOL) ? "true or false" : "a number");
    }

    const char *start = node->text;
    size_t size = node->text_size;

    while (size > 0 && strchr(" \t\r\n", start[0]) != NULL && start[0] != '\0')
    {
        start += 1;
        size -= 1;
    }

    while (size > 0 && strchr(" \t\r\n", start[size - 1]) != NULL && start[size - 1] != '\0')
    {
        size -= 1;
    }

    if (size >= sizeof(text))
    {
        return plib_archive_set_error(archive, PLIB_ERROR_CORRUPT_DATA, "'%s' is too long for a number", shown);
    }

    memcpy(text, start, size);
    text[size] = '\0';

    if (kind == PLIB_ARCHIVE_BOOL)
    {
        const bool is_true = strcmp(text, "true") == 0 || strcmp(text, "1") == 0;

        if (!is_true && strcmp(text, "false") != 0 && strcmp(text, "0") != 0)
        {
            return plib_archive_set_error(archive, PLIB_ERROR_CORRUPT_DATA, "'%s': \"%s\" is not true or false", shown, text);
        }

        *(bool *)out_value = is_true;
        return true;
    }

    if (!is_real(kind))
    {
        return parse_integer(archive, name, kind, text, out_value);
    }

    if (!parse_special_real(text, &real) && !parse_real(text, kind == PLIB_ARCHIVE_F32, &real))
    {
        return plib_archive_set_error(archive, PLIB_ERROR_CORRUPT_DATA, "'%s': \"%s\" is not a number", shown, text);
    }

    if (kind == PLIB_ARCHIVE_F32)
    {
        *(float *)out_value = (float)real;
    }
    else
    {
        *(double *)out_value = real;
    }

    return true;
}

static void swap_bytes(unsigned char *const bytes, const size_t size)
{
    for (size_t index = 0; index < size / 2; ++index)
    {
        const unsigned char byte = bytes[index];

        bytes[index] = bytes[size - 1 - index];
        bytes[size - 1 - index] = byte;
    }
}

static bool visit_binary_value(plib_archive_t *const archive, const char *const name, const plib_archive_basic_t kind, void *const value)
{
    const size_t size = basic_sizes[kind];
    unsigned char bytes[sizeof(uint64_t)];

    if (archive->is_loading)
    {
        if (!read_bytes(archive, name, bytes, size))
        {
            return false;
        }

        if (archive->is_swapped)
        {
            swap_bytes(bytes, size);
        }

        if (kind == PLIB_ARCHIVE_BOOL)
        {
            *(bool *)value = bytes[0] != 0; /* any other byte would not be a bool */
        }
        else
        {
            memcpy(value, bytes, size);
        }

        return true;
    }

    memcpy(bytes, value, size);

    if (archive->is_swapped)
    {
        swap_bytes(bytes, size);
    }

    return plib_archive_write(archive, bytes, size);
}

/** @brief Saves or loads one value.  Everything else is made of these. */
static bool visit_value(plib_archive_t *const archive, const char *const name, const plib_archive_basic_t kind, void *const value)
{
    if (!is_text(archive))
    {
        return visit_binary_value(archive, name, kind, value);
    }

    return archive->is_loading ? load_text_value(archive, name, kind, value) : save_text_value(archive, name, kind, value);
}

/** @brief For the table, and for arrays of the type. */
#define DEFINE_VISIT(suffix, type, kind)                                                                                                                   \
    static plib_result_t visit_##suffix(plib_archive_t *const archive, const char *const name, type *const value)                                           \
    {                                                                                                                                                      \
        if (is_ready(archive, value != NULL, name))                                                                                                        \
        {                                                                                                                                                  \
            visit_value(archive, name, kind, value);                                                                                                       \
        }                                                                                                                                                  \
                                                                                                                                                           \
        return get_result(archive);                                                                                                                        \
    }                                                                                                                                                      \
                                                                                                                                                           \
    static plib_result_t visit_any_##suffix(const plib_archive_api_t *const api, plib_archive_t *const archive, const char *const name, void *const value) \
    {                                                                                                                                                      \
        (void)api;                                                                                                                                         \
        return visit_##suffix(archive, name, (type *)value);                                                                                               \
    }

DEFINE_VISIT(bool, bool, PLIB_ARCHIVE_BOOL)
DEFINE_VISIT(i8, int8_t, PLIB_ARCHIVE_I8)
DEFINE_VISIT(i16, int16_t, PLIB_ARCHIVE_I16)
DEFINE_VISIT(i32, int32_t, PLIB_ARCHIVE_I32)
DEFINE_VISIT(i64, int64_t, PLIB_ARCHIVE_I64)
DEFINE_VISIT(u8, uint8_t, PLIB_ARCHIVE_U8)
DEFINE_VISIT(u16, uint16_t, PLIB_ARCHIVE_U16)
DEFINE_VISIT(u32, uint32_t, PLIB_ARCHIVE_U32)
DEFINE_VISIT(u64, uint64_t, PLIB_ARCHIVE_U64)
DEFINE_VISIT(f32, float, PLIB_ARCHIVE_F32)
DEFINE_VISIT(f64, double, PLIB_ARCHIVE_F64)

static plib_result_t visit_size(plib_archive_t *const archive, const char *const name, size_t *const value)
{
    if (is_ready(archive, value != NULL, name))
    {
        uint64_t stored = (uint64_t)*value;

        if (visit_value(archive, name, PLIB_ARCHIVE_U64, &stored) && archive->is_loading)
        {
            if (stored > SIZE_MAX)
            {
                plib_archive_set_error(archive, PLIB_ERROR_CORRUPT_DATA, "'%s' is out of range", plib_archive_show_name(name));
            }
            else
            {
                *value = (size_t)stored;
            }
        }
    }

    return get_result(archive);
}

static plib_result_t visit_enum(plib_archive_t *const archive, const char *const name, void *const value, const size_t size)
{
    if (is_ready(archive, value != NULL && (size == 1 || size == 2 || size == 4), name))
    {
        uint8_t byte = 0;
        uint16_t half = 0;
        int32_t stored = 0;

        if (!archive->is_loading)
        {
            memcpy((size == 1) ? (void *)&byte : (size == 2) ? (void *)&half : (void *)&stored, value, size);
            stored = (size == 1) ? byte : (size == 2) ? half : stored;
        }

        if (visit_value(archive, name, PLIB_ARCHIVE_I32, &stored) && archive->is_loading)
        {
            byte = (uint8_t)stored;
            half = (uint16_t)stored;

            if ((size == 1 && stored != byte) || (size == 2 && stored != half))
            {
                plib_archive_set_error(archive, PLIB_ERROR_CORRUPT_DATA, "'%s' is out of range", plib_archive_show_name(name));
            }
            else
            {
                memcpy(value, (size == 1) ? (const void *)&byte : (size == 2) ? (const void *)&half : (const void *)&stored, size);
            }
        }
    }

    return get_result(archive);
}

/* ========================================================================== */
/* Objects                                                                    */
/* ========================================================================== */

static bool open_object(plib_archive_t *const archive, const char *const name)
{
    if (archive->depth >= PLIB_ARCHIVE_MAX_DEPTH)
    {
        return plib_archive_set_error(archive, archive->is_loading ? PLIB_ERROR_CORRUPT_DATA : PLIB_ERROR_CAPACITY, "'%s': too many objects inside each other", plib_archive_show_name(name));
    }

    if (is_text(archive) && !(archive->is_loading ? plib_archive_text_enter(archive, name) : plib_archive_text_open(archive, name)))
    {
        return false;
    }

    archive->depth += 1;
    return true;
}

static bool close_object(plib_archive_t *const archive)
{
    if (archive->depth == 0)
    {
        return plib_archive_set_error(archive, PLIB_ERROR_INVALID_ARGUMENT, "end_object without begin_object");
    }

    archive->depth -= 1;

    if (is_text(archive))
    {
        if (!archive->is_loading)
        {
            return plib_archive_text_close(archive);
        }

        plib_archive_text_leave(archive);
    }

    return true;
}

static plib_result_t begin_object(plib_archive_t *const archive, const char *const name)
{
    if (is_ready(archive, true, name))
    {
        open_object(archive, name);
    }

    return get_result(archive);
}

static plib_result_t end_object(plib_archive_t *const archive)
{
    if (is_ready(archive, true, "end_object"))
    {
        close_object(archive);
    }

    return get_result(archive);
}

/** @brief The size in front of texts, bytes and arrays in binary files.  One that can't be true is refused. */
static bool visit_binary_size(plib_archive_t *const archive, const char *const name, size_t *const size)
{
    uint64_t stored = (uint64_t)*size;

    if (!visit_value(archive, name, PLIB_ARCHIVE_U64, &stored))
    {
        return false;
    }

    if (archive->is_loading)
    {
        if (stored > archive->in_size - archive->in_position)
        {
            return plib_archive_set_error(archive, PLIB_ERROR_CORRUPT_DATA, "'%s' is larger than the rest of the file", plib_archive_show_name(name));
        }

        *size = (size_t)stored;
    }

    return true;
}

static bool open_array(plib_archive_t *const archive, const char *const name, int32_t *const count)
{
    size_t stored = (size_t)*count;

    if (!open_object(archive, name))
    {
        return false;
    }

    if (!is_text(archive))
    {
        if (!visit_binary_size(archive, name, &stored))
        {
            return false;
        }
    }
    else if (archive->is_loading)
    {
        stored = plib_archive_text_get_child_count(archive);
    }
    else if (!plib_archive_text_set_array(archive))
    {
        return false;
    }

    if (stored > INT32_MAX)
    {
        return plib_archive_set_error(archive, PLIB_ERROR_CORRUPT_DATA, "'%s' has too many elements", plib_archive_show_name(name));
    }

    *count = (int32_t)stored;
    return true;
}

static plib_result_t begin_array(plib_archive_t *const archive, const char *const name, int32_t *const count)
{
    if (is_ready(archive, count != NULL && (is_loading(archive) || *count >= 0), name))
    {
        int32_t stored = archive->is_loading ? 0 : *count;

        open_array(archive, name, &stored);
        *count = (archive->result == PLIB_OK) ? stored : 0;
    }
    else if (count != NULL && is_loading(archive))
    {
        *count = 0; /* so that a loop over the elements ends at once */
    }

    return get_result(archive);
}

static plib_result_t visit_version(plib_archive_t *const archive, const char *const type_name, const uint32_t current_version, uint32_t *const out_version)
{
    uint32_t version = current_version;

    if (out_version != NULL)
    {
        *out_version = current_version;
    }

    if (!is_ready(archive, type_name != NULL && out_version != NULL, type_name))
    {
        return get_result(archive);
    }

    for (size_t index = 0; index < archive->version_count; ++index)
    {
        if (strcmp(archive->versions[index].type_name, type_name) == 0)
        {
            *out_version = archive->versions[index].version;
            return PLIB_OK;
        }
    }

    void *versions = archive->versions;

    if (!visit_value(archive, VERSION_NAME, PLIB_ARCHIVE_U32, &version) || !plib_archive_reserve(archive, &versions, &archive->version_capacity, archive->version_count + 1, sizeof(archive->versions[0])))
    {
        return archive->result;
    }

    archive->versions = (plib_archive_version_t *)versions;

    const size_t name_size = strlen(type_name) + 1;
    char *const copy = (char *)allocate(archive, name_size);

    if (copy != NULL)
    {
        memcpy(copy, type_name, name_size);
        archive->versions[archive->version_count] = (plib_archive_version_t){ .type_name = copy, .version = version };
        archive->version_count += 1;
        *out_version = version;
    }

    return archive->result;
}

/** @brief An object of floats that follow each other, such as a vector. */
static plib_result_t visit_floats(plib_archive_t *const archive, const char *const name, float *const values, const char *const names)
{
    begin_object(archive, name);

    for (size_t index = 0; names[index] != '\0'; ++index)
    {
        const char field[2] = { names[index], '\0' };

        visit_f32(archive, field, &values[index]);
    }

    return end_object(archive);
}

static plib_result_t visit_vec2(plib_archive_t *const archive, const char *const name, plib_vec2_t *const value)
{
    return is_ready(archive, value != NULL, name) ? visit_floats(archive, name, (float *)value, "xy") : get_result(archive);
}

static plib_result_t visit_vec3(plib_archive_t *const archive, const char *const name, plib_vec3_t *const value)
{
    return is_ready(archive, value != NULL, name) ? visit_floats(archive, name, (float *)value, "xyz") : get_result(archive);
}

static plib_result_t visit_color(plib_archive_t *const archive, const char *const name, plib_color_t *const value)
{
    if (!is_ready(archive, value != NULL, name))
    {
        return get_result(archive);
    }

    begin_object(archive, name);
    visit_u8(archive, "r", &value->r);
    visit_u8(archive, "g", &value->g);
    visit_u8(archive, "b", &value->b);
    visit_u8(archive, "a", &value->a);
    return end_object(archive);
}

static plib_result_t visit_any_vec2(const plib_archive_api_t *const api, plib_archive_t *const archive, const char *const name, void *const value)
{
    (void)api;
    return visit_vec2(archive, name, (plib_vec2_t *)value);
}

static plib_result_t visit_any_vec3(const plib_archive_api_t *const api, plib_archive_t *const archive, const char *const name, void *const value)
{
    (void)api;
    return visit_vec3(archive, name, (plib_vec3_t *)value);
}

static plib_result_t visit_any_color(const plib_archive_api_t *const api, plib_archive_t *const archive, const char *const name, void *const value)
{
    (void)api;
    return visit_color(archive, name, (plib_color_t *)value);
}

/* ========================================================================== */
/* Texts                                                                      */
/* ========================================================================== */

static bool save_string(plib_archive_t *const archive, const char *const name, const char *const text, const size_t length)
{
    size_t size = length;

    if (is_text(archive))
    {
        return plib_archive_text_write(archive, name, text, length, true);
    }

    return visit_binary_size(archive, name, &size) && plib_archive_write(archive, text, length);
}

/** @brief Finds a text in the file, without copying it. */
static bool find_string(plib_archive_t *const archive, const char *const name, const char **const out_text, size_t *const out_length)
{
    *out_length = 0;

    if (!is_text(archive))
    {
        if (!visit_binary_size(archive, name, out_length))
        {
            return false;
        }

        *out_text = (const char *)archive->in_data + archive->in_position;
        archive->in_position += *out_length;
        return true;
    }

    const plib_archive_node_t *const node = plib_archive_text_find(archive, name);

    if (node == NULL)
    {
        return false;
    }

    if (node->kind != PLIB_ARCHIVE_NODE_STRING && node->kind != PLIB_ARCHIVE_NODE_ELEMENT)
    {
        return plib_archive_set_error(archive, PLIB_ERROR_CORRUPT_DATA, "'%s' is not a text", plib_archive_show_name(name));
    }

    *out_text = node->text;
    *out_length = node->text_size;
    return true;
}

static plib_result_t visit_string(plib_archive_t *const archive, const char *const name, char *const text, const size_t capacity)
{
    const char *found = NULL;
    size_t length = 0;

    if (!is_ready(archive, text != NULL && capacity > 0, name))
    {
        return get_result(archive);
    }

    if (!archive->is_loading)
    {
        while (length < capacity && text[length] != '\0')
        {
            length += 1;
        }

        save_string(archive, name, text, length);
    }
    else if (find_string(archive, name, &found, &length))
    {
        if (length >= capacity)
        {
            plib_archive_set_error(archive, PLIB_ERROR_CAPACITY, "'%s' has %zu bytes, but there is only room for %zu", plib_archive_show_name(name), length, capacity - 1);
        }
        else
        {
            memcpy(text, found, length);
            text[length] = '\0';
        }
    }

    return archive->result;
}

static plib_result_t visit_string_allocated(plib_archive_t *const archive, const char *const name, char **const text)
{
    const char *found = NULL;
    size_t length = 0;

    if (!is_ready(archive, text != NULL, name))
    {
        return get_result(archive);
    }

    if (!archive->is_loading)
    {
        const char *const saved = (*text != NULL) ? *text : "";

        save_string(archive, name, saved, strlen(saved));
    }
    else if (find_string(archive, name, &found, &length))
    {
        char *const copy = (char *)allocate(archive, length + 1);

        if (copy != NULL)
        {
            memcpy(copy, found, length);
            *text = copy;
        }
    }

    return archive->result;
}

/* ========================================================================== */
/* Bytes, which JSON and XML hold as base64                                   */
/* ========================================================================== */

static bool save_base64(plib_archive_t *const archive, const char *const name, const unsigned char *const data, const size_t size)
{
    static const char digits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    plib_archive_buffer_t text = { NULL, 0, 0 };
    bool is_saved = true;

    for (size_t index = 0; index < size && is_saved; index += 3)
    {
        const size_t left = size - index;
        const uint32_t bits = ((uint32_t)data[index] << 16) | ((left > 1) ? (uint32_t)data[index + 1] << 8 : 0) | ((left > 2) ? (uint32_t)data[index + 2] : 0);
        const char group[4] = { digits[bits >> 18], digits[(bits >> 12) & 63], (left > 1) ? digits[(bits >> 6) & 63] : '=', (left > 2) ? digits[bits & 63] : '=' };

        is_saved = plib_archive_append(archive, &text, group, sizeof(group));
    }

    is_saved = is_saved && plib_archive_text_write(archive, name, (text.data != NULL) ? (const char *)text.data : "", text.size, true);
    archive->core->release(text.data);
    return is_saved;
}

static int get_base64_value(const char character)
{
    if (character >= 'A' && character <= 'Z')
    {
        return character - 'A';
    }

    if (character >= 'a' && character <= 'z')
    {
        return character - 'a' + 26;
    }

    if (character >= '0' && character <= '9')
    {
        return character - '0' + 52;
    }

    return (character == '+') ? 62 : (character == '/') ? 63 : -1;
}

/** @brief Decodes base64, or only counts the bytes when `out_data` is NULL. */
static bool decode_base64(const char *const text, const size_t length, unsigned char *const out_data, size_t *const out_size)
{
    uint32_t bits = 0;
    int bit_count = 0;
    bool is_over = false;

    *out_size = 0;

    for (size_t index = 0; index < length; ++index)
    {
        const char character = text[index];
        const int value = get_base64_value(character);

        if (character == ' ' || character == '\t' || character == '\n' || character == '\r')
        {
            continue;
        }

        if (character == '=')
        {
            is_over = true;
            continue;
        }

        if (value < 0 || is_over)
        {
            return false;
        }

        bits = (bits << 6) | (uint32_t)value;
        bit_count += 6;

        if (bit_count >= 8)
        {
            bit_count -= 8;

            if (out_data != NULL)
            {
                out_data[*out_size] = (unsigned char)(bits >> bit_count);
            }

            *out_size += 1;
        }
    }

    return true;
}

/** @brief Finds base64 in the file, and how many bytes it stands for. */
static const plib_archive_node_t *find_base64(plib_archive_t *const archive, const char *const name, size_t *const out_size)
{
    const plib_archive_node_t *const node = plib_archive_text_find(archive, name);

    if (node == NULL)
    {
        return NULL;
    }

    if ((node->kind != PLIB_ARCHIVE_NODE_STRING && node->kind != PLIB_ARCHIVE_NODE_ELEMENT) || !decode_base64(node->text, node->text_size, NULL, out_size))
    {
        plib_archive_set_error(archive, PLIB_ERROR_CORRUPT_DATA, "'%s' is not base64", plib_archive_show_name(name));
        return NULL;
    }

    return node;
}

static plib_result_t visit_bytes(plib_archive_t *const archive, const char *const name, void *const data, const size_t size)
{
    size_t stored = 0;

    if (!is_ready(archive, data != NULL || size == 0, name))
    {
        return get_result(archive);
    }

    if (!is_text(archive))
    {
        archive->is_loading ? read_bytes(archive, name, data, size) : plib_archive_write(archive, data, size);
        return archive->result;
    }

    if (!archive->is_loading)
    {
        save_base64(archive, name, (const unsigned char *)data, size);
        return archive->result;
    }

    const plib_archive_node_t *const node = find_base64(archive, name, &stored);

    if (node != NULL && stored != size)
    {
        plib_archive_set_error(archive, PLIB_ERROR_CORRUPT_DATA, "'%s' has %zu bytes instead of %zu", plib_archive_show_name(name), stored, size);
    }
    else if (node != NULL)
    {
        decode_base64(node->text, node->text_size, (unsigned char *)data, &stored);
    }

    return archive->result;
}

static plib_result_t visit_bytes_allocated(plib_archive_t *const archive, const char *const name, void **const data, size_t *const size)
{
    const plib_archive_node_t *node = NULL;
    size_t stored = 0;

    if (!is_ready(archive, data != NULL && size != NULL && (is_loading(archive) || *data != NULL || *size == 0), name))
    {
        return get_result(archive);
    }

    if (!archive->is_loading)
    {
        stored = *size;

        if (is_text(archive))
        {
            save_base64(archive, name, (const unsigned char *)*data, stored);
        }
        else if (visit_binary_size(archive, name, &stored))
        {
            plib_archive_write(archive, *data, stored);
        }

        return archive->result;
    }

    if (is_text(archive))
    {
        node = find_base64(archive, name, &stored);
    }
    else
    {
        visit_binary_size(archive, name, &stored);
    }

    unsigned char *const bytes = (archive->result == PLIB_OK) ? (unsigned char *)allocate(archive, stored + 1) : NULL;

    if (bytes == NULL)
    {
        return archive->result;
    }

    if (node != NULL)
    {
        decode_base64(node->text, node->text_size, bytes, &stored);
    }
    else
    {
        read_bytes(archive, name, bytes, stored);
    }

    *data = bytes;
    *size = stored;
    return archive->result;
}

/* ========================================================================== */
/* Arrays                                                                     */
/* ========================================================================== */

static const plib_archive_type_t *get_basic_type(const plib_archive_basic_t basic)
{
#define BASIC_TYPE(suffix, type) { sizeof(plib_archive_type_t), #suffix, sizeof(type), visit_any_##suffix }

    static const plib_archive_type_t types[] = {
        [PLIB_ARCHIVE_BOOL] = { sizeof(plib_archive_type_t), "bool", sizeof(bool), visit_any_bool },
        [PLIB_ARCHIVE_I8] = BASIC_TYPE(i8, int8_t),
        [PLIB_ARCHIVE_I16] = BASIC_TYPE(i16, int16_t),
        [PLIB_ARCHIVE_I32] = BASIC_TYPE(i32, int32_t),
        [PLIB_ARCHIVE_I64] = BASIC_TYPE(i64, int64_t),
        [PLIB_ARCHIVE_U8] = BASIC_TYPE(u8, uint8_t),
        [PLIB_ARCHIVE_U16] = BASIC_TYPE(u16, uint16_t),
        [PLIB_ARCHIVE_U32] = BASIC_TYPE(u32, uint32_t),
        [PLIB_ARCHIVE_U64] = BASIC_TYPE(u64, uint64_t),
        [PLIB_ARCHIVE_F32] = BASIC_TYPE(f32, float),
        [PLIB_ARCHIVE_F64] = BASIC_TYPE(f64, double),
        [PLIB_ARCHIVE_VEC2] = BASIC_TYPE(vec2, plib_vec2_t),
        [PLIB_ARCHIVE_VEC3] = BASIC_TYPE(vec3, plib_vec3_t),
        [PLIB_ARCHIVE_COLOR] = BASIC_TYPE(color, plib_color_t),
    };

#undef BASIC_TYPE

    return ((int)basic >= 0 && (size_t)basic < sizeof(types) / sizeof(types[0])) ? &types[basic] : NULL;
}

/** @brief Calls a type's visit function, and keeps an error that only it knows about. */
static bool visit_with(plib_archive_t *const archive, const plib_archive_type_t *const type, const char *const name, void *const value)
{
    const plib_result_t result = type->visit(plib_archive_get_api(), archive, name, value);

    if (result != PLIB_OK)
    {
        plib_archive_set_error(archive, result, "a '%s' could not be %s: %s", type->name, archive->is_loading ? "loaded" : "saved", plib_result_get_text(result));
    }

    return archive->result == PLIB_OK;
}

static bool visit_elements(plib_archive_t *const archive, const plib_archive_type_t *const type, void *const elements, const int32_t count)
{
    bool is_good = true;

    for (int32_t index = 0; index < count && is_good; ++index)
    {
        is_good = visit_with(archive, type, NULL, (unsigned char *)elements + (size_t)index * type->size);
    }

    return is_good;
}

static plib_result_t visit_fixed_array(plib_archive_t *const archive, const char *const name, const plib_archive_type_t *const type, void *const elements, const int32_t count)
{
    if (is_ready(archive, is_type(type) && count >= 0 && (elements != NULL || count == 0), name) && open_object(archive, name) && visit_elements(archive, type, elements, count))
    {
        close_object(archive);
    }

    return get_result(archive);
}

static plib_result_t visit_array(plib_archive_t *const archive, const char *const name, const plib_archive_type_t *const type, void *const elements, const int32_t capacity, int32_t *const count)
{
    if (!is_ready(archive, is_type(type) && capacity >= 0 && (elements != NULL || capacity == 0) && count != NULL && (is_loading(archive) || (*count >= 0 && *count <= capacity)), name))
    {
        return get_result(archive);
    }

    int32_t stored = archive->is_loading ? 0 : *count;

    if (!open_array(archive, name, &stored))
    {
        return archive->result;
    }

    if (stored > capacity)
    {
        plib_archive_set_error(archive, PLIB_ERROR_CAPACITY, "'%s' has %d elements, but there is only room for %d", plib_archive_show_name(name), (int)stored, (int)capacity);
    }
    else if (visit_elements(archive, type, elements, stored) && close_object(archive))
    {
        *count = stored;
    }

    return archive->result;
}

/** @brief Loads elements into memory that grows with them: a damaged count alone can't ask for much. */
static void load_elements(plib_archive_t *const archive, const plib_archive_type_t *const type, const int32_t stored, void **const elements, int32_t *const count)
{
    *elements = NULL;
    *count = 0;

    for (int32_t index = 0; index < stored; ++index)
    {
        if (index == *count)
        {
            const int32_t left = stored - index;
            const int32_t more = (index == 0) ? FIRST_ELEMENTS : index;
            const size_t new_count = (size_t)index + (size_t)((more < left) ? more : left);
            void *const grown = (new_count <= SIZE_MAX / type->size) ? allocate(archive, new_count * type->size) : NULL;

            if (grown == NULL)
            {
                plib_archive_set_error(archive, PLIB_ERROR_OUT_OF_MEMORY, "out of memory");
                return;
            }

            if (*elements != NULL)
            {
                memcpy(grown, *elements, (size_t)index * type->size);
                archive->core->release(*elements);
            }

            *elements = grown;
            *count = (int32_t)new_count;
        }

        if (!visit_with(archive, type, NULL, (unsigned char *)*elements + (size_t)index * type->size))
        {
            return;
        }
    }
}

static plib_result_t visit_array_allocated(plib_archive_t *const archive, const char *const name, const plib_archive_type_t *const type, void **const elements, int32_t *const count)
{
    if (!is_ready(archive, is_type(type) && elements != NULL && count != NULL && (is_loading(archive) || (*count >= 0 && (*elements != NULL || *count == 0))), name))
    {
        return get_result(archive);
    }

    int32_t stored = archive->is_loading ? 0 : *count;

    if (!open_array(archive, name, &stored))
    {
        return archive->result;
    }

    if (archive->is_loading)
    {
        load_elements(archive, type, stored, elements, count);
    }
    else
    {
        visit_elements(archive, type, *elements, stored);
    }

    return end_object(archive);
}

/* ========================================================================== */
/* Pointers                                                                   */
/* ========================================================================== */

static size_t hash_pointer(const void *const pointer)
{
    const uint64_t bits = (uint64_t)(uintptr_t)pointer * UINT64_C(0x9E3779B97F4A7C15);

    return (size_t)(bits ^ (bits >> 32));
}

/** @brief The slot of an address: its own, or the empty one where it belongs. */
static uint32_t *find_slot(const plib_archive_t *const archive, const void *const pointer)
{
    const size_t mask = archive->shared_slot_count - 1;
    size_t index = hash_pointer(pointer) & mask;

    while (archive->shared_slots[index] != 0 && archive->shared[archive->shared_slots[index] - 1].pointer != pointer)
    {
        index = (index + 1) & mask;
    }

    return &archive->shared_slots[index];
}

/** @brief Remembers an object.  Its id is then `shared_count`. */
static bool add_shared(plib_archive_t *const archive, void *const pointer, const plib_archive_type_t *const type)
{
    void *shared = archive->shared;

    if (!plib_archive_reserve(archive, &shared, &archive->shared_capacity, archive->shared_count + 1, sizeof(archive->shared[0])))
    {
        return false;
    }

    archive->shared = (plib_archive_shared_t *)shared;
    archive->shared[archive->shared_count] = (plib_archive_shared_t){ .pointer = pointer, .type = type };
    archive->shared_count += 1;
    return true;
}

/** @brief The id of an object to save.  A new one gets #IS_NEW with it, and 0 is an error. */
static uint32_t get_shared_id(plib_archive_t *const archive, void *const pointer, const plib_archive_type_t *const type)
{
    /* Half of the slots stay empty, so that searching ends soon. */
    if ((archive->shared_count + 1) * 2 > archive->shared_slot_count)
    {
        const size_t slot_count = (archive->shared_slot_count > 0) ? archive->shared_slot_count * 2 : FIRST_CAPACITY;
        uint32_t *const slots = (uint32_t *)allocate(archive, slot_count * sizeof(slots[0]));

        if (slots == NULL)
        {
            return 0;
        }

        archive->core->release(archive->shared_slots);
        archive->shared_slots = slots;
        archive->shared_slot_count = slot_count;

        for (size_t index = 0; index < archive->shared_count; ++index)
        {
            *find_slot(archive, archive->shared[index].pointer) = (uint32_t)index + 1;
        }
    }

    uint32_t *const slot = find_slot(archive, pointer);

    if (*slot == 0)
    {
        if (!add_shared(archive, pointer, type))
        {
            return 0;
        }

        *slot = (uint32_t)archive->shared_count;
        return *slot | IS_NEW;
    }

    if (!is_same_type(archive->shared[*slot - 1].type, type))
    {
        plib_archive_set_error(archive, PLIB_ERROR_INVALID_ARGUMENT, "one object is shared as a '%s' and as a '%s'", archive->shared[*slot - 1].type->name, type->name);
        return 0;
    }

    return *slot;
}

static bool visit_owned_object(plib_archive_t *const archive, const plib_archive_type_t *const type, void **const pointer)
{
    uint8_t is_valid = (*pointer != NULL) ? 1 : 0;

    if (!open_object(archive, WRAPPER_NAME) || !visit_value(archive, VALID_NAME, PLIB_ARCHIVE_U8, &is_valid))
    {
        return false;
    }

    if (archive->is_loading)
    {
        *pointer = (is_valid != 0) ? allocate(archive, type->size) : NULL;
    }

    return archive->result == PLIB_OK && (*pointer == NULL || visit_with(archive, type, DATA_NAME, *pointer)) && close_object(archive);
}

static bool save_shared_object(plib_archive_t *const archive, const plib_archive_type_t *const type, void *const pointer)
{
    uint32_t id = (pointer != NULL) ? get_shared_id(archive, pointer, type) : 0;

    if (archive->result != PLIB_OK || !visit_value(archive, ID_NAME, PLIB_ARCHIVE_U32, &id))
    {
        return false;
    }

    return (id & IS_NEW) == 0 || visit_with(archive, type, DATA_NAME, pointer);
}

static bool load_shared_object(plib_archive_t *const archive, const plib_archive_type_t *const type, void **const out_pointer)
{
    uint32_t id = 0;

    *out_pointer = NULL;

    if (!visit_value(archive, ID_NAME, PLIB_ARCHIVE_U32, &id))
    {
        return false;
    }

    if (id == 0)
    {
        return true;
    }

    const size_t index = (size_t)(id & ~IS_NEW) - 1;

    if ((id & IS_NEW) == 0)
    {
        if (index >= archive->shared_count || !is_same_type(archive->shared[index].type, type))
        {
            return plib_archive_set_error(archive, PLIB_ERROR_CORRUPT_DATA, "there is no shared '%s' with number %u", type->name, (unsigned int)id);
        }

        *out_pointer = archive->shared[index].pointer;
        return true;
    }

    /* New objects are numbered one after the other. */
    if (id == IS_NEW || index != archive->shared_count)
    {
        return plib_archive_set_error(archive, PLIB_ERROR_CORRUPT_DATA, "a shared '%s' has the wrong number", type->name);
    }

    void *const object = allocate(archive, type->size);

    if (object == NULL)
    {
        return false;
    }

    /* Known before its contents, which may point back to it. */
    if (!add_shared(archive, object, type))
    {
        archive->core->release(object);
        return false;
    }

    *out_pointer = object;
    return visit_with(archive, type, DATA_NAME, object);
}

static bool visit_shared_object(plib_archive_t *const archive, const plib_archive_type_t *const type, void **const pointer)
{
    return open_object(archive, WRAPPER_NAME) && (archive->is_loading ? load_shared_object(archive, type, pointer) : save_shared_object(archive, type, *pointer)) && close_object(archive);
}

static plib_result_t visit_owned(plib_archive_t *const archive, const char *const name, const plib_archive_type_t *const type, void **const pointer)
{
    if (is_ready(archive, is_type(type) && pointer != NULL, name) && open_object(archive, name) && visit_owned_object(archive, type, pointer))
    {
        close_object(archive);
    }

    return get_result(archive);
}

static plib_result_t visit_shared(plib_archive_t *const archive, const char *const name, const plib_archive_type_t *const type, void **const pointer)
{
    if (is_ready(archive, is_type(type) && pointer != NULL, name) && open_object(archive, name) && visit_shared_object(archive, type, pointer))
    {
        close_object(archive);
    }

    return get_result(archive);
}

/** @brief Finds a type in the config. */
static const plib_archive_type_t *find_type(plib_archive_t *const archive, const char *const type_name, const size_t length)
{
    for (int32_t index = 0; index < archive->config.type_count; ++index)
    {
        const plib_archive_type_t *const type = archive->config.types[index];

        if (strlen(type->name) == length && memcmp(type->name, type_name, length) == 0)
        {
            return type;
        }
    }

    plib_archive_set_error(archive, PLIB_ERROR_UNSUPPORTED, "the type '%.*s' is not in the config", (int)((length < PLIB_ARCHIVE_MESSAGE_SIZE) ? length : PLIB_ARCHIVE_MESSAGE_SIZE), type_name);
    return NULL;
}

static bool add_met_type(plib_archive_t *const archive, const plib_archive_type_t *const type)
{
    void *types = (void *)archive->met_types;

    if (!plib_archive_reserve(archive, &types, &archive->met_type_capacity, archive->met_type_count + 1, sizeof(archive->met_types[0])))
    {
        return false;
    }

    archive->met_types = (const plib_archive_type_t **)types;
    archive->met_types[archive->met_type_count] = type;
    archive->met_type_count += 1;
    return true;
}

/** @brief Saves which type follows: its name the first time, and then only its number. */
static bool save_type(plib_archive_t *const archive, const plib_archive_type_t *const type)
{
    const plib_archive_type_t *const known = find_type(archive, type->name, strlen(type->name));
    uint32_t id = 0;

    if (known == NULL)
    {
        return false;
    }

    while (id < archive->met_type_count && archive->met_types[id] != known)
    {
        id += 1;
    }

    const bool is_new = id == archive->met_type_count;

    id = (id + 1) | (is_new ? IS_NEW : 0);

    if ((is_new && !add_met_type(archive, known)) || !visit_value(archive, TYPE_ID_NAME, PLIB_ARCHIVE_U32, &id))
    {
        return false;
    }

    return !is_new || save_string(archive, TYPE_NAME_NAME, known->name, strlen(known->name));
}

/** @brief Loads which type follows.  NULL without an error is a pointer that is NULL. */
static const plib_archive_type_t *load_type(plib_archive_t *const archive, const plib_archive_type_t *const declared)
{
    uint32_t id = 0;
    const char *type_name = NULL;
    size_t length = 0;

    if (!visit_value(archive, TYPE_ID_NAME, PLIB_ARCHIVE_U32, &id) || id == 0)
    {
        return NULL;
    }

    if (id == IS_DECLARED_TYPE)
    {
        if (!is_type(declared))
        {
            plib_archive_set_error(archive, PLIB_ERROR_UNSUPPORTED, "the file leaves out a pointer's type: set it before loading");
            return NULL;
        }

        return declared;
    }

    const size_t index = (size_t)(id & ~IS_NEW) - 1;

    if ((id & IS_NEW) == 0 && index < archive->met_type_count)
    {
        return archive->met_types[index];
    }

    if (id == IS_NEW || (id & IS_NEW) == 0 || index != archive->met_type_count)
    {
        plib_archive_set_error(archive, PLIB_ERROR_CORRUPT_DATA, "a pointer's type has the wrong number");
        return NULL;
    }

    if (!find_string(archive, TYPE_NAME_NAME, &type_name, &length))
    {
        return NULL;
    }

    const plib_archive_type_t *const type = find_type(archive, type_name, length);

    return (type != NULL && add_met_type(archive, type)) ? type : NULL;
}

static plib_result_t visit_polymorphic(plib_archive_t *const archive, const char *const name, const bool is_shared, void **const pointer, const plib_archive_type_t **const type)
{
    uint32_t no_type = 0;

    if (!is_ready(archive, pointer != NULL && type != NULL && (is_loading(archive) || *pointer == NULL || is_type(*type)), name) || !open_object(archive, name))
    {
        return get_result(archive);
    }

    if (archive->is_loading)
    {
        *type = load_type(archive, *type);
        *pointer = NULL;
    }
    else if (*pointer == NULL)
    {
        visit_value(archive, TYPE_ID_NAME, PLIB_ARCHIVE_U32, &no_type);
    }
    else
    {
        save_type(archive, *type);
    }

    if (archive->result == PLIB_OK && (archive->is_loading ? *type != NULL : *pointer != NULL))
    {
        is_shared ? visit_shared_object(archive, *type, pointer) : visit_owned_object(archive, *type, pointer);
    }

    return end_object(archive);
}

/* ========================================================================== */
/* Files                                                                      */
/* ========================================================================== */

static plib_result_t write_file(const plib_core_api_t *const core, const plib_archive_config_t *const config, const char *const path, const plib_archive_type_t *const type, const void *const value)
{
    char new_path[PLIB_OS_MAX_PATH];
    plib_archive_t *archive = NULL;
    const void *data = NULL;
    size_t size = 0;

    if (core == NULL || path == NULL || strlen(path) + sizeof(NEW_EXTENSION) > sizeof(new_path) || !is_type(type) || value == NULL || (config != NULL && config->write != NULL))
    {
        return plib_internal_bad_call(core, PLIB_ARCHIVE_API_NAME, "write_file: an argument is missing or too long, or the config has `write`");
    }

    plib_result_t result = create_writer(core, config, &archive);

    if (result != PLIB_OK)
    {
        return result;
    }

    /* A visit function takes a pointer it could load into, but saving doesn't change anything. */
    visit_with(archive, type, type->name, (void *)value);
    result = finish(archive, &data, &size);

    if (result == PLIB_OK)
    {
        snprintf(new_path, sizeof(new_path), "%s" NEW_EXTENSION, path);
        result = plib_os_write_file(new_path, data, size);

        if (result == PLIB_OK && !plib_os_replace_file(new_path, path))
        {
            result = PLIB_ERROR_PLATFORM;
        }

        if (result != PLIB_OK)
        {
            plib_os_remove_file(new_path);
            core->log(PLIB_LOG_ERROR, PLIB_ARCHIVE_API_NAME, "write_file: the file could not be written");
        }
    }

    destroy(archive);
    return result;
}

static plib_result_t read_file(const plib_core_api_t *const core, const plib_archive_config_t *const config, const char *const path, const plib_archive_type_t *const type, void *const out_value)
{
    plib_archive_t *archive = NULL;
    void *data = NULL;
    size_t size = 0;

    if (core == NULL || path == NULL || !is_type(type) || out_value == NULL)
    {
        return plib_internal_bad_call(core, PLIB_ARCHIVE_API_NAME, "read_file: an argument is missing");
    }

    plib_result_t result = plib_os_read_file(core, PLIB_ARCHIVE_API_NAME, path, PLIB_ARCHIVE_MAX_BYTES, &data, &size);

    if (result != PLIB_OK)
    {
        return result;
    }

    result = create_reader_owning(core, config, data, size, &archive);

    if (result == PLIB_OK)
    {
        visit_with(archive, type, type->name, out_value);
        result = archive->result;
        destroy(archive);
    }

    return result;
}

static const plib_archive_api_t api_table = {
    .struct_size = sizeof(plib_archive_api_t),
    .create_writer = create_writer,
    .create_reader = create_reader,
    .destroy = destroy,
    .finish = finish,
    .write_file = write_file,
    .read_file = read_file,
    .is_loading = is_loading,
    .get_format = get_format,
    .get_user = get_user,
    .get_result = get_result,
    .get_message = get_message,
    .fail = fail,
    .begin_object = begin_object,
    .end_object = end_object,
    .begin_array = begin_array,
    .end_array = end_object,
    .visit_version = visit_version,
    .visit_bool = visit_bool,
    .visit_i8 = visit_i8,
    .visit_i16 = visit_i16,
    .visit_i32 = visit_i32,
    .visit_i64 = visit_i64,
    .visit_u8 = visit_u8,
    .visit_u16 = visit_u16,
    .visit_u32 = visit_u32,
    .visit_u64 = visit_u64,
    .visit_f32 = visit_f32,
    .visit_f64 = visit_f64,
    .visit_size = visit_size,
    .visit_enum = visit_enum,
    .visit_vec2 = visit_vec2,
    .visit_vec3 = visit_vec3,
    .visit_color = visit_color,
    .visit_string = visit_string,
    .visit_string_allocated = visit_string_allocated,
    .visit_bytes = visit_bytes,
    .visit_bytes_allocated = visit_bytes_allocated,
    .get_basic_type = get_basic_type,
    .visit_fixed_array = visit_fixed_array,
    .visit_array = visit_array,
    .visit_array_allocated = visit_array_allocated,
    .visit_owned = visit_owned,
    .visit_shared = visit_shared,
    .visit_polymorphic = visit_polymorphic,
};

PLIB_INTERNAL_DEFINE_PLUGIN(archive, ARCHIVE, api_table, NULL, 0)
