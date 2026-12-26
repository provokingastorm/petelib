/**
 * @file star_catcher_test.c
 * @brief `star_catcher --self-test`: the game plays itself without a window.
 *
 * It goes through every screen with the pad, as a player would, and the exit
 * code is the number of things that went wrong.
 */

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "star_catcher.h"

#define MIX_FRAMES (PLIB_AUDIO_SAMPLE_RATE / 60)
#define PLAY_FRAMES (20 * 60)
#define LONGEST_TEST (5 * 60 * 60) /**< frames */

static void expect(game_t *const game, const bool is_right, const char *const what)
{
    char message[128];

    if (!is_right)
    {
        game->test.failures += 1;

        snprintf(message, sizeof(message), "self test, step %d: %s", (int)game->test.step, what);
        game->core->log(PLIB_LOG_ERROR, PLIB_GAME_PLUGIN_NAME, message);
    }
}

static void press(const game_t *const game, const uint32_t buttons)
{
    const plib_input_sample_t sample = { .struct_size = sizeof(sample), .down = buttons };

    game->input->pad_apply(game->pad, &sample);
}

/** @brief The buttons that bring the basket under the lowest star and away from rocks. */
static uint32_t steer(const game_t *const game)
{
    const item_t *target = NULL;
    float goal = game->round.basket_x;

    for (int32_t index = 0; index < MAX_ITEMS; ++index)
    {
        const item_t *const item = &game->round.items[index];

        if ((item->kind == ITEM_STAR || item->kind == ITEM_HEART) && item->y < BASKET_Y && (target == NULL || item->y > target->y))
        {
            target = item;
        }
    }

    goal = (target != NULL) ? target->x : goal;

    if (fabsf(goal - game->round.basket_x) < 6.0f)
    {
        return 0;
    }

    return (goal < game->round.basket_x) ? 1u << BUTTON_LEFT : 1u << BUTTON_RIGHT;
}

static void next_step(game_t *const game)
{
    game->test.step += 1;
    game->test.frame = 0;
}

/** @brief What the save file says, through the public interface. */
static progress_t read_save(const game_t *const game)
{
    plib_save_data_t save = { .struct_size = sizeof(save) };
    progress_t progress = { 0, 0 };

    game->jobs->wait_for_owner(game->pool, PLIB_SAVE_API_NAME);

    if (game->save_api->read(game->core, game->save_path, SAVE_KIND, &save) == PLIB_OK && save.size == sizeof(progress))
    {
        memcpy(&progress, save.data, sizeof(progress));
    }

    game->save_api->release(game->core, &save);
    return progress;
}

void run_self_test(game_t *const game)
{
    static const uint32_t menu_path[] = { BUTTON_DOWN, BUTTON_CONFIRM, BUTTON_MENU_LEFT, BUTTON_DOWN, BUTTON_DOWN, BUTTON_DOWN, BUTTON_CONFIRM }; /* pause menu, settings, volume down, a key */
    float samples[MIX_FRAMES * 2];
    self_test_t *const test = &game->test;
    uint32_t buttons = 0;

    game->audio->mix(game->mixer, samples, MIX_FRAMES);

    for (int32_t index = 0; index < MIX_FRAMES * 2; ++index)
    {
        test->loudest = fmaxf(test->loudest, fabsf(samples[index]));
    }

    switch (test->step)
    {
        case 0: /* the title */
            if (test->frame == 0)
            {
                game->save_api->remove(game->save_path);
                expect(game, game->assets_api->wait(game->assets, game->sprites) == PLIB_ASSET_READY, "the sprites did not load");
                expect(game, game->screen == SCREEN_TITLE, "no title screen");
            }

            buttons = (test->frame == 30) ? 1u << BUTTON_CONFIRM : 0;

            if (test->frame == 31)
            {
                expect(game, game->screen == SCREEN_PLAYING && game->round.lives == START_LIVES, "the game did not start");
                expect(game, test->loudest > 0.02f && test->loudest <= 1.0f, "no music, or too loud");
                next_step(game);
            }

            break;

        case 1: /* play well */
            buttons = steer(game);

            if (test->frame == PLAY_FRAMES || game->screen != SCREEN_PLAYING)
            {
                test->score_seen = game->round.score;

                expect(game, game->screen == SCREEN_PLAYING, "lost although every star was within reach");
                expect(game, game->round.score >= 5, "too few stars were caught");
                expect(game, test->thefts > 0, "the magpie took no star");

                buttons = 1u << BUTTON_BACK;
                next_step(game);
            }

            break;

        case 2: /* pause, settings, back */
            if (test->frame == 1)
            {
                expect(game, game->screen == SCREEN_PAUSED, "Back did not pause");
            }

            if (test->frame % 2 == 0 && test->frame > 1 && test->frame / 2 <= (int32_t)(sizeof(menu_path) / sizeof(menu_path[0])))
            {
                buttons = 1u << menu_path[test->frame / 2 - 1];
            }

            if (test->frame == 20)
            {
                expect(game, game->screen == SCREEN_SETTINGS && game->is_rebinding, "the settings did not ask for a key");
                expect(game, fabs(game->settings_api->get_number(game->settings, "audio.master") - 0.7) < 0.001, "the volume did not change");
                expect(game, fabsf(game->audio->get_group_volume(game->mixer, GROUP_MASTER) - 0.7f) < 0.001f, "the mixer did not follow");

                /* Without a window nobody can press a key: put one in, as the menu does. */
                game->is_rebinding = false;
                game->settings_api->set_text(game->settings, "input.left", "key:74");
                game->settings_api->set_text(game->settings, "game.language", "de-AT");
                buttons = 1u << BUTTON_BACK;
            }

            if (test->frame == 21)
            {
                plib_input_binding_t binding;
                char keys[128];

                game->input->pad_get_binding(game->pad, BUTTON_LEFT, &binding);
                expect(game, binding.keys[0] == 74 && binding.keys[1] == 0, "the new key was not used");
                expect(game, strcmp(game->text_api->get(game->texts, "title.play"), "Spielen") == 0, "the texts are not in German");
                game->input->pad_get_binding(game->pad, BUTTON_RIGHT, &binding);
                get_keys_text(game, &binding, keys, sizeof(keys));
                expect(game, strcmp(keys, "Rechts oder D oder Pad rechts") == 0, "the keys are not in German");
                expect(game, game->text_api->get_missing(game->texts, "de", 0) == NULL, "a German text is missing");
                expect(game, game->screen == SCREEN_PAUSED && game->round.score == test->score_seen, "the pause did not hold the game");

                buttons = 0;
            }

            if (test->frame == 22)
            {
                game->jobs->wait_for_owner(game->pool, PLIB_SETTINGS_API_NAME);
                game->settings_api->reset(game->settings, NULL);
                expect(game, game->settings_api->load(game->settings, game->settings_path) == PLIB_OK, "the settings were not saved");
                expect(game, fabs(game->settings_api->get_number(game->settings, "audio.master") - 0.7) < 0.001, "the saved volume is wrong");

                buttons = 1u << BUTTON_BACK;
                next_step(game);
            }

            break;

        case 3: /* stand in the corner until it is over */
            buttons = 1u << BUTTON_LEFT;

            if (game->screen == SCREEN_GAME_OVER)
            {
                const progress_t progress = read_save(game);

                expect(game, game->is_best && progress.best_score == (uint32_t)game->round.score && progress.games_played == 1, "the best score was not saved");

                buttons = 0;
                test->round_seen = game->round;
                next_step(game);
            }

            break;

        case 4: /* watch the round again: the last item of this screen */
            buttons = (test->frame == 5) ? 1u << BUTTON_DOWN : ((test->frame == 7) ? 1u << BUTTON_CONFIRM : 0);

            if (test->frame == 8)
            {
                expect(game, game->screen == SCREEN_PLAYING && game->is_watching, "the recorded round did not start");
            }

            if (test->frame > 8 && game->screen == SCREEN_GAME_OVER)
            {
                expect(game, !game->has_gone_astray, "the replay differs from the round");
                expect(game, game->round.score == test->round_seen.score && game->round.random == test->round_seen.random, "the replay ended in another way");
                expect(game, fabsf(game->round.played_seconds - test->round_seen.played_seconds) < 0.001f, "the replay took another time");
                expect(game, read_save(game).games_played == 1, "the replay counted as a game");
                next_step(game);
            }

            break;

        case 5: /* leave through the menus */
            buttons = (test->frame == 5) ? 1u << BUTTON_CONFIRM : ((test->frame == 7) ? 1u << BUTTON_UP : ((test->frame == 9) ? 1u << BUTTON_CONFIRM : 0));

            if (test->frame == 7)
            {
                expect(game, game->screen == SCREEN_TITLE, "the game over screen did not close");
            }

            break;

        default:
            break;
    }

    test->frame += 1;

    if (test->frame > LONGEST_TEST)
    {
        expect(game, false, "stuck");
        game->wants_quit = true;
    }

    press(game, buttons);
}
