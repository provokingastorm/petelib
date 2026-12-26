/**
 * @file petelib_replay_api.h
 * @brief Records what the players did, to play it again: a function table.
 *
 * A replay holds the input of every step instead of pictures.  The game starts
 * the same way, gets the same input, and so does the same things again.  Use it
 * for bug reports, for tests that play a whole level, and for ghosts and demos.
 *
 * @code{.c}
 * // Recording, once per step:
 * input->pad_poll(pad);
 * input->pad_get_sample(pad, &step.samples[0]);
 * step.delta_seconds = delta_seconds;
 * step.check = replays->hash(&world, sizeof(world), 0);
 * replays->add_step(replay, &step);
 * update_world(&world, pad, step.delta_seconds);
 *
 * // Playing:
 * replays->get_step(replay, step_index, &step);
 * input->pad_apply(pad, &step.samples[0]);
 * update_world(&world, pad, step.delta_seconds);
 * @endcode
 *
 * @par What the game must do
 * The same input only gives the same game when nothing else gets in:
 * - Take random numbers from streams that start at the replay's `seed`
 *   (`random_u32` in petelib_core.h), also for behavior trees
 *   (`actor_set_random` in petelib_behavior_api.h).
 * - Don't look at the clock, and don't let the game wait for files or jobs.
 * - Record what else decides something, such as the mouse, in `extra`.
 *
 * Put a hash of the important things into `check`.  When it differs while
 * playing, that step is where the game went another way.
 *
 * Replays are sure to work with the same build of the game.  Another compiler or
 * processor may round differently, so check there before you rely on it.
 *
 * @par Threads
 * One thread per replay.  `hash` works from any thread.
 */

#ifndef PETELIB_REPLAY_API_H
#define PETELIB_REPLAY_API_H

#include <stddef.h>
#include <stdint.h>

#include "petelib_core.h"
#include "petelib_input_api.h"
#include "petelib_plugin.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define PLIB_REPLAY_API_NAME "plib.replay"
#define PLIB_REPLAY_API_MAJOR 1
#define PLIB_REPLAY_API_MINOR 0

#define PLIB_REPLAY_MAX_PADS 4
#define PLIB_REPLAY_MAX_EXTRA 1024 /**< bytes per step */

    typedef struct plib_replay_s plib_replay_t;

    typedef struct plib_replay_config_s
    {
        uint32_t struct_size; /**< sizeof(plib_replay_config_t) */
        const char *kind;     /**< names your game; less than 16 characters */
        uint32_t version;     /**< raise it when the same input gives another game */
        int32_t pad_count;    /**< 1 to #PLIB_REPLAY_MAX_PADS */
        int32_t extra_size;   /**< bytes of `extra` in every step; 0 for none */
        uint64_t seed;        /**< for the game's random streams */
        int32_t max_steps;    /**< 0 for an hour at 60 per second */
    } plib_replay_config_t;

    /** @brief One step of the game. */
    typedef struct plib_replay_step_s
    {
        uint32_t struct_size; /**< sizeof(plib_replay_step_t), also before get_step */
        float delta_seconds;
        uint32_t check; /**< for example `hash` of the game's state; 0 if you don't use it */
        plib_input_sample_t samples[PLIB_REPLAY_MAX_PADS]; /**< the first `pad_count` count */
        const void *extra; /**< `extra_size` bytes, or NULL for zeros; from get_step: valid until the next add_step */
    } plib_replay_step_t;

    typedef struct plib_replay_info_s
    {
        uint32_t struct_size; /**< set it before the call */
        uint32_t version;
        int32_t pad_count;
        int32_t extra_size;
        uint64_t seed;
        int32_t step_count;
        double seconds; /**< all steps together */
    } plib_replay_info_t;

    typedef struct plib_replay_api_s
    {
        uint32_t struct_size;
        /** @brief Starts an empty replay. */
        plib_result_t (*create)(const plib_core_api_t *core, const plib_replay_config_t *config, plib_replay_t **out_replay);
        void (*destroy)(plib_replay_t *replay);
        /**
         * @brief Adds a step at the end.  Copied.
         * @return PLIB_ERROR_CAPACITY after `max_steps`: what is there stays.
         */
        plib_result_t (*add_step)(plib_replay_t *replay, const plib_replay_step_t *step);
        /** @return PLIB_ERROR_NOT_FOUND after the last step; `out_step` then has no input. */
        plib_result_t (*get_step)(const plib_replay_t *replay, int32_t index, plib_replay_step_t *out_step);
        plib_result_t (*get_info)(const plib_replay_t *replay, plib_replay_info_t *out_info);
        /** @brief Writes a file as petelib_save_api.h does.  About 100 KB per minute for one pad. */
        plib_result_t (*save)(const plib_replay_t *replay, const char *path);
        /**
         * @brief Reads a file.
         * @return PLIB_ERROR_VERSION_MISMATCH when it was recorded with another `version`,
         *     PLIB_ERROR_UNSUPPORTED for another `kind`, and PLIB_ERROR_CORRUPT_DATA when it is
         *     damaged.
         */
        plib_result_t (*load)(const plib_core_api_t *core, const char *path, const char *kind, uint32_t version, plib_replay_t **out_replay);
        /**
         * @brief A number for a block of memory, to compare two runs.
         *
         * Clear structs with memset before you fill them, or hash their fields one by one: the
         * unused bytes between fields count too.
         * @param start 0, or the hash of the block before, to combine several.
         */
        uint32_t (*hash)(const void *data, size_t size, uint32_t start);
    } plib_replay_api_t;

    /** @brief The table, for programs that don't use the plugin registry.  Never NULL. */
    const plib_replay_api_t *plib_replay_get_api(void);

    /** @brief Replays as a plugin, for plib_plugin_add_static_v2. */
    const plib_plugin_desc_v2_t *plib_replay_get_plugin_desc(void);

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_REPLAY_API_H */
