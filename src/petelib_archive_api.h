/**
 * @file petelib_archive_api.h
 * @brief Turns structs into bytes, JSON or XML and back, as a function table.
 *
 * You write one function for each of your types.  It visits every field, and the
 * same function saves and loads:
 *
 * @code{.c}
 * static plib_result_t visit_player(const plib_archive_api_t *api, plib_archive_t *archive, const char *name, void *value)
 * {
 *     player_t *player = (player_t *)value;
 *
 *     api->begin_object(archive, name);
 *     api->visit_string(archive, "name", player->name, sizeof(player->name));
 *     api->visit_i32(archive, "lives", &player->lives);
 *     api->visit_vec2(archive, "position", &player->position);
 *     return api->end_object(archive);
 * }
 * @endcode
 *
 * @par Errors
 * An archive keeps its first error.  After that, every call does nothing and
 * returns the same error, so check only the last one.  The log says what was
 * wrong, for example "no value named 'lives' in 'player'".
 *
 * @par Loading
 * A file can be damaged or edited.  Sizes are checked for you, but not what the
 * values mean: check those yourself, and call `fail` when one is wrong.  Load into
 * a struct of zeros that the game doesn't use yet, because an error can leave it
 * half filled.
 *
 * @par Memory
 * What the `_allocated` and pointer functions load comes from the core.  Give it
 * back with the core's `release`.  They overwrite a pointer without releasing what
 * it had, and a failed load can leave some of them set.
 *
 * @par Files of the C++ library cereal
 * The four formats are those of cereal 1.3, so both can read each other's files.
 * That is why some names in the files begin with "cereal".
 *
 * @par Threads
 * Any thread, one at a time for each archive.  Changing the C locale meanwhile
 * isn't safe.
 *
 * @note This module does not depend on raylib.  petelib_archive_raylib.h has
 * raylib's types.
 */

#ifndef PETELIB_ARCHIVE_API_H
#define PETELIB_ARCHIVE_API_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "petelib_core.h"
#include "petelib_plugin.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define PLIB_ARCHIVE_API_NAME "plib.archive"
#define PLIB_ARCHIVE_API_MAJOR 1
#define PLIB_ARCHIVE_API_MINOR 0

#define PLIB_ARCHIVE_MAX_DEPTH 512                 /**< objects inside each other; a pointer takes two */
#define PLIB_ARCHIVE_MAX_BYTES (256 * 1024 * 1024) /**< largest file for `read_file` */

    /** @brief Saves or loads, never both. */
    typedef struct plib_archive_s plib_archive_t;

    struct plib_archive_api_s;

    typedef enum plib_archive_format_e
    {
        PLIB_ARCHIVE_BINARY = 0,      /**< smallest and fastest; in this processor's byte order */
        PLIB_ARCHIVE_PORTABLE_BINARY, /**< the same, and readable on every processor */
        PLIB_ARCHIVE_JSON,            /**< text; finds values by name, in any order */
        PLIB_ARCHIVE_XML              /**< text; finds values by name, in any order */
    } plib_archive_format_t;

    /**
     * @brief Saves or loads one value of a type, as one entry called `name`.
     *
     * `api` is the table that `archive` belongs to.  `name` is NULL inside arrays.
     * @return What the last call returned, or an error of your own, which `archive` then keeps.
     */
    typedef plib_result_t (*plib_archive_visit_fn)(const struct plib_archive_api_s *api, plib_archive_t *archive, const char *name, void *value);

    /** @brief A type for arrays, pointers and files.  Must stay valid while an archive uses it. */
    typedef struct plib_archive_type_s
    {
        uint32_t struct_size; /**< sizeof(plib_archive_type_t) */
        const char *name;     /**< files hold it for `visit_polymorphic` and `write_file`, so keep it */
        size_t size;          /**< sizeof the type */
        plib_archive_visit_fn visit;
    } plib_archive_type_t;

    /** @brief The types that need no visit function of yours. */
    typedef enum plib_archive_basic_e
    {
        PLIB_ARCHIVE_BOOL = 0,
        PLIB_ARCHIVE_I8,
        PLIB_ARCHIVE_I16,
        PLIB_ARCHIVE_I32,
        PLIB_ARCHIVE_I64,
        PLIB_ARCHIVE_U8,
        PLIB_ARCHIVE_U16,
        PLIB_ARCHIVE_U32,
        PLIB_ARCHIVE_U64,
        PLIB_ARCHIVE_F32,
        PLIB_ARCHIVE_F64,
        PLIB_ARCHIVE_VEC2, /**< plib_vec2_t */
        PLIB_ARCHIVE_VEC3, /**< plib_vec3_t */
        PLIB_ARCHIVE_COLOR /**< plib_color_t */
    } plib_archive_basic_t;

    /** @brief How an archive works.  Zero fields use the defaults. */
    typedef struct plib_archive_config_s
    {
        uint32_t struct_size; /**< sizeof(plib_archive_config_t) */
        plib_archive_format_t format;
        void *user;                              /**< for your visit functions (`get_user`) and `write` */
        const plib_archive_type_t *const *types; /**< every type that `visit_polymorphic` may meet */
        int32_t type_count;
        /**
         * @brief Receives the bytes in pieces while saving, instead of keeping them all.
         *
         * Return false when they could not be written.  Not for `write_file`.
         */
        bool (*write)(void *user, const void *data, size_t size);
        bool is_big_endian;    /**< PLIB_ARCHIVE_PORTABLE_BINARY: the byte order to write */
        bool is_compact;       /**< JSON and XML: all on one line */
        int32_t indent_size;   /**< JSON and XML: 0 for 4 spaces in JSON and 1 tab in XML */
        char indent_character; /**< a space or a tab; 0 for the default */
        int32_t float_digits;  /**< JSON and XML: 0 for as many as it takes to read back the same number */
        bool has_no_xml_sizes; /**< XML: leaves out size="dynamic", which cereal writes at arrays */
    } plib_archive_config_t;

    typedef struct plib_archive_api_s
    {
        uint32_t struct_size;

        /* Archives */

        /** @brief Starts saving.  `config` may be NULL. */
        plib_result_t (*create_writer)(const plib_core_api_t *core, const plib_archive_config_t *config, plib_archive_t **out_archive);
        /**
         * @brief Starts loading.  `config` may be NULL.  The bytes are copied.
         * @return PLIB_ERROR_CORRUPT_DATA when the JSON or XML is not valid.
         */
        plib_result_t (*create_reader)(const plib_core_api_t *core, const plib_archive_config_t *config, const void *data, size_t size, plib_archive_t **out_archive);
        /** @brief Frees an archive.  Saving is only complete after `finish`. */
        void (*destroy)(plib_archive_t *archive);
        /**
         * @brief Completes saving.
         *
         * The bytes belong to the archive and stay until `destroy`.  With `write` in the config
         * there are none.  Either output may be NULL.
         */
        plib_result_t (*finish)(plib_archive_t *archive, const void **out_data, size_t *out_size);
        /**
         * @brief Saves one value to a file, under the name of its type.
         *
         * The old file stays until the new one is complete.  For a player's progress, `plib.save`
         * also keeps a backup and finds damage: give it the bytes from `finish`.
         * @return PLIB_ERROR_PLATFORM when it can't be written.
         */
        plib_result_t (*write_file)(const plib_core_api_t *core, const plib_archive_config_t *config, const char *path, const plib_archive_type_t *type, const void *value);
        /** @brief Loads what `write_file` saved.  @return PLIB_ERROR_NOT_FOUND when there is no file. */
        plib_result_t (*read_file)(const plib_core_api_t *core, const plib_archive_config_t *config, const char *path, const plib_archive_type_t *type, void *out_value);

        /* State */

        bool (*is_loading)(const plib_archive_t *archive);
        plib_archive_format_t (*get_format)(const plib_archive_t *archive);
        /** @brief `user` of the config. */
        void *(*get_user)(const plib_archive_t *archive);
        /** @brief The first error, or PLIB_OK. */
        plib_result_t (*get_result)(const plib_archive_t *archive);
        /** @brief What was wrong, in words.  Empty without an error, never NULL. */
        const char *(*get_message)(const plib_archive_t *archive);
        /** @brief Gives an archive an error of your own, for example for a value that makes no sense. */
        plib_result_t (*fail)(plib_archive_t *archive, plib_result_t result, const char *message);

        /* Structs and lists.  Every begin needs its end. */

        plib_result_t (*begin_object)(plib_archive_t *archive, const char *name);
        plib_result_t (*end_object)(plib_archive_t *archive);
        /** @brief A list of any length, for containers of your own.  Saves or loads `count`; name the elements NULL. */
        plib_result_t (*begin_array)(plib_archive_t *archive, const char *name, int32_t *count);
        plib_result_t (*end_array)(plib_archive_t *archive);
        /**
         * @brief The version of a type's layout.  Call it right after `begin_object`.
         *
         * An archive holds the version of each `type_name` once.  `out_version` is
         * `current_version` when saving, and what the file has when loading.
         */
        plib_result_t (*visit_version)(plib_archive_t *archive, const char *type_name, uint32_t current_version, uint32_t *out_version);

        /* Values.  Without a name they are called "value0", "value1" and so on. */

        plib_result_t (*visit_bool)(plib_archive_t *archive, const char *name, bool *value);
        plib_result_t (*visit_i8)(plib_archive_t *archive, const char *name, int8_t *value);
        plib_result_t (*visit_i16)(plib_archive_t *archive, const char *name, int16_t *value);
        plib_result_t (*visit_i32)(plib_archive_t *archive, const char *name, int32_t *value);
        plib_result_t (*visit_i64)(plib_archive_t *archive, const char *name, int64_t *value);
        plib_result_t (*visit_u8)(plib_archive_t *archive, const char *name, uint8_t *value);
        plib_result_t (*visit_u16)(plib_archive_t *archive, const char *name, uint16_t *value);
        plib_result_t (*visit_u32)(plib_archive_t *archive, const char *name, uint32_t *value);
        plib_result_t (*visit_u64)(plib_archive_t *archive, const char *name, uint64_t *value);
        plib_result_t (*visit_f32)(plib_archive_t *archive, const char *name, float *value);
        plib_result_t (*visit_f64)(plib_archive_t *archive, const char *name, double *value);
        /** @brief A size_t, stored as 64 bits. */
        plib_result_t (*visit_size)(plib_archive_t *archive, const char *name, size_t *value);
        /**
         * @brief An enumeration, stored as 32 bits.
         * @param size sizeof the enumeration: 1, 2 or 4.
         */
        plib_result_t (*visit_enum)(plib_archive_t *archive, const char *name, void *value, size_t size);
        plib_result_t (*visit_vec2)(plib_archive_t *archive, const char *name, plib_vec2_t *value);
        plib_result_t (*visit_vec3)(plib_archive_t *archive, const char *name, plib_vec3_t *value);
        plib_result_t (*visit_color)(plib_archive_t *archive, const char *name, plib_color_t *value);
        /** @brief Text in an array of `capacity` bytes.  PLIB_ERROR_CAPACITY when it doesn't fit. */
        plib_result_t (*visit_string)(plib_archive_t *archive, const char *name, char *text, size_t capacity);
        /** @brief Text of any length.  NULL is saved as "". */
        plib_result_t (*visit_string_allocated)(plib_archive_t *archive, const char *name, char **text);
        /** @brief Exactly `size` bytes.  JSON and XML hold them as base64. */
        plib_result_t (*visit_bytes)(plib_archive_t *archive, const char *name, void *data, size_t size);
        /** @brief Bytes of any number. */
        plib_result_t (*visit_bytes_allocated)(plib_archive_t *archive, const char *name, void **data, size_t *size);

        /* Arrays */

        /** @brief Describes a basic type, for arrays and pointers.  NULL for an unknown one. */
        const plib_archive_type_t *(*get_basic_type)(plib_archive_basic_t basic);
        /** @brief An array that always has `count` elements. */
        plib_result_t (*visit_fixed_array)(plib_archive_t *archive, const char *name, const plib_archive_type_t *type, void *elements, int32_t count);
        /** @brief `count` elements in an array with room for `capacity`.  PLIB_ERROR_CAPACITY when the file has more. */
        plib_result_t (*visit_array)(plib_archive_t *archive, const char *name, const plib_archive_type_t *type, void *elements, int32_t capacity, int32_t *count);
        /** @brief An array of any length.  An empty one is NULL. */
        plib_result_t (*visit_array_allocated)(plib_archive_t *archive, const char *name, const plib_archive_type_t *type, void **elements, int32_t *count);

        /* Pointers.  They may be NULL.  Loading allocates what they point to, zeroed. */

        /** @brief The only pointer to its object. */
        plib_result_t (*visit_owned)(plib_archive_t *archive, const char *name, const plib_archive_type_t *type, void **pointer);
        /** @brief One of several pointers to an object, which is saved once.  Loops are fine.  Release it once. */
        plib_result_t (*visit_shared)(plib_archive_t *archive, const char *name, const plib_archive_type_t *type, void **pointer);
        /**
         * @brief A pointer to one of several types.  `type` says which, and loading sets it.
         *
         * The type must be in `types` of the config.  For a file from C++ cereal, set `type` to the
         * pointer's declared type before loading: the file leaves that one out.
         */
        plib_result_t (*visit_polymorphic)(plib_archive_t *archive, const char *name, bool is_shared, void **pointer, const plib_archive_type_t **type);
    } plib_archive_api_t;

    /** @brief The table, for programs that don't use the plugin registry.  Never NULL. */
    const plib_archive_api_t *plib_archive_get_api(void);

    /** @brief Archives as a plugin, for plib_plugin_add_static_v2. */
    const plib_plugin_desc_v2_t *plib_archive_get_plugin_desc(void);

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_ARCHIVE_API_H */
