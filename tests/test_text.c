/**
 * @file test_text.c
 * @brief Checks texts in several languages.
 */

#include <stdio.h>
#include <string.h>

#include "petelib_core.h"
#include "petelib_os.h"
#include "petelib_text_api.h"

#include "check.h"

#define PATH "petelib_test_text.txt"

static int checks_run = 0;
static int checks_failed = 0;
static int warnings = 0;
static char last_message[512];

static const plib_core_api_t *core = NULL;
static const plib_text_api_t *api = NULL;

static const char english[] =
    "\xEF\xBB\xBF# Comment\r\n"
    "language.name = English\r\n"
    "  play  =  Play the game  \r\n"
    "equals = 1 + 1 = 2 # not a comment\r\n"
    "lines = one\\ntwo\\\\n\\t.\r\n"
    "empty =\r\n"
    "only.english = Only here\r\n"
    "stars.one = {count} star\r\n"
    "stars.other = {count} stars";
static const char german[] = "language.name = Deutsch\nplay = Spielen\nstars.one = {count} Stern\nstars.other = {count} Sterne\ngr\xC3\xBC\xC3\x9F = x\nsize = Gr\xC3\xB6\xC3\x9F" "e\n";

static void count_log(void *const user, const plib_log_level_t level, const char *const module, const char *const message)
{
    (void)user;
    (void)module;

    warnings += level >= PLIB_LOG_WARNING;
    snprintf(last_message, sizeof(last_message), "%s", message);
}

static bool is_text(const char *const text, const char *const wanted)
{
    if (text == NULL || strcmp(text, wanted) != 0)
    {
        printf("  expected '%s', got '%s'\n", wanted, (text != NULL) ? text : "(null)");
        return false;
    }

    return true;
}

static plib_text_t *make_texts(void)
{
    plib_text_t *texts = NULL;

    CHECK(api->create(core, &texts) == PLIB_OK);
    return texts;
}

static void test_languages(void)
{
    plib_text_t *const texts = make_texts();

    CHECK(is_text(api->get(texts, "play"), "play") && is_text(api->get_language(texts), "") && api->get_language_count(texts) == 0);
    warnings = 0;
    CHECK(api->load_memory(texts, "en", english, sizeof(english) - 1) == PLIB_OK && warnings == 0);
    CHECK(is_text(api->get(texts, "play"), "Play the game"));
    CHECK(is_text(api->get(texts, "equals"), "1 + 1 = 2 # not a comment"));
    CHECK(is_text(api->get(texts, "lines"), "one\ntwo\\n\t."));
    CHECK(is_text(api->get(texts, "empty"), "") && is_text(api->get(texts, "nothing"), "nothing"));

    /* A key must be ASCII: that line is skipped, the others work. */
    CHECK(api->load_memory(texts, "de", german, sizeof(german) - 1) == PLIB_OK && warnings == 1);
    CHECK(strstr(last_message, "de, line 5") != NULL);
    CHECK(is_text(api->get_language(texts), "en") && is_text(api->get(texts, "play"), "Play the game"));

    const uint32_t changes = api->get_change_count(texts);

    CHECK(api->set_language(texts, "de-AT") == PLIB_OK && is_text(api->get_language(texts), "de"));
    CHECK(api->get_change_count(texts) == changes + 1);
    CHECK(is_text(api->get(texts, "play"), "Spielen") && is_text(api->get(texts, "only.english"), "Only here"));
    CHECK(api->set_language(texts, "DE") == PLIB_OK && api->get_change_count(texts) == changes + 1);
    CHECK(api->set_language(texts, "fr") == PLIB_ERROR_NOT_FOUND && is_text(api->get_language(texts), "de"));
    CHECK(api->set_language(texts, "") == PLIB_ERROR_INVALID_ARGUMENT && api->set_language(texts, NULL) == PLIB_ERROR_INVALID_ARGUMENT);

    /* A menu of languages, each by its own name. */
    CHECK(api->get_language_count(texts) == 2 && is_text(api->get_language_code(texts, 1), "de") && api->get_language_code(texts, 2) == NULL && api->get_language_code(texts, -1) == NULL);
    CHECK(is_text(api->find(texts, "en", "language.name"), "English") && is_text(api->find(texts, "de", "language.name"), "Deutsch"));
    CHECK(api->find(texts, "de", "only.english") == NULL && api->find(texts, "fr", "play") == NULL && api->find(texts, "de", NULL) == NULL);

    /* What is left to translate. */
    CHECK(is_text(api->get_missing(texts, "de", 0), "empty") && is_text(api->get_missing(texts, "de", 3), "only.english") && api->get_missing(texts, "de", 4) == NULL);
    CHECK(api->get_missing(texts, "en", 0) == NULL && api->get_missing(texts, "fr", 0) == NULL && api->get_missing(texts, "de", -1) == NULL);

    /* A region finds its language, and a language some region. */
    CHECK(api->load_memory(texts, "pt_BR", "play = Jogar", 12) == PLIB_OK);
    CHECK(api->set_language(texts, "pt") == PLIB_OK && is_text(api->get(texts, "play"), "Jogar"));
    CHECK(api->set_language(texts, "en-GB") == PLIB_OK && api->set_language(texts, "pt-br") == PLIB_OK && is_text(api->get_language(texts), "pt_BR"));

    /* Loaded again: replaced, not added. */
    CHECK(api->load_memory(texts, "pt-BR", "play = Joga\nplay = Jogo", 23) == PLIB_OK && api->get_language_count(texts) == 3);
    CHECK(is_text(api->get(texts, "play"), "Jogo") && strstr(last_message, "'play' is there twice") != NULL);
    api->destroy(texts);
}

static void test_plurals(void)
{
    static const struct
    {
        const char *language;
        const char *forms; /**< for 0, 1, 2, 3, 5, 11, 12, 21, 22, 25, 100, 101, 102, 111, 1000000 */
    } languages[] = {
        { "en", "oOooooooooooooo" },
        { "xx", "oOooooooooooooo" },
        { "ja", "ooooooooooooooo" },
        { "fr", "OOooooooooooooo" },
        { "pt-BR", "OOooooooooooooo" },
        { "pt-PT", "oOooooooooooooo" },
        { "ru", "mOffmmmOfmmOfmm" },
        { "hr", "oOffoooOfooOfoo" },
        { "pl", "mOffmmmmfmmmfmm" },
        { "cs", "oOffooooooooooo" },
        { "lt", "oOfffooOffoOfoo" },
        { "lv", "zOooozzOoozOozz" },
        { "ro", "fOfffffoooofffo" },
        { "sl", "oOtfoooooooOtoo" },
        { "ar", "zOtffmmmmmooomo" },
        { "he", "oOtoooooooooooo" },
    };
    static const int64_t counts[] = { 0, 1, 2, 3, 5, 11, 12, 21, 22, 25, 100, 101, 102, 111, 1000000 };
    static const char all[] = "n.zero=z\nn.one=O\nn.two=t\nn.few=f\nn.many=m\nn.other=o\n";

    for (size_t index = 0; index < sizeof(languages) / sizeof(languages[0]); ++index)
    {
        plib_text_t *const texts = make_texts();
        char forms[sizeof(counts) / sizeof(counts[0]) + 1] = "";

        api->load_memory(texts, languages[index].language, all, sizeof(all) - 1);

        for (size_t count = 0; count < sizeof(counts) / sizeof(counts[0]); ++count)
        {
            forms[count] = api->get_plural(texts, "n", counts[count])[0];
        }

        if (!is_text(forms, languages[index].forms))
        {
            printf("  in %s\n", languages[index].language);
        }

        CHECK(strcmp(forms, languages[index].forms) == 0);
        api->destroy(texts);
    }

    plib_text_t *const texts = make_texts();

    api->load_memory(texts, "en", english, sizeof(english) - 1);
    api->load_memory(texts, "pl", "stars.few = {count} gwiazdki", 28);
    api->set_language(texts, "pl");
    CHECK(is_text(api->get_plural(texts, "stars", 3), "{count} gwiazdki"));
    CHECK(is_text(api->get_plural(texts, "stars", 1), "{count} star")); /* from English, with English rules */
    CHECK(is_text(api->get_plural(texts, "stars", -1), "{count} star") && is_text(api->get_plural(texts, "stars", INT64_MIN), "{count} stars"));
    CHECK(is_text(api->get_plural(texts, "play", 2), "Play the game") && is_text(api->get_plural(texts, "nothing", 2), "nothing"));
    CHECK(is_text(api->get_plural(NULL, "play", 2), "play") && is_text(api->get_plural(texts, NULL, 2), ""));
    api->destroy(texts);
}

static void test_format(void)
{
    const plib_text_argument_t arguments[] = { { .name = "player", .text = "J\xC3\xBCrgen" }, { .name = "count", .number = -12 }, { .name = "tricky", .text = "{count}" } };
    char text[64];

    CHECK(api->format("{count} for {player}, {player}!", arguments, 3, text, sizeof(text)) == PLIB_OK && is_text(text, "-12 for J\xC3\xBCrgen, J\xC3\xBCrgen!"));
    CHECK(api->format("{unknown} {{count} { } {count", arguments, 3, text, sizeof(text)) == PLIB_OK && is_text(text, "{unknown} {count} { } {count"));
    CHECK(api->format("{tricky}{}", arguments, 3, text, sizeof(text)) == PLIB_OK && is_text(text, "{count}{}"));
    CHECK(api->format("%s %n", NULL, 0, text, sizeof(text)) == PLIB_OK && is_text(text, "%s %n"));
    CHECK(api->format("", NULL, 0, text, 1) == PLIB_OK && is_text(text, ""));

    /* Cut, but never through the middle of a letter. */
    CHECK(api->format("{player}", arguments, 3, text, 3) == PLIB_ERROR_CAPACITY && is_text(text, "J"));
    CHECK(api->format("{player}", arguments, 3, text, 4) == PLIB_ERROR_CAPACITY && is_text(text, "J\xC3\xBC"));
    CHECK(api->format("{player}", arguments, 3, text, 8) == PLIB_OK && api->format("{player}", arguments, 3, text, 7) == PLIB_ERROR_CAPACITY);
    CHECK(api->format("a", NULL, 0, text, 1) == PLIB_ERROR_CAPACITY && is_text(text, ""));
    CHECK(api->format(NULL, NULL, 0, text, 8) == PLIB_ERROR_INVALID_ARGUMENT && api->format("a", NULL, 1, text, 8) == PLIB_ERROR_INVALID_ARGUMENT && api->format("a", NULL, 0, NULL, 8) == PLIB_ERROR_INVALID_ARGUMENT);
}

static void test_codepoints(void)
{
    plib_text_t *const texts = make_texts();
    int32_t codepoints[128];
    int32_t count = 0;

    api->load_memory(texts, "en", "a = plain\\n", 11);
    api->load_memory(texts, "ja", "a = \xE3\x81\x82\xE3\x81\x82\xF0\x9F\x98\x80", 14);
    CHECK(api->get_codepoints(texts, "en", codepoints, 128, &count) == PLIB_OK && count == 95 && codepoints[0] == 32 && codepoints[94] == 126);
    CHECK(api->get_codepoints(texts, NULL, codepoints, 128, &count) == PLIB_OK && count == 97 && codepoints[95] == 0x3042 && codepoints[96] == 0x1F600);
    CHECK(api->get_codepoints(texts, "ja", NULL, 0, &count) == PLIB_OK && count == 97);
    CHECK(api->get_codepoints(texts, NULL, codepoints, 96, &count) == PLIB_ERROR_CAPACITY && count == 97);
    CHECK(api->get_codepoints(texts, "fr", codepoints, 128, &count) == PLIB_ERROR_NOT_FOUND && count == 0);
    CHECK(api->get_codepoints(NULL, NULL, codepoints, 128, &count) == PLIB_ERROR_INVALID_ARGUMENT);
    api->destroy(texts);
}

static void test_mistakes(void)
{
    static const char *const bad_lines[] = { "no equals", " = no key", "spa ce = x", "a = \xFF", "a = \xC3", "a = \xC0\x80", "a = \xED\xA0\x80", "a = \xF4\x90\x80\x80", "a = \\x", "a = \\", "a_key_that_is_much_longer_than_a_key_may_ever_be_because_there_is_a_limit = x" };
    static const char utf16[] = "a\0=\0b\0";
    plib_text_t *const texts = make_texts();
    char language[8];

    for (size_t index = 0; index < sizeof(bad_lines) / sizeof(bad_lines[0]); ++index)
    {
        char data[160];
        const int size = snprintf(data, sizeof(data), "%s\ngood = yes", bad_lines[index]);

        warnings = 0;
        CHECK(api->load_memory(texts, "en", data, (size_t)size) == PLIB_OK && warnings == 1 && strstr(last_message, "line 1") != NULL);
        CHECK(is_text(api->get(texts, "good"), "yes") && is_text(api->get(texts, "a"), "a"));
    }

    CHECK(api->load_memory(texts, "en", utf16, 6) == PLIB_ERROR_CORRUPT_DATA && is_text(api->get(texts, "good"), "yes"));
    CHECK(api->load_memory(texts, "en", NULL, 0) == PLIB_OK && is_text(api->get(texts, "good"), "good"));
    CHECK(api->load_memory(texts, "e n", "", 0) == PLIB_ERROR_INVALID_ARGUMENT && api->load_memory(texts, "a-code-that-is-too-long", "", 0) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(api->load_memory(NULL, "en", "", 0) == PLIB_ERROR_INVALID_ARGUMENT && api->load(texts, "en", NULL) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(api->load(texts, "de", "petelib_no_such_file") == PLIB_ERROR_NOT_FOUND && api->get_language_count(texts) == 1);

    for (int index = 1; index < PLIB_TEXT_MAX_LANGUAGES; ++index)
    {
        snprintf(language, sizeof(language), "x%d", index);
        CHECK(api->load_memory(texts, language, "", 0) == PLIB_OK);
    }

    CHECK(api->load_memory(texts, "full", "", 0) == PLIB_ERROR_CAPACITY && api->load_memory(texts, "x5", "", 0) == PLIB_OK);
    CHECK(is_text(api->get(texts, NULL), "") && is_text(api->get(NULL, "key"), "key") && api->get_change_count(NULL) == 0 && api->reload_changed(NULL) == 0);
    api->destroy(texts);
    api->destroy(NULL);
}

static void test_files(void)
{
    static const char first[] = "play = Play";
    static const char second[] = "play = Play now";
    plib_text_t *const texts = make_texts();
    char language[32];
    char tiny[1];

    CHECK(plib_os_write_file(PATH, first, sizeof(first) - 1) == PLIB_OK && api->load(texts, "en", PATH) == PLIB_OK);
    api->load_memory(texts, "de", german, sizeof(german) - 1);
    CHECK(is_text(api->get(texts, "play"), "Play") && api->reload_changed(texts) == 0);
    CHECK(plib_os_write_file(PATH, second, sizeof(second) - 1) == PLIB_OK && api->reload_changed(texts) == 1 && api->reload_changed(texts) == 0);
    CHECK(is_text(api->get(texts, "play"), "Play now") && is_text(api->get_language(texts), "en"));

    /* While an editor saves, the file may be gone for a moment. */
    CHECK(plib_os_remove_file(PATH) && api->reload_changed(texts) == 0 && is_text(api->get(texts, "play"), "Play now"));
    api->destroy(texts);

    const plib_result_t result = api->get_system_language(language, sizeof(language));

    printf("  this system: '%s'\n", language);
    CHECK((result == PLIB_OK && strlen(language) >= 2 && strchr(language, '_') == NULL && strchr(language, '.') == NULL) || (result == PLIB_ERROR_NOT_FOUND && language[0] == '\0'));
    CHECK(result != PLIB_OK || api->get_system_language(tiny, 1) == PLIB_ERROR_CAPACITY);
    CHECK(api->get_system_language(NULL, 0) == PLIB_ERROR_INVALID_ARGUMENT);
}

int main(void)
{
    const plib_core_config_t core_config = { .struct_size = sizeof(core_config), .log = count_log };

    plib_core_init(&core_config);

    core = plib_core_get_api();
    api = plib_text_get_api();

    test_languages();
    test_plurals();
    test_format();
    test_codepoints();
    test_mistakes();
    test_files();
    CHECK(plib_core_shutdown() == 0);

    printf("%d/%d checks passed\n", checks_run - checks_failed, checks_run);
    return checks_failed != 0;
}
