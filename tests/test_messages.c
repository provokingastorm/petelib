/**
 * @file test_messages.c
 * @brief Checks for messages between plugins.
 */

#include <stdio.h>
#include <string.h>

#include "petelib_core.h"
#include "petelib_jobs_api.h"
#include "petelib_messages_api.h"

#include "check.h"

#define POST_COUNT 2000

static int checks_run = 0;
static int checks_failed = 0;

static const plib_core_api_t *core = NULL;
static const plib_messages_api_t *messages = NULL;

typedef struct listener_s
{
    plib_messages_t *bus;
    char heard[64]; /**< one letter per message */
    int32_t calls;
    int64_t sum;
} listener_t;

static void ignore_log(void *const user, const plib_log_level_t level, const char *const module, const char *const message)
{
    (void)level;
    (void)module;
    (void)message;

    *(int *)user += 1;
}

static void hear(void *const user, const plib_message_t *const message)
{
    listener_t *const listener = (listener_t *)user;
    int32_t value = 0;

    if (message->size == sizeof(value))
    {
        memcpy(&value, message->data, sizeof(value));
    }

    if (listener->calls < (int32_t)sizeof(listener->heard) - 1)
    {
        listener->heard[listener->calls] = (char)('a' + value % 26);
    }

    listener->calls += 1;
    listener->sum += value;
}

static void hear_and_repeat(void *const user, const plib_message_t *const message)
{
    listener_t *const listener = (listener_t *)user;

    listener->calls += 1;
    messages->send(listener->bus, message->name, NULL, 0);
}

static void hear_and_post(void *const user, const plib_message_t *const message)
{
    listener_t *const listener = (listener_t *)user;

    listener->calls += 1;
    messages->post(listener->bus, message->name, NULL, 0);
}

static void hear_and_leave(void *const user, const plib_message_t *const message)
{
    listener_t *const listener = (listener_t *)user;

    (void)message;

    listener->calls += 1;
    messages->unsubscribe_owner(listener->bus, "both");
}

static void hear_and_add(void *const user, const plib_message_t *const message)
{
    listener_t *const listener = (listener_t *)user;

    /* Enough to move the list while it is being read. */
    for (int index = 0; index < 40; ++index)
    {
        messages->subscribe(listener->bus, "added", message->name, hear, listener);
    }
}

static void test_send(plib_messages_t *const bus)
{
    listener_t first = { .bus = bus };
    listener_t second = { .bus = bus };
    int32_t value = 1;

    CHECK(messages->send(bus, "door.open", &value, sizeof(value)) == PLIB_OK); /* nobody listens */
    CHECK(messages->subscribe(bus, "one", "door.open", hear, &first) == PLIB_OK);
    CHECK(messages->subscribe(bus, "two", "door.open", hear, &second) == PLIB_OK);
    CHECK(messages->subscribe(bus, "two", "door.closed", hear, &second) == PLIB_OK);
    CHECK(messages->get_subscriber_count(bus, "door.open") == 2);

    messages->send(bus, "door.open", &value, sizeof(value));
    value = 2;
    messages->send(bus, "door.closed", &value, sizeof(value));
    CHECK(strcmp(first.heard, "b") == 0 && strcmp(second.heard, "bc") == 0);

    CHECK(messages->unsubscribe_owner(bus, "two") == 2);
    CHECK(messages->unsubscribe_owner(bus, "two") == 0);
    messages->send(bus, "door.open", NULL, 0);
    CHECK(first.calls == 2 && second.calls == 2);
    CHECK(messages->unsubscribe_owner(bus, "one") == 1);
}

static void test_post(plib_messages_t *const bus)
{
    listener_t listener = { .bus = bus };

    messages->subscribe(bus, "one", "tick", hear, &listener);

    for (int32_t value = 0; value < 3; ++value)
    {
        CHECK(messages->post(bus, "tick", &value, sizeof(value)) == PLIB_OK); /* it must copy the value */
    }

    CHECK(listener.calls == 0);
    CHECK(messages->deliver(bus) == 3);
    CHECK(strcmp(listener.heard, "abc") == 0);
    CHECK(messages->deliver(bus) == 0);
    messages->unsubscribe_owner(bus, "one");

    /* What is posted while delivering waits, or this would never end. */
    listener.calls = 0;
    messages->subscribe(bus, "one", "again", hear_and_post, &listener);
    messages->post(bus, "again", NULL, 0);
    CHECK(messages->deliver(bus) == 1 && listener.calls == 1);
    CHECK(messages->deliver(bus) == 1 && listener.calls == 2);
    messages->unsubscribe_owner(bus, "one");
    CHECK(messages->deliver(bus) == 1 && listener.calls == 2);
}

static void test_changes_inside(plib_messages_t *const bus)
{
    listener_t first = { .bus = bus };
    listener_t second = { .bus = bus };

    /* The first one removes them both: the second must not be called any more. */
    messages->subscribe(bus, "both", "bye", hear_and_leave, &first);
    messages->subscribe(bus, "both", "bye", hear, &second);
    messages->send(bus, "bye", NULL, 0);
    CHECK(first.calls == 1 && second.calls == 0);
    CHECK(messages->get_subscriber_count(bus, "bye") == 0);

    /* New ones start with the next message. */
    messages->subscribe(bus, "one", "more", hear_and_add, &first);
    messages->subscribe(bus, "one", "more", hear, &second);

    first.calls = 0;
    messages->send(bus, "more", NULL, 0);
    CHECK(first.calls == 0 && second.calls == 1);
    CHECK(messages->unsubscribe_owner(bus, "one") == 2);
    messages->send(bus, "more", NULL, 0);
    CHECK(first.calls == 40);
    CHECK(messages->unsubscribe_owner(bus, "added") == 40);

    /* A message that sends itself stops. */
    first.calls = 0;
    messages->subscribe(bus, "one", "echo", hear_and_repeat, &first);
    CHECK(messages->send(bus, "echo", NULL, 0) == PLIB_OK);
    CHECK(first.calls == PLIB_MESSAGES_MAX_DEPTH);
    messages->unsubscribe_owner(bus, "one");
}

static void test_limits(void)
{
    const plib_messages_config_t config = { .struct_size = sizeof(config), .max_waiting_bytes = 400 };
    const plib_messages_config_t no_size = { .max_waiting_bytes = 400 };
    const char *const long_name = "a name that is much too long to be the name of a message";
    unsigned char data[500] = { 0 };
    plib_messages_t *bus = NULL;

    CHECK(messages->create(core, &no_size, &bus) == PLIB_ERROR_INVALID_ARGUMENT && bus == NULL);
    CHECK(messages->create(core, &config, &bus) == PLIB_OK);
    CHECK(messages->post(bus, "big", data, sizeof(data)) == PLIB_ERROR_CAPACITY);
    CHECK(messages->post(bus, "big", data, SIZE_MAX) == PLIB_ERROR_CAPACITY);
    CHECK(messages->post(bus, "fits", data, 200) == PLIB_OK);
    CHECK(messages->post(bus, "full", data, 200) == PLIB_ERROR_CAPACITY);
    messages->deliver(bus);
    CHECK(messages->post(bus, "fits", data, 200) == PLIB_OK); /* destroy drops it */

    CHECK(messages->post(bus, "x", NULL, 4) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(messages->send(bus, "", data, 4) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(messages->send(bus, long_name, data, 4) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(messages->subscribe(bus, "one", long_name, hear, NULL) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(messages->subscribe(bus, NULL, "x", hear, NULL) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(messages->subscribe(bus, "one", "x", NULL, NULL) == PLIB_ERROR_INVALID_ARGUMENT);
    messages->destroy(bus);

    CHECK(messages->send(NULL, "x", NULL, 0) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(messages->post(NULL, "x", NULL, 0) == PLIB_ERROR_INVALID_ARGUMENT);
    CHECK(messages->deliver(NULL) == 0 && messages->unsubscribe_owner(NULL, "x") == 0);
    messages->destroy(NULL);
}

static void post_range(void *const user, const int32_t first, const int32_t count)
{
    for (int32_t value = first; value < first + count; ++value)
    {
        messages->post((plib_messages_t *)user, "job.done", &value, sizeof(value));
    }
}

static void test_threads(plib_messages_t *const bus)
{
    const plib_jobs_api_t *const jobs = plib_jobs_get_api();
    const plib_jobs_config_t config = { .struct_size = sizeof(config), .worker_count = 4, .capacity = POST_COUNT };
    listener_t listener = { .bus = bus };
    plib_jobs_t *pool = NULL;

    messages->subscribe(bus, "one", "job.done", hear, &listener);
    CHECK(jobs->create(core, &config, &pool) == PLIB_OK);
    CHECK(jobs->run_parallel(pool, POST_COUNT, 10, post_range, bus) == PLIB_OK);
    jobs->destroy(pool);
    CHECK(messages->deliver(bus) == POST_COUNT);
    CHECK(listener.calls == POST_COUNT && listener.sum == (int64_t)POST_COUNT * (POST_COUNT - 1) / 2);
    messages->unsubscribe_owner(bus, "one");
}

int main(void)
{
    int log_lines = 0;
    const plib_core_config_t config = { .struct_size = sizeof(config), .user = &log_lines, .log = ignore_log };
    plib_messages_t *bus = NULL;

    plib_core_init(&config);

    core = plib_core_get_api();
    messages = plib_messages_get_api();
    CHECK(messages->create(core, NULL, &bus) == PLIB_OK);
    test_send(bus);
    test_post(bus);
    test_changes_inside(bus);
    test_threads(bus);
    CHECK(log_lines == 1); /* the echo */
    test_limits();
    messages->destroy(bus);
    CHECK(plib_core_shutdown() == 0);

    printf("%d/%d checks passed\n", checks_run - checks_failed, checks_run);
    return checks_failed != 0;
}
