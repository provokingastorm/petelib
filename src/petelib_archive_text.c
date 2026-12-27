/**
 * @file petelib_archive_text.c
 * @brief JSON and XML for archives (see petelib_archive_internal.h).
 *
 * Writing goes straight to the output.  Reading first cuts the whole file into
 * nodes, because entries can come in any order.
 *
 * Based on cereal, Copyright (c) 2014 Randolph Voorhies, Shane Grant, and its C version,
 * Copyright (c) 2026 the cereal C99 port contributors.  BSD 3-Clause licence: see
 * THIRD_PARTY_NOTICES.md.
 */

#include <stdio.h>

#include "petelib_archive_internal.h"
#include "petelib_internal.h"

#define ROOT_NAME "cereal"
#define BYTE_ORDER_MARK "\xEF\xBB\xBF"
#define AUTOMATIC_NAME_SIZE 32
#define LAST_CODEPOINT 0x10FFFFu
#define MAX_PARSE_DEPTH (PLIB_ARCHIVE_MAX_DEPTH + 2) /* the root, and the values in the deepest object */

static bool is_space(const char character)
{
    return character == ' ' || character == '\t' || character == '\n' || character == '\r';
}

static bool is_json(const plib_archive_t *const archive)
{
    return archive->config.format == PLIB_ARCHIVE_JSON;
}

/* ========================================================================== */
/* Writing: both formats                                                      */
/* ========================================================================== */

static bool write_text(plib_archive_t *const archive, const char *const text)
{
    return plib_archive_write(archive, text, strlen(text));
}

static bool write_new_line(plib_archive_t *const archive, const size_t depth)
{
    if (archive->config.is_compact)
    {
        return true;
    }

    bool is_written = write_text(archive, "\n");

    for (size_t count = depth * (size_t)archive->config.indent_size; count > 0 && is_written; --count)
    {
        is_written = plib_archive_write(archive, &archive->config.indent_character, 1);
    }

    return is_written;
}

static plib_archive_out_frame_t *get_out_frame(const plib_archive_t *const archive)
{
    return &archive->out_frames[archive->out_frame_count - 1];
}

static plib_archive_out_frame_t *push_out_frame(plib_archive_t *const archive)
{
    void *frames = archive->out_frames;

    if (!plib_archive_reserve(archive, &frames, &archive->out_frame_capacity, archive->out_frame_count + 1, sizeof(archive->out_frames[0])))
    {
        return NULL;
    }

    archive->out_frames = (plib_archive_out_frame_t *)frames;
    archive->out_frame_count += 1;

    plib_archive_out_frame_t *const frame = get_out_frame(archive);

    memset(frame, 0, sizeof(*frame));
    return frame;
}

/** @brief Gives an entry without a name the next one: "value0", "value1" and so on. */
static const char *choose_name(plib_archive_out_frame_t *const frame, const char *const name, char *const buffer)
{
    if (name != NULL)
    {
        return name;
    }

    snprintf(buffer, AUTOMATIC_NAME_SIZE, "value%u", (unsigned int)frame->name_counter);
    frame->name_counter += 1;
    return buffer;
}

/* ========================================================================== */
/* Writing JSON                                                               */
/* ========================================================================== */

static bool write_json_string(plib_archive_t *const archive, const char *const text, const size_t size)
{
    size_t start = 0;
    bool is_written = write_text(archive, "\"");

    for (size_t index = 0; index < size && is_written; ++index)
    {
        const unsigned char character = (unsigned char)text[index];
        char escape[8];

        switch (character)
        {
            case '"':
                snprintf(escape, sizeof(escape), "\\\"");
                break;

            case '\\':
                snprintf(escape, sizeof(escape), "\\\\");
                break;

            case '\b':
                snprintf(escape, sizeof(escape), "\\b");
                break;

            case '\f':
                snprintf(escape, sizeof(escape), "\\f");
                break;

            case '\n':
                snprintf(escape, sizeof(escape), "\\n");
                break;

            case '\r':
                snprintf(escape, sizeof(escape), "\\r");
                break;

            case '\t':
                snprintf(escape, sizeof(escape), "\\t");
                break;

            default:
                if (character >= ' ')
                {
                    continue;
                }

                snprintf(escape, sizeof(escape), "\\u%04X", (unsigned int)character);
                break;
        }

        is_written = plib_archive_write(archive, text + start, index - start) && write_text(archive, escape);
        start = index + 1;
    }

    return is_written && plib_archive_write(archive, text + start, size - start) && write_text(archive, "\"");
}

/** @brief Writes what comes before a value: the bracket of its object, a comma and its name. */
static bool begin_json_value(plib_archive_t *const archive, const char *const name)
{
    plib_archive_out_frame_t *const frame = get_out_frame(archive);
    char buffer[AUTOMATIC_NAME_SIZE];
    const char *const before = (frame->child_count > 0) ? "," : frame->is_array ? "[" : "{";

    frame->child_count += 1;

    if (!write_text(archive, before) || !write_new_line(archive, archive->out_frame_count))
    {
        return false;
    }

    if (frame->is_array)
    {
        return true;
    }

    const char *const chosen = choose_name(frame, name, buffer);

    return write_json_string(archive, chosen, strlen(chosen)) && write_text(archive, archive->config.is_compact ? ":" : ": ");
}

static bool close_json(plib_archive_t *const archive)
{
    const plib_archive_out_frame_t frame = *get_out_frame(archive);

    archive->out_frame_count -= 1;

    if (frame.child_count == 0)
    {
        return write_text(archive, frame.is_array ? "[]" : "{}");
    }

    return write_new_line(archive, archive->out_frame_count) && write_text(archive, frame.is_array ? "]" : "}");
}

/* ========================================================================== */
/* Writing XML                                                                */
/* ========================================================================== */

static bool write_xml_escaped(plib_archive_t *const archive, const char *const text, const size_t size)
{
    size_t start = 0;
    bool is_written = true;

    for (size_t index = 0; index < size && is_written; ++index)
    {
        const char *entity = NULL;

        switch (text[index])
        {
            case '&':
                entity = "&amp;";
                break;

            case '<':
                entity = "&lt;";
                break;

            case '>':
                entity = "&gt;";
                break;

            case '"':
                entity = "&quot;";
                break;

            case '\'':
                entity = "&apos;";
                break;

            default:
                continue;
        }

        is_written = plib_archive_write(archive, text + start, index - start) && write_text(archive, entity);
        start = index + 1;
    }

    return is_written && plib_archive_write(archive, text + start, size - start);
}

/** @brief Whether a name can stand in a tag. */
static bool is_xml_name(const char *const name)
{
    return name[0] != '\0' && strpbrk(name, " \t\r\n/<>=&\"'") == NULL && name[0] != '!' && name[0] != '?';
}

static bool finish_tag(plib_archive_t *const archive, plib_archive_out_frame_t *const frame)
{
    if (!frame->is_tag_open)
    {
        return true;
    }

    frame->is_tag_open = false;
    return write_text(archive, ">");
}

static bool open_xml(plib_archive_t *const archive, const char *const name)
{
    plib_archive_out_frame_t *const parent = get_out_frame(archive);
    char buffer[AUTOMATIC_NAME_SIZE];
    const char *const chosen = choose_name(parent, name, buffer);
    const size_t name_offset = archive->open_names.size;

    if (!is_xml_name(chosen))
    {
        return plib_archive_set_error(archive, PLIB_ERROR_INVALID_ARGUMENT, "'%s' can't be a name in XML", chosen);
    }

    parent->child_count += 1;

    if (!finish_tag(archive, parent) || !write_new_line(archive, archive->out_frame_count) || !write_text(archive, "<") || !write_text(archive, chosen) || !plib_archive_append(archive, &archive->open_names, chosen, strlen(chosen) + 1))
    {
        return false;
    }

    plib_archive_out_frame_t *const frame = push_out_frame(archive);

    if (frame == NULL)
    {
        return false;
    }

    frame->name_offset = name_offset;
    frame->is_tag_open = true;
    return true;
}

static bool close_xml(plib_archive_t *const archive)
{
    const plib_archive_out_frame_t frame = *get_out_frame(archive);

    archive->out_frame_count -= 1;
    archive->open_names.size = frame.name_offset;

    if (frame.is_tag_open)
    {
        return write_text(archive, "/>");
    }

    if (frame.child_count > 0 && !write_new_line(archive, archive->out_frame_count))
    {
        return false;
    }

    return write_text(archive, "</") && write_text(archive, (const char *)archive->open_names.data + frame.name_offset) && write_text(archive, ">");
}

static bool write_xml_value(plib_archive_t *const archive, const char *const name, const char *const text, const size_t size)
{
    if (!open_xml(archive, name))
    {
        return false;
    }

    /* Readers cut off spaces around a text, unless this asks them not to. */
    if (size > 0 && (is_space(text[0]) || is_space(text[size - 1])) && !write_text(archive, " xml:space=\"preserve\""))
    {
        return false;
    }

    return finish_tag(archive, get_out_frame(archive)) && write_xml_escaped(archive, text, size) && close_xml(archive);
}

/* ========================================================================== */
/* Writing: what petelib_archive_api.c calls                                  */
/* ========================================================================== */

bool plib_archive_text_begin(plib_archive_t *const archive)
{
    if (is_json(archive))
    {
        return push_out_frame(archive) != NULL;
    }

    if (!write_text(archive, "<?xml version=\"1.0\" encoding=\"utf-8\"?>") || !write_new_line(archive, 0) || !write_text(archive, "<" ROOT_NAME) || !plib_archive_append(archive, &archive->open_names, ROOT_NAME, sizeof(ROOT_NAME)))
    {
        return false;
    }

    plib_archive_out_frame_t *const root = push_out_frame(archive);

    if (root == NULL)
    {
        return false;
    }

    root->is_tag_open = true;
    return true;
}

bool plib_archive_text_finish(plib_archive_t *const archive)
{
    return plib_archive_text_close(archive) && write_new_line(archive, 0);
}

bool plib_archive_text_open(plib_archive_t *const archive, const char *const name)
{
    return is_json(archive) ? (begin_json_value(archive, name) && push_out_frame(archive) != NULL) : open_xml(archive, name);
}

bool plib_archive_text_close(plib_archive_t *const archive)
{
    return is_json(archive) ? close_json(archive) : close_xml(archive);
}

bool plib_archive_text_set_array(plib_archive_t *const archive)
{
    if (is_json(archive))
    {
        get_out_frame(archive)->is_array = true;
        return true;
    }

    return archive->config.has_no_xml_sizes || write_text(archive, " size=\"dynamic\"");
}

bool plib_archive_text_write(plib_archive_t *const archive, const char *const name, const char *const text, const size_t size, const bool is_string)
{
    if (!is_json(archive))
    {
        return write_xml_value(archive, name, text, size);
    }

    return begin_json_value(archive, name) && (is_string ? write_json_string(archive, text, size) : plib_archive_write(archive, text, size));
}

/* ========================================================================== */
/* Parsing: both formats                                                      */
/* ========================================================================== */

typedef struct parser_s
{
    plib_archive_t *archive;
    char *start;
    char *at;
    char *end; /**< a zero byte stands here */
    int32_t depth;
} parser_t;

/** @return Always false. */
static bool fail_parsing(const parser_t *const parser, const char *const what)
{
    return plib_archive_set_error(parser->archive, PLIB_ERROR_CORRUPT_DATA, "%s: %s at byte %zu", is_json(parser->archive) ? "JSON" : "XML", what, (size_t)(parser->at - parser->start));
}

static bool is_at_end(const parser_t *const parser)
{
    return parser->at >= parser->end;
}

/** @brief Whether `character` comes next.  Never at the end of the file. */
static bool is_next(const parser_t *const parser, const char character)
{
    return !is_at_end(parser) && *parser->at == character;
}

static bool is_next_text(const parser_t *const parser, const char *const text)
{
    const size_t size = strlen(text);

    return (size_t)(parser->end - parser->at) >= size && memcmp(parser->at, text, size) == 0;
}

static void skip_spaces(parser_t *const parser)
{
    while (!is_at_end(parser) && is_space(*parser->at))
    {
        parser->at += 1;
    }
}

static plib_archive_node_t *add_node(plib_archive_t *const archive, plib_archive_node_t *const parent)
{
    if (archive->node_blocks == NULL || archive->node_blocks->used == PLIB_ARCHIVE_NODE_BLOCK_SIZE)
    {
        plib_archive_node_block_t *const block = (plib_archive_node_block_t *)archive->core->allocate(sizeof(*block), 0, PLIB_ARCHIVE_API_NAME);

        if (block == NULL)
        {
            plib_archive_set_error(archive, PLIB_ERROR_OUT_OF_MEMORY, "out of memory");
            return NULL;
        }

        block->next = archive->node_blocks;
        block->used = 0;
        archive->node_blocks = block;
    }

    plib_archive_node_t *const node = &archive->node_blocks->nodes[archive->node_blocks->used];

    archive->node_blocks->used += 1;
    memset(node, 0, sizeof(*node));
    node->text = "";

    if (parent != NULL)
    {
        if (parent->last_child != NULL)
        {
            parent->last_child->next = node;
        }
        else
        {
            parent->first_child = node;
        }

        parent->last_child = node;
        parent->child_count += 1;
    }

    return node;
}

/** @brief The value of a digit in base 10 or 16, or -1. */
static int get_digit(const char character, const int base)
{
    int digit = -1;

    if (character >= '0' && character <= '9')
    {
        digit = character - '0';
    }
    else if (character >= 'a' && character <= 'f')
    {
        digit = character - 'a' + 10;
    }
    else if (character >= 'A' && character <= 'F')
    {
        digit = character - 'A' + 10;
    }

    return (digit < base) ? digit : -1;
}

/** @brief Writes a character as UTF-8.  @return The number of bytes, up to 4. */
static size_t put_utf8(const uint32_t codepoint, char *const out)
{
    if (codepoint < 0x80)
    {
        out[0] = (char)codepoint;
        return 1;
    }

    if (codepoint < 0x800)
    {
        out[0] = (char)(0xC0 | (codepoint >> 6));
        out[1] = (char)(0x80 | (codepoint & 0x3F));
        return 2;
    }

    if (codepoint < 0x10000)
    {
        out[0] = (char)(0xE0 | (codepoint >> 12));
        out[1] = (char)(0x80 | ((codepoint >> 6) & 0x3F));
        out[2] = (char)(0x80 | (codepoint & 0x3F));
        return 3;
    }

    out[0] = (char)(0xF0 | (codepoint >> 18));
    out[1] = (char)(0x80 | ((codepoint >> 12) & 0x3F));
    out[2] = (char)(0x80 | ((codepoint >> 6) & 0x3F));
    out[3] = (char)(0x80 | (codepoint & 0x3F));
    return 4;
}

/* ========================================================================== */
/* Parsing JSON                                                               */
/* ========================================================================== */

static bool parse_hex4(parser_t *const parser, uint32_t *const out_value)
{
    *out_value = 0;

    for (int count = 0; count < 4; ++count)
    {
        const int digit = is_at_end(parser) ? -1 : get_digit(*parser->at, 16);

        if (digit < 0)
        {
            return fail_parsing(parser, "invalid \\u");
        }

        *out_value = (*out_value << 4) | (uint32_t)digit;
        parser->at += 1;
    }

    return true;
}

/** @brief Reads what follows "\u", and a second "\u" for characters that need two. */
static bool parse_json_codepoint(parser_t *const parser, uint32_t *const out_codepoint)
{
    uint32_t low = 0;

    if (!parse_hex4(parser, out_codepoint))
    {
        return false;
    }

    if (*out_codepoint < 0xD800 || *out_codepoint > 0xDFFF)
    {
        return true;
    }

    if (*out_codepoint > 0xDBFF || !is_next_text(parser, "\\u"))
    {
        return fail_parsing(parser, "half a character");
    }

    parser->at += 2;

    if (!parse_hex4(parser, &low))
    {
        return false;
    }

    if (low < 0xDC00 || low > 0xDFFF)
    {
        return fail_parsing(parser, "half a character");
    }

    *out_codepoint = 0x10000 + ((*out_codepoint - 0xD800) << 10) + (low - 0xDC00);
    return true;
}

/** @brief Reads a string where it stands.  What it stands for is never longer than how it is written. */
static bool parse_json_string(parser_t *const parser, const char **const out_text, size_t *const out_size)
{
    parser->at += 1;

    char *const start = parser->at;
    char *write = start;

    while (!is_at_end(parser))
    {
        char character = *parser->at;

        parser->at += 1;

        if (character == '"')
        {
            *write = '\0';
            *out_text = start;
            *out_size = (size_t)(write - start);
            return true;
        }

        if ((unsigned char)character < ' ')
        {
            return fail_parsing(parser, "a control character in a string");
        }

        if (character == '\\')
        {
            uint32_t codepoint = 0;

            character = *parser->at; /* the zero at the end isn't an escape */
            parser->at += is_at_end(parser) ? 0 : 1;

            switch (character)
            {
                case '"':
                case '\\':
                case '/':
                    break;

                case 'b':
                    character = '\b';
                    break;

                case 'f':
                    character = '\f';
                    break;

                case 'n':
                    character = '\n';
                    break;

                case 'r':
                    character = '\r';
                    break;

                case 't':
                    character = '\t';
                    break;

                case 'u':
                    if (!parse_json_codepoint(parser, &codepoint))
                    {
                        return false;
                    }

                    write += put_utf8(codepoint, write);
                    continue;

                default:
                    return fail_parsing(parser, "an unknown escape");
            }
        }

        *write = character;
        write += 1;
    }

    return fail_parsing(parser, "a string without an end");
}

static bool parse_json_word(parser_t *const parser, plib_archive_node_t *const node, const plib_archive_node_kind_t kind, const char *const word)
{
    if (!is_next_text(parser, word))
    {
        return fail_parsing(parser, "an unknown word");
    }

    parser->at += strlen(word);
    node->kind = kind;
    node->text = word;
    node->text_size = strlen(word);
    return true;
}

static bool parse_json_number(parser_t *const parser, plib_archive_node_t *const node)
{
    const char *const start = parser->at;

    while (!is_at_end(parser) && *parser->at != '\0' && strchr("+-.eE0123456789", *parser->at) != NULL)
    {
        parser->at += 1;
    }

    if (parser->at == start)
    {
        return fail_parsing(parser, "an unexpected character");
    }

    node->kind = PLIB_ARCHIVE_NODE_NUMBER;
    node->text = start;
    node->text_size = (size_t)(parser->at - start);
    return true;
}

static bool parse_json_value(parser_t *parser, plib_archive_node_t *node);

static bool parse_json_children(parser_t *const parser, plib_archive_node_t *const node)
{
    const bool is_object = node->kind == PLIB_ARCHIVE_NODE_OBJECT;
    const char closing = is_object ? '}' : ']';

    parser->at += 1;
    parser->depth += 1;

    if (parser->depth > MAX_PARSE_DEPTH)
    {
        return fail_parsing(parser, "too many objects inside each other");
    }

    skip_spaces(parser);

    if (is_next(parser, closing))
    {
        parser->at += 1;
        parser->depth -= 1;
        return true;
    }

    for (;;)
    {
        plib_archive_node_t *const child = add_node(parser->archive, node);
        size_t name_size = 0;

        if (child == NULL)
        {
            return false;
        }

        if (is_object)
        {
            skip_spaces(parser);

            if (!is_next(parser, '"'))
            {
                return fail_parsing(parser, "a name is missing");
            }

            if (!parse_json_string(parser, &child->name, &name_size))
            {
                return false;
            }

            skip_spaces(parser);

            if (!is_next(parser, ':'))
            {
                return fail_parsing(parser, "':' is missing");
            }

            parser->at += 1;
        }

        if (!parse_json_value(parser, child))
        {
            return false;
        }

        skip_spaces(parser);

        if (is_next(parser, closing))
        {
            parser->at += 1;
            parser->depth -= 1;
            return true;
        }

        if (!is_next(parser, ','))
        {
            return fail_parsing(parser, is_object ? "',' or '}' is missing" : "',' or ']' is missing");
        }

        parser->at += 1;
    }
}

static bool parse_json_value(parser_t *const parser, plib_archive_node_t *const node)
{
    skip_spaces(parser);

    switch (*parser->at)
    {
        case '{':
            node->kind = PLIB_ARCHIVE_NODE_OBJECT;
            return parse_json_children(parser, node);

        case '[':
            node->kind = PLIB_ARCHIVE_NODE_ARRAY;
            return parse_json_children(parser, node);

        case '"':
            node->kind = PLIB_ARCHIVE_NODE_STRING;
            return parse_json_string(parser, &node->text, &node->text_size);

        case 't':
            return parse_json_word(parser, node, PLIB_ARCHIVE_NODE_BOOL, "true");

        case 'f':
            return parse_json_word(parser, node, PLIB_ARCHIVE_NODE_BOOL, "false");

        case 'n':
            return parse_json_word(parser, node, PLIB_ARCHIVE_NODE_NULL, "null");

        default:
            return parse_json_number(parser, node);
    }
}

static bool parse_json(parser_t *const parser, plib_archive_node_t *const root)
{
    skip_spaces(parser);

    if (!is_next(parser, '{'))
    {
        return fail_parsing(parser, "'{' is missing");
    }

    if (!parse_json_value(parser, root))
    {
        return false;
    }

    skip_spaces(parser);
    return is_at_end(parser) || fail_parsing(parser, "something follows the last '}'");
}

/* ========================================================================== */
/* Parsing XML: elements, comments, CDATA and entities                        */
/* ========================================================================== */

static bool skip_past(parser_t *const parser, const char *const text)
{
    while (!is_at_end(parser))
    {
        if (is_next_text(parser, text))
        {
            parser->at += strlen(text);
            return true;
        }

        parser->at += 1;
    }

    return fail_parsing(parser, "a comment or tag without an end");
}

static size_t skip_xml_name(parser_t *const parser)
{
    const char *const start = parser->at;

    while (!is_at_end(parser) && *parser->at != '\0' && !is_space(*parser->at) && strchr("/<>=", *parser->at) == NULL)
    {
        parser->at += 1;
    }

    return (size_t)(parser->at - start);
}

/** @brief Reads "&#65;" or "&#x41;" from after the '#'.  It is always longer than its UTF-8. */
static bool parse_character_number(parser_t *const parser, char **const write)
{
    const bool is_hexadecimal = is_next(parser, 'x') || is_next(parser, 'X');
    const int base = is_hexadecimal ? 16 : 10;
    uint32_t codepoint = 0;
    int32_t digit_count = 0;

    parser->at += is_hexadecimal ? 1 : 0;

    for (; !is_at_end(parser) && *parser->at != ';'; ++parser->at)
    {
        const int digit = get_digit(*parser->at, base);

        if (digit < 0 || codepoint > LAST_CODEPOINT)
        {
            return fail_parsing(parser, "an invalid character number");
        }

        codepoint = codepoint * (uint32_t)base + (uint32_t)digit;
        digit_count += 1;
    }

    if (is_at_end(parser) || digit_count == 0 || codepoint > LAST_CODEPOINT)
    {
        return fail_parsing(parser, "an invalid character number");
    }

    parser->at += 1;
    *write += put_utf8(codepoint, *write);
    return true;
}

/** @brief Reads text up to `stop`, and puts what it stands for at `write`. */
static bool parse_xml_text(parser_t *const parser, const char stop, char **const write)
{
    static const struct
    {
        const char *name;
        char character;
    } entities[] = { { "lt;", '<' }, { "gt;", '>' }, { "amp;", '&' }, { "quot;", '"' }, { "apos;", '\'' } };

    while (!is_at_end(parser) && *parser->at != stop)
    {
        const char character = *parser->at;
        bool is_known = false;

        parser->at += 1;

        if (character != '&')
        {
            **write = character;
            *write += 1;
            continue;
        }

        if (is_next(parser, '#'))
        {
            parser->at += 1;

            if (!parse_character_number(parser, write))
            {
                return false;
            }

            continue;
        }

        for (size_t index = 0; index < sizeof(entities) / sizeof(entities[0]) && !is_known; ++index)
        {
            if (is_next_text(parser, entities[index].name))
            {
                parser->at += strlen(entities[index].name);
                **write = entities[index].character;
                *write += 1;
                is_known = true;
            }
        }

        if (!is_known)
        {
            return fail_parsing(parser, "an unknown entity");
        }
    }

    return true;
}

/** @brief Reads the attributes of a tag.  Only xml:space="preserve" matters. */
static bool parse_xml_attributes(parser_t *const parser, bool *const out_keeps_spaces)
{
    *out_keeps_spaces = false;

    for (;;)
    {
        skip_spaces(parser);

        if (is_next(parser, '>') || is_next(parser, '/'))
        {
            return true;
        }

        const char *const name = parser->at;
        const size_t name_size = skip_xml_name(parser);

        skip_spaces(parser);

        if (name_size == 0 || !is_next(parser, '='))
        {
            return fail_parsing(parser, "a damaged tag");
        }

        parser->at += 1;
        skip_spaces(parser);

        if (!is_next(parser, '"') && !is_next(parser, '\''))
        {
            return fail_parsing(parser, "an attribute without quotes");
        }

        const char quote = *parser->at;

        parser->at += 1;

        char *const value = parser->at;
        char *write = value;

        if (!parse_xml_text(parser, quote, &write))
        {
            return false;
        }

        if (is_at_end(parser))
        {
            return fail_parsing(parser, "an attribute without an end");
        }

        parser->at += 1;

        const size_t value_size = (size_t)(write - value);

        if (name_size == strlen("xml:space") && memcmp(name, "xml:space", name_size) == 0 && value_size == strlen("preserve") && memcmp(value, "preserve", value_size) == 0)
        {
            *out_keeps_spaces = true;
        }
    }
}

/** @brief The text of an element, put together from pieces at its first one. */
typedef struct xml_text_s
{
    char *start;
    char *end;
} xml_text_t;

static bool is_blank(const char *const start, const char *const end)
{
    for (const char *at = start; at < end; ++at)
    {
        if (!is_space(*at))
        {
            return false;
        }
    }

    return true;
}

/** @brief Reads one piece of plain text or CDATA. */
static bool parse_xml_piece(parser_t *const parser, xml_text_t *const text)
{
    static const char cdata[] = "<![CDATA[";
    const bool is_cdata = is_next_text(parser, cdata);

    parser->at += is_cdata ? strlen(cdata) : 0;

    if (text->start == NULL)
    {
        text->start = parser->at;
        text->end = parser->at;
    }

    if (!is_cdata)
    {
        return parse_xml_text(parser, '<', &text->end);
    }

    const char *const start = parser->at;

    if (!skip_past(parser, "]]>"))
    {
        return false;
    }

    const size_t size = (size_t)(parser->at - start) - strlen("]]>");

    memmove(text->end, start, size);
    text->end += size;
    return true;
}

static bool parse_xml_element(parser_t *parser, plib_archive_node_t *node);

/** @brief Reads what is between the tags, up to "</". */
static bool parse_xml_contents(parser_t *const parser, plib_archive_node_t *const node, xml_text_t *const text)
{
    for (;;)
    {
        if (is_at_end(parser))
        {
            return fail_parsing(parser, "an element without an end");
        }

        if (is_next_text(parser, "</"))
        {
            break;
        }

        if (is_next_text(parser, "<!--"))
        {
            if (!skip_past(parser, "-->"))
            {
                return false;
            }
        }
        else if (is_next_text(parser, "<?"))
        {
            if (!skip_past(parser, "?>"))
            {
                return false;
            }
        }
        else if (*parser->at != '<' || is_next_text(parser, "<![CDATA["))
        {
            if (!parse_xml_piece(parser, text))
            {
                return false;
            }
        }
        else
        {
            plib_archive_node_t *const child = add_node(parser->archive, node);

            if (child == NULL || !parse_xml_element(parser, child))
            {
                return false;
            }
        }

        /* Between elements there may only be spaces. */
        if (node->first_child != NULL && text->start != NULL)
        {
            if (!is_blank(text->start, text->end))
            {
                return fail_parsing(parser, "text beside elements");
            }

            text->start = NULL;
        }
    }

    return true;
}

static bool parse_xml_element(parser_t *const parser, plib_archive_node_t *const node)
{
    xml_text_t text = { NULL, NULL };
    bool keeps_spaces = false;

    parser->at += 1;
    parser->depth += 1;

    if (parser->depth > MAX_PARSE_DEPTH)
    {
        return fail_parsing(parser, "too many elements inside each other");
    }

    char *const name = parser->at;
    const size_t name_size = skip_xml_name(parser);

    if (name_size == 0)
    {
        return fail_parsing(parser, "a name is missing");
    }

    node->kind = PLIB_ARCHIVE_NODE_ELEMENT;

    if (!parse_xml_attributes(parser, &keeps_spaces))
    {
        return false;
    }

    const bool is_empty = is_next(parser, '/');

    parser->at += is_empty ? 1 : 0;

    if (!is_next(parser, '>'))
    {
        return fail_parsing(parser, "'>' is missing");
    }

    /* Everything up to here has been read, so the zero after the name does no harm. */
    parser->at += 1;
    name[name_size] = '\0';
    node->name = name;

    if (!is_empty)
    {
        if (!parse_xml_contents(parser, node, &text))
        {
            return false;
        }

        parser->at += 2;

        const char *const end_name = parser->at;

        if (skip_xml_name(parser) != name_size || memcmp(end_name, name, name_size) != 0)
        {
            return fail_parsing(parser, "the end tag has another name");
        }

        skip_spaces(parser);

        if (!is_next(parser, '>'))
        {
            return fail_parsing(parser, "'>' is missing");
        }

        parser->at += 1;
    }

    if (text.start != NULL)
    {
        while (!keeps_spaces && text.start < text.end && is_space(text.start[0]))
        {
            text.start += 1;
        }

        while (!keeps_spaces && text.start < text.end && is_space(text.end[-1]))
        {
            text.end -= 1;
        }

        *text.end = '\0';
        node->text = text.start;
        node->text_size = (size_t)(text.end - text.start);
    }

    parser->depth -= 1;
    return true;
}

/** @brief Skips what may stand around the root element. */
static bool skip_xml_extras(parser_t *const parser)
{
    for (;;)
    {
        skip_spaces(parser);

        const char *const end = is_next_text(parser, "<?") ? "?>" : is_next_text(parser, "<!--") ? "-->" : is_next_text(parser, "<!") ? ">" : NULL;

        if (end == NULL)
        {
            return true;
        }

        if (!skip_past(parser, end))
        {
            return false;
        }
    }
}

static bool parse_xml(parser_t *const parser, plib_archive_node_t *const root)
{
    if (!skip_xml_extras(parser))
    {
        return false;
    }

    if (!is_next(parser, '<'))
    {
        return fail_parsing(parser, "there is no element");
    }

    if (!parse_xml_element(parser, root) || !skip_xml_extras(parser))
    {
        return false;
    }

    if (!is_at_end(parser))
    {
        return fail_parsing(parser, "something follows the last element");
    }

    return strcmp(root->name, ROOT_NAME) == 0 || plib_archive_set_error(parser->archive, PLIB_ERROR_CORRUPT_DATA, "XML: the file begins with <%s> instead of <" ROOT_NAME ">", root->name);
}

/* ========================================================================== */
/* Reading: what petelib_archive_api.c calls                                  */
/* ========================================================================== */

static bool push_in_frame(plib_archive_t *const archive, plib_archive_node_t *const node)
{
    void *frames = archive->in_frames;

    if (!plib_archive_reserve(archive, &frames, &archive->in_frame_capacity, archive->in_frame_count + 1, sizeof(archive->in_frames[0])))
    {
        return false;
    }

    archive->in_frames = (plib_archive_in_frame_t *)frames;
    archive->in_frames[archive->in_frame_count] = (plib_archive_in_frame_t){ .node = node, .cursor = node->first_child };
    archive->in_frame_count += 1;
    return true;
}

bool plib_archive_text_parse(plib_archive_t *const archive)
{
    char *const text = (char *)archive->in_data;
    parser_t parser = { .archive = archive, .start = text, .at = text, .end = text + archive->in_size };

    if (is_next_text(&parser, BYTE_ORDER_MARK))
    {
        parser.at += strlen(BYTE_ORDER_MARK);
    }

    archive->root = add_node(archive, NULL);

    if (archive->root == NULL)
    {
        return false;
    }

    return (is_json(archive) ? parse_json(&parser, archive->root) : parse_xml(&parser, archive->root)) && push_in_frame(archive, archive->root);
}

/** @brief The next entry, or the one called `name` when that isn't it. */
static plib_archive_node_t *find_child(plib_archive_t *const archive, const char *const name)
{
    plib_archive_in_frame_t *const frame = &archive->in_frames[archive->in_frame_count - 1];
    plib_archive_node_t *child = frame->cursor;

    if (name != NULL && frame->node->kind != PLIB_ARCHIVE_NODE_ARRAY && (child == NULL || strcmp(child->name, name) != 0))
    {
        child = frame->node->first_child;

        while (child != NULL && strcmp(child->name, name) != 0)
        {
            child = child->next;
        }

        if (child == NULL)
        {
            plib_archive_set_error(archive, PLIB_ERROR_NOT_FOUND, "no value named '%s' in '%s'", name, plib_archive_show_name(frame->node->name));
            return NULL;
        }
    }

    if (child == NULL)
    {
        plib_archive_set_error(archive, PLIB_ERROR_CORRUPT_DATA, "'%s' has no more values", plib_archive_show_name(frame->node->name));
        return NULL;
    }

    frame->cursor = child->next;
    return child;
}

/** @brief Whether a node can hold others.  An XML element without children may be an empty object. */
static bool can_enter(const plib_archive_node_t *const node)
{
    return node->kind == PLIB_ARCHIVE_NODE_OBJECT || node->kind == PLIB_ARCHIVE_NODE_ARRAY || node->kind == PLIB_ARCHIVE_NODE_ELEMENT;
}

bool plib_archive_text_enter(plib_archive_t *const archive, const char *const name)
{
    plib_archive_node_t *const node = find_child(archive, name);

    if (node == NULL)
    {
        return false;
    }

    if (!can_enter(node))
    {
        return plib_archive_set_error(archive, PLIB_ERROR_CORRUPT_DATA, "'%s' is a value, not an object", plib_archive_show_name(name));
    }

    return push_in_frame(archive, node);
}

void plib_archive_text_leave(plib_archive_t *const archive)
{
    archive->in_frame_count -= 1;
}

size_t plib_archive_text_get_child_count(const plib_archive_t *const archive)
{
    return archive->in_frames[archive->in_frame_count - 1].node->child_count;
}

const plib_archive_node_t *plib_archive_text_find(plib_archive_t *const archive, const char *const name)
{
    const plib_archive_node_t *const node = find_child(archive, name);

    if (node != NULL && can_enter(node) && (node->kind != PLIB_ARCHIVE_NODE_ELEMENT || node->first_child != NULL))
    {
        plib_archive_set_error(archive, PLIB_ERROR_CORRUPT_DATA, "'%s' is an object, not a value", plib_archive_show_name(name));
        return NULL;
    }

    return node;
}
