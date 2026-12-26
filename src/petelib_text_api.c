/**
 * @file petelib_text_api.c
 * @brief The game's texts in several languages (see petelib_text_api.h).
 *
 * A language keeps its whole file in memory.  The keys and texts are cut out of
 * it where they stand, and the entries that point at them are sorted by key.
 */

#include <ctype.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>

#include "petelib_internal.h"
#include "petelib_os.h"
#include "petelib_text_api.h"

#define MAX_FILE_SIZE (16 * 1024 * 1024)
#define MESSAGE_SIZE 256
#define CODEPOINT_LIMIT 0x110000
#define FIRST_PRINTABLE 32
#define LAST_PRINTABLE 126
#define NUMBER_SIZE 24
#define NOT_LOADED (-1)

typedef struct entry_s
{
    const char *key;
    const char *text;
} entry_t;

typedef struct language_s
{
    char code[PLIB_TEXT_MAX_CODE];
    char path[PLIB_OS_MAX_PATH]; /**< empty when it came from memory */
    plib_os_stamp_t stamp;
    char *contents;
    entry_t *entries; /**< sorted by key */
    int32_t count;
} language_t;

struct plib_text_s
{
    const plib_core_api_t *core;
    language_t *languages[PLIB_TEXT_MAX_LANGUAGES];
    int32_t language_count;
    int32_t current;
    uint32_t change_count;
};

static plib_result_t create(const plib_core_api_t *const core, plib_text_t **const out_texts)
{
    if (out_texts != NULL)
    {
        *out_texts = NULL;
    }

    if (core == NULL || out_texts == NULL)
    {
        return plib_internal_bad_call(core, PLIB_TEXT_API_NAME, "create: a pointer is NULL");
    }

    plib_text_t *const texts = (plib_text_t *)plib_internal_allocate(core, PLIB_TEXT_API_NAME, sizeof(*texts));

    if (texts == NULL)
    {
        return PLIB_ERROR_OUT_OF_MEMORY;
    }

    texts->core = core;
    *out_texts = texts;
    return PLIB_OK;
}

static void release_language(const plib_core_api_t *const core, language_t *const language)
{
    if (language != NULL)
    {
        core->release(language->contents);
        core->release(language->entries);
        core->release(language);
    }
}

static void destroy(plib_text_t *const texts)
{
    if (texts == NULL)
    {
        return;
    }

    for (int32_t index = 0; index < texts->language_count; ++index)
    {
        release_language(texts->core, texts->languages[index]);
    }

    texts->core->release(texts);
}

/* ========================================================================== */
/* Languages                                                                  */
/* ========================================================================== */

/** @brief Turns "pt_br" into "pt-br", so that codes can be compared.  @return false for no code. */
static bool make_code(const char *const language, char *const out_code)
{
    size_t length = 0;

    if (language == NULL)
    {
        return false;
    }

    for (; language[length] != '\0'; ++length)
    {
        const unsigned char character = (unsigned char)language[length];

        if (length + 1 >= PLIB_TEXT_MAX_CODE || (!isalnum(character) && character != '-' && character != '_'))
        {
            return false;
        }

        out_code[length] = (character == '_') ? '-' : (char)tolower(character);
    }

    out_code[length] = '\0';
    return length > 0;
}

/** @brief Compares two codes, or only the language in front of the region. */
static bool is_same_code(const char *const left, const char *const right, const bool is_exact)
{
    const size_t left_length = is_exact ? strlen(left) : strcspn(left, "-");
    const size_t right_length = is_exact ? strlen(right) : strcspn(right, "-");

    return left_length == right_length && memcmp(left, right, left_length) == 0;
}

/** @return The language's index, or NOT_LOADED. */
static int32_t find_language(const plib_text_t *const texts, const char *const language, const bool is_exact)
{
    char wanted[PLIB_TEXT_MAX_CODE];
    char code[PLIB_TEXT_MAX_CODE];

    if (texts == NULL || !make_code(language, wanted))
    {
        return NOT_LOADED;
    }

    for (int32_t index = 0; index < texts->language_count; ++index)
    {
        make_code(texts->languages[index]->code, code);

        if (is_same_code(code, wanted, is_exact))
        {
            return index;
        }
    }

    return NOT_LOADED;
}

static plib_result_t set_language(plib_text_t *const texts, const char *const language)
{
    char base[PLIB_TEXT_MAX_CODE];

    if (texts == NULL || !make_code(language, base))
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    int32_t index = find_language(texts, language, true);

    /* "de-AT": rather "de" than "de-CH". */
    if (index == NOT_LOADED)
    {
        base[strcspn(base, "-")] = '\0';
        index = find_language(texts, base, true);
    }

    index = (index == NOT_LOADED) ? find_language(texts, language, false) : index;

    if (index == NOT_LOADED)
    {
        return PLIB_ERROR_NOT_FOUND;
    }

    if (index != texts->current)
    {
        texts->current = index;
        texts->change_count += 1;
    }

    return PLIB_OK;
}

static const char *get_language_code(const plib_text_t *const texts, const int32_t index)
{
    return (texts != NULL && index >= 0 && index < texts->language_count) ? texts->languages[index]->code : NULL;
}

static const char *get_language(const plib_text_t *const texts)
{
    const char *const code = (texts != NULL) ? get_language_code(texts, texts->current) : NULL;

    return (code != NULL) ? code : "";
}

static int32_t get_language_count(const plib_text_t *const texts)
{
    return (texts != NULL) ? texts->language_count : 0;
}

static uint32_t get_change_count(const plib_text_t *const texts)
{
    return (texts != NULL) ? texts->change_count : 0;
}

/* ========================================================================== */
/* UTF-8                                                                      */
/* ========================================================================== */

/** @brief Reads one character and moves on.  @return -1 for bytes that are no UTF-8. */
static int32_t take_codepoint(const char **const text)
{
    static const int32_t lowest[] = { 0, 0x80, 0x800, 0x10000 };
    const unsigned char *const bytes = (const unsigned char *)*text;
    const int extra = (bytes[0] < 0x80) ? 0 : (bytes[0] >= 0xC0 && bytes[0] < 0xE0) ? 1 : (bytes[0] >= 0xE0 && bytes[0] < 0xF0) ? 2 : (bytes[0] >= 0xF0 && bytes[0] < 0xF8) ? 3 : -1;

    if (extra < 0)
    {
        return -1;
    }

    int32_t codepoint = (extra == 0) ? bytes[0] : bytes[0] & (0x3F >> extra);

    for (int index = 1; index <= extra; ++index)
    {
        if ((bytes[index] & 0xC0) != 0x80)
        {
            return -1; /* also at the end of the text */
        }

        codepoint = (codepoint << 6) | (bytes[index] & 0x3F);
    }

    const bool is_surrogate = codepoint >= 0xD800 && codepoint < 0xE000;

    if (codepoint < lowest[extra] || codepoint >= CODEPOINT_LIMIT || is_surrogate)
    {
        return -1;
    }

    *text += extra + 1;
    return codepoint;
}

static bool is_utf8(const char *text)
{
    while (*text != '\0')
    {
        if (take_codepoint(&text) < 0)
        {
            return false;
        }
    }

    return true;
}

/* ========================================================================== */
/* Files                                                                      */
/* ========================================================================== */

static bool is_key(const char *const key)
{
    size_t length = 0;

    for (; key[length] != '\0'; ++length)
    {
        const unsigned char character = (unsigned char)key[length];

        if (!isalnum(character) && character != '_' && character != '-' && character != '.')
        {
            return false;
        }
    }

    return length > 0 && length < PLIB_TEXT_MAX_KEY;
}

/** @brief Cuts spaces off both ends, in place.  @return The new start. */
static char *trim(char *text)
{
    while (*text == ' ' || *text == '\t')
    {
        text += 1;
    }

    size_t length = strlen(text);

    while (length > 0 && (text[length - 1] == ' ' || text[length - 1] == '\t' || text[length - 1] == '\r'))
    {
        length -= 1;
    }

    text[length] = '\0';
    return text;
}

/** @brief Replaces \n, \t and \\, in place.  @return false for something else after a backslash. */
static bool replace_escapes(char *const text)
{
    const char *from = text;
    char *to = text;

    while (*from != '\0')
    {
        char character = *from;

        if (character == '\\')
        {
            from += 1;

            if (*from != 'n' && *from != 't' && *from != '\\')
            {
                return false;
            }

            character = (*from == 'n') ? '\n' : (*from == 't') ? '\t' : '\\';
        }

        *to = character;
        to += 1;
        from += 1;
    }

    *to = '\0';
    return true;
}

static void warn(const plib_core_api_t *const core, const language_t *const language, const int32_t number, const char *const problem)
{
    char message[MESSAGE_SIZE];

    snprintf(message, sizeof(message), "%.120s, line %d: %s", (language->path[0] != '\0') ? language->path : language->code, (int)number, problem);
    core->log(PLIB_LOG_WARNING, PLIB_TEXT_API_NAME, message);
}

/** @brief Cuts a line into an entry.  @return What is wrong with it, or NULL. */
static const char *parse_line(char *const line, entry_t *const out_entry)
{
    char *const equals = strchr(line, '=');

    if (equals == NULL)
    {
        return "there is no '='";
    }

    *equals = '\0';

    char *const key = trim(line);
    char *const text = trim(equals + 1);

    if (!is_key(key))
    {
        return "a key has up to 63 letters, digits, '_', '-' and '.'";
    }

    if (!is_utf8(text))
    {
        return "the text is not UTF-8";
    }

    if (!replace_escapes(text))
    {
        return "after a backslash comes n, t or another backslash";
    }

    *out_entry = (entry_t){ key, text };
    return NULL;
}

static int compare_entries(const void *const left, const void *const right)
{
    const entry_t *const first = (const entry_t *)left;
    const entry_t *const second = (const entry_t *)right;
    const int order = strcmp(first->key, second->key);

    /* The same key twice: in the order of the file. */
    return (order != 0) ? order : (first->key > second->key) - (first->key < second->key);
}

/** @brief Sorts the entries.  Of several with one key, the last one in the file stays. */
static void sort_entries(const plib_core_api_t *const core, language_t *const language)
{
    int32_t kept = 0;

    if (language->count == 0)
    {
        return;
    }

    qsort(language->entries, (size_t)language->count, sizeof(*language->entries), compare_entries);

    for (int32_t index = 1; index < language->count; ++index)
    {
        if (strcmp(language->entries[kept].key, language->entries[index].key) == 0)
        {
            char message[MESSAGE_SIZE];

            snprintf(message, sizeof(message), "%.120s: '%s' is there twice", (language->path[0] != '\0') ? language->path : language->code, language->entries[index].key);
            core->log(PLIB_LOG_WARNING, PLIB_TEXT_API_NAME, message);
        }
        else
        {
            kept += 1;
        }

        language->entries[kept] = language->entries[index];
    }

    language->count = kept + 1;
}

/** @brief Fills in the entries from `contents`, which is `size` bytes and a zero. */
static plib_result_t parse_contents(const plib_core_api_t *const core, language_t *const language, const size_t size)
{
    char *line = language->contents;
    char *const end = line + size;
    int32_t line_count = 1;
    int32_t number = 0;

    if (memchr(line, '\0', size) != NULL)
    {
        core->log(PLIB_LOG_ERROR, PLIB_TEXT_API_NAME, "this is not a UTF-8 text file; some editors call it UTF-8 when saving");
        return PLIB_ERROR_CORRUPT_DATA;
    }

    for (const char *place = line; place < end; ++place)
    {
        line_count += *place == '\n';
    }

    language->entries = (entry_t *)plib_internal_allocate(core, PLIB_TEXT_API_NAME, (size_t)line_count * sizeof(*language->entries));

    if (language->entries == NULL)
    {
        return PLIB_ERROR_OUT_OF_MEMORY;
    }

    /* Some editors put an invisible mark in front. */
    if (size >= 3 && memcmp(line, "\xEF\xBB\xBF", 3) == 0)
    {
        line += 3;
    }

    while (line < end)
    {
        char *const newline = (char *)memchr(line, '\n', (size_t)(end - line));
        char *const next = (newline != NULL) ? newline + 1 : end;

        if (newline != NULL)
        {
            *newline = '\0';
        }

        char *const start = trim(line);

        number += 1;

        if (start[0] != '\0' && start[0] != '#')
        {
            const char *const problem = parse_line(start, &language->entries[language->count]);

            if (problem != NULL)
            {
                warn(core, language, number, problem);
            }

            language->count += problem == NULL;
        }

        line = next;
    }

    sort_entries(core, language);
    return PLIB_OK;
}

/** @brief Adds a language, or replaces it.  Takes over `contents`, also when it fails. */
static plib_result_t add_language(plib_text_t *const texts, const char *const code, const char *const path, const plib_os_stamp_t stamp, char *const contents, const size_t size)
{
    const plib_core_api_t *const core = texts->core;
    const int32_t existing = find_language(texts, code, true);
    language_t *const language = (language_t *)plib_internal_allocate(core, PLIB_TEXT_API_NAME, sizeof(*language));

    if (language == NULL)
    {
        core->release(contents);
        return PLIB_ERROR_OUT_OF_MEMORY;
    }

    memcpy(language->code, code, strlen(code) + 1);
    memcpy(language->path, path, strlen(path) + 1);

    language->stamp = stamp;
    language->contents = contents;

    const bool is_full = existing == NOT_LOADED && texts->language_count >= PLIB_TEXT_MAX_LANGUAGES;
    const plib_result_t result = is_full ? PLIB_ERROR_CAPACITY : parse_contents(core, language, size);

    if (result != PLIB_OK)
    {
        release_language(core, language);
        return result;
    }

    if (existing != NOT_LOADED)
    {
        release_language(core, texts->languages[existing]);

        texts->languages[existing] = language;
    }
    else
    {
        texts->languages[texts->language_count] = language;
        texts->language_count += 1;
    }

    texts->change_count += 1;
    return PLIB_OK;
}

static plib_result_t load(plib_text_t *const texts, const char *const language, const char *const path)
{
    char code[PLIB_TEXT_MAX_CODE];
    void *contents = NULL;
    size_t size = 0;

    if (texts == NULL || path == NULL || strlen(path) >= PLIB_OS_MAX_PATH || !make_code(language, code))
    {
        return plib_internal_bad_call((texts != NULL) ? texts->core : NULL, PLIB_TEXT_API_NAME, "load: the language or the path is missing or too long");
    }

    /* Before reading: a change right after it is then noticed. */
    const plib_os_stamp_t stamp = plib_os_get_stamp(path);
    const plib_result_t result = plib_os_read_file(texts->core, PLIB_TEXT_API_NAME, path, MAX_FILE_SIZE, &contents, &size);

    return (result == PLIB_OK) ? add_language(texts, language, path, stamp, (char *)contents, size) : result;
}

static plib_result_t load_memory(plib_text_t *const texts, const char *const language, const char *const data, const size_t size)
{
    const plib_os_stamp_t no_stamp = { .write_time = PLIB_OS_NO_TIME };
    char code[PLIB_TEXT_MAX_CODE];

    if (texts == NULL || (data == NULL && size > 0) || size > MAX_FILE_SIZE || !make_code(language, code))
    {
        return plib_internal_bad_call((texts != NULL) ? texts->core : NULL, PLIB_TEXT_API_NAME, "load_memory: the language or the text is missing or too long");
    }

    char *const contents = (char *)plib_internal_allocate(texts->core, PLIB_TEXT_API_NAME, size + 1);

    if (contents == NULL)
    {
        return PLIB_ERROR_OUT_OF_MEMORY;
    }

    if (size > 0)
    {
        memcpy(contents, data, size);
    }

    return add_language(texts, language, "", no_stamp, contents, size);
}

static int32_t reload_changed(plib_text_t *const texts)
{
    int32_t count = 0;

    for (int32_t index = 0; texts != NULL && index < texts->language_count; ++index)
    {
        language_t *const language = texts->languages[index];
        const bool is_file = language->path[0] != '\0';
        const plib_os_stamp_t stamp = is_file ? plib_os_get_stamp(language->path) : language->stamp;

        /* Some editors delete the file before they write the new one. */
        if (stamp.write_time == PLIB_OS_NO_TIME || plib_os_is_same_stamp(stamp, language->stamp))
        {
            continue;
        }

        char code[PLIB_TEXT_MAX_CODE];
        char path[PLIB_OS_MAX_PATH];

        /* `load` frees the ones in the language.  When it fails, it tries again after the next change. */
        memcpy(code, language->code, sizeof(code));
        memcpy(path, language->path, sizeof(path));

        language->stamp = stamp;
        count += load(texts, code, path) == PLIB_OK;
    }

    return count;
}

/* ========================================================================== */
/* Texts                                                                      */
/* ========================================================================== */

static int compare_key(const void *const key, const void *const entry)
{
    return strcmp((const char *)key, ((const entry_t *)entry)->key);
}

static const char *find_text(const language_t *const language, const char *const key)
{
    if (language->count == 0)
    {
        return NULL;
    }

    const entry_t *const entry = (const entry_t *)bsearch(key, language->entries, (size_t)language->count, sizeof(*language->entries), compare_key);

    return (entry != NULL) ? entry->text : NULL;
}

static const char *find(const plib_text_t *const texts, const char *const language, const char *const key)
{
    const int32_t index = find_language(texts, language, true);

    return (index != NOT_LOADED && key != NULL) ? find_text(texts->languages[index], key) : NULL;
}

static const char *get(const plib_text_t *const texts, const char *const key)
{
    if (key == NULL)
    {
        return "";
    }

    if (texts == NULL || texts->language_count == 0)
    {
        return key;
    }

    const char *text = find_text(texts->languages[texts->current], key);

    text = (text == NULL) ? find_text(texts->languages[0], key) : text;
    return (text != NULL) ? text : key;
}

typedef enum plural_rule_e
{
    PLURAL_ENGLISH = 0, /**< one: 1 */
    PLURAL_NONE,
    PLURAL_FRENCH, /**< one: 0 and 1 */
    PLURAL_RUSSIAN,
    PLURAL_SERBIAN,
    PLURAL_POLISH,
    PLURAL_CZECH,
    PLURAL_LITHUANIAN,
    PLURAL_LATVIAN,
    PLURAL_ROMANIAN,
    PLURAL_SLOVENIAN,
    PLURAL_ARABIC,
    PLURAL_HEBREW
} plural_rule_t;

static plural_rule_t get_plural_rule(const char *const language)
{
    static const struct
    {
        const char *codes; /**< with a space before and after each */
        plural_rule_t rule;
    } rules[] = {
        { " ja zh ko vi th id ms lo my yue ", PLURAL_NONE },
        { " fr pt hi bn fa gu kn zu am hy ", PLURAL_FRENCH },
        { " ru uk be ", PLURAL_RUSSIAN },
        { " sr hr bs sh ", PLURAL_SERBIAN },
        { " pl ", PLURAL_POLISH },
        { " cs sk ", PLURAL_CZECH },
        { " lt ", PLURAL_LITHUANIAN },
        { " lv ", PLURAL_LATVIAN },
        { " ro mo ", PLURAL_ROMANIAN },
        { " sl ", PLURAL_SLOVENIAN },
        { " ar ", PLURAL_ARABIC },
        { " he iw ", PLURAL_HEBREW },
    };
    char code[PLIB_TEXT_MAX_CODE];
    char word[PLIB_TEXT_MAX_CODE + 2];

    if (!make_code(language, code) || strcmp(code, "pt-pt") == 0)
    {
        return PLURAL_ENGLISH;
    }

    snprintf(word, sizeof(word), " %.*s ", (int)strcspn(code, "-"), code);

    for (size_t index = 0; index < sizeof(rules) / sizeof(rules[0]); ++index)
    {
        if (strstr(rules[index].codes, word) != NULL)
        {
            return rules[index].rule;
        }
    }

    return PLURAL_ENGLISH;
}

/** @brief The name of the form that a number takes in a language. */
static const char *get_plural_form(const char *const language, const int64_t count)
{
    const uint64_t number = (count < 0) ? 0u - (uint64_t)count : (uint64_t)count;
    const unsigned int last = (unsigned int)(number % 10u);
    const unsigned int last_two = (unsigned int)(number % 100u);
    const bool is_teen = last_two >= 11 && last_two <= 19;
    const bool is_slavic_few = last >= 2 && last <= 4 && !(last_two >= 12 && last_two <= 14);
    const bool is_slavic_one = last == 1 && last_two != 11;

    switch (get_plural_rule(language))
    {
        case PLURAL_NONE:
            return "other";

        case PLURAL_FRENCH:
            return (number <= 1) ? "one" : "other";

        case PLURAL_RUSSIAN:
            return is_slavic_one ? "one" : is_slavic_few ? "few" : "many";

        case PLURAL_SERBIAN:
            return is_slavic_one ? "one" : is_slavic_few ? "few" : "other";

        case PLURAL_POLISH:
            return (number == 1) ? "one" : is_slavic_few ? "few" : "many";

        case PLURAL_CZECH:
            return (number == 1) ? "one" : (number >= 2 && number <= 4) ? "few" : "other";

        case PLURAL_LITHUANIAN:
            return (last == 1 && !is_teen) ? "one" : (last >= 2 && !is_teen) ? "few" : "other";

        case PLURAL_LATVIAN:
            return (last == 0 || is_teen) ? "zero" : (last == 1) ? "one" : "other";

        case PLURAL_ROMANIAN:
            return (number == 1) ? "one" : (number == 0 || (last_two >= 1 && last_two <= 19)) ? "few" : "other";

        case PLURAL_SLOVENIAN:
            return (last_two == 1) ? "one" : (last_two == 2) ? "two" : (last_two == 3 || last_two == 4) ? "few" : "other";

        case PLURAL_ARABIC:
            return (number == 0) ? "zero" : (number == 1) ? "one" : (number == 2) ? "two" : (last_two >= 3 && last_two <= 10) ? "few" : (last_two >= 11) ? "many" : "other";

        case PLURAL_HEBREW:
            return (number == 1) ? "one" : (number == 2) ? "two" : "other";

        case PLURAL_ENGLISH:
            break;
    }

    return (number == 1) ? "one" : "other";
}

static const char *find_plural(const language_t *const language, const char *const key, const int64_t count)
{
    char full_key[PLIB_TEXT_MAX_KEY];
    const int length = snprintf(full_key, sizeof(full_key), "%s.%s", key, get_plural_form(language->code, count));
    const char *const text = (length < PLIB_TEXT_MAX_KEY) ? find_text(language, full_key) : NULL;

    if (text != NULL)
    {
        return text;
    }

    const int other_length = snprintf(full_key, sizeof(full_key), "%s.other", key);

    return (other_length < PLIB_TEXT_MAX_KEY) ? find_text(language, full_key) : NULL;
}

static const char *get_plural(const plib_text_t *const texts, const char *const key, const int64_t count)
{
    if (texts == NULL || texts->language_count == 0 || key == NULL)
    {
        return get(texts, key);
    }

    const char *text = find_plural(texts->languages[texts->current], key, count);

    /* The other language has its own rules. */
    text = (text == NULL) ? find_plural(texts->languages[0], key, count) : text;
    return (text != NULL) ? text : get(texts, key);
}

static const char *get_missing(const plib_text_t *const texts, const char *const language, int32_t index)
{
    const int32_t place = find_language(texts, language, true);

    if (place == NOT_LOADED || index < 0)
    {
        return NULL;
    }

    const language_t *const first = texts->languages[0];

    for (int32_t entry = 0; entry < first->count; ++entry)
    {
        if (find_text(texts->languages[place], first->entries[entry].key) != NULL)
        {
            continue;
        }

        if (index == 0)
        {
            return first->entries[entry].key;
        }

        index -= 1;
    }

    return NULL;
}

/* ========================================================================== */
/* Values in texts                                                            */
/* ========================================================================== */

typedef struct writer_s
{
    char *text;
    size_t length;
    size_t capacity; /**< without the terminator */
    bool is_cut;
} writer_t;

static void write_bytes(writer_t *const writer, const char *const bytes, const size_t count)
{
    const size_t room = writer->capacity - writer->length;
    const size_t written = writer->is_cut ? 0 : (count < room) ? count : room;

    memcpy(writer->text + writer->length, bytes, written);

    writer->length += written;
    writer->is_cut = writer->is_cut || written < count;
}

/** @brief Takes away the start of a character that was cut in the middle. */
static void drop_half_character(writer_t *const writer)
{
    size_t start = writer->length;

    while (start > 0 && ((unsigned char)writer->text[start - 1] & 0xC0) == 0x80)
    {
        start -= 1;
    }

    if (start > 0 && ((unsigned char)writer->text[start - 1] & 0xC0) == 0xC0)
    {
        const char *place = &writer->text[start - 1];

        writer->text[writer->length] = '\0';

        if (take_codepoint(&place) < 0)
        {
            writer->length = start - 1;
        }
    }
}

static const plib_text_argument_t *find_argument(const plib_text_argument_t *const arguments, const int32_t argument_count, const char *const name, const size_t length)
{
    for (int32_t index = 0; index < argument_count; ++index)
    {
        const char *const other = arguments[index].name;

        if (other != NULL && strlen(other) == length && memcmp(other, name, length) == 0)
        {
            return &arguments[index];
        }
    }

    return NULL;
}

static plib_result_t format(const char *text, const plib_text_argument_t *const arguments, const int32_t argument_count, char *const out_text, const size_t capacity)
{
    if (out_text == NULL || capacity == 0)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    out_text[0] = '\0';

    if (text == NULL || argument_count < 0 || (arguments == NULL && argument_count > 0))
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    writer_t writer = { .text = out_text, .capacity = capacity - 1 };

    while (*text != '\0')
    {
        const size_t plain = strcspn(text, "{");

        write_bytes(&writer, text, plain);

        text += plain;

        if (*text == '\0')
        {
            break;
        }

        const size_t length = strcspn(text + 1, "{}");
        const bool is_name = text[1 + length] == '}';
        const plib_text_argument_t *const argument = is_name ? find_argument(arguments, argument_count, text + 1, length) : NULL;

        if (argument != NULL)
        {
            char number[NUMBER_SIZE];

            snprintf(number, sizeof(number), "%" PRId64, argument->number);

            const char *const value = (argument->text != NULL) ? argument->text : number;

            write_bytes(&writer, value, strlen(value));

            text += length + 2;
        }
        else
        {
            write_bytes(&writer, "{", 1);

            text += (text[1] == '{') ? 2 : 1;
        }
    }

    if (writer.is_cut)
    {
        drop_half_character(&writer);
    }

    out_text[writer.length] = '\0';
    return writer.is_cut ? PLIB_ERROR_CAPACITY : PLIB_OK;
}

/* ========================================================================== */
/* Fonts and the system                                                       */
/* ========================================================================== */

static void mark_codepoints(const language_t *const language, unsigned char *const marks)
{
    for (int32_t index = 0; index < language->count; ++index)
    {
        const char *text = language->entries[index].text;

        while (*text != '\0')
        {
            const int32_t codepoint = take_codepoint(&text);

            /* Line breaks and tabs have no picture. */
            if (codepoint >= FIRST_PRINTABLE)
            {
                marks[codepoint / 8] |= (unsigned char)(1u << (codepoint % 8));
            }
            else if (codepoint < 0)
            {
                break; /* checked when it was loaded */
            }
        }
    }
}

static plib_result_t get_codepoints(const plib_text_t *const texts, const char *const language, int32_t *const out_codepoints, const int32_t capacity, int32_t *const out_count)
{
    if (out_count != NULL)
    {
        *out_count = 0;
    }

    if (texts == NULL || out_count == NULL || capacity < 0)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    const int32_t only = find_language(texts, language, true);

    if (language != NULL && only == NOT_LOADED)
    {
        return PLIB_ERROR_NOT_FOUND;
    }

    unsigned char *const marks = (unsigned char *)plib_internal_allocate(texts->core, PLIB_TEXT_API_NAME, CODEPOINT_LIMIT / 8);

    if (marks == NULL)
    {
        return PLIB_ERROR_OUT_OF_MEMORY;
    }

    for (int32_t index = 0; index < texts->language_count; ++index)
    {
        if (language == NULL || index == only)
        {
            mark_codepoints(texts->languages[index], marks);
        }
    }

    for (int32_t codepoint = FIRST_PRINTABLE; codepoint < CODEPOINT_LIMIT; ++codepoint)
    {
        const bool is_used = codepoint <= LAST_PRINTABLE || (marks[codepoint / 8] & (1u << (codepoint % 8))) != 0;

        if (is_used && out_codepoints != NULL && *out_count < capacity)
        {
            out_codepoints[*out_count] = codepoint;
        }

        *out_count += is_used;
    }

    texts->core->release(marks);
    return (out_codepoints != NULL && *out_count > capacity) ? PLIB_ERROR_CAPACITY : PLIB_OK;
}

static plib_result_t get_system_language(char *const out_language, const size_t capacity)
{
    char language[64];

    if (out_language == NULL || capacity == 0)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    out_language[0] = '\0';

    if (!plib_os_get_language(language, sizeof(language)))
    {
        return PLIB_ERROR_NOT_FOUND;
    }

    /* "de_DE.UTF-8" and "sr_RS@latin" say more than is wanted. */
    language[strcspn(language, ".@")] = '\0';

    for (char *place = strchr(language, '_'); place != NULL; place = strchr(place, '_'))
    {
        *place = '-';
    }

    if (language[0] == '\0' || strcmp(language, "C") == 0 || strcmp(language, "POSIX") == 0)
    {
        return PLIB_ERROR_NOT_FOUND;
    }

    if (strlen(language) >= capacity)
    {
        return PLIB_ERROR_CAPACITY;
    }

    memcpy(out_language, language, strlen(language) + 1);
    return PLIB_OK;
}

static const plib_text_api_t text_api = {
    .struct_size = sizeof(plib_text_api_t),
    .create = create,
    .destroy = destroy,
    .load = load,
    .load_memory = load_memory,
    .reload_changed = reload_changed,
    .set_language = set_language,
    .get_language = get_language,
    .get_language_count = get_language_count,
    .get_language_code = get_language_code,
    .get = get,
    .get_plural = get_plural,
    .find = find,
    .get_missing = get_missing,
    .format = format,
    .get_codepoints = get_codepoints,
    .get_system_language = get_system_language,
    .get_change_count = get_change_count,
};

PLIB_INTERNAL_DEFINE_PLUGIN(text, TEXT, text_api, NULL, 0)
