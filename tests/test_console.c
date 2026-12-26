/**
 * @file test_console.c
 * @brief Checks registering, running and removing console commands.
 */

#include <stdio.h>
#include <string.h>

#include "check.h"
#include "petelib.h"

static int checks_run = 0;
static int checks_failed = 0;

static void count_call(plib_console_t *const console, const int count, const char *const *const arguments, void *const user)
{
    (void)console;
    (void)count;
    (void)arguments;

    *(int *)user += 1;
}

static void remove_itself(plib_console_t *const console, const int count, const char *const *const arguments, void *const user)
{
    (void)count;
    (void)arguments;

    *(int *)user += plib_console_unregister(console, "once");
}

int main(void)
{
    static plib_console_t console;
    int calls_a = 0;
    int calls_b = 0;

    plib_console_init(&console);

    const int built_in_count = console.command_count;

    CHECK(plib_console_register(&console, "host", count_call, &calls_a));
    CHECK(plib_console_register_owned(&console, "ai", "ai_one", count_call, &calls_a));
    CHECK(plib_console_register_owned(&console, "net", "net_one", count_call, &calls_b));
    CHECK(plib_console_register_owned(&console, "ai", "ai_two", count_call, &calls_a));

    /* Names belong to whoever took them first. */
    CHECK(!plib_console_register_owned(&console, "ai", "net_one", count_call, &calls_a));
    CHECK(!plib_console_register_owned(&console, "ai", "host", count_call, &calls_a));
    CHECK(plib_console_register_owned(&console, "ai", "ai_one", count_call, &calls_a));
    CHECK(!plib_console_register_owned(&console, "", "x", count_call, NULL));
    CHECK(!plib_console_register_owned(&console, NULL, "x", count_call, NULL));
    CHECK(!plib_console_register_owned(&console, "ai", NULL, count_call, NULL));
    CHECK(console.command_count == built_in_count + 4);

    CHECK(plib_console_execute(&console, "ai_one") && calls_a == 1);
    CHECK(plib_console_unregister_owner(&console, "ai") == 2);
    CHECK(plib_console_unregister_owner(&console, "ai") == 0);
    CHECK(plib_console_unregister_owner(&console, "") == 0);
    CHECK(plib_console_unregister_owner(&console, NULL) == 0);
    CHECK(!plib_console_execute(&console, "ai_one") && calls_a == 1);
    CHECK(plib_console_execute(&console, "net_one") && calls_b == 1);
    CHECK(plib_console_execute(&console, "host") && calls_a == 2);

    CHECK(plib_console_unregister(&console, "host"));
    CHECK(!plib_console_unregister(&console, "host"));
    CHECK(!plib_console_unregister(&console, NULL));

    /* A command that removes itself while it runs. */
    CHECK(plib_console_register(&console, "once", remove_itself, &calls_b));
    CHECK(plib_console_execute(&console, "once") && calls_b == 2);
    CHECK(!plib_console_execute(&console, "once"));

    /* Removing makes room, up to the full table. */
    while (console.command_count < PLIB_CONSOLE_MAX_COMMANDS)
    {
        char name[PLIB_CONSOLE_MAX_NAME];

        snprintf(name, sizeof(name), "fill_%d", console.command_count);

        if (!plib_console_register_owned(&console, "fill", name, count_call, NULL))
        {
            break;
        }
    }

    CHECK(console.command_count == PLIB_CONSOLE_MAX_COMMANDS);
    CHECK(!plib_console_register_owned(&console, "fill", "one_more", count_call, NULL));
    CHECK(plib_console_unregister_owner(&console, "fill") > 0);
    CHECK(console.command_count == built_in_count + 1);

    printf("%d/%d checks passed\n", checks_run - checks_failed, checks_run);
    return (checks_failed == 0) ? 0 : 1;
}
