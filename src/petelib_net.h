/*
 * petelib_net.h
 * ----------------------------------------------------------------------------
 * UDP networking and packet serialization: non-blocking datagram sockets on
 * Winsock or BSD sockets, IPv4 addresses, a headless wall clock, packet
 * readers and writers, datagram batches, and a reliable message channel.
 *
 * The socket implementation is kept independent of raylib because windows.h
 * (pulled in by winsock2.h) clashes with raylib names.  Packet helpers use
 * raylib's Vector3 and Color types.  petelib_net.c defines
 * PETELIB_NET_NO_PACKET_API so its socket implementation only sees the UDP
 * declarations.
 *
 * Programs that use it link ws2_32 on Windows; petelib's CMake does that.
 * ----------------------------------------------------------------------------
 */

#ifndef PETELIB_NET_H
#define PETELIB_NET_H

#include <stdbool.h>

#ifndef PETELIB_NET_NO_PACKET_API
#include "raylib.h"
#endif

#ifdef __cplusplus
extern "C"
{
#endif

    /* An IPv4 address and port, both in host byte order. */
    typedef struct pl_net_address_s
    {
        unsigned int host;
        unsigned short port;
    }
    pl_net_address_t;

    typedef struct pl_net_socket_s
    {
        unsigned long long handle;
        bool open;
    }
    pl_net_socket_t;

    /* Opens a non-blocking UDP socket bound to `port` on every interface
     * (0 = let the system pick one), with 1 MB send and receive buffers so a
     * burst of datagrams is not dropped.  False on failure. */
    bool pl_net_socket_open(pl_net_socket_t *socket, unsigned short port);
    void pl_net_socket_close(pl_net_socket_t *socket);

    /* Sends one datagram.  False if the system refused it. */
    bool pl_net_send(pl_net_socket_t *socket, const pl_net_address_t *to, const void *data,
                     int size);

    /* Reads one waiting datagram.  Returns its size, or -1 when nothing is
     * waiting (or on error). */
    int pl_net_receive(pl_net_socket_t *socket, pl_net_address_t *from, void *buffer, int capacity);

    /* "host", "host:port", "1.2.3.4" or "1.2.3.4:port" -> address ("" and
     * ":port" mean this machine).  Uses `default_port` when none is given.
     * False if the name does not resolve. */
    bool pl_net_resolve(const char *text, unsigned short default_port, pl_net_address_t *out);

    bool pl_net_address_equal(pl_net_address_t a, pl_net_address_t b);

    /* "1.2.3.4:27960" */
    void pl_net_address_text(pl_net_address_t address, char *buffer, int buffer_size);

    /* The machine's own IPv4 addresses on the local network (loopback left
     * out), for a host's "tell your friends to join ..." line.  Returns how
     * many were written; their ports are 0. */
    int pl_net_local_addresses(pl_net_address_t *out, int capacity);

    /* Monotonic wall clock seconds and a sleep.  Unlike raylib's GetTime and
     * WaitTime they work in headless programs, which have no window. */
    double pl_net_time_seconds(void);
    void pl_net_sleep_seconds(double seconds);

#ifndef PETELIB_NET_NO_PACKET_API

#define PL_PACKET_MAX_DATAGRAM 1200 /* stays under every common MTU     */
#define PL_PACKET_MAX_STRING 255    /* strings carry a one byte length  */
#define PL_RELIABLE_CAPACITY 64     /* unacknowledged messages kept     */
#define PL_RELIABLE_MAX_BYTES 255   /* payload of one message           */

    /* ====================================================================== */
    /* Packet writer and reader                                               */
    /* ====================================================================== */

    typedef struct pl_writer_s
    {
        unsigned char *data;
        int size;
        int capacity;
        bool overflow;
    } pl_writer_t;

    typedef struct pl_reader_s
    {
        const unsigned char *data;
        int size;
        int at;
        bool overflow;
    } pl_reader_t;

    void pl_writer_init(pl_writer_t *writer, unsigned char *buffer, int capacity);
    void pl_reader_init(pl_reader_t *reader, const unsigned char *data, int size);

    void pl_write_bytes(pl_writer_t *writer, const void *bytes, int count);
    void pl_write_u8(pl_writer_t *writer, unsigned int value);
    void pl_write_u16(pl_writer_t *writer, unsigned int value);
    void pl_write_u32(pl_writer_t *writer, unsigned int value);
    void pl_write_i8(pl_writer_t *writer, int value);
    void pl_write_i16(pl_writer_t *writer, int value);
    void pl_write_f32(pl_writer_t *writer, float value);
    void pl_write_unit(pl_writer_t *writer, float value, float max_value);
    void pl_write_signed(pl_writer_t *writer, float value, float max_value);
    void pl_write_angle(pl_writer_t *writer, float radians);
    void pl_write_vec3(pl_writer_t *writer, Vector3 value);
    void pl_write_vec3_fixed(pl_writer_t *writer, Vector3 value, float scale);
    void pl_write_color(pl_writer_t *writer, Color color);
    void pl_write_string(pl_writer_t *writer, const char *text, int max_length);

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
    void pl_read_string(pl_reader_t *reader, char *out, int out_size);

    /* ====================================================================== */
    /* Datagram batch                                                         */
    /* ====================================================================== */

    typedef void (*pl_batch_send_fn)(const unsigned char *data, int size, void *user);

    typedef struct pl_batch_s
    {
        unsigned char buffer[PL_PACKET_MAX_DATAGRAM];
        pl_writer_t packet;
        unsigned char header[32];
        int header_size;
        int capacity;
        pl_batch_send_fn send;
        void *user;
        int datagrams;
    } pl_batch_t;

    void pl_batch_begin(pl_batch_t *batch, const void *header, int header_size, int capacity,
                        pl_batch_send_fn send, void *user);
    void pl_batch_add(pl_batch_t *batch, const pl_writer_t *chunk);
    void pl_batch_flush(pl_batch_t *batch);
    int pl_batch_max_chunk(const pl_batch_t *batch);

    /* ====================================================================== */
    /* Reliable channel                                                       */
    /* ====================================================================== */

    typedef struct pl_reliable_message_s
    {
        unsigned int id;
        unsigned char kind;
        int length;
        unsigned char data[PL_RELIABLE_MAX_BYTES];
    } pl_reliable_message_t;

    typedef struct pl_reliable_outbox_s
    {
        pl_reliable_message_t messages[PL_RELIABLE_CAPACITY];
        unsigned int next_id;
        unsigned int acked_id;
    } pl_reliable_outbox_t;

    typedef struct pl_reliable_inbox_s
    {
        unsigned int done_id;
    } pl_reliable_inbox_t;

    void pl_reliable_outbox_init(pl_reliable_outbox_t *outbox);
    bool pl_reliable_push(pl_reliable_outbox_t *outbox, unsigned int kind, const void *data,
                          int length);
    void pl_reliable_ack(pl_reliable_outbox_t *outbox, unsigned int acked_id);
    int pl_reliable_pending(const pl_reliable_outbox_t *outbox, const pl_reliable_message_t **out,
                            int max_out);
    void pl_reliable_inbox_init(pl_reliable_inbox_t *inbox);
    bool pl_reliable_accept(pl_reliable_inbox_t *inbox, unsigned int id);

#endif /* PETELIB_NET_NO_PACKET_API */

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_NET_H */
