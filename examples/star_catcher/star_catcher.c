/**
 * @file star_catcher.c
 * @brief The example game (see star_catcher.h).
 */

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "raylib.h"
#include "star_catcher.h"

#define SAMPLE_RATE 44100
#define SOUND_SAMPLES (SAMPLE_RATE / 2)
#define NOTE_SECONDS 0.2f
#define NOTE_COUNT 32
#define NOTE_SAMPLES 8820 /**< NOTE_SECONDS at SAMPLE_RATE */
#define MUSIC_SAMPLES (NOTE_COUNT * NOTE_SAMPLES)
#define BASKET_SPEED 260.0f
#define CATCH_DISTANCE 20.0f
#define SPRITE_SCALE 2.0f
#define ASSET_SECONDS 0.002f /**< per frame, for finishing assets */
#define LONGEST_STEP 0.05f
#define VOLUME_STEP 0.1

static const char *const volume_settings[] = { "audio.master", "audio.music", "audio.effects" }; /* by audio_group_t */
static const char *const key_settings[] = { "input.left", "input.right" };                      /* by button_t */

static const plib_input_binding_t default_bindings[BUTTON_COUNT] = {
    [BUTTON_LEFT] = { .keys = { KEY_LEFT, KEY_A }, .pad_buttons = { GAMEPAD_BUTTON_LEFT_FACE_LEFT } },
    [BUTTON_RIGHT] = { .keys = { KEY_RIGHT, KEY_D }, .pad_buttons = { GAMEPAD_BUTTON_LEFT_FACE_RIGHT } },
    [BUTTON_MENU_LEFT] = { .keys = { KEY_LEFT }, .pad_buttons = { GAMEPAD_BUTTON_LEFT_FACE_LEFT } },
    [BUTTON_MENU_RIGHT] = { .keys = { KEY_RIGHT }, .pad_buttons = { GAMEPAD_BUTTON_LEFT_FACE_RIGHT } },
    [BUTTON_UP] = { .keys = { KEY_UP }, .pad_buttons = { GAMEPAD_BUTTON_LEFT_FACE_UP } },
    [BUTTON_DOWN] = { .keys = { KEY_DOWN }, .pad_buttons = { GAMEPAD_BUTTON_LEFT_FACE_DOWN } },
    [BUTTON_CONFIRM] = { .keys = { KEY_ENTER, KEY_SPACE }, .pad_buttons = { GAMEPAD_BUTTON_RIGHT_FACE_DOWN } },
    [BUTTON_BACK] = { .keys = { KEY_ESCAPE }, .pad_buttons = { GAMEPAD_BUTTON_MIDDLE_RIGHT, GAMEPAD_BUTTON_RIGHT_FACE_RIGHT } },
};

/* ========================================================================== */
/* Sound                                                                      */
/* ========================================================================== */

static plib_result_t make_sound(game_t *const game, const sound_t sound, float *const mix, const int32_t sample_count, int16_t *const samples)
{
    const plib_audio_samples_t data = { .struct_size = sizeof(data), .samples = samples, .frame_count = sample_count, .channel_count = 1, .sample_rate = SAMPLE_RATE };

    game->synth->convert_to_16_bit(mix, sample_count, samples);
    return game->audio->sound_create(game->mixer, &data, &game->sounds[sound]);
}

/** @brief Four chords, each a bass note and an arpeggio. */
static void render_music(const game_t *const game, float *const mix, uint32_t *const noise)
{
    static const float roots[4] = { 130.81f, 98.00f, 110.00f, 87.31f }; /* C, G, A minor, F */
    static const float thirds[4] = { 1.26f, 1.26f, 1.189f, 1.26f };

    for (int32_t note = 0; note < NOTE_COUNT; ++note)
    {
        const int32_t chord = note / 8;
        const float steps[4] = { 2.0f, 2.0f * thirds[chord], 3.0f, 4.0f };
        const plib_synth_voice_t melody = { .oscillator = PLIB_SYNTH_OSCILLATOR_TRIANGLE, .frequency_start = roots[chord] * steps[(note * 3) % 4], .duration = NOTE_SECONDS * 2.0f, .attack = 0.01f, .volume = 0.22f };
        const plib_synth_voice_t bass = { .oscillator = PLIB_SYNTH_OSCILLATOR_SINE, .frequency_start = roots[chord], .duration = NOTE_SECONDS * 4.0f, .attack = 0.02f, .volume = 0.35f };
        plib_synth_render_t render = { .struct_size = sizeof(render), .voice = &melody, .sample_rate = SAMPLE_RATE, .start_sample = note * NOTE_SAMPLES, .is_looping = true, .noise = noise };

        game->synth->render_voice(mix, MUSIC_SAMPLES, &render);

        if (note % 4 == 0)
        {
            render.voice = &bass;
            game->synth->render_voice(mix, MUSIC_SAMPLES, &render);
        }
    }
}

static plib_result_t create_sounds(game_t *const game)
{
    static const plib_synth_voice_t voices[SOUND_MUSIC] = {
        [SOUND_CATCH] = { .oscillator = PLIB_SYNTH_OSCILLATOR_SQUARE, .frequency_start = 660.0f, .duration = 0.18f, .volume = 0.3f, .arp_step_seconds = 0.05f, .arp_count = 2, .arp_ratios = { 1.0f, 1.5f } },
        [SOUND_HURT] = { .oscillator = PLIB_SYNTH_OSCILLATOR_SAW, .frequency_start = 220.0f, .frequency_end = 55.0f, .duration = 0.4f, .volume = 0.4f, .lowpass = 0.3f },
        [SOUND_HEART] = { .oscillator = PLIB_SYNTH_OSCILLATOR_TRIANGLE, .frequency_start = 523.0f, .duration = 0.45f, .volume = 0.5f, .arp_step_seconds = 0.08f, .arp_count = 4, .arp_ratios = { 1.0f, 1.26f, 1.5f, 2.0f } },
        [SOUND_MENU] = { .oscillator = PLIB_SYNTH_OSCILLATOR_SINE, .frequency_start = 880.0f, .duration = 0.06f, .volume = 0.3f },
    };
    const size_t mix_size = MUSIC_SAMPLES * sizeof(float);
    float *const mix = (float *)game->core->allocate(mix_size, 0, PLIB_GAME_PLUGIN_NAME);
    int16_t *const samples = (int16_t *)game->core->allocate(MUSIC_SAMPLES * sizeof(int16_t), 0, PLIB_GAME_PLUGIN_NAME);
    plib_result_t result = (mix != NULL && samples != NULL) ? PLIB_OK : PLIB_ERROR_OUT_OF_MEMORY;
    uint32_t noise = 1;

    for (int32_t sound = 0; sound < SOUND_COUNT && result == PLIB_OK; ++sound)
    {
        memset(mix, 0, mix_size);

        if (sound == SOUND_MUSIC)
        {
            render_music(game, mix, &noise);

            result = make_sound(game, (sound_t)sound, mix, MUSIC_SAMPLES, samples);
        }
        else
        {
            const plib_synth_render_t render = { .struct_size = sizeof(render), .voice = &voices[sound], .sample_rate = SAMPLE_RATE, .noise = &noise };

            game->synth->render_voice(mix, SOUND_SAMPLES, &render);

            result = make_sound(game, (sound_t)sound, mix, SOUND_SAMPLES, samples);
        }
    }

    game->core->release(samples);
    game->core->release(mix);
    return result;
}

static void play_effect(const game_t *const game, const sound_t sound, const float pitch)
{
    const float pan = (sound == SOUND_MENU) ? 0.0f : (game->basket_x / GAME_WIDTH - 0.5f) * 1.2f;
    const plib_audio_play_t play = { .struct_size = sizeof(play), .sound = game->sounds[sound], .group = GROUP_EFFECTS, .pitch = pitch, .pan = pan, .max_overlap = 4 };

    game->audio->play(game->mixer, &play, NULL);
}

/* ========================================================================== */
/* Settings and saves                                                         */
/* ========================================================================== */

/** @brief Also run after a reload, so that new settings and limits work at once. */
static plib_result_t add_settings(const game_t *const game)
{
    char text[PLIB_INPUT_MAX_BINDING_TEXT];
    plib_result_t result = PLIB_OK;

    for (int32_t group = GROUP_MASTER; group <= GROUP_EFFECTS && result == PLIB_OK; ++group)
    {
        const plib_setting_config_t volume = { .struct_size = sizeof(volume), .name = volume_settings[group], .description = "volume, 0 to 1", .type = PLIB_SETTING_FLOAT, .default_number = (group == GROUP_MUSIC) ? 0.6 : 0.8, .maximum = 1.0 };

        result = game->settings_api->add(game->settings, &volume);
    }

    for (int32_t button = BUTTON_LEFT; button <= BUTTON_RIGHT && result == PLIB_OK; ++button)
    {
        const plib_setting_config_t key = { .struct_size = sizeof(key), .name = key_settings[button], .description = "keys and gamepad buttons", .type = PLIB_SETTING_TEXT, .default_text = text };

        game->input->format_binding(&default_bindings[button], text, sizeof(text));

        result = game->settings_api->add(game->settings, &key);
    }

    return result;
}

static void apply_settings(game_t *const game)
{
    char text[PLIB_INPUT_MAX_BINDING_TEXT];

    for (int32_t group = GROUP_MASTER; group <= GROUP_EFFECTS; ++group)
    {
        const float volume = (float)game->settings_api->get_number(game->settings, volume_settings[group]);

        game->audio->set_group_volume(game->mixer, group, volume, 0.05f);
    }

    for (int32_t button = BUTTON_LEFT; button <= BUTTON_RIGHT; ++button)
    {
        plib_input_binding_t binding;

        /* A player may have typed nonsense into the file. */
        if (game->settings_api->get_text(game->settings, key_settings[button], text, sizeof(text)) != PLIB_OK || game->input->parse_binding(text, &binding) != PLIB_OK)
        {
            binding = default_bindings[button];
        }

        game->input->pad_set_binding(game->pad, button, &binding);
    }

    game->settings_change = game->settings_api->get_change_count(game->settings);
}

static void load_progress(game_t *const game)
{
    plib_save_data_t save = { .struct_size = sizeof(save) };

    if (game->save_api->read(game->core, game->save_path, SAVE_KIND, &save) != PLIB_OK)
    {
        return; /* the first start, or damaged beyond repair: the log says which */
    }

    if (save.version == SAVE_VERSION && save.size == sizeof(game->progress))
    {
        memcpy(&game->progress, save.data, sizeof(game->progress));
    }

    game->save_api->release(game->core, &save);
}

static void save_progress(const game_t *const game)
{
    const plib_save_write_t save = { .struct_size = sizeof(save), .path = game->save_path, .kind = SAVE_KIND, .version = SAVE_VERSION, .data = &game->progress, .size = sizeof(game->progress) };

    game->save_api->write_in_background(game->core, &save, game->jobs, game->pool);
}

/* ========================================================================== */
/* The game itself                                                            */
/* ========================================================================== */

static float get_random(game_t *const game, const float low, const float high)
{
    return low + (high - low) * (float)(game->core->random_u32(&game->random) >> 8) / 16777216.0f;
}

static void open_screen(game_t *const game, const screen_t screen)
{
    game->screen = screen;
    game->row = 0;
    game->is_rebinding = false;
    game->audio->set_group_paused(game->mixer, GROUP_EFFECTS, false);
}

static void start_round(game_t *const game)
{
    memset(game->items, 0, sizeof(game->items));

    game->basket_x = GAME_WIDTH * 0.5f;
    game->catch_seconds = 0.0f;
    game->spawn_seconds = 0.5f;
    game->played_seconds = 0.0f;
    game->score = 0;
    game->lives = START_LIVES;
    game->is_best = false;

    open_screen(game, SCREEN_PLAYING);
}

static void end_round(game_t *const game)
{
    game->progress.games_played += 1;
    game->is_best = (uint32_t)game->score > game->progress.best_score;

    if (game->is_best)
    {
        game->progress.best_score = (uint32_t)game->score;
    }

    save_progress(game);
    open_screen(game, SCREEN_GAME_OVER);
}

static void lose_life(game_t *const game)
{
    game->lives -= 1;

    play_effect(game, SOUND_HURT, 1.0f);
}

static void spawn_item(game_t *const game)
{
    const float roll = get_random(game, 0.0f, 1.0f);

    for (int32_t index = 0; index < MAX_ITEMS; ++index)
    {
        item_t *const item = &game->items[index];

        if (item->kind == ITEM_NONE)
        {
            item->kind = (roll < 0.04f) ? ITEM_HEART : ((roll < 0.3f) ? ITEM_ROCK : ITEM_STAR);
            item->x = get_random(game, 24.0f, GAME_WIDTH - 24.0f);
            item->y = -16.0f;
            item->speed = get_random(game, 70.0f, 90.0f) + fminf(game->played_seconds, 90.0f);
            return;
        }
    }
}

static void catch_item(game_t *const game, const item_kind_t kind)
{
    game->catch_seconds = 0.12f;

    if (kind == ITEM_ROCK)
    {
        lose_life(game);
    }
    else if (kind == ITEM_HEART)
    {
        game->lives += game->lives < START_LIVES;

        play_effect(game, SOUND_HEART, 1.0f);
    }
    else
    {
        game->score += 1;

        play_effect(game, SOUND_CATCH, 1.0f + 0.05f * (float)(game->score % 10));
    }
}

static void update_items(game_t *const game, const float delta_seconds)
{
    for (int32_t index = 0; index < MAX_ITEMS; ++index)
    {
        item_t *const item = &game->items[index];

        if (item->kind == ITEM_NONE)
        {
            continue;
        }

        const float old_y = item->y;

        item->y += item->speed * delta_seconds;

        if (old_y < BASKET_Y && item->y >= BASKET_Y && fabsf(item->x - game->basket_x) < CATCH_DISTANCE)
        {
            catch_item(game, item->kind);

            item->kind = ITEM_NONE;
        }
        else if (item->y > GAME_HEIGHT + 16.0f)
        {
            if (item->kind == ITEM_STAR)
            {
                lose_life(game);
            }

            item->kind = ITEM_NONE;
        }
    }
}

/** @brief How the window shows the game: scaled to fit, in the middle. */
static Camera2D get_camera(void)
{
    const float width = (float)GetScreenWidth();
    const float height = (float)GetScreenHeight();
    const float zoom = fminf(width / GAME_WIDTH, height / GAME_HEIGHT);

    return (Camera2D){ .offset = { (width - GAME_WIDTH * zoom) * 0.5f, (height - GAME_HEIGHT * zoom) * 0.5f }, .zoom = zoom };
}

static void update_round(game_t *const game, const float delta_seconds)
{
    plib_input_pointer_t pointer = { .struct_size = sizeof(pointer) };
    float move = game->input->get_move(game->pad).x * BASKET_SPEED * delta_seconds;

    if (game->input->is_pressed(game->pad, BUTTON_BACK))
    {
        open_screen(game, SCREEN_PAUSED);
        game->audio->set_group_paused(game->mixer, GROUP_EFFECTS, true);
        return;
    }

    /* A held mouse button or a finger pulls the basket along. */
    if (game->has_window && game->input->get_pointer(&pointer) == PLIB_OK && pointer.is_held)
    {
        const float target = GetScreenToWorld2D((Vector2){ pointer.position.x, pointer.position.y }, get_camera()).x;
        const float reach = BASKET_SPEED * delta_seconds;

        move = fmaxf(-reach, fminf(reach, target - game->basket_x));
    }

    game->basket_x = fmaxf(18.0f, fminf(GAME_WIDTH - 18.0f, game->basket_x + move));
    game->catch_seconds = fmaxf(0.0f, game->catch_seconds - delta_seconds);
    game->played_seconds += delta_seconds;
    game->spawn_seconds -= delta_seconds;

    if (game->spawn_seconds <= 0.0f)
    {
        game->spawn_seconds += fmaxf(0.45f, 1.1f - game->played_seconds * 0.008f);

        spawn_item(game);
    }

    update_items(game, delta_seconds);

    if (game->lives <= 0)
    {
        end_round(game);
    }
}

/* ========================================================================== */
/* Menus                                                                      */
/* ========================================================================== */

#define SETTINGS_KEY_ROW 3 /**< after the three volumes */
#define SETTINGS_BACK_ROW 5

/** @brief Takes the next key or gamepad button for the chosen row. */
static void update_rebinding(game_t *const game)
{
    const button_t button = (button_t)(game->row - SETTINGS_KEY_ROW);
    char text[PLIB_INPUT_MAX_BINDING_TEXT];
    plib_input_binding_t found;
    plib_input_binding_t binding;

    if (!game->has_window || game->input->detect_binding(0, &found) != PLIB_OK)
    {
        return;
    }

    game->is_rebinding = false;

    if (found.keys[0] == KEY_ESCAPE)
    {
        return;
    }

    /* A new key leaves the gamepad as it was, and the other way around. */
    game->input->pad_get_binding(game->pad, button, &binding);

    if (found.keys[0] != KEY_NULL)
    {
        memcpy(binding.keys, found.keys, sizeof(binding.keys));
    }
    else
    {
        memcpy(found.keys, binding.keys, sizeof(found.keys));

        binding = found;
    }

    game->input->format_binding(&binding, text, sizeof(text));
    game->settings_api->set_text(game->settings, key_settings[button], text);
}

static void leave_settings(game_t *const game)
{
    game->settings_api->save_in_background(game->settings, game->settings_path, game->jobs, game->pool);
    open_screen(game, game->settings_from);
}

static void choose_row(game_t *const game)
{
    const bool is_settings_row = game->row == 1;

    if (game->screen == SCREEN_SETTINGS)
    {
        game->is_rebinding = game->row >= SETTINGS_KEY_ROW && game->row < SETTINGS_BACK_ROW;

        if (game->row == SETTINGS_BACK_ROW)
        {
            leave_settings(game);
        }
    }
    else if (game->screen == SCREEN_GAME_OVER)
    {
        open_screen(game, SCREEN_TITLE);
    }
    else if (is_settings_row)
    {
        game->settings_from = game->screen;

        open_screen(game, SCREEN_SETTINGS);
    }
    else if (game->screen == SCREEN_TITLE)
    {
        if (game->row == 0)
        {
            start_round(game);
        }
        else
        {
            game->wants_quit = true;
        }
    }
    else
    {
        open_screen(game, (game->row == 0) ? SCREEN_PLAYING : SCREEN_TITLE);
    }
}

static int32_t get_row_count(const screen_t screen)
{
    switch (screen)
    {
        case SCREEN_TITLE:
        case SCREEN_PAUSED:
            return 3;

        case SCREEN_SETTINGS:
            return SETTINGS_BACK_ROW + 1;

        case SCREEN_PLAYING:
        case SCREEN_GAME_OVER:
        default:
            return 1;
    }
}

static void update_menu(game_t *const game)
{
    const plib_input_api_t *const input = game->input;
    const int32_t row_count = get_row_count(game->screen);
    const int32_t step = (int32_t)input->is_pressed(game->pad, BUTTON_DOWN) - (int32_t)input->is_pressed(game->pad, BUTTON_UP);
    const int32_t change = (int32_t)input->is_pressed(game->pad, BUTTON_MENU_RIGHT) - (int32_t)input->is_pressed(game->pad, BUTTON_MENU_LEFT);

    if (game->is_rebinding)
    {
        update_rebinding(game);
        return;
    }

    if (step != 0)
    {
        game->row = (game->row + step + row_count) % row_count;

        play_effect(game, SOUND_MENU, 1.0f);
    }

    if (game->screen == SCREEN_SETTINGS && change != 0 && game->row < SETTINGS_KEY_ROW)
    {
        const char *const name = volume_settings[game->row];
        const double steps = round(game->settings_api->get_number(game->settings, name) / VOLUME_STEP);

        game->settings_api->set_number(game->settings, name, (steps + (double)change) * VOLUME_STEP);
        play_effect(game, SOUND_MENU, 1.0f);
    }

    if (input->is_pressed(game->pad, BUTTON_CONFIRM))
    {
        play_effect(game, SOUND_MENU, 1.5f);
        choose_row(game);
    }
    else if (input->is_pressed(game->pad, BUTTON_BACK))
    {
        if (game->screen == SCREEN_SETTINGS)
        {
            leave_settings(game);
        }
        else if (game->screen == SCREEN_PAUSED)
        {
            open_screen(game, SCREEN_PLAYING);
        }
    }
}

/* ========================================================================== */
/* Drawing                                                                    */
/* ========================================================================== */

static void draw_text(const game_t *const game, const char *const text, const float x, const float y, const int32_t size, const plib_ui_align_t align, const plib_color_t color)
{
    const plib_ui_text_t line = { .struct_size = sizeof(line), .text = text, .x = (int32_t)x, .y = (int32_t)y, .font_size = size, .align = align, .color = color, .shadow_offset = 1, .shadow_color = { 10, 8, 24, 255 } };

    game->ui->draw_text(&line);
}

/** @brief Draws the frame that a tag starts with, plus `offset`, around a point. */
static void draw_sprite(const game_t *const game, const char *const tag_name, const int32_t offset, const float x, const float y)
{
    const plib_aseprite_document_t *const document = game->assets_api->get_document(game->assets, game->sprites);
    plib_aseprite_tag_info_t tag = { .struct_size = sizeof(tag) };

    if (game->aseprite->get_tag(document, game->aseprite->find_tag(document, tag_name), &tag) == PLIB_OK)
    {
        const plib_sprite_draw_t draw = { .struct_size = sizeof(draw), .frame = tag.first_frame + offset, .position = { x, y }, .pivot = { 8.0f, 8.0f }, .scale = SPRITE_SCALE, .tint = { 255, 255, 255, 255 } };

        game->sprite_api->draw(game->assets_api->get_sprite(game->assets, game->sprites), &draw);
    }
}

static void draw_sky(void)
{
    DrawRectangleGradientV(0, 0, (int)GAME_WIDTH, (int)GAME_HEIGHT, (Color){ 24, 20, 54, 255 }, (Color){ 74, 52, 104, 255 });

    for (int index = 0; index < 60; ++index)
    {
        DrawPixel((index * 97) % (int)GAME_WIDTH, (index * 53) % 220, (Color){ 220, 220, 255, (unsigned char)(60 + (index * 37) % 140) });
    }

    DrawRectangle(0, 254, (int)GAME_WIDTH, 16, (Color){ 34, 60, 58, 255 });
    DrawRectangle(0, 254, (int)GAME_WIDTH, 2, (Color){ 78, 130, 98, 255 });
}

static void draw_round(const game_t *const game)
{
    char text[64];

    for (int32_t index = 0; index < MAX_ITEMS; ++index)
    {
        const item_t *const item = &game->items[index];

        if (item->kind == ITEM_STAR)
        {
            const int32_t first_frame = game->star.from;

            draw_sprite(game, "star", game->star.frame - first_frame, item->x, item->y);
        }
        else if (item->kind != ITEM_NONE)
        {
            draw_sprite(game, (item->kind == ITEM_ROCK) ? "rock" : "heart", 0, item->x, item->y);
        }
    }

    draw_sprite(game, (game->catch_seconds > 0.0f) ? "catch" : "basket", 0, game->basket_x, BASKET_Y + 4.0f);

    snprintf(text, sizeof(text), "%d", (int)game->score);
    draw_text(game, text, 12.0f, 10.0f, 20, PLIB_UI_ALIGN_LEFT, (plib_color_t){ 255, 230, 140, 255 });

    for (int32_t life = 0; life < game->lives; ++life)
    {
        draw_sprite(game, "heart", 0, GAME_WIDTH - 24.0f - 36.0f * (float)life, 22.0f);
    }
}

static void get_row_text(const game_t *const game, const int32_t row, char *const out_text, const size_t capacity)
{
    static const char *const title_rows[] = { "Play", "Settings", "Quit" };
    static const char *const pause_rows[] = { "Continue", "Settings", "Give up" };
    static const char *const labels[] = { "Volume", "Music", "Effects", "Move left", "Move right", "Back" };
    char keys[96] = "";
    plib_input_binding_t binding;

    if (game->screen == SCREEN_TITLE || game->screen == SCREEN_PAUSED)
    {
        snprintf(out_text, capacity, "%s", (game->screen == SCREEN_TITLE) ? title_rows[row] : pause_rows[row]);
    }
    else if (game->screen == SCREEN_GAME_OVER)
    {
        snprintf(out_text, capacity, "OK");
    }
    else if (row < SETTINGS_KEY_ROW)
    {
        snprintf(out_text, capacity, "%s: %d%%", labels[row], (int)round(game->settings_api->get_number(game->settings, volume_settings[row]) * 100.0));
    }
    else if (row == SETTINGS_BACK_ROW)
    {
        snprintf(out_text, capacity, "%s", labels[row]);
    }
    else if (game->is_rebinding && row == game->row)
    {
        snprintf(out_text, capacity, "%s: press a key or button", labels[row]);
    }
    else
    {
        game->input->pad_get_binding(game->pad, row - SETTINGS_KEY_ROW, &binding);
        game->input->describe_binding(&binding, keys, sizeof(keys));
        snprintf(out_text, capacity, "%s: %s", labels[row], keys);
    }
}

static void draw_menu(const game_t *const game)
{
    static const char *const headings[] = { "STAR CATCHER", "", "PAUSED", "SETTINGS", "GAME OVER" }; /* by screen_t */
    const float middle = GAME_WIDTH * 0.5f;
    const float top = (game->screen == SCREEN_SETTINGS) ? 90.0f : 140.0f;
    char text[128];

    DrawRectangle(0, 0, (int)GAME_WIDTH, (int)GAME_HEIGHT, (Color){ 10, 8, 24, 130 });
    draw_text(game, headings[game->screen], middle, 40.0f, 40, PLIB_UI_ALIGN_CENTER, (plib_color_t){ 255, 230, 140, 255 });

    if (game->screen == SCREEN_TITLE)
    {
        snprintf(text, sizeof(text), "Best: %u", (unsigned int)game->progress.best_score);
        draw_text(game, text, middle, 92.0f, 20, PLIB_UI_ALIGN_CENTER, (plib_color_t){ 200, 200, 230, 255 });
    }
    else if (game->screen == SCREEN_GAME_OVER)
    {
        snprintf(text, sizeof(text), game->is_best ? "%d stars - your best yet!" : "%d stars", (int)game->score);
        draw_text(game, text, middle, 92.0f, 20, PLIB_UI_ALIGN_CENTER, (plib_color_t){ 200, 200, 230, 255 });
    }

    for (int32_t row = 0; row < get_row_count(game->screen); ++row)
    {
        const bool is_chosen = row == game->row;

        get_row_text(game, row, text, sizeof(text));
        draw_text(game, text, middle, top + 26.0f * (float)row, 20, PLIB_UI_ALIGN_CENTER, is_chosen ? (plib_color_t){ 255, 255, 255, 255 } : (plib_color_t){ 140, 136, 170, 255 });
    }
}

static void draw(const game_t *const game)
{
    BeginDrawing();
    ClearBackground(BLACK);
    BeginMode2D(get_camera());
    draw_sky();

    if (game->assets_api->get_state(game->assets, game->sprites) != PLIB_ASSET_READY)
    {
        const bool has_failed = game->assets_api->get_state(game->assets, game->sprites) == PLIB_ASSET_FAILED;

        draw_text(game, has_failed ? "The pictures are missing" : "Loading", GAME_WIDTH * 0.5f, 120.0f, 20, PLIB_UI_ALIGN_CENTER, (plib_color_t){ 255, 255, 255, 255 });
    }
    else
    {
        if (game->screen != SCREEN_TITLE && !(game->screen == SCREEN_SETTINGS && game->settings_from == SCREEN_TITLE))
        {
            draw_round(game);
        }

        if (game->screen != SCREEN_PLAYING)
        {
            draw_menu(game);
        }
    }

    EndMode2D();

    if (game->is_profile_shown && game->devtools != NULL)
    {
        const plib_devtools_panel_t panel = { .struct_size = sizeof(panel), .x = 10, .y = 10 };

        game->devtools->draw_profile(game->profiler, &panel);
    }

    game->console_api->draw(game->console);
    EndDrawing();
}

/* ========================================================================== */
/* The plugin                                                                 */
/* ========================================================================== */

static bool frame(void *const state, const float delta_seconds)
{
    game_t *const game = (game_t *)state;
    const float step = game->has_window ? fminf(delta_seconds, LONGEST_STEP) : 1.0f / 60.0f;

    game->profiler_api->begin(game->profiler, "update");
    game->assets_api->update(game->assets, ASSET_SECONDS);

    if (!game->has_window)
    {
        run_self_test(game);
    }
    else if (game->console_api->update(game->console))
    {
        const plib_input_sample_t nothing = { .struct_size = sizeof(nothing) };

        game->input->pad_apply(game->pad, &nothing);
    }
    else
    {
        game->input->pad_poll(game->pad);

        game->is_profile_shown = game->is_profile_shown != IsKeyPressed(KEY_F3);
    }

    const plib_aseprite_document_t *const document = game->assets_api->get_document(game->assets, game->sprites);
    const uint32_t version = game->assets_api->get_version(game->assets, game->sprites);

    /* The first load, or somebody saved the file in Aseprite. */
    if (version != game->sprites_version)
    {
        game->sprites_version = version;
        game->animation->play(&game->star, document, game->aseprite->find_tag(document, "star"));
    }

    game->animation->update(&game->star, document, step);

    if (game->screen == SCREEN_PLAYING)
    {
        update_round(game, step);
    }
    else
    {
        update_menu(game);
    }

    game->input->pad_end_step(game->pad);

    if (game->settings_change != game->settings_api->get_change_count(game->settings))
    {
        apply_settings(game);
    }

    game->profiler_api->end(game->profiler);

    if (game->has_window)
    {
        game->profiler_api->begin(game->profiler, "draw"); /* also waits for the screen */
        draw(game);
        game->profiler_api->end(game->profiler);
    }

    return !game->wants_quit;
}

static int32_t get_exit_code(const void *const state)
{
    return ((const game_t *)state)->test.failures;
}

static const void *find(const plib_plugin_context_v2_t *const context, const char *const name, bool *const is_complete)
{
    const void *const api = context->find_api(context, name, 1, 0);

    *is_complete = *is_complete && api != NULL;
    return api;
}

static bool find_modules(game_t *const game, const plib_plugin_context_v2_t *const context)
{
    bool is_complete = true;

    game->core = context->core;
    game->jobs = (const plib_jobs_api_t *)find(context, PLIB_JOBS_API_NAME, &is_complete);
    game->audio = (const plib_audio_api_t *)find(context, PLIB_AUDIO_API_NAME, &is_complete);
    game->assets_api = (const plib_assets_api_t *)find(context, PLIB_ASSETS_API_NAME, &is_complete);
    game->settings_api = (const plib_settings_api_t *)find(context, PLIB_SETTINGS_API_NAME, &is_complete);
    game->save_api = (const plib_save_api_t *)find(context, PLIB_SAVE_API_NAME, &is_complete);
    game->input = (const plib_input_api_t *)find(context, PLIB_INPUT_API_NAME, &is_complete);
    game->console_api = (const plib_console_api_t *)find(context, PLIB_CONSOLE_API_NAME, &is_complete);
    game->crash = (const plib_crash_api_t *)find(context, PLIB_CRASH_API_NAME, &is_complete);
    game->aseprite = (const plib_aseprite_api_t *)find(context, PLIB_ASEPRITE_API_NAME, &is_complete);
    game->animation = (const plib_animation_api_t *)find(context, PLIB_ANIMATION_API_NAME, &is_complete);
    game->sprite_api = (const plib_sprite_api_t *)find(context, PLIB_SPRITE_API_NAME, &is_complete);
    game->synth = (const plib_synth_api_t *)find(context, PLIB_SYNTH_API_NAME, &is_complete);
    game->ui = (const plib_ui_api_t *)find(context, PLIB_UI_API_NAME, &is_complete);
    game->profiler_api = (const plib_profiler_api_t *)find(context, PLIB_PROFILER_API_NAME, &is_complete);
    game->devtools = (const plib_devtools_api_t *)context->find_api(context, PLIB_DEVTOOLS_API_NAME, 1, 1);
    game->profiler = ((const plib_game_host_t *)context->host)->profiler;
    return is_complete;
}

static plib_result_t open_window(const game_t *const game, const plib_game_host_t *const host)
{
    const plib_game_config_t config = {
        .struct_size = sizeof(config),
        .is_windowed = game->has_window,
        .has_audio = game->has_window,
        .width = 960,
        .height = 540,
        .target_fps = 60,
        .window_flags = FLAG_WINDOW_RESIZABLE | FLAG_VSYNC_HINT,
        .title = "Star Catcher",
    };

    return host->open_window(&config);
}

/** @brief Where saves, settings and crash reports go. */
static void choose_folders(game_t *const game)
{
    char folder[400];
    char crash_folder[sizeof(folder) + 16];
    const plib_crash_config_t crash_config = { .struct_size = sizeof(crash_config), .folder = crash_folder, .application = "Star Catcher", .version = "1.0.0" };

    /* The self test must not touch the player's files. */
    if (!game->has_window)
    {
        snprintf(folder, sizeof(folder), "self_test");
        snprintf(crash_folder, sizeof(crash_folder), "%s", folder);
    }
    else
    {
        if (game->save_api->get_folder("petelib_star_catcher", folder, sizeof(folder)) != PLIB_OK)
        {
            snprintf(folder, sizeof(folder), ".");
        }

        snprintf(crash_folder, sizeof(crash_folder), "%s/crashes", folder);
    }

    game->crash->install(game->core, &crash_config);
    snprintf(game->save_path, sizeof(game->save_path), "%s/progress.sav", folder);
    snprintf(game->settings_path, sizeof(game->settings_path), "%s/settings.txt", folder);
}

static plib_result_t create_objects(game_t *const game, const plib_game_host_t *const host)
{
    const plib_jobs_config_t jobs_config = { .struct_size = sizeof(jobs_config) };
    const plib_audio_config_t audio_config = { .struct_size = sizeof(audio_config) };
    const plib_input_config_t pad_config = { .bindings = default_bindings, .button_count = BUTTON_COUNT, .left = BUTTON_LEFT, .right = BUTTON_RIGHT, .up = BUTTON_UP, .down = BUTTON_DOWN, .stick_deadzone = 0.2f, .stick_menu_threshold = 0.5f };
    plib_result_t result = game->jobs->create(game->core, &jobs_config, &game->pool);

    result = (result == PLIB_OK) ? game->audio->create(game->core, &audio_config, &game->mixer) : result;
    result = (result == PLIB_OK) ? game->input->pad_create(game->core, &pad_config, &game->pad) : result;
    result = (result == PLIB_OK) ? game->console_api->create(game->core, &game->console) : result;
    result = (result == PLIB_OK) ? game->settings_api->create(game->core, &game->settings) : result;
    result = (result == PLIB_OK) ? create_sounds(game) : result;
    result = (result == PLIB_OK) ? add_settings(game) : result;

    if (result != PLIB_OK)
    {
        return result;
    }

    const plib_assets_config_t assets_config = { .struct_size = sizeof(assets_config), .pool = game->pool, .mixer = game->mixer, .folder = host->assets_folder, .is_watching = host->is_development };

    result = game->assets_api->create(game->core, &assets_config, &game->assets);
    result = (result == PLIB_OK) ? game->assets_api->request(game->assets, game->has_window ? PLIB_ASSET_SPRITE : PLIB_ASSET_DOCUMENT, "sprites.aseprite", &game->sprites) : result;
    return (result == PLIB_OK) ? game->settings_api->add_commands(game->settings, game->console_api, game->console) : result;
}

static void stop(const plib_plugin_context_v2_t *const context)
{
    game_t *const game = (game_t *)context->state;

    /* In reverse; each of these accepts what was never created.  The pool finishes a save first. */
    game->assets_api->destroy(game->assets);
    game->console_api->destroy(game->console);
    game->settings_api->destroy(game->settings);
    game->input->pad_destroy(game->pad);
    game->audio->destroy(game->mixer);
    game->jobs->destroy(game->pool);
    game->crash->uninstall();
}

static plib_result_t start(const plib_plugin_context_v2_t *const context)
{
    game_t *const game = (game_t *)context->state;
    const plib_game_host_t *const host = (const plib_game_host_t *)context->host;

    if (!find_modules(game, context))
    {
        return PLIB_ERROR_NOT_FOUND;
    }

    game->has_window = host->argument_count < 2 || strcmp(host->arguments[1], "--self-test") != 0;
    game->random = game->has_window ? (uint64_t)(game->core->time_seconds() * 1000000.0) : 1;

    choose_folders(game);

    plib_result_t result = open_window(game, host);

    result = (result == PLIB_OK) ? create_objects(game, host) : result;

    if (result != PLIB_OK)
    {
        stop(context);
        return result;
    }

    const plib_audio_play_t music = { .struct_size = sizeof(music), .sound = game->sounds[SOUND_MUSIC], .group = GROUP_MUSIC, .is_looping = true, .fade_in_seconds = 1.0f, .priority = 100 };

    if (game->has_window)
    {
        game->settings_api->load(game->settings, game->settings_path);
        load_progress(game);
        game->audio->open_device(game->mixer); /* without a sound card the game is silent */
    }

    apply_settings(game);
    game->audio->play(game->mixer, &music, NULL);
    open_screen(game, SCREEN_TITLE);
    return PLIB_OK;
}

static plib_result_t suspend(const plib_plugin_context_v2_t *const context)
{
    (void)context;
    return PLIB_OK; /* nothing outside points into this code */
}

static plib_result_t resume(const plib_plugin_context_v2_t *const context)
{
    const game_t *const game = (const game_t *)context->state;
    const plib_result_t result = add_settings(game);

    return (result == PLIB_OK) ? open_window(game, (const plib_game_host_t *)context->host) : result;
}

static const plib_game_api_t game_api = {
    .struct_size = sizeof(plib_game_api_t),
    .frame = frame,
    .get_exit_code = get_exit_code,
};

static const plib_plugin_desc_v2_t descriptor = {
    .abi_version = PLIB_PLUGIN_ABI_VERSION_2,
    .struct_size = sizeof(plib_plugin_desc_v2_t),
    .name = PLIB_GAME_PLUGIN_NAME,
    .api = &game_api,
    .api_size = sizeof(game_api),
    .api_major = PLIB_GAME_API_MAJOR,
    .api_minor = PLIB_GAME_API_MINOR,
    .state_size = sizeof(game_t),
    .state_version = 2, /* raise it when game_t changes */
    .start = start,
    .stop = stop,
    .suspend = suspend,
    .resume = resume,
};

PLIB_PLUGIN_DEFINE_ENTRY(&descriptor)
