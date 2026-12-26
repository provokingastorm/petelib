/**
 * @file test_net.c
 * @brief Checks for petelib's packet module and UDP sockets.
 *
 * Build with -DPETELIB_BUILD_TESTS=ON, then run petelib_test_net. Exits with 0
 * when every check passes.  The socket checks talk to 127.0.0.1 only.
 */

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "check.h"
#include "petelib.h"

#define TEST_PORT 47391
#define TEST_WAIT_SECONDS 2.0

static int checks_run = 0;
static int checks_failed = 0;

static bool near(const float actual, const float expected, const float tolerance)
{
    return fabsf(actual - expected) <= tolerance;
}

static void test_round_trip(void)
{
    unsigned char buffer[128];
    plib_writer_t writer;
    plib_writer_init(&writer, buffer, (int)sizeof(buffer));
    plib_write_u8(&writer, 200u);
    plib_write_u16(&writer, 0xBEEFu);
    plib_write_u32(&writer, 0xDEADBEEFu);
    plib_write_i8(&writer, -100);
    plib_write_i8(&writer, 999); /* clamps to 127        */
    plib_write_i16(&writer, -12345);
    plib_write_f32(&writer, 3.25f);
    plib_write_unit(&writer, 0.5f, 2.0f);
    plib_write_signed(&writer, -0.75f, 1.0f);
    plib_write_angle(&writer, -PI * 0.5f); /* reads as 1.5 pi      */
    plib_write_vec3(&writer, (Vector3){ 1.5f, -2.0f, 1000.25f });
    plib_write_vec3_fixed(&writer, (Vector3){ 12.34f, -0.5f, 900.0f }, 32.0f);
    plib_write_color(&writer, (Color){ 1, 2, 3, 4 });
    plib_write_string(&writer, "Ines", 200);
    plib_write_string(&writer, "truncated", 5);
    CHECK(!writer.overflow);

    plib_reader_t reader;
    plib_reader_init(&reader, buffer, writer.size);
    CHECK(plib_read_u8(&reader) == 200u);
    CHECK(plib_read_u16(&reader) == 0xBEEFu);
    CHECK(plib_read_u32(&reader) == 0xDEADBEEFu);
    CHECK(plib_read_i8(&reader) == -100);
    CHECK(plib_read_i8(&reader) == 127);
    CHECK(plib_read_i16(&reader) == -12345);
    CHECK(plib_read_f32(&reader) == 3.25f);
    CHECK(near(plib_read_unit(&reader, 2.0f), 0.5f, 2.0f / 255.0f));
    CHECK(near(plib_read_signed(&reader, 1.0f), -0.75f, 1.0f / 127.0f));
    CHECK(near(plib_read_angle(&reader), PI * 1.5f, 0.001f));

    const Vector3 position = plib_read_vec3(&reader);

    CHECK(position.x == 1.5f && position.y == -2.0f && position.z == 1000.25f);

    const Vector3 fixed_position = plib_read_vec3_fixed(&reader, 32.0f);

    CHECK(near(fixed_position.x, 12.34f, 1.0f / 64.0f) && fixed_position.y == -0.5f && fixed_position.z == 900.0f);

    const Color color = plib_read_color(&reader);

    CHECK(color.r == 1 && color.g == 2 && color.b == 3 && color.a == 4);
    char text[16];
    plib_read_string(&reader, text, (int)sizeof(text));
    CHECK(strcmp(text, "Ines") == 0);
    plib_read_string(&reader, text, (int)sizeof(text));
    CHECK(strcmp(text, "trunc") == 0);
    CHECK(!reader.overflow && reader.at == reader.size);
}

static void test_overflow_and_bad_input(void)
{
    unsigned char buffer[4];
    plib_writer_t writer;
    plib_writer_init(&writer, buffer, (int)sizeof(buffer));
    plib_write_u16(&writer, 1u);
    plib_write_u32(&writer, 2u); /* does not fit         */
    CHECK(writer.overflow && writer.size == 2);

    /* A NaN off the wire reads as 0; reading past the end gives zeros. */
    const unsigned char nan_bytes[4] = { 0x00, 0x00, 0xC0, 0x7F };
    plib_reader_t reader;
    plib_reader_init(&reader, nan_bytes, 4);
    CHECK(plib_read_f32(&reader) == 0.0f);
    CHECK(plib_read_u32(&reader) == 0u && reader.overflow);

    /* A string that claims more bytes than the packet holds. */
    const unsigned char short_string[3] = { 10, 'h', 'i' };
    char text[8] = "junk";

    plib_reader_init(&reader, short_string, 3);
    plib_read_string(&reader, text, (int)sizeof(text));
    CHECK(text[0] == '\0' && reader.overflow);
}

/** @brief Counts so large that adding them to the position would overflow an int. */
static void test_huge_counts(void)
{
    unsigned char buffer[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
    plib_reader_t reader;
    plib_reader_init(&reader, buffer, (int)sizeof(buffer));
    plib_read_u8(&reader);
    CHECK(plib_read_take(&reader, INT_MAX) == NULL);
    CHECK(reader.overflow && reader.at == reader.size);

    /* Taking exactly what is left is still fine. */
    plib_reader_init(&reader, buffer, (int)sizeof(buffer));
    plib_read_u8(&reader);
    CHECK(plib_read_take(&reader, 7) == buffer + 1 && !reader.overflow);

    plib_writer_t writer;
    plib_writer_init(&writer, buffer, (int)sizeof(buffer));
    plib_write_u8(&writer, 1u);
    plib_write_bytes(&writer, buffer, INT_MAX);
    CHECK(writer.overflow && writer.size == 1);
}

/** @brief A negative limit writes an empty string, not a mismatched length. */
static void test_negative_string_limit(void)
{
    char long_text[301];
    memset(long_text, 'x', sizeof(long_text) - 1);

    long_text[sizeof(long_text) - 1] = '\0';

    unsigned char buffer[512];
    plib_writer_t writer;
    plib_writer_init(&writer, buffer, (int)sizeof(buffer));
    plib_write_string(&writer, long_text, -1);
    plib_write_u8(&writer, 99u);
    CHECK(!writer.overflow && writer.size == 2);

    plib_reader_t reader;
    plib_reader_init(&reader, buffer, writer.size);
    char text[16] = "junk";
    plib_read_string(&reader, text, (int)sizeof(text));
    CHECK(text[0] == '\0');
    CHECK(plib_read_u8(&reader) == 99u && !reader.overflow); /* still in step */
}

/** @brief Batch: collects what it "sends". */
typedef struct sent_s
{
    int count;
    int sizes[16];
    unsigned char data[16][PLIB_PACKET_MAX_DATAGRAM];
} sent_t;

static void record_send(const unsigned char *const data, const int size, void *const user)
{
    sent_t *const sent = (sent_t *)user;

    if (sent->count < 16)
    {
        memcpy(sent->data[sent->count], data, (size_t)size);

        sent->sizes[sent->count] = size;
        sent->count += 1;
    }
}

static sent_t sent;

static void test_batch(void)
{
    memset(&sent, 0, sizeof(sent));

    const unsigned char header[3] = { 'H', 'D', 'R' };
    plib_batch_t batch;
    plib_batch_begin(&batch, header, 3, 100, record_send, &sent);
    CHECK(plib_batch_max_chunk(&batch) == 96);

    plib_batch_flush(&batch); /* nothing yet          */
    CHECK(sent.count == 0);

    /* Five 40 byte chunks: two fit per 100 byte datagram. */
    unsigned char bytes[40];

    for (int index = 0; index < 5; ++index)
    {
        memset(bytes, index + 1, sizeof(bytes));
        plib_writer_t chunk;
        plib_writer_init(&chunk, bytes, (int)sizeof(bytes));

        chunk.size = (int)sizeof(bytes);

        plib_batch_add(&batch, &chunk);
    }

    plib_batch_flush(&batch);
    CHECK(sent.count == 3 && batch.datagrams == 3);
    CHECK(sent.sizes[0] == 3 + 80 + 1 && sent.sizes[2] == 3 + 40 + 1);

    for (int index = 0; index < sent.count; ++index)
    {
        CHECK(memcmp(sent.data[index], header, 3) == 0);
        CHECK(sent.data[index][sent.sizes[index] - 1] == 0u); /* end byte */
    }

    CHECK(sent.data[1][3] == 3 && sent.data[1][3 + 40] == 4); /* whole chunks */

    /* Chunks that can never fit, or overflowed, are dropped. */
    unsigned char big[120] = { 0 };
    plib_writer_t chunk;
    plib_writer_init(&chunk, big, (int)sizeof(big));

    chunk.size = (int)sizeof(big);

    plib_batch_add(&batch, &chunk);
    plib_batch_flush(&batch);
    CHECK(sent.count == 3);
}

static void test_reliable(void)
{
    plib_reliable_outbox_t outbox;
    plib_reliable_inbox_t inbox;
    plib_reliable_outbox_init(&outbox);
    plib_reliable_inbox_init(&inbox);

    CHECK(plib_reliable_push(&outbox, 7u, "one", 3));
    CHECK(plib_reliable_push(&outbox, 8u, "two", 3));
    CHECK(plib_reliable_push(&outbox, 9u, "three", 5));
    const plib_reliable_message_t *pending[PLIB_RELIABLE_CAPACITY];
    CHECK(plib_reliable_pending(&outbox, pending, PLIB_RELIABLE_CAPACITY) == 3);
    CHECK(pending[0]->id == 1u && pending[0]->kind == 7u && pending[2]->length == 5);

    /* Message 1 is lost: 2 arrives first and must wait for the resend. */
    CHECK(!plib_reliable_accept(&inbox, 2u));
    CHECK(plib_reliable_accept(&inbox, 1u));
    CHECK(!plib_reliable_accept(&inbox, 1u)); /* duplicate            */
    CHECK(plib_reliable_accept(&inbox, 2u));
    plib_reliable_ack(&outbox, inbox.done_id);
    CHECK(plib_reliable_pending(&outbox, pending, PLIB_RELIABLE_CAPACITY) == 1);
    CHECK(pending[0]->id == 3u);
    plib_reliable_ack(&outbox, 1u);  /* stale: ignored       */
    plib_reliable_ack(&outbox, 99u); /* impossible: ignored  */
    CHECK(outbox.acked_id == 2u);

    /* A receiver that never acknowledges fills the outbox. */
    int pushed = 0;

    while (plib_reliable_push(&outbox, 0u, NULL, 0) && pushed < 1000)
    {
        ++pushed;
    }

    CHECK(outbox.next_id - outbox.acked_id == PLIB_RELIABLE_CAPACITY);
    CHECK(!plib_reliable_push(&outbox, 0u, "x", PLIB_RELIABLE_MAX_BYTES + 1));
}

static void test_addresses(void)
{
    plib_net_address_t address;
    CHECK(plib_net_resolve("127.0.0.1:1234", 99, &address));
    CHECK(address.host == 0x7F000001u && address.port == 1234);
    CHECK(plib_net_resolve("127.0.0.1", 99, &address) && address.port == 99);
    CHECK(plib_net_resolve(":555", 99, &address) && address.host == 0x7F000001u);
    CHECK(!plib_net_resolve("127.0.0.1:99999", 99, &address));
    char text[32];
    plib_net_address_text(address, text, (int)sizeof(text));
    CHECK(strcmp(text, "127.0.0.1:555") == 0);

    const plib_net_address_t other = { 0x7F000001u, 556 };

    CHECK(!plib_net_address_equal(address, other));
}

static void test_loopback(void)
{
    plib_net_socket_t server;
    plib_net_socket_t client;
    CHECK(plib_net_socket_open(&server, TEST_PORT));
    CHECK(plib_net_socket_open(&client, 0));
    plib_net_address_t to;
    CHECK(plib_net_resolve("127.0.0.1", TEST_PORT, &to));

    unsigned char data[PLIB_PACKET_MAX_DATAGRAM];
    plib_writer_t writer;
    plib_writer_init(&writer, data, (int)sizeof(data));
    plib_write_u32(&writer, 0x50434F32u);
    plib_write_string(&writer, "hello", 200);
    CHECK(plib_net_send(&client, &to, data, writer.size));

    /* Non-blocking: poll until it shows up. */
    unsigned char received[PLIB_PACKET_MAX_DATAGRAM];
    plib_net_address_t from = { 0, 0 };
    int size = -1;
    const double start = plib_net_time_seconds();

    while (size < 0 && plib_net_time_seconds() - start < TEST_WAIT_SECONDS)
    {
        size = plib_net_receive(&server, &from, received, (int)sizeof(received));

        if (size < 0)
        {
            plib_net_sleep_seconds(0.01);
        }
    }

    CHECK(size == writer.size);
    CHECK(from.host == 0x7F000001u && from.port != 0);
    plib_reader_t reader;
    plib_reader_init(&reader, received, size > 0 ? size : 0);
    char text[16];
    CHECK(plib_read_u32(&reader) == 0x50434F32u);
    plib_read_string(&reader, text, (int)sizeof(text));
    CHECK(strcmp(text, "hello") == 0);
    CHECK(plib_net_receive(&server, &from, received, (int)sizeof(received)) == -1);

    plib_net_socket_close(&client);
    plib_net_socket_close(&server);
    CHECK(!server.open && plib_net_receive(&server, &from, received, 16) == -1);
}

static void test_clock(void)
{
    const double start = plib_net_time_seconds();

    plib_net_sleep_seconds(0.05);

    const double elapsed = plib_net_time_seconds() - start;

    CHECK(elapsed >= 0.04 && elapsed < 1.0);
}

int main(void)
{
    test_round_trip();
    test_overflow_and_bad_input();
    test_huge_counts();
    test_negative_string_limit();
    test_batch();
    test_reliable();
    test_addresses();
    test_loopback();
    test_clock();

    printf("%d/%d checks passed\n", checks_run - checks_failed, checks_run);
    return (checks_failed == 0) ? 0 : 1;
}
