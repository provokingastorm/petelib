/**
 * @file petelib_archive_internal.h
 * @brief Shared by the archive sources.  Not part of the public interface.
 *
 * The formats, and much of the code, come from the C++ library cereal: see
 * THIRD_PARTY_NOTICES.md.
 */

#ifndef PETELIB_ARCHIVE_INTERNAL_H
#define PETELIB_ARCHIVE_INTERNAL_H

#include "petelib_archive_api.h"

#define PLIB_ARCHIVE_MESSAGE_SIZE 256
#define PLIB_ARCHIVE_NODE_BLOCK_SIZE 256 /**< nodes allocated at once */

typedef struct plib_archive_buffer_s
{
    unsigned char *data;
    size_t size;
    size_t capacity;
} plib_archive_buffer_t;

typedef enum plib_archive_node_kind_e
{
    PLIB_ARCHIVE_NODE_NULL = 0,
    PLIB_ARCHIVE_NODE_OBJECT,
    PLIB_ARCHIVE_NODE_ARRAY,
    PLIB_ARCHIVE_NODE_STRING,
    PLIB_ARCHIVE_NODE_NUMBER,
    PLIB_ARCHIVE_NODE_BOOL,
    PLIB_ARCHIVE_NODE_ELEMENT /**< XML: children or text */
} plib_archive_node_kind_t;

/** @brief One entry of a JSON or XML file.  Its texts are cut out of the archive's copy of the file. */
typedef struct plib_archive_node_s
{
    const char *name; /**< NULL inside a JSON array */
    const char *text; /**< for a number, only `text_size` ends it */
    size_t text_size;
    struct plib_archive_node_s *first_child;
    struct plib_archive_node_s *last_child;
    struct plib_archive_node_s *next;
    size_t child_count;
    plib_archive_node_kind_t kind;
} plib_archive_node_t;

typedef struct plib_archive_node_block_s
{
    struct plib_archive_node_block_s *next;
    size_t used;
    plib_archive_node_t nodes[PLIB_ARCHIVE_NODE_BLOCK_SIZE];
} plib_archive_node_block_t;

/** @brief An open object while writing JSON or XML. */
typedef struct plib_archive_out_frame_s
{
    uint32_t name_counter; /**< of the next "value0", "value1" */
    size_t child_count;
    size_t name_offset;  /**< XML: in `open_names` */
    bool is_array;       /**< JSON */
    bool is_tag_open;    /**< XML: the closing '>' is still missing, so attributes fit */
    bool has_text;       /**< XML */
} plib_archive_out_frame_t;

/** @brief An open object while reading JSON or XML. */
typedef struct plib_archive_in_frame_s
{
    plib_archive_node_t *node;
    plib_archive_node_t *cursor; /**< read next, unless a name says otherwise */
} plib_archive_in_frame_t;

typedef struct plib_archive_version_s
{
    char *type_name;
    uint32_t version;
} plib_archive_version_t;

/** @brief An object behind shared pointers.  Its id is its place in the list plus 1. */
typedef struct plib_archive_shared_s
{
    void *pointer;
    const plib_archive_type_t *type;
} plib_archive_shared_t;

struct plib_archive_s
{
    const plib_core_api_t *core;
    plib_archive_config_t config; /**< with the defaults filled in */
    bool is_loading;
    bool is_finished;
    bool is_swapped; /**< portable binary: the file has the other byte order */
    plib_result_t result;
    char message[PLIB_ARCHIVE_MESSAGE_SIZE];
    int32_t depth; /**< open objects */

    /* Saving */
    plib_archive_buffer_t out;
    plib_archive_out_frame_t *out_frames;
    size_t out_frame_count;
    size_t out_frame_capacity;
    plib_archive_buffer_t open_names; /**< XML: the names of the open elements, one after the other */

    /* Loading */
    unsigned char *in_data; /**< a zero byte follows */
    size_t in_size;
    size_t in_position;
    plib_archive_node_block_t *node_blocks;
    plib_archive_node_t *root;
    plib_archive_in_frame_t *in_frames;
    size_t in_frame_count;
    size_t in_frame_capacity;

    /* Versions and pointers */
    plib_archive_version_t *versions;
    size_t version_count;
    size_t version_capacity;
    plib_archive_shared_t *shared;
    size_t shared_count;
    size_t shared_capacity;
    uint32_t *shared_slots; /**< saving: finds the id of an address; 0 is an empty slot */
    size_t shared_slot_count;
    const plib_archive_type_t **met_types; /**< polymorphic types met so far; the id is the place plus 1 */
    size_t met_type_count;
    size_t met_type_capacity;
};

/* ========================================================================== */
/* petelib_archive_api.c                                                      */
/* ========================================================================== */

/** @brief Keeps the first error and logs it.  @return Always false. */
bool plib_archive_set_error(plib_archive_t *archive, plib_result_t result, const char *format, ...);

/** @brief Makes room for `needed` items.  @return false, with an error, when there is no memory. */
bool plib_archive_reserve(plib_archive_t *archive, void **items, size_t *capacity, size_t needed, size_t item_size);

bool plib_archive_append(plib_archive_t *archive, plib_archive_buffer_t *buffer, const void *data, size_t size);

/** @brief Adds bytes to the output. */
bool plib_archive_write(plib_archive_t *archive, const void *data, size_t size);

/** @brief A name for messages, never NULL. */
const char *plib_archive_show_name(const char *name);

/* ========================================================================== */
/* petelib_archive_text.c: JSON and XML                                       */
/* ========================================================================== */

bool plib_archive_text_begin(plib_archive_t *archive);
bool plib_archive_text_finish(plib_archive_t *archive);
bool plib_archive_text_open(plib_archive_t *archive, const char *name);
bool plib_archive_text_close(plib_archive_t *archive);
/** @brief Turns the object that was just opened into a list. */
bool plib_archive_text_set_array(plib_archive_t *archive);
/** @brief Writes one value.  `is_string` puts quotes around it in JSON. */
bool plib_archive_text_write(plib_archive_t *archive, const char *name, const char *text, size_t size, bool is_string);

/** @brief Reads the whole file into nodes. */
bool plib_archive_text_parse(plib_archive_t *archive);
/** @brief Goes into an object.  plib_archive_text_leave goes back. */
bool plib_archive_text_enter(plib_archive_t *archive, const char *name);
void plib_archive_text_leave(plib_archive_t *archive);
size_t plib_archive_text_get_child_count(const plib_archive_t *archive);
/** @brief Finds an entry without children.  @return NULL, with an error, when there is none. */
const plib_archive_node_t *plib_archive_text_find(plib_archive_t *archive, const char *name);

#endif /* PETELIB_ARCHIVE_INTERNAL_H */
