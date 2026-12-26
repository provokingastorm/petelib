/**
 * @file test_behavior_text.c
 * @brief Checks behavior trees from text files.
 */

#include <stdio.h>
#include <string.h>

#include "petelib_behavior_api.h"
#include "petelib_core.h"
#include "petelib_os.h"

#include "check.h"

#define PATH "petelib_test_tree.txt"

static int checks_run = 0;
static int checks_failed = 0;

static const plib_core_api_t *core = NULL;
static const plib_behavior_api_t *api = NULL;
static char last_message[512];

typedef struct guard_s
{
    char did[64]; /**< one letter per update, large for an exit */
    bool is_shooting_possible;
} guard_t;

static void remember_log(void *const user, const plib_log_level_t level, const char *const module, const char *const message)
{
    (void)user;
    (void)level;
    (void)module;
    snprintf(last_message, sizeof(last_message), "%s", message);
}

static void note(void *const context, const char letter)
{
    guard_t *const guard = (guard_t *)context;
    const size_t length = strlen(guard->did);

    if (length + 1 < sizeof(guard->did))
    {
        guard->did[length] = letter;
        guard->did[length + 1] = '\0';
    }
}

static plib_behavior_status_t shoot(void *const context, const float delta_seconds)
{
    (void)delta_seconds;
    note(context, 's');
    return PLIB_BEHAVIOR_STATUS_SUCCEEDED;
}

static plib_behavior_status_t walk(void *const context, const float delta_seconds)
{
    (void)delta_seconds;
    note(context, 'w');
    return PLIB_BEHAVIOR_STATUS_RUNNING;
}

static plib_behavior_status_t flee(void *const context, const float delta_seconds)
{
    (void)delta_seconds;
    note(context, 'f');
    return PLIB_BEHAVIOR_STATUS_RUNNING;
}

static void stop_walking(void *const context, const plib_behavior_status_t status)
{
    (void)status;
    note(context, 'W');
}

static bool can_shoot(void *const context)
{
    return ((const guard_t *)context)->is_shooting_possible;
}

static const plib_behavior_binding_t bindings[] = {
    { .name = "shoot", .relevance = can_shoot, .update = shoot },
    { .name = "walk", .update = walk, .exit = stop_walking },
    { .name = "flee", .update = flee },
    { .name = "no_update", .relevance = can_shoot },
};
static const char *const tags[] = { "armed", "calm" };
static const char *const stimuli[] = { "noise", "grenade", "on_fire" };

static const plib_behavior_text_config_t config = { .struct_size = sizeof(config), .bindings = bindings, .binding_count = 4, .tag_names = tags, .tag_count = 2, .stimulus_names = stimuli, .stimulus_count = 3 };

static const char guard_text[] =
    "\xEF\xBB\xBF# A guard.\r\n"
    "priority brain\r\n"
    "    impulse panic target=flee stimuli=grenade,on_fire   # runs first\r\n"
    "    action shoot tags=armed cooldown=2.5\r\n"
    "\r\n"
    "    use patrol\r\n"
    "\r\n"
    "action flee uninterruptible\r\n"
    "loop patrol\r\n"
    "    action walk limit=1\r\n"
    "    random\r\n"
    "        action walk weight=0.5\r\n"
    "        use flee weight=3";

static plib_behavior_graph_t *parse(const char *const text)
{
    plib_behavior_graph_t *tree = NULL;

    last_message[0] = '\0';
    CHECK((api->tree_parse(core, text, strlen(text), "test", &config, &tree) == PLIB_OK) == (tree != NULL));
    return tree;
}

/** @brief Is the text refused, with this in the log? */
static bool is_refused(const char *const text, const char *const message)
{
    plib_behavior_graph_t *const tree = parse(text);
    const bool is_right = tree == NULL && strstr(last_message, message) != NULL;

    if (!is_right)
    {
        printf("  expected '%s', got '%s'\n", message, last_message);
    }

    api->tree_destroy(tree);
    return is_right;
}

static void test_guard(void)
{
    plib_behavior_graph_t *const tree = parse(guard_text);
    plib_behavior_node_info_t info = { .struct_size = sizeof(info) };
    plib_behavior_agent_t *actor = NULL;
    guard_t guard = { .is_shooting_possible = true };

    CHECK(tree != NULL && last_message[0] == '\0');
    CHECK(api->tree_get_node_count(tree) == 8);

    const int32_t brain = api->tree_find_node(tree, "brain");
    const int32_t patrol = api->tree_find_node(tree, "patrol");
    const int32_t panic = api->tree_find_node(tree, "panic");

    CHECK(api->tree_get_root(tree) == brain && api->tree_find_node(tree, "nobody") == PLIB_BEHAVIOR_INVALID_NODE);
    CHECK(api->tree_find_node(NULL, "brain") == PLIB_BEHAVIOR_INVALID_NODE && api->tree_find_node(tree, NULL) == PLIB_BEHAVIOR_INVALID_NODE);
    CHECK(api->tree_get_node(tree, brain, &info) == PLIB_OK && info.type == PLIB_BEHAVIOR_NODE_PRIORITY && info.child_count == 3 && info.children[0] == panic && info.children[2] == patrol);
    CHECK(api->tree_get_node(tree, panic, &info) == PLIB_OK && info.target == api->tree_find_node(tree, "flee"));
    CHECK(api->tree_get_node(tree, patrol, &info) == PLIB_OK && info.type == PLIB_BEHAVIOR_NODE_SEQUENCE_LOOP && info.child_count == 2);

    CHECK(api->actor_create(core, tree, NULL, &guard, &actor) == PLIB_OK);
    api->actor_tick(actor, 0.25f); /* not armed: walks */
    api->actor_set_tags(actor, 1u << 0);
    api->actor_tick(actor, 0.25f); /* shoots */
    api->actor_tick(actor, 0.25f); /* cooldown */
    api->actor_post_stimulus(actor, 1, 1.0f);
    api->actor_tick(actor, 0.25f); /* a grenade */
    CHECK(strcmp(guard.did, "wWswWf") == 0);

    /* Another tree: the old action ends, tags and stimuli stay. */
    plib_behavior_graph_t *const other = parse("priority\n\taction shoot tags=armed stimuli=grenade\n\taction walk");

    guard.did[0] = '\0';
    CHECK(api->actor_set_tree(actor, other, NULL) == PLIB_OK && api->actor_get_tree(actor) == other);
    api->tree_destroy(tree);
    api->actor_tick(actor, 0.25f);
    CHECK(strcmp(guard.did, "s") == 0);
    CHECK(api->actor_set_tree(actor, NULL, NULL) == PLIB_ERROR_INVALID_ARGUMENT && api->actor_set_tree(NULL, other, NULL) == PLIB_ERROR_INVALID_ARGUMENT);

    /* The functions can be bound again after a reload. */
    CHECK(api->tree_bind(other, bindings, 4) == PLIB_OK);
    api->actor_destroy(actor);
    api->tree_destroy(other);
}

static void test_mistakes(void)
{
    char text[8192];
    size_t length = 0;

    CHECK(is_refused("", "no node"));
    CHECK(is_refused("# nothing\n\n", "no node"));
    CHECK(is_refused("priority\n    acton walk\n", "line 2: unknown kind of node 'acton'"));
    CHECK(is_refused("priority\n    action walk cooldwn=3\n", "line 2: unknown option 'cooldwn'"));
    CHECK(is_refused("action walk fast\n", "unknown word 'fast'"));
    CHECK(is_refused("action walk cooldown=2,5\n", "cooldown needs seconds, not '2,5'"));
    CHECK(is_refused("action walk cooldown=-1\n", "cooldown"));
    CHECK(is_refused("action walk cooldown=\n", "cooldown"));
    CHECK(is_refused("action walk limit=1e9\n", "limit"));
    CHECK(is_refused("random\n  action walk weight=0\n", "weight"));
    CHECK(is_refused("action walk tags=armed,asleep\n", "unknown tag 'asleep'"));
    CHECK(is_refused("action walk stimuli=\n", "unknown stimulus ''"));
    CHECK(is_refused("action\n", "a name is missing after 'action'"));
    CHECK(is_refused("action w@lk\n", "a name has"));
    CHECK(is_refused("action a_name_that_is_far_too_long_for_a_node\n", "a name has"));
    CHECK(is_refused("action dance\n", "no update function for 'dance'"));
    CHECK(is_refused("action no_update\n", "no update function for 'no_update'"));
    CHECK(is_refused("priority\n", "needs children"));
    CHECK(is_refused("action walk\n  action flee\n", "line 2: an action"));
    CHECK(is_refused("  action walk\n", "the first node must not be indented"));
    CHECK(is_refused("priority\n    action walk\n  action flee\n", "line 3: the indentation"));
    CHECK(is_refused("priority\n    action walk\n\taction flee\n", "not with both"));
    CHECK(is_refused("priority\n  impulse target=nobody\n", "no node is called 'nobody'"));
    CHECK(is_refused("priority\n  impulse target=walk\n  action walk\n  action walk\n", "more than one node is called 'walk'"));
    CHECK(is_refused("priority\n  impulse panic\n", "needs a target"));
    CHECK(is_refused("priority\n  action walk\nuse walk\n", "only stand below"));
    CHECK(is_refused("priority\n  action walk\n  use walk cooldown=3\n", "only takes a weight"));
    CHECK(is_refused("priority a\n  use a\n", "contain itself"));
    CHECK(is_refused("priority a\n  use b\nsequence b\n  action walk\n  use a\n", "contains itself"));

    /* Too much of everything. */
    length = (size_t)snprintf(text, sizeof(text), "priority\n");

    for (int count = 0; count < 17; ++count)
    {
        length += (size_t)snprintf(text + length, sizeof(text) - length, " action walk\n");
    }

    CHECK(is_refused(text, "line 18: a node can have 16 children"));

    length = 0;

    for (int count = 0; count < 129; ++count)
    {
        length += (size_t)snprintf(text + length, sizeof(text) - length, "action walk\n");
    }

    CHECK(is_refused(text, "line 129: a tree can have 128 nodes"));

    length = 0;

    for (int count = 0; count < 25; ++count)
    {
        length += (size_t)snprintf(text + length, sizeof(text) - length, "%*s%s\n", count, "", (count < 24) ? "priority" : "action walk");
    }

    CHECK(is_refused(text, "24 levels"));

    memset(text, 'x', 600);
    text[600] = '\0';
    CHECK(is_refused(text, "too long"));

    /* An impulse up the tree is allowed: it fails instead of going around in circles. */
    plib_behavior_graph_t *const circle = parse("priority top\n  impulse target=top\n  action walk\n");
    plib_behavior_agent_t *actor = NULL;
    guard_t guard = { .is_shooting_possible = true };

    CHECK(circle != NULL && api->actor_create(core, circle, NULL, &guard, &actor) == PLIB_OK);
    CHECK(api->actor_tick(actor, 0.1f) != PLIB_BEHAVIOR_STATUS_INTERRUPTED); /* and it comes back */
    api->actor_destroy(actor);
    api->tree_destroy(circle);

    /* Bad calls. */
    const plib_behavior_text_config_t no_size = { .bindings = bindings, .binding_count = 4 };
    const plib_behavior_text_config_t no_names = { .struct_size = sizeof(no_names), .tag_count = 3 };
    plib_behavior_graph_t *tree = circle;

    CHECK(api->tree_parse(core, "x", 1, NULL, &no_size, &tree) == PLIB_ERROR_INVALID_ARGUMENT && tree == NULL);
    CHECK(api->tree_parse(core, "x", 1, NULL, &no_names, &tree) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(api->tree_parse(core, NULL, 1, NULL, &config, &tree) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(api->tree_parse(core, "x", 1, NULL, &config, &tree) == PLIB_ERROR_CORRUPT_DATA);
    CHECK(api->tree_load(core, NULL, &config, &tree) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(api->tree_load(core, "petelib_no_such_file", &config, &tree) == PLIB_ERROR_NOT_FOUND && strstr(last_message, "petelib_no_such_file") != NULL);
}

static void test_file(void)
{
    static const char first[] = "action walk\n";
    static const char second[] = "priority\n  action flee\n";
    plib_behavior_graph_t *tree = NULL;
    plib_behavior_graph_t *newer = NULL;

    CHECK(plib_os_write_file(PATH, first, sizeof(first) - 1) == PLIB_OK);
    CHECK(api->tree_load(core, PATH, &config, &tree) == PLIB_OK);
    CHECK(!api->tree_has_changed(tree) && !api->tree_has_changed(NULL));
    CHECK(plib_os_write_file(PATH, second, sizeof(second) - 1) == PLIB_OK);
    CHECK(api->tree_has_changed(tree) && !api->tree_has_changed(tree));
    CHECK(api->tree_load(core, PATH, &config, &newer) == PLIB_OK && api->tree_get_node_count(newer) == 2);
    CHECK(plib_os_remove_file(PATH) && !api->tree_has_changed(newer));
    api->tree_destroy(tree);
    api->tree_destroy(newer);

    /* A tree from memory has no file. */
    tree = parse("action walk");
    CHECK(tree != NULL && !api->tree_has_changed(tree));
    api->tree_destroy(tree);
}

/** @brief With a stream of its own, an actor makes the same choices every time. */
static void test_random(void)
{
    plib_behavior_graph_t *const tree = parse("loop\n random\n  action walk limit=0.1\n  action flee limit=0.1\n");
    char first[64] = "";
    int32_t walks = 0;
    int32_t runs = 0;

    for (int round = 0; round < 2; ++round)
    {
        plib_behavior_agent_t *actor = NULL;
        guard_t guard = { .is_shooting_possible = true };
        uint64_t stream = 99;

        api->actor_create(core, tree, NULL, &guard, &actor);
        api->actor_set_random(actor, &stream);

        for (int step = 0; step < 100; ++step)
        {
            api->actor_tick(actor, 0.06f);
        }

        CHECK(stream != 99 && (round == 0 || strcmp(first, guard.did) == 0));
        memcpy(first, guard.did, sizeof(first));
        api->actor_destroy(actor);
    }

    for (const char *letter = first; *letter != '\0'; ++letter)
    {
        walks += *letter == 'w';
        runs += *letter == 'f';
    }

    CHECK(walks > 5 && runs > 5);
    api->actor_set_random(NULL, NULL);
    api->tree_destroy(tree);
}

int main(void)
{
    const plib_core_config_t core_config = { .struct_size = sizeof(core_config), .log = remember_log };

    plib_core_init(&core_config);

    core = plib_core_get_api();
    api = plib_behavior_get_api();

    test_guard();
    test_mistakes();
    test_file();
    test_random();
    CHECK(plib_core_shutdown() == 0);

    printf("%d/%d checks passed\n", checks_run - checks_failed, checks_run);
    return checks_failed != 0;
}
