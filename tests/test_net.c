/*
 * test_net.c - checks for petelib's packet module and UDP sockets.
 * Build with -DPETELIB_BUILD_TESTS=ON, then run petelib_test_net.
 * Exits with 0 when every check passes.  The socket checks talk to
 * 127.0.0.1 only.
 */

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "petelib_net.h"
#include "petelib_packet.h"

#define TEST_PORT 47391
#define TEST_WAIT_SECONDS 2.0

static int checks_run = 0;
static int checks_failed = 0;

#define CHECK(condition)                                                                           \
    do                                                                                             \
    {                                                                                              \
        checks_run += 1;                                                                           \
        if (!(condition))                                                                          \
        {                                                                                          \
            checks_failed += 1;                                                                    \
            printf("  FAILED %s:%d: %s\n", __FILE__, __LINE__, #condition);                        \
        }                                                                                          \
    } while (0)

static bool near(const float a, const float b, const float tolerance)
{
    return fabsf(a - b) <= tolerance;
}

static void test_round_trip(void)
{
    unsigned char buffer[128];
    pl_writer_t w;
    pl_writer_init(&w, buffer, (int)sizeof(buffer));
    pl_write_u8(&w, 200u);
    pl_write_u16(&w, 0xBEEFu);
    pl_write_u32(&w, 0xDEADBEEFu);
    pl_write_i8(&w, -100);
    pl_write_i8(&w, 999); /* clamps to 127        */
    pl_write_i16(&w, -12345);
    pl_write_f32(&w, 3.25f);
    pl_write_unit(&w, 0.5f, 2.0f);
    pl_write_signed(&w, -0.75f, 1.0f);
    pl_write_angle(&w, -PI * 0.5f); /* reads as 1.5 pi      */
    pl_write_vec3(&w, (Vector3)
    {
        1.5f, -2.0f, 1000.25f
    }
    );
    pl_write_vec3_fixed(&w, (Vector3)
    {
        12.34f, -0.5f, 900.0f
    }
    , 32.0f);
    pl_write_color(&w, (Color)
    {
        1, 2, 3, 4
    }
    );
    pl_write_string(&w, "Ines", 200);
    pl_write_string(&w, "truncated", 5);
    CHECK(!w.overflow);

    pl_reader_t r;
    pl_reader_init(&r, buffer, w.size);
    CHECK(pl_read_u8(&r) == 200u);
    CHECK(pl_read_u16(&r) == 0xBEEFu);
    CHECK(pl_read_u32(&r) == 0xDEADBEEFu);
    CHECK(pl_read_i8(&r) == -100);
    CHECK(pl_read_i8(&r) == 127);
    CHECK(pl_read_i16(&r) == -12345);
    CHECK(pl_read_f32(&r) == 3.25f);
    CHECK(near(pl_read_unit(&r, 2.0f), 0.5f, 2.0f / 255.0f));
    CHECK(near(pl_read_signed(&r, 1.0f), -0.75f, 1.0f / 127.0f));
    CHECK(near(pl_read_angle(&r), PI * 1.5f, 0.001f));
    const Vector3 v = pl_read_vec3(&r);
    CHECK(v.x == 1.5f && v.y == -2.0f && v.z == 1000.25f);
    const Vector3 p = pl_read_vec3_fixed(&r, 32.0f);
    CHECK(near(p.x, 12.34f, 1.0f / 64.0f) && p.y == -0.5f && p.z == 900.0f);
    const Color c = pl_read_color(&r);
    CHECK(c.r == 1 && c.g == 2 && c.b == 3 && c.a == 4);
    char text[16];
    pl_read_string(&r, text, (int)sizeof(text));
    CHECK(strcmp(text, "Ines") == 0);
    pl_read_string(&r, text, (int)sizeof(text));
    CHECK(strcmp(text, "trunc") == 0);
    CHECK(!r.overflow && r.at == r.size);
}

static void test_overflow_and_bad_input(void)
{
    unsigned char buffer[4];
    pl_writer_t w;
    pl_writer_init(&w, buffer, (int)sizeof(buffer));
    pl_write_u16(&w, 1u);
    pl_write_u32(&w, 2u); /* does not fit         */
    CHECK(w.overflow && w.size == 2);

    /* A NaN off the wire reads as 0; reading past the end gives zeros. */
    const unsigned char nan_bytes[4] =
    {
        0x00, 0x00, 0xC0, 0x7F
    }
    ;
    pl_reader_t r;
    pl_reader_init(&r, nan_bytes, 4);
    CHECK(pl_read_f32(&r) == 0.0f);
    CHECK(pl_read_u32(&r) == 0u && r.overflow);

    /* A string that claims more bytes than the packet holds. */
    const unsigned char short_string[3] =
    {
        10, 'h', 'i'
    }
    ;
    char text[8] = "junk";
    pl_reader_init(&r, short_string, 3);
    pl_read_string(&r, text, (int)sizeof(text));
    CHECK(text[0] == '\0' && r.overflow);
}

/* Batch: collects what it "sends". */
typedef struct sent_s
{
    int count;
    int sizes[16];
    unsigned char data[16][PL_PACKET_MAX_DATAGRAM];
}
sent_t;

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
    const unsigned char header[3] =
    {
        'H', 'D', 'R'
    }
    ;
    pl_batch_t batch;
    pl_batch_begin(&batch, header, 3, 100, record_send, &sent);
    CHECK(pl_batch_max_chunk(&batch) == 96);

    pl_batch_flush(&batch); /* nothing yet          */
    CHECK(sent.count == 0);

    /* Five 40 byte chunks: two fit per 100 byte datagram. */
    unsigned char bytes[40];
    for (int index = 0; index < 5; ++index)
    {
        memset(bytes, index + 1, sizeof(bytes));
        pl_writer_t chunk;
        pl_writer_init(&chunk, bytes, (int)sizeof(bytes));
        chunk.size = (int)sizeof(bytes);
        pl_batch_add(&batch, &chunk);
    }
    pl_batch_flush(&batch);
    CHECK(sent.count == 3 && batch.datagrams == 3);
    CHECK(sent.sizes[0] == 3 + 80 + 1 && sent.sizes[2] == 3 + 40 + 1);
    for (int index = 0; index < sent.count; ++index)
    {
        CHECK(memcmp(sent.data[index], header, 3) == 0);
        CHECK(sent.data[index][sent.sizes[index] - 1] == 0u); /* end byte */
    }
    CHECK(sent.data[1][3] == 3 && sent.data[1][3 + 40] == 4); /* whole chunks */

    /* Chunks that can never fit, or overflowed, are dropped. */
    unsigned char big[120] =
    {
        0
    }
    ;
    pl_writer_t chunk;
    pl_writer_init(&chunk, big, (int)sizeof(big));
    chunk.size = (int)sizeof(big);
    pl_batch_add(&batch, &chunk);
    pl_batch_flush(&batch);
    CHECK(sent.count == 3);
}

static void test_reliable(void)
{
    pl_reliable_outbox_t outbox;
    pl_reliable_inbox_t inbox;
    pl_reliable_outbox_init(&outbox);
    pl_reliable_inbox_init(&inbox);

    CHECK(pl_reliable_push(&outbox, 7u, "one", 3));
    CHECK(pl_reliable_push(&outbox, 8u, "two", 3));
    CHECK(pl_reliable_push(&outbox, 9u, "three", 5));
    const pl_reliable_message_t *pending[PL_RELIABLE_CAPACITY];
    CHECK(pl_reliable_pending(&outbox, pending, PL_RELIABLE_CAPACITY) == 3);
    CHECK(pending[0]->id == 1u && pending[0]->kind == 7u && pending[2]->length == 5);

    /* Message 1 is lost: 2 arrives first and must wait for the resend. */
    CHECK(!pl_reliable_accept(&inbox, 2u));
    CHECK(pl_reliable_accept(&inbox, 1u));
    CHECK(!pl_reliable_accept(&inbox, 1u)); /* duplicate            */
    CHECK(pl_reliable_accept(&inbox, 2u));
    pl_reliable_ack(&outbox, inbox.done_id);
    CHECK(pl_reliable_pending(&outbox, pending, PL_RELIABLE_CAPACITY) == 1);
    CHECK(pending[0]->id == 3u);
    pl_reliable_ack(&outbox, 1u);  /* stale: ignored       */
    pl_reliable_ack(&outbox, 99u); /* impossible: ignored  */
    CHECK(outbox.acked_id == 2u);

    /* A receiver that never acknowledges fills the outbox. */
    int pushed = 0;
    while (pl_reliable_push(&outbox, 0u, NULL, 0) && pushed < 1000)
    {
        ++pushed;
    }
    CHECK(outbox.next_id - outbox.acked_id == PL_RELIABLE_CAPACITY);
    CHECK(!pl_reliable_push(&outbox, 0u, "x", PL_RELIABLE_MAX_BYTES + 1));
}

static void test_addresses(void)
{
    pl_net_address_t address;
    CHECK(pl_net_resolve("127.0.0.1:1234", 99, &address));
    CHECK(address.host == 0x7F000001u && address.port == 1234);
    CHECK(pl_net_resolve("127.0.0.1", 99, &address) && address.port == 99);
    CHECK(pl_net_resolve(":555", 99, &address) && address.host == 0x7F000001u);
    CHECK(!pl_net_resolve("127.0.0.1:99999", 99, &address));
    char text[32];
    pl_net_address_text(address, text, (int)sizeof(text));
    CHECK(strcmp(text, "127.0.0.1:555") == 0);
    const pl_net_address_t other =
    {
        0x7F000001u, 556
    }
    ;
    CHECK(!pl_net_address_equal(address, other));
}

static void test_loopback(void)
{
    pl_net_socket_t server;
    pl_net_socket_t client;
    CHECK(pl_net_socket_open(&server, TEST_PORT));
    CHECK(pl_net_socket_open(&client, 0));
    pl_net_address_t to;
    CHECK(pl_net_resolve("127.0.0.1", TEST_PORT, &to));

    unsigned char data[PL_PACKET_MAX_DATAGRAM];
    pl_writer_t w;
    pl_writer_init(&w, data, (int)sizeof(data));
    pl_write_u32(&w, 0x50434F32u);
    pl_write_string(&w, "hello", 200);
    CHECK(pl_net_send(&client, &to, data, w.size));

    /* Non-blocking: poll until it shows up. */
    unsigned char received[PL_PACKET_MAX_DATAGRAM];
    pl_net_address_t from =
    {
        0, 0
    }
    ;
    int size = -1;
    const double start = pl_net_time_seconds();
    while (size < 0 && pl_net_time_seconds() - start < TEST_WAIT_SECONDS)
    {
        size = pl_net_receive(&server, &from, received, (int)sizeof(received));
        if (size < 0)
        {
            pl_net_sleep_seconds(0.01);
        }
    }
    CHECK(size == w.size);
    CHECK(from.host == 0x7F000001u && from.port != 0);
    pl_reader_t r;
    pl_reader_init(&r, received, size > 0 ? size : 0);
    char text[16];
    CHECK(pl_read_u32(&r) == 0x50434F32u);
    pl_read_string(&r, text, (int)sizeof(text));
    CHECK(strcmp(text, "hello") == 0);
    CHECK(pl_net_receive(&server, &from, received, (int)sizeof(received)) == -1);

    pl_net_socket_close(&client);
    pl_net_socket_close(&server);
    CHECK(!server.open && pl_net_receive(&server, &from, received, 16) == -1);
}

static void test_clock(void)
{
    const double start = pl_net_time_seconds();
    pl_net_sleep_seconds(0.05);
    const double elapsed = pl_net_time_seconds() - start;
    CHECK(elapsed >= 0.04 && elapsed < 1.0);
}

int main(void)
{
    test_round_trip();
    test_overflow_and_bad_input();
    test_batch();
    test_reliable();
    test_addresses();
    test_loopback();
    test_clock();

    printf("%d/%d checks passed\n", checks_run - checks_failed, checks_run);
    return (checks_failed == 0) ? 0 : 1;
}
