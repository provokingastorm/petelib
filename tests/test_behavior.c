/**
 * @file test_behavior.c
 * @brief Checks for petelib's behavior system.
 *
 * Build with -DPETELIB_BUILD_TESTS=ON, then run petelib_test_behavior. Exits
 * with 0 when every check passes.
 */

#include <stdio.h>
#include <string.h>

#include "petelib.h"

#define TEST_DELTA_SECONDS 0.1f
#define TEST_STIMULUS_DAMAGED 0
#define TEST_STIMULUS_DURATION 0.25f
#define TEST_GRENADE_COOLDOWN 1.0f
#define TEST_TIMEOUT_SECONDS 0.3f
#define TEST_TAG_IDLE (1u << 0)
#define TEST_TAG_COMBAT (1u << 1)
#define TEST_ONE_OFF_CHILD_COUNT 3
#define TEST_PATH_CAPACITY 8
#define TEST_WALK_TICKS 2

static int checks_run = 0;
static int checks_failed = 0;

/** @brief Fake "enemy" the callbacks read and write. */
typedef struct test_enemy_s
{
    bool has_target;
    bool is_grenade_nearby;
    int idle_ticks;
    int attack_ticks;
    int flee_ticks;
    int grenade_throws;
    int idle_interrupted_count;
    int walk_ticks;
    int one_off_counts[TEST_ONE_OFF_CHILD_COUNT];
    char order[16];
    int order_length;
} test_enemy_t;

static void record(test_enemy_t *const enemy, const char letter)
{
    if (enemy->order_length < (int)sizeof(enemy->order) - 1)
    {
        enemy->order[enemy->order_length] = letter;
        enemy->order_length += 1;
        enemy->order[enemy->order_length] = '\0';
    }
}

/* --- callbacks ------------------------------------------------------------ */

static bool has_target(void *const context)
{
    return ((const test_enemy_t *)context)->has_target;
}

static bool is_grenade_nearby(void *const context)
{
    return ((const test_enemy_t *)context)->is_grenade_nearby;
}

static plib_behavior_status_t idle_update(void *const context, const float dt)
{
    (void)dt;
    ((test_enemy_t *)context)->idle_ticks += 1;
    return PLIB_BEHAVIOR_STATUS_RUNNING;
}

static void idle_exit(void *const context, const plib_behavior_status_t status)
{
    if (status == PLIB_BEHAVIOR_STATUS_INTERRUPTED)
    {
        ((test_enemy_t *)context)->idle_interrupted_count += 1;
    }
}

static plib_behavior_status_t attack_update(void *const context, const float dt)
{
    (void)dt;
    ((test_enemy_t *)context)->attack_ticks += 1;
    return PLIB_BEHAVIOR_STATUS_RUNNING;
}

static plib_behavior_status_t flee_update(void *const context, const float dt)
{
    (void)dt;
    ((test_enemy_t *)context)->flee_ticks += 1;
    return PLIB_BEHAVIOR_STATUS_RUNNING;
}

static plib_behavior_status_t grenade_update(void *const context, const float dt)
{
    (void)dt;
    ((test_enemy_t *)context)->grenade_throws += 1;
    return PLIB_BEHAVIOR_STATUS_SUCCEEDED;
}

static plib_behavior_status_t walk_update(void *const context, const float dt)
{
    test_enemy_t *const enemy = (test_enemy_t *)context;
    (void)dt;
    enemy->walk_ticks += 1;
    record(enemy, 'w');
    return (enemy->walk_ticks >= TEST_WALK_TICKS) ? PLIB_BEHAVIOR_STATUS_SUCCEEDED
                                                  : PLIB_BEHAVIOR_STATUS_RUNNING;
}

static plib_behavior_status_t look_update(void *const context, const float dt)
{
    (void)dt;
    record((test_enemy_t *)context, 'l');
    return PLIB_BEHAVIOR_STATUS_SUCCEEDED;
}

static plib_behavior_status_t taunt_update(void *const context, const float dt)
{
    (void)dt;
    record((test_enemy_t *)context, 't');
    return PLIB_BEHAVIOR_STATUS_SUCCEEDED;
}

static plib_behavior_status_t fail_update(void *const context, const float dt)
{
    (void)context;
    (void)dt;
    return PLIB_BEHAVIOR_STATUS_FAILED;
}

static plib_behavior_status_t one_off_0(void *const context, const float dt)
{
    (void)dt;
    ((test_enemy_t *)context)->one_off_counts[0] += 1;
    return PLIB_BEHAVIOR_STATUS_SUCCEEDED;
}
static plib_behavior_status_t one_off_1(void *const context, const float dt)
{
    (void)dt;
    ((test_enemy_t *)context)->one_off_counts[1] += 1;
    return PLIB_BEHAVIOR_STATUS_SUCCEEDED;
}
static plib_behavior_status_t one_off_2(void *const context, const float dt)
{
    (void)dt;
    ((test_enemy_t *)context)->one_off_counts[2] += 1;
    return PLIB_BEHAVIOR_STATUS_SUCCEEDED;
}

/* --- shared combat tree --------------------------------------------------- */

typedef struct combat_tree_s
{
    plib_behavior_tree_t tree;
    int root;
    int flee_impulse;
    int flee_on_damage;
    int grenade;
    int attack;
    int flee;
    int idle;
} combat_tree_t;

/**
 * @brief Builds the shared combat tree.
 *
 * @verbatim
 * root (priority)
 *   flee_impulse   -> flee, while a grenade is nearby
 *   flee_on_damage -> flee, stimulus: damaged
 *   grenade        cooldown 1 s, combat only
 *   attack         needs a target, combat only
 *   flee           (home position, never relevant on its own)
 *   idle
 * @endverbatim
 */
static void build_combat_tree(combat_tree_t *const combat)
{
    plib_behavior_tree_t *const tree = &combat->tree;
    plib_behavior_tree_init(tree);

    const plib_behavior_node_config_t root_config =
    {
        .name = "root"
    }
    ;
    combat->root = plib_behavior_add_decider(tree, PLIB_BEHAVIOR_NODE_PRIORITY, &root_config);

    const plib_behavior_node_config_t flee_config =
    {
        .name = "flee",
                                                    .update = flee_update,
                                                    .relevance = is_grenade_nearby
                                                    }
                                                    ;
    combat->flee = plib_behavior_add_action(tree, &flee_config);

    const plib_behavior_node_config_t impulse_config =
    {
        .name = "flee_impulse",
                                                       .relevance = is_grenade_nearby
                                                       }
                                                       ;
    combat->flee_impulse = plib_behavior_add_impulse(tree, combat->flee, &impulse_config);

    /* Stimulus version: its own flee action without the grenade check. */
    const plib_behavior_node_config_t damaged_config =
    {
        .name = "flee_on_damage",
                                                       .update = flee_update,
                                                       .stimulus_mask = 1u
                                                                        << TEST_STIMULUS_DAMAGED
                                                                        }
                                                                        ;
    combat->flee_on_damage = plib_behavior_add_action(tree, &damaged_config);

    const plib_behavior_node_config_t grenade_config =
    {
        .name = "grenade",
                                                       .update = grenade_update,
                                                       .relevance = has_target,
                                                       .tag_mask = TEST_TAG_COMBAT,
                                                       .cooldown_seconds = TEST_GRENADE_COOLDOWN
                                                       }
                                                       ;
    combat->grenade = plib_behavior_add_action(tree, &grenade_config);

    const plib_behavior_node_config_t attack_config =
    {
        .name = "attack",
                                                      .update = attack_update,
                                                      .relevance = has_target,
                                                      .tag_mask = TEST_TAG_COMBAT
                                                      }
                                                      ;
    combat->attack = plib_behavior_add_action(tree, &attack_config);

    const plib_behavior_node_config_t idle_config =
    {
        .name = "idle",
                                                    .update = idle_update,
                                                    .exit = idle_exit
                                                    }
                                                    ;
    combat->idle = plib_behavior_add_action(tree, &idle_config);

    plib_behavior_add_child(tree, combat->root, combat->flee_impulse);
    plib_behavior_add_child(tree, combat->root, combat->flee_on_damage);
    plib_behavior_add_child(tree, combat->root, combat->grenade);
    plib_behavior_add_child(tree, combat->root, combat->attack);
    plib_behavior_add_child(tree, combat->root, combat->flee);
    plib_behavior_add_child(tree, combat->root, combat->idle);
    plib_behavior_set_root(tree, combat->root);
}

/* --- tests ---------------------------------------------------------------- */

static void test_priority_tags_and_cooldown(void)
{
    static combat_tree_t combat;
    static plib_behavior_actor_t actor;
    test_enemy_t enemy =
    {
        0
    }
    ;
    build_combat_tree(&combat);
    plib_behavior_actor_init(&actor, &combat.tree, NULL, &enemy);
    plib_behavior_actor_set_tags(&actor, TEST_TAG_IDLE);

    plib_behavior_actor_tick(&actor, TEST_DELTA_SECONDS);
    CHECK(plib_behavior_actor_is_node_active(&actor, combat.idle));

    /* A target alone is not enough: grenade/attack are combat only. */
    enemy.has_target = true;
    plib_behavior_actor_tick(&actor, TEST_DELTA_SECONDS);
    CHECK(plib_behavior_actor_is_node_active(&actor, combat.idle));

    /* In combat the grenade (higher priority) interrupts idle and finishes
     * at once; attack takes over while the grenade cools down. */
    plib_behavior_actor_set_tags(&actor, TEST_TAG_COMBAT);
    plib_behavior_actor_tick(&actor, TEST_DELTA_SECONDS);
    CHECK(enemy.grenade_throws == 1);
    CHECK(enemy.idle_interrupted_count == 1);
    plib_behavior_actor_tick(&actor, TEST_DELTA_SECONDS);
    CHECK(plib_behavior_actor_is_node_active(&actor, combat.attack));

    /* Before the cooldown has elapsed, no second grenade. */
    for (int tick = 0; tick < 5; ++tick)
    {
        plib_behavior_actor_tick(&actor, TEST_DELTA_SECONDS);
    }
    CHECK(enemy.grenade_throws == 1);

    /* After it, the grenade interrupts attack again. */
    for (int tick = 0; tick < 6; ++tick)
    {
        plib_behavior_actor_tick(&actor, TEST_DELTA_SECONDS);
    }
    CHECK(enemy.grenade_throws == 2);
}

static void test_stimulus_and_impulse(void)
{
    static combat_tree_t combat;
    static plib_behavior_actor_t actor;
    test_enemy_t enemy =
    {
        0
    }
    ;
    build_combat_tree(&combat);
    plib_behavior_actor_init(&actor, &combat.tree, NULL, &enemy);
    plib_behavior_actor_set_tags(&actor, TEST_TAG_COMBAT);
    enemy.has_target = true;

    plib_behavior_actor_tick(&actor, TEST_DELTA_SECONDS); /* grenade */
    plib_behavior_actor_tick(&actor, TEST_DELTA_SECONDS); /* attack  */
    CHECK(plib_behavior_actor_is_node_active(&actor, combat.attack));

    /* Getting shot inserts the stimulus behavior for its duration. */
    plib_behavior_actor_post_stimulus(&actor, TEST_STIMULUS_DAMAGED, TEST_STIMULUS_DURATION);
    plib_behavior_actor_tick(&actor, TEST_DELTA_SECONDS);
    CHECK(plib_behavior_actor_is_node_active(&actor, combat.flee_on_damage));
    for (int tick = 0; tick < 3; ++tick)
    {
        plib_behavior_actor_tick(&actor, TEST_DELTA_SECONDS);
    }
    CHECK(!plib_behavior_actor_has_stimulus(&actor, TEST_STIMULUS_DAMAGED));
    CHECK(plib_behavior_actor_is_node_active(&actor, combat.attack));

    /* The impulse raises "flee" above everything while a grenade is near.
     * The flee node runs in the impulse's place, not at its home slot. */
    enemy.is_grenade_nearby = true;
    plib_behavior_actor_tick(&actor, TEST_DELTA_SECONDS);
    CHECK(plib_behavior_actor_is_node_active(&actor, combat.flee_impulse));
    CHECK(plib_behavior_actor_is_node_active(&actor, combat.flee));
    CHECK(!plib_behavior_actor_is_node_active(&actor, combat.attack));

    int path[TEST_PATH_CAPACITY];
    const int path_length = plib_behavior_actor_get_active_path(&actor, path, TEST_PATH_CAPACITY);
    CHECK(path_length == 3);
    CHECK(path_length == 3 && path[0] == combat.root && path[1] == combat.flee_impulse &&
          path[2] == combat.flee);

    enemy.is_grenade_nearby = false;
    plib_behavior_actor_tick(&actor, TEST_DELTA_SECONDS);
    CHECK(!plib_behavior_actor_is_node_active(&actor, combat.flee));
}

static void test_styles(void)
{
    static combat_tree_t combat;
    static plib_behavior_actor_t coward;
    static plib_behavior_actor_t brave;
    static plib_behavior_style_t coward_style;
    static plib_behavior_style_t brave_style;
    test_enemy_t coward_enemy =
    {
        0
    }
    ;
    test_enemy_t brave_enemy =
    {
        0
    }
    ;
    build_combat_tree(&combat);

    /* "coward" never fights; "brave" inherits coward but re-enables attack
     * (grenades stay disabled through inheritance). */
    plib_behavior_style_init(&coward_style, NULL);
    plib_behavior_style_set(&coward_style, combat.attack, PLIB_BEHAVIOR_STYLE_DISABLE);
    plib_behavior_style_set(&coward_style, combat.grenade, PLIB_BEHAVIOR_STYLE_DISABLE);
    plib_behavior_style_init(&brave_style, &coward_style);
    plib_behavior_style_set(&brave_style, combat.attack, PLIB_BEHAVIOR_STYLE_ENABLE);

    plib_behavior_actor_init(&coward, &combat.tree, &coward_style, &coward_enemy);
    plib_behavior_actor_init(&brave, &combat.tree, &brave_style, &brave_enemy);
    plib_behavior_actor_set_tags(&coward, TEST_TAG_COMBAT);
    plib_behavior_actor_set_tags(&brave, TEST_TAG_COMBAT);
    coward_enemy.has_target = true;
    brave_enemy.has_target = true;

    plib_behavior_actor_tick(&coward, TEST_DELTA_SECONDS);
    plib_behavior_actor_tick(&brave, TEST_DELTA_SECONDS);
    CHECK(plib_behavior_actor_is_node_active(&coward, combat.idle));
    CHECK(plib_behavior_actor_is_node_active(&brave, combat.attack));
    CHECK(brave_enemy.grenade_throws == 0);
}

static void test_sequence_and_timeout(void)
{
    static plib_behavior_tree_t tree;
    static plib_behavior_actor_t actor;
    test_enemy_t enemy =
    {
        0
    }
    ;
    plib_behavior_tree_init(&tree);

    /* patrol (sequence): walk (2 ticks), look, taunt, then repeat. */
    const plib_behavior_node_config_t patrol_config =
    {
        .name = "patrol"
    }
    ;
    const int patrol =
        plib_behavior_add_decider(&tree, PLIB_BEHAVIOR_NODE_SEQUENCE_LOOP, &patrol_config);
    const plib_behavior_node_config_t walk_config =
    {
        .name = "walk", .update = walk_update
    }
    ;
    const plib_behavior_node_config_t look_config =
    {
        .name = "look", .update = look_update
    }
    ;
    const plib_behavior_node_config_t taunt_config =
    {
        .name = "taunt", .update = taunt_update
    }
    ;
    plib_behavior_add_child(&tree, patrol, plib_behavior_add_action(&tree, &walk_config));
    plib_behavior_add_child(&tree, patrol, plib_behavior_add_action(&tree, &look_config));
    plib_behavior_add_child(&tree, patrol, plib_behavior_add_action(&tree, &taunt_config));
    plib_behavior_set_root(&tree, patrol);
    plib_behavior_actor_init(&actor, &tree, NULL, &enemy);

    for (int tick = 0; tick < 5; ++tick)
    {
        plib_behavior_actor_tick(&actor, TEST_DELTA_SECONDS);
    }
    /* walk, walk, look, taunt, then walk again (walk_ticks keeps counting
     * so the second walk finishes in one tick). */
    CHECK(strcmp(enemy.order, "wwltw") == 0);

    /* A plain sequence fails as soon as one child fails. */
    static plib_behavior_tree_t failing_tree;
    static plib_behavior_actor_t failing_actor;
    plib_behavior_tree_init(&failing_tree);
    const plib_behavior_node_config_t sequence_config =
    {
        .name = "sequence"
    }
    ;
    const int sequence =
        plib_behavior_add_decider(&failing_tree, PLIB_BEHAVIOR_NODE_SEQUENCE, &sequence_config);
    const plib_behavior_node_config_t fail_config =
    {
        .name = "fail", .update = fail_update
    }
    ;
    plib_behavior_add_child(&failing_tree, sequence,
                          plib_behavior_add_action(&failing_tree, &fail_config));
    plib_behavior_set_root(&failing_tree, sequence);
    plib_behavior_actor_init(&failing_actor, &failing_tree, NULL, &enemy);
    CHECK(plib_behavior_actor_tick(&failing_actor, TEST_DELTA_SECONDS) == PLIB_BEHAVIOR_STATUS_FAILED);

    /* max_run_seconds ends a behavior that would otherwise run forever. */
    static plib_behavior_tree_t timeout_tree;
    static plib_behavior_actor_t timeout_actor;
    plib_behavior_tree_init(&timeout_tree);
    const plib_behavior_node_config_t search_config =
    {
        .name = "search",
                                                      .update = idle_update,
                                                      .max_run_seconds = TEST_TIMEOUT_SECONDS
                                                      }
                                                      ;
    const int search = plib_behavior_add_action(&timeout_tree, &search_config);
    plib_behavior_set_root(&timeout_tree, search);
    plib_behavior_actor_init(&timeout_actor, &timeout_tree, NULL, &enemy);
    plib_behavior_status_t status = PLIB_BEHAVIOR_STATUS_RUNNING;
    int ticks = 0;
    while (status == PLIB_BEHAVIOR_STATUS_RUNNING && ticks < 10)
    {
        status = plib_behavior_actor_tick(&timeout_actor, TEST_DELTA_SECONDS);
        ticks += 1;
    }
    CHECK(status == PLIB_BEHAVIOR_STATUS_SUCCEEDED);
    CHECK(ticks >= 3 && ticks <= 4); /* 0.3 s at 0.1 s per tick (+rounding) */
}

static void test_one_off_random(void)
{
    static plib_behavior_tree_t tree;
    static plib_behavior_actor_t actor;
    test_enemy_t enemy =
    {
        0
    }
    ;
    plib_behavior_tree_init(&tree);

    const plib_behavior_node_config_t quip_config =
    {
        .name = "quip"
    }
    ;
    const int quip = plib_behavior_add_decider(&tree, PLIB_BEHAVIOR_NODE_ONE_OFF_RANDOM, &quip_config);
    const plib_behavior_update_fn updates[TEST_ONE_OFF_CHILD_COUNT] =
    {
        one_off_0, one_off_1,
                                                                      one_off_2
                                                                      }
                                                                      ;
    for (int index = 0; index < TEST_ONE_OFF_CHILD_COUNT; ++index)
    {
        const plib_behavior_node_config_t config =
        {
            .name = "line", .update = updates[index]
        }
        ;
        plib_behavior_add_child(&tree, quip, plib_behavior_add_action(&tree, &config));
    }
    plib_behavior_set_root(&tree, quip);
    plib_behavior_actor_init(&actor, &tree, NULL, &enemy);

    /* Every line once before any repeats, twice over. */
    for (int round = 1; round <= 2; ++round)
    {
        for (int tick = 0; tick < TEST_ONE_OFF_CHILD_COUNT; ++tick)
        {
            plib_behavior_actor_tick(&actor, TEST_DELTA_SECONDS);
        }
        for (int index = 0; index < TEST_ONE_OFF_CHILD_COUNT; ++index)
        {
            CHECK(enemy.one_off_counts[index] == round);
        }
    }
}

static void test_non_interruptible(void)
{
    static plib_behavior_tree_t tree;
    static plib_behavior_actor_t actor;
    test_enemy_t enemy =
    {
        0
    }
    ;
    plib_behavior_tree_init(&tree);

    const plib_behavior_node_config_t root_config =
    {
        .name = "root"
    }
    ;
    const int root = plib_behavior_add_decider(&tree, PLIB_BEHAVIOR_NODE_PRIORITY, &root_config);
    const plib_behavior_node_config_t attack_config =
    {
        .name = "attack",
                                                      .update = attack_update,
                                                      .relevance = has_target
                                                      }
                                                      ;
    const int attack = plib_behavior_add_action(&tree, &attack_config);
    const plib_behavior_node_config_t reload_config =
    {
        .name = "reload",
                                                      .update = idle_update,
                                                      .flags = PLIB_BEHAVIOR_FLAG_NON_INTERRUPTIBLE,
                                                      .max_run_seconds = TEST_TIMEOUT_SECONDS
                                                      }
                                                      ;
    const int reload = plib_behavior_add_action(&tree, &reload_config);
    plib_behavior_add_child(&tree, root, attack);
    plib_behavior_add_child(&tree, root, reload);
    plib_behavior_set_root(&tree, root);
    plib_behavior_actor_init(&actor, &tree, NULL, &enemy);

    plib_behavior_actor_tick(&actor, TEST_DELTA_SECONDS);
    CHECK(plib_behavior_actor_is_node_active(&actor, reload));

    /* Attack becomes relevant, but the reload must finish first. */
    enemy.has_target = true;
    plib_behavior_actor_tick(&actor, TEST_DELTA_SECONDS);
    CHECK(plib_behavior_actor_is_node_active(&actor, reload));
    CHECK(enemy.attack_ticks == 0);
    for (int tick = 0; tick < 3; ++tick)
    {
        plib_behavior_actor_tick(&actor, TEST_DELTA_SECONDS);
    }
    CHECK(plib_behavior_actor_is_node_active(&actor, attack));
}

static void test_builder_validation(void)
{
    static plib_behavior_tree_t tree;
    plib_behavior_tree_init(&tree);
    const plib_behavior_node_config_t empty_config =
    {
        .name = "empty"
    }
    ;
    const plib_behavior_node_config_t action_config =
    {
        .name = "action", .update = idle_update
    }
    ;

    CHECK(plib_behavior_add_action(&tree, &empty_config) == PLIB_BEHAVIOR_INVALID_NODE);
    CHECK(plib_behavior_add_decider(&tree, PLIB_BEHAVIOR_NODE_ACTION, &empty_config) ==
          PLIB_BEHAVIOR_INVALID_NODE);
    const int action = plib_behavior_add_action(&tree, &action_config);
    const int other = plib_behavior_add_action(&tree, &action_config);
    CHECK(!plib_behavior_add_child(&tree, action, other)); /* not a decider */
    CHECK(plib_behavior_add_impulse(&tree, PLIB_BEHAVIOR_MAX_NODES, NULL) == PLIB_BEHAVIOR_INVALID_NODE);
}

int main(void)
{
    test_priority_tags_and_cooldown();
    test_stimulus_and_impulse();
    test_styles();
    test_sequence_and_timeout();
    test_one_off_random();
    test_non_interruptible();
    test_builder_validation();

    printf("%d/%d checks passed\n", checks_run - checks_failed, checks_run);
    return (checks_failed == 0) ? 0 : 1;
}
