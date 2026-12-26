/**
 * @file petelib_behavior_internal.h
 * @brief Shared by the behavior tree sources.  Not part of the public interface.
 */

#ifndef PETELIB_BEHAVIOR_INTERNAL_H
#define PETELIB_BEHAVIOR_INTERNAL_H

#include "petelib_behavior_api.h"

/** @brief plib_behavior_actor_tick with random numbers from a stream; NULL for raylib's. */
plib_behavior_status_t plib_behavior_actor_tick_random(plib_behavior_actor_t *actor, float delta_seconds, uint64_t *random_stream);

/** @brief Builds a tree from text (petelib_behavior_text.c).  `name` is for messages. */
plib_result_t plib_behavior_parse(const plib_core_api_t *core, const char *text, size_t size, const char *name, const plib_behavior_text_config_t *config, plib_behavior_graph_t **out_tree);

#endif /* PETELIB_BEHAVIOR_INTERNAL_H */
