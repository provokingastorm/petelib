/**
 * @file petelib_messages_api.h
 * @brief Messages between plugins, as a function table.
 *
 * A plugin says what happened, under a name, and whoever subscribed to that name
 * hears of it.  Neither has to know the other.
 *
 * @code{.c}
 * messages->subscribe(bus, "my_hud", "player.hurt", on_player_hurt, hud);
 * ...
 * const player_hurt_t hurt = { .health = 40 };
 * messages->send(bus, "player.hurt", &hurt, sizeof(hurt));
 * @endcode
 *
 * The game host makes one for all plugins: `messages` in plib_game_host_t.  It
 * calls `deliver` once per frame, before the plugins' `update`.
 *
 * @par The contents
 * Both sides must agree on the struct behind a name.  Compare `size` with it
 * before you read, because the sender may be another build.  Keep function
 * pointers and pointers to a plugin's own data out of it.
 *
 * @par Threads
 * `post` works from any thread.  Everything else belongs to the main thread.
 *
 * @par Reloading
 * Subscriptions hold functions of your plugin.  Call unsubscribe_owner in
 * `suspend` and `stop`, and subscribe again in `resume`.
 */

#ifndef PETELIB_MESSAGES_API_H
#define PETELIB_MESSAGES_API_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "petelib_core.h"
#include "petelib_plugin.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define PLIB_MESSAGES_API_NAME "plib.messages"
#define PLIB_MESSAGES_API_MAJOR 1
#define PLIB_MESSAGES_API_MINOR 0

#define PLIB_MESSAGES_MAX_NAME 48  /**< of messages and owners, with the terminator */
#define PLIB_MESSAGES_MAX_DEPTH 16 /**< messages sent from inside a message, one in the other */

    typedef struct plib_messages_s plib_messages_t;

    typedef struct plib_messages_config_s
    {
        uint32_t struct_size; /**< sizeof(plib_messages_config_t) */
        size_t max_waiting_bytes; /**< most memory for posted messages; 0 for 1 MiB */
    } plib_messages_config_t;

    /** @brief What a subscriber gets.  Only valid during the call. */
    typedef struct plib_message_s
    {
        uint32_t struct_size;
        const char *name;
        const void *data; /**< NULL when `size` is 0 */
        size_t size;
    } plib_message_t;

    typedef void (*plib_message_fn)(void *user, const plib_message_t *message);

    typedef struct plib_messages_api_s
    {
        uint32_t struct_size;
        /** @brief `config` may be NULL for the defaults. */
        plib_result_t (*create)(const plib_core_api_t *core, const plib_messages_config_t *config, plib_messages_t **out_messages);
        /** @brief Drops what was posted and not delivered.  Not from inside a message. */
        void (*destroy)(plib_messages_t *messages);
        /**
         * @brief Calls `receive` for every message called `name`, in the order of subscribing.
         *
         * `owner` names your plugin, for unsubscribe_owner.  Both names are copied.
         */
        plib_result_t (*subscribe)(plib_messages_t *messages, const char *owner, const char *name, plib_message_fn receive, void *user);
        /** @brief Removes all subscriptions of an owner, also from inside a message.  @return How many. */
        int32_t (*unsubscribe_owner)(plib_messages_t *messages, const char *owner);
        /**
         * @brief Calls the subscribers now.
         * @return PLIB_OK, also when nobody listens; PLIB_ERROR_CAPACITY after
         *     #PLIB_MESSAGES_MAX_DEPTH messages one in the other.
         */
        plib_result_t (*send)(plib_messages_t *messages, const char *name, const void *data, size_t size);
        /**
         * @brief Copies the message for the next `deliver`.  Any thread.
         * @return PLIB_ERROR_CAPACITY when too much is waiting.
         */
        plib_result_t (*post)(plib_messages_t *messages, const char *name, const void *data, size_t size);
        /**
         * @brief Calls the subscribers for what was posted, oldest first.  Once per frame.
         *
         * What is posted meanwhile waits for the next call.
         * @return How many messages were delivered.
         */
        int32_t (*deliver)(plib_messages_t *messages);
        int32_t (*get_subscriber_count)(const plib_messages_t *messages, const char *name);
    } plib_messages_api_t;

    /** @brief The table, for programs that don't use the plugin registry.  Never NULL. */
    const plib_messages_api_t *plib_messages_get_api(void);

    /** @brief Messages as a plugin, for plib_plugin_add_static_v2. */
    const plib_plugin_desc_v2_t *plib_messages_get_plugin_desc(void);

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_MESSAGES_API_H */
