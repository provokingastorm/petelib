/**
 * @file star_catcher.h
 * @brief A small complete game that uses only petelib's public interfaces.
 *
 * Catch the stars, let the rocks fall, and don't miss: three mistakes end the
 * game.  It has menus, sound, music, settings, changeable keys, a saved best
 * score, a console and crash reports.  All of its state is in one struct, so its
 * code can be reloaded in the middle of a game.
 */

#ifndef STAR_CATCHER_H
#define STAR_CATCHER_H

#include "petelib.h"

#define GAME_WIDTH 480.0f /**< everything is drawn this size and scaled up */
#define GAME_HEIGHT 270.0f
#define BASKET_Y 236.0f /**< where things are caught */
#define MAX_ITEMS 16
#define START_LIVES 3
#define SAVE_KIND "star_catcher"

typedef enum screen_e
{
    SCREEN_TITLE = 0,
    SCREEN_PLAYING,
    SCREEN_PAUSED,
    SCREEN_SETTINGS,
    SCREEN_GAME_OVER
} screen_t;

/** @brief Buttons of the pad.  Players can change the first two. */
typedef enum button_e
{
    BUTTON_LEFT = 0,
    BUTTON_RIGHT,
    BUTTON_MENU_LEFT,
    BUTTON_MENU_RIGHT,
    BUTTON_UP,
    BUTTON_DOWN,
    BUTTON_CONFIRM,
    BUTTON_BACK,
    BUTTON_COUNT
} button_t;

typedef enum audio_group_e
{
    GROUP_MASTER = PLIB_AUDIO_MASTER,
    GROUP_MUSIC,
    GROUP_EFFECTS
} audio_group_t;

typedef enum sound_e
{
    SOUND_CATCH = 0,
    SOUND_HURT,
    SOUND_HEART,
    SOUND_MENU,
    SOUND_MUSIC,
    SOUND_COUNT
} sound_t;

typedef enum item_kind_e
{
    ITEM_NONE = 0,
    ITEM_STAR,
    ITEM_ROCK,
    ITEM_HEART
} item_kind_t;

typedef struct item_s
{
    item_kind_t kind;
    float x;
    float y;
    float speed;
} item_t;

/** @brief What the save file holds.  Raise SAVE_VERSION when it changes. */
typedef struct progress_s
{
    uint32_t best_score;
    uint32_t games_played;
} progress_t;

#define SAVE_VERSION 1

typedef struct self_test_s
{
    int32_t step;
    int32_t frame;
    int32_t failures;
    int32_t score_seen;
    float loudest;
} self_test_t;

typedef struct game_s
{
    /* petelib.  The registry keeps these addresses the same through a reload. */
    const plib_core_api_t *core;
    const plib_jobs_api_t *jobs;
    const plib_audio_api_t *audio;
    const plib_assets_api_t *assets_api;
    const plib_settings_api_t *settings_api;
    const plib_save_api_t *save_api;
    const plib_input_api_t *input;
    const plib_console_api_t *console_api;
    const plib_crash_api_t *crash;
    const plib_aseprite_api_t *aseprite;
    const plib_animation_api_t *animation;
    const plib_sprite_api_t *sprite_api;
    const plib_synth_api_t *synth;
    const plib_ui_api_t *ui;
    const plib_profiler_api_t *profiler_api;
    const plib_devtools_api_t *devtools; /**< may be NULL: a shipped game can leave it out */

    plib_jobs_t *pool;
    plib_audio_t *mixer;
    plib_assets_t *assets;
    plib_settings_t *settings;
    plib_console_t *console;
    plib_input_pad_t *pad;
    plib_profiler_t *profiler; /**< the host's; NULL in a shipped game */

    plib_asset_t sprites;
    uint32_t sprites_version;
    plib_aseprite_anim_t star;
    plib_audio_sound_t *sounds[SOUND_COUNT];
    uint32_t settings_change;
    char save_path[512];
    char settings_path[512];
    bool has_window;
    bool wants_quit;
    bool is_profile_shown; /**< F3 */

    screen_t screen;
    screen_t settings_from; /**< where "Back" in the settings leads */
    int32_t row;            /**< of the menu */
    bool is_rebinding;

    progress_t progress;
    uint64_t random;
    item_t items[MAX_ITEMS];
    float basket_x;
    float catch_seconds; /**< the basket is still squashed */
    float spawn_seconds; /**< until the next item */
    float played_seconds;
    int32_t score;
    int32_t lives;
    bool is_best;

    self_test_t test;
} game_t;

/** @brief Plays one frame of the self test: feeds the pad, checks the game.  See --self-test. */
void run_self_test(game_t *game);

#endif /* STAR_CATCHER_H */
