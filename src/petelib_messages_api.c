/**
 * @file petelib_messages_api.c
 * @brief Messages between plugins (see petelib_messages_api.h).
 *
 * Subscriptions belong to the main thread.  The mutex only guards the list of
 * posted messages.
 */

#include <stdio.h>

#include "petelib_internal.h"
#include "petelib_messages_api.h"
#include "petelib_os.h"

#define DEFAULT_WAITING_BYTES ((size_t)1024 * 1024)
#define FIRST_CAPACITY 16
#define LOG_LINE_SIZE 128

typedef struct subscription_s
{
    char name[PLIB_MESSAGES_MAX_NAME];
    char owner[PLIB_MESSAGES_MAX_NAME];
    plib_message_fn receive; /**< NULL: removed while a message was on its way */
    void *user;
} subscription_t;

/** @brief A posted message.  Its contents follow, at DATA_OFFSET. */
typedef struct waiting_s
{
    struct waiting_s *next;
    size_t size;
    char name[PLIB_MESSAGES_MAX_NAME];
} waiting_t;

/* The contents may hold any basic type, so they start where one may. */
#define DATA_OFFSET ((sizeof(waiting_t) + 15) / 16 * 16)

struct plib_messages_s
{
    const plib_core_api_t *core;
    subscription_t *subscriptions;
    int32_t subscription_count;
    int32_t subscription_capacity;
    int32_t depth; /**< messages on their way now */
    bool has_removed;

    plib_os_mutex_t mutex;
    waiting_t *first_waiting;
    waiting_t *last_waiting;
    size_t waiting_bytes;
    size_t max_waiting_bytes;
};

static bool is_name(const char *const name)
{
    return name != NULL && name[0] != '\0' && strlen(name) < PLIB_MESSAGES_MAX_NAME;
}

static void release_waiting(const plib_core_api_t *const core, waiting_t *first)
{
    while (first != NULL)
    {
        waiting_t *const next = first->next;

        core->release(first);
        first = next;
    }
}

static plib_result_t create(const plib_core_api_t *const core, const plib_messages_config_t *const config, plib_messages_t **const out_messages)
{
    if (out_messages != NULL)
    {
        *out_messages = NULL;
    }

    if (core == NULL || out_messages == NULL || (config != NULL && config->struct_size < sizeof(*config)))
    {
        return plib_internal_bad_call(core, PLIB_MESSAGES_API_NAME, "create: a pointer is NULL, or struct_size is not set");
    }

    plib_messages_t *const messages = (plib_messages_t *)plib_internal_allocate(core, PLIB_MESSAGES_API_NAME, sizeof(*messages));

    if (messages == NULL)
    {
        return PLIB_ERROR_OUT_OF_MEMORY;
    }

    messages->core = core;
    messages->max_waiting_bytes = (config != NULL && config->max_waiting_bytes > 0) ? config->max_waiting_bytes : DEFAULT_WAITING_BYTES;

    plib_os_mutex_init(&messages->mutex);

    *out_messages = messages;
    return PLIB_OK;
}

static void destroy(plib_messages_t *const messages)
{
    if (messages == NULL)
    {
        return;
    }

    if (messages->depth > 0)
    {
        plib_internal_bad_call(messages->core, PLIB_MESSAGES_API_NAME, "destroy: not from inside a message");
        return;
    }

    release_waiting(messages->core, messages->first_waiting);
    plib_os_mutex_destroy(&messages->mutex);
    messages->core->release(messages->subscriptions);
    messages->core->release(messages);
}

/* ========================================================================== */
/* Subscriptions                                                              */
/* ========================================================================== */

/** @brief Makes room for one more.  The list may move, also while a message is on its way. */
static bool reserve_subscription(plib_messages_t *const messages)
{
    if (messages->subscription_count < messages->subscription_capacity)
    {
        return true;
    }

    const int32_t capacity = (messages->subscription_capacity > 0) ? messages->subscription_capacity * 2 : FIRST_CAPACITY;
    subscription_t *const bigger = (subscription_t *)plib_internal_allocate(messages->core, PLIB_MESSAGES_API_NAME, (size_t)capacity * sizeof(*bigger));

    if (bigger == NULL)
    {
        return false;
    }

    if (messages->subscription_count > 0)
    {
        memcpy(bigger, messages->subscriptions, (size_t)messages->subscription_count * sizeof(*bigger));
    }

    messages->core->release(messages->subscriptions);

    messages->subscriptions = bigger;
    messages->subscription_capacity = capacity;
    return true;
}

static plib_result_t subscribe(plib_messages_t *const messages, const char *const owner, const char *const name, const plib_message_fn receive, void *const user)
{
    if (messages == NULL)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    if (!is_name(owner) || !is_name(name) || receive == NULL)
    {
        return plib_internal_bad_call(messages->core, PLIB_MESSAGES_API_NAME, "subscribe: a name is missing or too long, or there is no function");
    }

    if (!reserve_subscription(messages))
    {
        return PLIB_ERROR_OUT_OF_MEMORY;
    }

    subscription_t *const subscription = &messages->subscriptions[messages->subscription_count];

    snprintf(subscription->name, sizeof(subscription->name), "%s", name);
    snprintf(subscription->owner, sizeof(subscription->owner), "%s", owner);

    subscription->receive = receive;
    subscription->user = user;
    messages->subscription_count += 1;
    return PLIB_OK;
}

/** @brief Closes the gaps, once no message is on its way. */
static void remove_gaps(plib_messages_t *const messages)
{
    int32_t kept = 0;

    if (messages->depth > 0 || !messages->has_removed)
    {
        return;
    }

    for (int32_t index = 0; index < messages->subscription_count; ++index)
    {
        if (messages->subscriptions[index].receive != NULL)
        {
            messages->subscriptions[kept] = messages->subscriptions[index];
            kept += 1;
        }
    }

    messages->subscription_count = kept;
    messages->has_removed = false;
}

static int32_t unsubscribe_owner(plib_messages_t *const messages, const char *const owner)
{
    int32_t removed = 0;

    if (messages == NULL || owner == NULL)
    {
        return 0;
    }

    for (int32_t index = 0; index < messages->subscription_count; ++index)
    {
        subscription_t *const subscription = &messages->subscriptions[index];

        if (subscription->receive != NULL && strcmp(subscription->owner, owner) == 0)
        {
            subscription->receive = NULL;
            messages->has_removed = true;
            removed += 1;
        }
    }

    remove_gaps(messages);
    return removed;
}

static int32_t get_subscriber_count(const plib_messages_t *const messages, const char *const name)
{
    int32_t count = 0;

    if (messages == NULL || name == NULL)
    {
        return 0;
    }

    for (int32_t index = 0; index < messages->subscription_count; ++index)
    {
        count += messages->subscriptions[index].receive != NULL && strcmp(messages->subscriptions[index].name, name) == 0;
    }

    return count;
}

/* ========================================================================== */
/* Messages                                                                   */
/* ========================================================================== */

static plib_result_t send_now(plib_messages_t *const messages, const char *const name, const void *const data, const size_t size)
{
    if (messages == NULL)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    if (!is_name(name) || (data == NULL && size > 0))
    {
        return plib_internal_bad_call(messages->core, PLIB_MESSAGES_API_NAME, "send: the name is missing or too long, or there is no data");
    }

    if (messages->depth >= PLIB_MESSAGES_MAX_DEPTH)
    {
        char line[LOG_LINE_SIZE];

        snprintf(line, sizeof(line), "'%s' was dropped: too many messages sent from inside each other", name);
        messages->core->log(PLIB_LOG_ERROR, PLIB_MESSAGES_API_NAME, line);
        return PLIB_ERROR_CAPACITY;
    }

    const plib_message_t message = { .struct_size = sizeof(message), .name = name, .data = (size > 0) ? data : NULL, .size = size };
    const int32_t count = messages->subscription_count; /* later ones wait for the next message */

    messages->depth += 1;

    for (int32_t index = 0; index < count; ++index)
    {
        /* Look again each time: a subscriber may have changed the list. */
        const subscription_t *const subscription = &messages->subscriptions[index];

        if (subscription->receive != NULL && strcmp(subscription->name, name) == 0)
        {
            subscription->receive(subscription->user, &message);
        }
    }

    messages->depth -= 1;

    remove_gaps(messages);
    return PLIB_OK;
}

static plib_result_t post(plib_messages_t *const messages, const char *const name, const void *const data, const size_t size)
{
    if (messages == NULL)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    if (!is_name(name) || (data == NULL && size > 0))
    {
        return plib_internal_bad_call(messages->core, PLIB_MESSAGES_API_NAME, "post: the name is missing or too long, or there is no data");
    }

    if (size > messages->max_waiting_bytes || messages->max_waiting_bytes - size < DATA_OFFSET)
    {
        return PLIB_ERROR_CAPACITY;
    }

    const size_t bytes = DATA_OFFSET + size;
    waiting_t *const waiting = (waiting_t *)messages->core->allocate(bytes, 0, PLIB_MESSAGES_API_NAME);

    if (waiting == NULL)
    {
        return PLIB_ERROR_OUT_OF_MEMORY;
    }

    waiting->next = NULL;
    waiting->size = size;
    snprintf(waiting->name, sizeof(waiting->name), "%s", name);

    if (size > 0)
    {
        memcpy((unsigned char *)waiting + DATA_OFFSET, data, size);
    }

    plib_os_mutex_lock(&messages->mutex);

    const bool has_room = bytes <= messages->max_waiting_bytes - messages->waiting_bytes;

    if (has_room)
    {
        if (messages->last_waiting != NULL)
        {
            messages->last_waiting->next = waiting;
        }
        else
        {
            messages->first_waiting = waiting;
        }

        messages->last_waiting = waiting;
        messages->waiting_bytes += bytes;
    }

    plib_os_mutex_unlock(&messages->mutex);

    if (!has_room)
    {
        messages->core->release(waiting);
        return PLIB_ERROR_CAPACITY;
    }

    return PLIB_OK;
}

static int32_t deliver(plib_messages_t *const messages)
{
    int32_t delivered = 0;

    if (messages == NULL || messages->depth > 0)
    {
        return 0;
    }

    plib_os_mutex_lock(&messages->mutex);

    waiting_t *waiting = messages->first_waiting;

    messages->first_waiting = NULL;
    messages->last_waiting = NULL;
    messages->waiting_bytes = 0;

    plib_os_mutex_unlock(&messages->mutex);

    while (waiting != NULL)
    {
        waiting_t *const next = waiting->next;

        send_now(messages, waiting->name, (const unsigned char *)waiting + DATA_OFFSET, waiting->size);
        messages->core->release(waiting);

        waiting = next;
        delivered += 1;
    }

    return delivered;
}

static const plib_messages_api_t messages_api = {
    .struct_size = sizeof(plib_messages_api_t),
    .create = create,
    .destroy = destroy,
    .subscribe = subscribe,
    .unsubscribe_owner = unsubscribe_owner,
    .send = send_now,
    .post = post,
    .deliver = deliver,
    .get_subscriber_count = get_subscriber_count,
};

PLIB_INTERNAL_DEFINE_PLUGIN(messages, MESSAGES, messages_api, NULL, 0)
