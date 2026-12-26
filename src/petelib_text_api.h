/**
 * @file petelib_text_api.h
 * @brief The game's texts in several languages, as a function table.
 *
 * Each language is a UTF-8 text file of `key = text` lines:
 * @verbatim
 * # de.txt
 * language.name = Deutsch
 * menu.play = Spielen
 * greeting = Hallo {player}!\nBereit?
 * stars.one = {count} Stern
 * stars.other = {count} Sterne
 * @endverbatim
 * `\n` starts a new line, `\t` is a tab and `\\` a backslash.  A line that starts
 * with # is a comment.
 *
 * @code{.c}
 * texts->load(all, "en", "assets/text/en.txt");  // the first one fills in what others lack
 * texts->load(all, "de", "assets/text/de.txt");
 * texts->set_language(all, "de-AT");             // finds "de"
 *
 * draw(texts->get(all, "menu.play"));
 *
 * const plib_text_argument_t count = { .name = "count", .number = stars };
 * texts->format(texts->get_plural(all, "stars", stars), &count, 1, line, sizeof(line));
 * @endcode
 *
 * @par Plural forms
 * `get_plural` looks for the key with `.zero`, `.one`, `.two`, `.few`, `.many` or
 * `.other` behind it.  English uses one and other; Russian and Polish use one,
 * few and many; Japanese only other.  A form that is missing becomes `.other`.
 * The rules are those of Unicode CLDR for whole numbers.  A language it has no
 * rule for works like English.
 *
 * @par Fonts
 * raylib's built-in font has only Latin letters.  Give the list from
 * `get_codepoints` to LoadFontEx, with a font that has the rest.  raylib draws
 * letters one by one from left to right, which isn't enough for Arabic, Hebrew
 * or Hindi.
 *
 * @par How long texts stay valid
 * What `get`, `get_plural` and `find` return belongs to its language: until that
 * language is loaded again, `reload_changed` finds a change, or `destroy`.
 *
 * @par Threads
 * One thread at a time.  `format` works from any thread.
 */

#ifndef PETELIB_TEXT_API_H
#define PETELIB_TEXT_API_H

#include <stddef.h>
#include <stdint.h>

#include "petelib_core.h"
#include "petelib_plugin.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define PLIB_TEXT_API_NAME "plib.text"
#define PLIB_TEXT_API_MAJOR 1
#define PLIB_TEXT_API_MINOR 0

#define PLIB_TEXT_MAX_LANGUAGES 64
#define PLIB_TEXT_MAX_CODE 16 /**< of a language, with the terminator */
#define PLIB_TEXT_MAX_KEY 64  /**< with the terminator */

    typedef struct plib_text_s plib_text_t;

    /** @brief What `{name}` in a text stands for. */
    typedef struct plib_text_argument_s
    {
        const char *name;
        const char *text; /**< NULL to use `number` */
        int64_t number;
    } plib_text_argument_t;

    typedef struct plib_text_api_s
    {
        uint32_t struct_size;
        plib_result_t (*create)(const plib_core_api_t *core, plib_text_t **out_texts);
        void (*destroy)(plib_text_t *texts);
        /**
         * @brief Reads a language, or reads it again.
         *
         * The first language is used at once, and later for texts that others don't have.  Lines
         * with a mistake are skipped, with a warning in the log.
         * @param language A code such as "en", "de" or "pt-BR".
         * @return PLIB_ERROR_NOT_FOUND without the file; what was loaded before stays.
         */
        plib_result_t (*load)(plib_text_t *texts, const char *language, const char *path);
        /** @brief The same from memory, for example from petelib_assets_api.h.  Copied. */
        plib_result_t (*load_memory)(plib_text_t *texts, const char *language, const char *data, size_t size);
        /** @brief Reads the files that changed on the disk, for translators.  @return How many. */
        int32_t (*reload_changed)(plib_text_t *texts);
        /**
         * @brief Chooses a language, or a near one: "de-AT" finds "de", and "pt" finds "pt-BR".
         * @return PLIB_ERROR_NOT_FOUND without one; the language stays as it was.
         */
        plib_result_t (*set_language)(plib_text_t *texts, const char *language);
        const char *(*get_language)(const plib_text_t *texts); /**< "" before the first `load` */
        int32_t (*get_language_count)(const plib_text_t *texts);
        const char *(*get_language_code)(const plib_text_t *texts, int32_t index); /**< in the order of `load`; NULL after the last */
        /** @brief The text in the chosen language, else in the first one, else the key itself.  Never NULL. */
        const char *(*get)(const plib_text_t *texts, const char *key);
        /** @brief The form of a text that fits a number: see "Plural forms" above.  Never NULL. */
        const char *(*get_plural)(const plib_text_t *texts, const char *key, int64_t count);
        /** @brief The text in exactly this language, or NULL.  For example each language's own name in a menu. */
        const char *(*find)(const plib_text_t *texts, const char *language, const char *key);
        /**
         * @brief Lists the keys of the first language that another one doesn't have.
         * @return The key, or NULL after the last.  Plural forms are listed too, and some languages don't need all.
         */
        const char *(*get_missing)(const plib_text_t *texts, const char *language, int32_t index);
        /**
         * @brief Puts values into a text, wherever the translator wants them.
         *
         * `{{` stands for a single brace.  A name without a value stays as it is.
         * @return PLIB_ERROR_CAPACITY when it was cut, between two letters.
         */
        plib_result_t (*format)(const char *text, const plib_text_argument_t *arguments, int32_t argument_count, char *out_text, size_t capacity);
        /**
         * @brief Every character that a language uses, sorted, to load a font with.
         *
         * Printable ASCII is always in the list, for numbers and names.
         * @param language NULL for all of them.
         * @param out_codepoints NULL to ask for the count only.
         * @return PLIB_ERROR_CAPACITY when they don't fit; `out_count` is what is needed.
         */
        plib_result_t (*get_codepoints)(const plib_text_t *texts, const char *language, int32_t *out_codepoints, int32_t capacity, int32_t *out_count);
        /**
         * @brief The language of the player's system, for the first start.
         * @return PLIB_ERROR_NOT_FOUND when the system doesn't say, which is usual on macOS.
         */
        plib_result_t (*get_system_language)(char *out_language, size_t capacity);
        /** @brief Changes with every load and choice, to know when to lay out texts again. */
        uint32_t (*get_change_count)(const plib_text_t *texts);
    } plib_text_api_t;

    /** @brief The table, for programs that don't use the plugin registry.  Never NULL. */
    const plib_text_api_t *plib_text_get_api(void);

    /** @brief Translated text as a plugin, for plib_plugin_add_static_v2. */
    const plib_plugin_desc_v2_t *plib_text_get_plugin_desc(void);

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_TEXT_API_H */
