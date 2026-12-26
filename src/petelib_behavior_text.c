/**
 * @file petelib_behavior_text.c
 * @brief Reads behavior trees from text (see petelib_behavior_api.h).
 *
 * In three steps: every line becomes a node, then the nodes get their children
 * and targets, because those may stand further down, and then the tree is
 * checked for what would never run or never end.
 */

#include <ctype.h>
#include <stdio.h>

#include "petelib_behavior_internal.h"
#include "petelib_internal.h"

#define MAX_LINES 1024 /**< with something on them; `use` lines aren't nodes */
#define MAX_LINE_LENGTH 512
#define MESSAGE_SIZE 256
#define MAX_TAGS 32
#define MAX_SECONDS 1000000.0f
#define NO_PARENT (-1)

typedef enum line_kind_e
{
    LINE_NODE = 0,
    LINE_IMPULSE,
    LINE_USE
} line_kind_t;

typedef struct line_s
{
    line_kind_t kind;
    int32_t number; /**< in the file, from 1 */
    int32_t indent;
    int32_t parent; /**< index of another line, or NO_PARENT */
    int32_t node;
    int32_t child_count;
    float weight;
    plib_behavior_node_type_t type;
    plib_behavior_node_config_t config;
    char name[PLIB_BEHAVIOR_MAX_NAME];
    char target[PLIB_BEHAVIOR_MAX_NAME]; /**< of an impulse */
} line_t;

typedef struct parser_s
{
    const plib_core_api_t *core;
    const plib_behavior_api_t *behavior;
    const plib_behavior_text_config_t *config;
    const char *name;
    plib_behavior_graph_t *tree;
    int32_t line_count;
    char indent_character; /**< a space, a tab, or 0 before the first indented line */
    line_t lines[MAX_LINES];
} parser_t;

/** @brief Logs a mistake with its place.  @return PLIB_ERROR_CORRUPT_DATA. */
static plib_result_t report(const parser_t *const parser, const int32_t number, const char *const problem, const char *const word)
{
    char message[MESSAGE_SIZE];

    snprintf(message, sizeof(message), "%.120s, line %d: %s%s%.40s%s", parser->name, (int)number, problem, (word != NULL) ? " '" : "", (word != NULL) ? word : "", (word != NULL) ? "'" : "");
    parser->core->log(PLIB_LOG_ERROR, PLIB_BEHAVIOR_API_NAME, message);
    return PLIB_ERROR_CORRUPT_DATA;
}

/* ========================================================================== */
/* Lines                                                                      */
/* ========================================================================== */

static bool is_name(const char *const text)
{
    size_t length = 0;

    while (text[length] != '\0')
    {
        const unsigned char character = (unsigned char)text[length];

        if (!isalnum(character) && character != '_' && character != '-' && character != '.')
        {
            return false;
        }

        length += 1;
    }

    return length > 0 && length < PLIB_BEHAVIOR_MAX_NAME;
}

/** @brief Reads a number such as 2 or 0.5.  Not strtod: that wants a comma in some countries. */
static bool parse_number(const char *text, float *const out_value)
{
    double value = 0.0;
    double place = 1.0;
    int digit_count = 0;
    bool has_point = false;

    for (; *text != '\0'; ++text)
    {
        if (*text == '.' && !has_point)
        {
            has_point = true;
            continue;
        }

        if (!isdigit((unsigned char)*text) || digit_count >= 15)
        {
            return false;
        }

        value = value * 10.0 + (double)(*text - '0');
        place = has_point ? place * 10.0 : place;
        digit_count += 1;
    }

    *out_value = (float)(value / place);
    return digit_count > 0 && *out_value <= MAX_SECONDS;
}

/** @brief Reads names with commas between them into bits.  Changes `text`. */
static plib_result_t parse_mask(const parser_t *const parser, const int32_t number, char *text, const char *const *const names, const int32_t name_count, const char *const problem, unsigned int *const out_mask)
{
    while (text != NULL)
    {
        char *const comma = strchr(text, ',');
        int32_t bit = 0;

        if (comma != NULL)
        {
            *comma = '\0';
        }

        while (bit < name_count && (names[bit] == NULL || strcmp(names[bit], text) != 0))
        {
            bit += 1;
        }

        if (bit == name_count)
        {
            return report(parser, number, problem, text);
        }

        *out_mask |= 1u << bit;
        text = (comma != NULL) ? comma + 1 : NULL;
    }

    return PLIB_OK;
}

static plib_result_t parse_option(const parser_t *const parser, line_t *const line, char *const word)
{
    const plib_behavior_text_config_t *const config = parser->config;
    char *const equals = strchr(word, '=');

    if (strcmp(word, "uninterruptible") == 0 && line->kind != LINE_USE)
    {
        line->config.flags |= PLIB_BEHAVIOR_FLAG_NON_INTERRUPTIBLE;
        return PLIB_OK;
    }

    if (equals == NULL)
    {
        return report(parser, line->number, "unknown word", word);
    }

    *equals = '\0';

    char *const value = equals + 1;

    if (strcmp(word, "weight") == 0)
    {
        return (parse_number(value, &line->weight) && line->weight > 0.0f) ? PLIB_OK : report(parser, line->number, "weight needs a number above 0, not", value);
    }

    if (line->kind == LINE_USE)
    {
        return report(parser, line->number, "'use' only takes a weight, not", word);
    }

    if (strcmp(word, "cooldown") == 0)
    {
        return parse_number(value, &line->config.cooldown_seconds) ? PLIB_OK : report(parser, line->number, "cooldown needs seconds, not", value);
    }

    if (strcmp(word, "limit") == 0)
    {
        return parse_number(value, &line->config.max_run_seconds) ? PLIB_OK : report(parser, line->number, "limit needs seconds, not", value);
    }

    if (strcmp(word, "tags") == 0)
    {
        return parse_mask(parser, line->number, value, config->tag_names, config->tag_count, "unknown tag", &line->config.tag_mask);
    }

    if (strcmp(word, "stimuli") == 0)
    {
        return parse_mask(parser, line->number, value, config->stimulus_names, config->stimulus_count, "unknown stimulus", &line->config.stimulus_mask);
    }

    if (strcmp(word, "target") == 0 && line->kind == LINE_IMPULSE)
    {
        if (!is_name(value))
        {
            return report(parser, line->number, "target needs the name of a node, not", value);
        }

        memcpy(line->target, value, strlen(value) + 1);
        return PLIB_OK;
    }

    return report(parser, line->number, "unknown option", word);
}

/** @brief Cuts the next word off.  @return NULL at the end. */
static char *take_word(char **const text)
{
    char *start = *text;

    while (*start == ' ' || *start == '\t')
    {
        start += 1;
    }

    char *end = start;

    while (*end != '\0' && *end != ' ' && *end != '\t')
    {
        end += 1;
    }

    *text = (*end != '\0') ? end + 1 : end;
    *end = '\0';
    return (start != end) ? start : NULL;
}

static bool parse_kind(const char *const word, line_t *const line)
{
    static const struct
    {
        const char *word;
        line_kind_t kind;
        plib_behavior_node_type_t type;
    } kinds[] = {
        { "action", LINE_NODE, PLIB_BEHAVIOR_NODE_ACTION },
        { "priority", LINE_NODE, PLIB_BEHAVIOR_NODE_PRIORITY },
        { "sequence", LINE_NODE, PLIB_BEHAVIOR_NODE_SEQUENCE },
        { "loop", LINE_NODE, PLIB_BEHAVIOR_NODE_SEQUENCE_LOOP },
        { "random", LINE_NODE, PLIB_BEHAVIOR_NODE_RANDOM },
        { "once", LINE_NODE, PLIB_BEHAVIOR_NODE_ONE_OFF_RANDOM },
        { "impulse", LINE_IMPULSE, PLIB_BEHAVIOR_NODE_IMPULSE },
        { "use", LINE_USE, PLIB_BEHAVIOR_NODE_ACTION },
    };

    for (size_t index = 0; index < sizeof(kinds) / sizeof(kinds[0]); ++index)
    {
        if (strcmp(kinds[index].word, word) == 0)
        {
            line->kind = kinds[index].kind;
            line->type = kinds[index].type;
            return true;
        }
    }

    return false;
}

/** @brief Finds the line that this one belongs to, by how far they stand in. */
static plib_result_t find_parent(const parser_t *const parser, line_t *const line)
{
    int32_t above = parser->line_count - 1;

    line->parent = NO_PARENT;

    if (above < 0)
    {
        return (line->indent == 0) ? PLIB_OK : report(parser, line->number, "the first node must not be indented", NULL);
    }

    if (line->indent > parser->lines[above].indent)
    {
        line->parent = above;
        return PLIB_OK;
    }

    while (above != NO_PARENT && parser->lines[above].indent > line->indent)
    {
        above = parser->lines[above].parent;
    }

    if (above == NO_PARENT || parser->lines[above].indent != line->indent)
    {
        return report(parser, line->number, "the indentation matches no line above", NULL);
    }

    line->parent = parser->lines[above].parent;
    return PLIB_OK;
}

static void bind_functions(const parser_t *const parser, line_t *const line)
{
    for (int32_t index = 0; index < parser->config->binding_count; ++index)
    {
        const plib_behavior_binding_t *const binding = &parser->config->bindings[index];

        if (binding->name != NULL && strcmp(binding->name, line->name) == 0)
        {
            line->config.relevance = binding->relevance;
            line->config.enter = binding->enter;
            line->config.update = binding->update;
            line->config.exit = binding->exit;
            return;
        }
    }
}

/** @brief Reads the words of a line.  `text` starts after the indentation. */
static plib_result_t parse_words(const parser_t *const parser, line_t *const line, char *text)
{
    const char *const kind = take_word(&text);
    plib_result_t result = PLIB_OK;
    bool is_first = true;

    if (!parse_kind(kind, line))
    {
        return report(parser, line->number, "unknown kind of node", kind);
    }

    for (char *word = take_word(&text); word != NULL && result == PLIB_OK; word = take_word(&text))
    {
        const bool is_option = strchr(word, '=') != NULL || strcmp(word, "uninterruptible") == 0;

        if (is_first && !is_option)
        {
            if (!is_name(word))
            {
                return report(parser, line->number, "a name has up to 31 letters, digits, '_', '-' and '.', unlike", word);
            }

            memcpy(line->name, word, strlen(word) + 1);
        }
        else
        {
            result = parse_option(parser, line, word);
        }

        is_first = false;
    }

    if (result != PLIB_OK)
    {
        return result;
    }

    if (line->name[0] == '\0' && (line->kind == LINE_USE || line->type == PLIB_BEHAVIOR_NODE_ACTION))
    {
        return report(parser, line->number, "a name is missing after", kind);
    }

    if (line->kind == LINE_IMPULSE && line->target[0] == '\0')
    {
        return report(parser, line->number, "an impulse needs a target=", NULL);
    }

    bind_functions(parser, line);

    if (line->kind == LINE_NODE && line->type == PLIB_BEHAVIOR_NODE_ACTION && line->config.update == NULL)
    {
        return report(parser, line->number, "the game has no update function for", line->name);
    }

    return PLIB_OK;
}

/** @brief Reads one line.  `text` is a copy, and is changed. */
static plib_result_t parse_line(parser_t *const parser, const int32_t number, char *text)
{
    char *const comment = strchr(text, '#');
    int32_t indent = 0;

    if (comment != NULL)
    {
        *comment = '\0';
    }

    while (text[indent] == ' ' || text[indent] == '\t')
    {
        indent += 1;
    }

    if (text[indent] == '\0')
    {
        return PLIB_OK;
    }

    if (indent > 0 && parser->indent_character == '\0')
    {
        parser->indent_character = text[0];
    }

    /* A tab has no fixed width, so mixing them would be guesswork. */
    for (int32_t index = 0; index < indent; ++index)
    {
        if (text[index] != parser->indent_character)
        {
            return report(parser, number, "indent with spaces or with tabs, not with both", NULL);
        }
    }

    if (parser->line_count >= MAX_LINES)
    {
        return report(parser, number, "too many nodes", NULL);
    }

    line_t *const line = &parser->lines[parser->line_count];

    line->number = number;
    line->indent = indent;
    line->node = PLIB_BEHAVIOR_INVALID_NODE;
    line->weight = 1.0f;

    plib_result_t result = parse_words(parser, line, text + indent);

    result = (result == PLIB_OK) ? find_parent(parser, line) : result;

    if (result != PLIB_OK)
    {
        return result;
    }

    if (line->parent == NO_PARENT && line->kind != LINE_NODE)
    {
        return report(parser, number, "this can only stand below another node", NULL);
    }

    if (line->parent != NO_PARENT)
    {
        line_t *const parent = &parser->lines[line->parent];

        if (parent->kind != LINE_NODE || parent->type == PLIB_BEHAVIOR_NODE_ACTION)
        {
            return report(parser, number, "an action, impulse or 'use' can't have children", NULL);
        }

        parent->child_count += 1;

        if (parent->child_count > PLIB_BEHAVIOR_MAX_CHILDREN)
        {
            return report(parser, number, "a node can have 16 children", NULL);
        }
    }

    parser->line_count += 1;
    return PLIB_OK;
}

static plib_result_t parse_lines(parser_t *const parser, const char *text, const size_t size)
{
    const char *const end = text + size;
    int32_t number = 0;
    plib_result_t result = PLIB_OK;

    /* Some editors put an invisible mark in front. */
    if (size >= 3 && memcmp(text, "\xEF\xBB\xBF", 3) == 0)
    {
        text += 3;
    }

    while (text < end && result == PLIB_OK)
    {
        const char *const newline = (const char *)memchr(text, '\n', (size_t)(end - text));
        const char *const line_end = (newline != NULL) ? newline : end;
        size_t length = (size_t)(line_end - text);
        char line[MAX_LINE_LENGTH];

        number += 1;

        if (length >= sizeof(line) || memchr(text, '\0', length) != NULL)
        {
            return report(parser, number, "the line is too long, or this is no text file", NULL);
        }

        memcpy(line, text, length);

        length -= length > 0 && line[length - 1] == '\r';
        line[length] = '\0';
        result = parse_line(parser, number, line);
        text = line_end + 1;

        /* One past `end` is not a place to compare with. */
        if (newline == NULL)
        {
            break;
        }
    }

    return result;
}

/* ========================================================================== */
/* The tree                                                                   */
/* ========================================================================== */

/** @brief Finds the one node with a name, for `use` and `target`. */
static plib_result_t find_named(const parser_t *const parser, const int32_t number, const char *const name, int32_t *const out_node)
{
    for (int32_t index = 0; index < parser->line_count; ++index)
    {
        const line_t *const line = &parser->lines[index];

        if (line->kind == LINE_USE || strcmp(line->name, name) != 0)
        {
            continue;
        }

        if (*out_node != PLIB_BEHAVIOR_INVALID_NODE)
        {
            return report(parser, number, "more than one node is called", name);
        }

        *out_node = line->node;
    }

    return (*out_node != PLIB_BEHAVIOR_INVALID_NODE) ? PLIB_OK : report(parser, number, "no node is called", name);
}

static plib_result_t add_node(const parser_t *const parser, line_t *const line, const int32_t target)
{
    plib_result_t result = PLIB_OK;

    line->config.name = (line->name[0] != '\0') ? line->name : NULL;

    if (line->kind == LINE_IMPULSE)
    {
        result = parser->behavior->tree_add_impulse(parser->tree, target, &line->config, &line->node);
    }
    else if (line->type == PLIB_BEHAVIOR_NODE_ACTION)
    {
        result = parser->behavior->tree_add_action(parser->tree, &line->config, &line->node);
    }
    else
    {
        result = parser->behavior->tree_add_decider(parser->tree, line->type, &line->config, &line->node);
    }

    return (result == PLIB_ERROR_CAPACITY) ? report(parser, line->number, "a tree can have 128 nodes", NULL) : result;
}

/** @brief Adds the nodes.  The impulses come last, because their targets must be there. */
static plib_result_t add_nodes(parser_t *const parser)
{
    for (int32_t index = 0; index < parser->line_count; ++index)
    {
        line_t *const line = &parser->lines[index];
        const plib_result_t result = (line->kind == LINE_NODE) ? add_node(parser, line, 0) : PLIB_OK;

        if (result != PLIB_OK)
        {
            return result;
        }

        if (line->kind == LINE_NODE && line->type != PLIB_BEHAVIOR_NODE_ACTION && line->child_count == 0)
        {
            return report(parser, line->number, "this node needs children", NULL);
        }
    }

    for (int32_t index = 0; index < parser->line_count; ++index)
    {
        line_t *const line = &parser->lines[index];
        int32_t target = PLIB_BEHAVIOR_INVALID_NODE;

        if (line->kind != LINE_IMPULSE)
        {
            continue;
        }

        plib_result_t result = find_named(parser, line->number, line->target, &target);

        result = (result == PLIB_OK) ? add_node(parser, line, target) : result;

        if (result != PLIB_OK)
        {
            return result;
        }
    }

    return PLIB_OK;
}

static plib_result_t link_nodes(parser_t *const parser)
{
    for (int32_t index = 0; index < parser->line_count; ++index)
    {
        line_t *const line = &parser->lines[index];
        plib_result_t result = PLIB_OK;

        if (line->kind == LINE_USE)
        {
            result = find_named(parser, line->number, line->name, &line->node);
        }

        if (result == PLIB_OK && line->parent != NO_PARENT)
        {
            const int32_t parent = parser->lines[line->parent].node;

            result = (parent != line->node) ? parser->behavior->tree_add_child(parser->tree, parent, line->node, line->weight) : report(parser, line->number, "a node can't contain itself", NULL);
        }

        if (result != PLIB_OK)
        {
            return result;
        }
    }

    return parser->behavior->tree_set_root(parser->tree, parser->lines[0].node);
}

typedef enum visit_e
{
    VISIT_NONE = 0,
    VISIT_OPEN, /**< above the node that is looked at */
    VISIT_DONE
} visit_t;

/**
 * @brief Looks for a node that contains itself through `use`, and for trees that are too deep.
 * @return How many levels there are below the node and with it, or 0 for a circle.
 */
static int32_t measure_depth(const parser_t *const parser, const int32_t node, unsigned char *const visits, int32_t *const depths)
{
    plib_behavior_node_info_t info = { .struct_size = sizeof(info) };
    int32_t deepest = 0;

    if (visits[node] == VISIT_OPEN)
    {
        return 0;
    }

    if (visits[node] == VISIT_DONE)
    {
        return depths[node];
    }

    visits[node] = VISIT_OPEN;
    parser->behavior->tree_get_node(parser->tree, node, &info);

    for (int32_t index = 0; index < info.child_count; ++index)
    {
        const int32_t depth = measure_depth(parser, info.children[index], visits, depths);

        if (depth == 0)
        {
            return 0;
        }

        deepest = (depth > deepest) ? depth : deepest;
    }

    visits[node] = VISIT_DONE;
    depths[node] = deepest + 1;
    return deepest + 1;
}

static plib_result_t check_tree(const parser_t *const parser)
{
    unsigned char visits[PLIB_BEHAVIOR_MAX_NODES] = { VISIT_NONE };
    int32_t depths[PLIB_BEHAVIOR_MAX_NODES] = { 0 };

    for (int32_t index = 0; index < parser->line_count; ++index)
    {
        const line_t *const line = &parser->lines[index];
        const int32_t depth = measure_depth(parser, line->node, visits, depths);

        if (depth == 0)
        {
            return report(parser, line->number, "through 'use', this node contains itself", NULL);
        }

        if (depth > PLIB_BEHAVIOR_MAX_DEPTH)
        {
            return report(parser, line->number, "the tree is more than 24 levels deep", NULL);
        }
    }

    return PLIB_OK;
}

static bool is_config(const plib_behavior_text_config_t *const config)
{
    return config != NULL && config->struct_size >= sizeof(*config) && config->binding_count >= 0 && (config->bindings != NULL || config->binding_count == 0) && config->tag_count >= 0 && config->tag_count <= MAX_TAGS && (config->tag_names != NULL || config->tag_count == 0) && config->stimulus_count >= 0 && config->stimulus_count <= PLIB_BEHAVIOR_MAX_STIMULI && (config->stimulus_names != NULL || config->stimulus_count == 0);
}

plib_result_t plib_behavior_parse(const plib_core_api_t *const core, const char *const text, const size_t size, const char *const name, const plib_behavior_text_config_t *const config, plib_behavior_graph_t **const out_tree)
{
    if (out_tree != NULL)
    {
        *out_tree = NULL;
    }

    if (core == NULL || text == NULL || out_tree == NULL || !is_config(config))
    {
        return plib_internal_bad_call(core, PLIB_BEHAVIOR_API_NAME, "tree_parse: a pointer is NULL, struct_size is not set, or a count is out of range");
    }

    parser_t *const parser = (parser_t *)plib_internal_allocate(core, PLIB_BEHAVIOR_API_NAME, sizeof(*parser));

    if (parser == NULL)
    {
        return PLIB_ERROR_OUT_OF_MEMORY;
    }

    parser->core = core;
    parser->behavior = plib_behavior_get_api();
    parser->config = config;
    parser->name = (name != NULL) ? name : "tree";

    plib_result_t result = parse_lines(parser, text, size);

    if (result == PLIB_OK && parser->line_count == 0)
    {
        result = report(parser, 1, "there is no node in the file", NULL);
    }

    result = (result == PLIB_OK) ? parser->behavior->tree_create(core, &parser->tree) : result;
    result = (result == PLIB_OK) ? add_nodes(parser) : result;
    result = (result == PLIB_OK) ? link_nodes(parser) : result;
    result = (result == PLIB_OK) ? check_tree(parser) : result;

    if (result == PLIB_OK)
    {
        *out_tree = parser->tree;
    }
    else
    {
        parser->behavior->tree_destroy(parser->tree);
    }

    core->release(parser);
    return result;
}
