/*
 * petelib_packet.h
 * ----------------------------------------------------------------------------
 * Building and reading network packets: the parts of a game protocol that
 * are the same in every game.
 *
 * Writer and reader
 *   Little endian, bounds checked, no allocation.  Writing past the end
 *   sets `overflow` and drops the bytes; reading past the end sets
 *   `overflow` and returns zeros.  So a protocol can write or read a whole
 *   message and check the flag once at the end.  Floats that come in are
 *   never NaN or infinite.
 *
 *   Compact values for snapshots:
 *     unit     0 .. max in one byte          (health, throttle)
 *     signed   -max .. max in one byte       (stick axes)
 *     angle    a full turn in two bytes      (yaw, pitch), read as 0 .. 2 pi
 *     fixed    a Vector3 as three int16 at 1/scale steps (positions:
 *              scale 32 covers +-1 km at 3 cm)
 *
 * Batch
 *   Packs many small chunks into as few datagrams as possible.  Each
 *   datagram starts with the same header and ends with a 0 byte, so chunk
 *   type 0 is reserved for "end".  Chunks are never split, so each
 *   datagram can be read on its own, in any order, and a lost one loses
 *   only what it carried.
 *
 * Reliable channel
 *   For the few messages that must arrive (a notice, a kill confirm) over
 *   a link that loses packets.  The sender keeps each message, numbered
 *   from 1, until the receiver acknowledges it, and the game writes every
 *   unacknowledged one into each outgoing packet.  The receiver handles
 *   them strictly in order and acknowledges the last one handled.
 * ----------------------------------------------------------------------------
 */

#ifndef PETELIB_PACKET_H
#define PETELIB_PACKET_H

#include <stdbool.h>

#include "raylib.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define PL_PACKET_MAX_DATAGRAM 1200 /* stays under every common MTU     */
#define PL_PACKET_MAX_STRING 255    /* strings carry a one byte length  */
#define PL_RELIABLE_CAPACITY 64     /* unacknowledged messages kept     */
#define PL_RELIABLE_MAX_BYTES 255   /* payload of one message           */

    /* ========================================================================== */
    /* Writer and reader                                                          */
    /* ========================================================================== */

    typedef struct pl_writer_s
    {
        unsigned char *data;
        int size;
        int capacity;
        bool overflow;
    }
    pl_writer_t;

    typedef struct pl_reader_s
    {
        const unsigned char *data;
        int size;
        int at;
        bool overflow;
    }
    pl_reader_t;

    void pl_writer_init(pl_writer_t *writer, unsigned char *buffer, int capacity);
    void pl_reader_init(pl_reader_t *reader, const unsigned char *data, int size);

    void pl_write_bytes(pl_writer_t *writer, const void *bytes, int count);
    void pl_write_u8(pl_writer_t *writer, unsigned int value);
    void pl_write_u16(pl_writer_t *writer, unsigned int value);
    void pl_write_u32(pl_writer_t *writer, unsigned int value);
    void pl_write_i8(pl_writer_t *writer, int value);  /* clamped       */
    void pl_write_i16(pl_writer_t *writer, int value); /* clamped       */
    void pl_write_f32(pl_writer_t *writer, float value);
    void pl_write_unit(pl_writer_t *writer, float value, float max_value);
    void pl_write_signed(pl_writer_t *writer, float value, float max_value);
    void pl_write_angle(pl_writer_t *writer, float radians);
    void pl_write_vec3(pl_writer_t *writer, Vector3 value); /* full floats   */
    void pl_write_vec3_fixed(pl_writer_t *writer, Vector3 value, float scale);
    void pl_write_color(pl_writer_t *writer, Color color);
    /* Up to `max_length` (<= PL_PACKET_MAX_STRING) bytes of the text. */
    void pl_write_string(pl_writer_t *writer, const char *text, int max_length);

    /* The next `count` bytes in place, or NULL (and overflow) if too few. */
    const unsigned char *pl_read_take(pl_reader_t *reader, int count);
    unsigned int pl_read_u8(pl_reader_t *reader);
    unsigned int pl_read_u16(pl_reader_t *reader);
    unsigned int pl_read_u32(pl_reader_t *reader);
    int pl_read_i8(pl_reader_t *reader);
    int pl_read_i16(pl_reader_t *reader);
    float pl_read_f32(pl_reader_t *reader);
    float pl_read_unit(pl_reader_t *reader, float max_value);
    float pl_read_signed(pl_reader_t *reader, float max_value);
    float pl_read_angle(pl_reader_t *reader);
    Vector3 pl_read_vec3(pl_reader_t *reader);
    Vector3 pl_read_vec3_fixed(pl_reader_t *reader, float scale);
    Color pl_read_color(pl_reader_t *reader);
    /* Always terminates `out` (truncating to out_size - 1). */
    void pl_read_string(pl_reader_t *reader, char *out, int out_size);

    /* ========================================================================== */
    /* Batch                                                                      */
    /* ========================================================================== */

    /* Sends one finished datagram. */
    typedef void (*pl_batch_send_fn)(const unsigned char *data, int size, void *user);

    typedef struct pl_batch_s
    {
        unsigned char buffer[PL_PACKET_MAX_DATAGRAM];
        pl_writer_t packet;
        unsigned char header[32];
        int header_size;
        int capacity; /* datagram size limit               */
        pl_batch_send_fn send;
        void *user;
        int datagrams; /* sent since pl_batch_begin          */
    }
    pl_batch_t;

    /* Starts a batch whose datagrams all begin with `header` (at most 32
     * bytes) and hold at most `capacity` bytes (<= PL_PACKET_MAX_DATAGRAM). */
    void pl_batch_begin(pl_batch_t *batch, const void *header, int header_size, int capacity,
                        pl_batch_send_fn send, void *user);

    /* Appends a finished chunk, sending the current datagram first when the
     * chunk would not fit.  Empty or overflowed chunks are skipped. */
    void pl_batch_add(pl_batch_t *batch, const pl_writer_t *chunk);

    /* Sends the current datagram if it holds any chunk.  Call at the end. */
    void pl_batch_flush(pl_batch_t *batch);

    /* Largest chunk that always fits in a datagram of this batch. */
    int pl_batch_max_chunk(const pl_batch_t *batch);

    /* ========================================================================== */
    /* Reliable channel                                                           */
    /* ========================================================================== */

    typedef struct pl_reliable_message_s
    {
        unsigned int id;
        unsigned char kind; /* the game's message type           */
        int length;
        unsigned char data[PL_RELIABLE_MAX_BYTES];
    }
    pl_reliable_message_t;

    /* Sender side. */
    typedef struct pl_reliable_outbox_s
    {
        pl_reliable_message_t messages[PL_RELIABLE_CAPACITY];
        unsigned int next_id;  /* id the next message gets          */
        unsigned int acked_id; /* every id <= this has arrived      */
    }
    pl_reliable_outbox_t;

    /* Receiver side. */
    typedef struct pl_reliable_inbox_s
    {
        unsigned int done_id; /* every id <= this was handled      */
    }
    pl_reliable_inbox_t;

    void pl_reliable_outbox_init(pl_reliable_outbox_t *outbox);

    /* Queues a message.  False when it is too long, or when
     * PL_RELIABLE_CAPACITY messages are already waiting (the receiver is
     * hopelessly behind and should be timed out). */
    bool pl_reliable_push(pl_reliable_outbox_t *outbox, unsigned int kind, const void *data,
                          int length);

    /* The receiver reported every id <= acked_id handled.  Stale or
     * impossible values are ignored. */
    void pl_reliable_ack(pl_reliable_outbox_t *outbox, unsigned int acked_id);

    /* The unacknowledged messages, oldest first: writes up to `max_out`
     * pointers and returns how many. */
    int pl_reliable_pending(const pl_reliable_outbox_t *outbox, const pl_reliable_message_t **out,
                            int max_out);

    void pl_reliable_inbox_init(pl_reliable_inbox_t *inbox);

    /* True when message `id` is the next one to handle (and marks it handled).
     * False for repeats and for messages that arrived ahead of a missing one,
     * which the sender will repeat. */
    bool pl_reliable_accept(pl_reliable_inbox_t *inbox, unsigned int id);

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_PACKET_H */
