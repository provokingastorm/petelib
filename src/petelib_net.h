/**
 * @file petelib_net.h
 * @brief UDP networking and packet serialization.
 *
 * Non-blocking datagram sockets on Winsock or BSD sockets, IPv4 addresses, a
 * headless wall clock, packet readers and writers, datagram batches, and a
 * reliable message channel.
 *
 * The socket implementation is kept independent of raylib because windows.h
 * (pulled in by winsock2.h) clashes with raylib names.  Packet helpers use
 * raylib's Vector3 and Color types.  petelib_net.c defines
 * `PETELIB_NET_NO_PACKET_API` so its socket implementation only sees the UDP
 * declarations.
 *
 * @note Programs that use it link ws2_32 on Windows; petelib's CMake does that.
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

    /** @brief An IPv4 address and port, both in host byte order. */
    typedef struct plib_net_address_s
    {
        unsigned int host;
        unsigned short port;
    } plib_net_address_t;

    typedef struct plib_net_socket_s
    {
        unsigned long long handle;
        bool open;
    } plib_net_socket_t;

    /**
     * @brief Opens a non-blocking UDP socket on every interface.
     *
     * The socket gets 1 MB send and receive buffers so a burst of datagrams is not dropped.
     * @param[out] socket Socket to open.
     * @param port Port to bind (0 = let the system pick one).
     * @return true on success, false on failure.
     */
    bool plib_net_socket_open(plib_net_socket_t *socket, unsigned short port);
    void plib_net_socket_close(plib_net_socket_t *socket);

    /**
     * @brief Sends one datagram.
     * @param socket Socket to send from.
     * @param to Destination address.
     * @param data The datagram's bytes.
     * @param size Size of `data` in bytes.
     * @return false if the system refused it.
     */
    bool plib_net_send(plib_net_socket_t *socket, const plib_net_address_t *to, const void *data,
                     int size);

    /**
     * @brief Reads one waiting datagram.
     * @param socket Socket to read from.
     * @param[out] from Receives the sender's address.
     * @param[out] buffer Receives the datagram.
     * @param capacity Size of `buffer` in bytes.
     * @return The datagram's size, or -1 when nothing is waiting (or on error).
     */
    int plib_net_receive(plib_net_socket_t *socket, plib_net_address_t *from, void *buffer, int capacity);

    /**
     * @brief Turns text into an address.
     * @param text "host", "host:port", "1.2.3.4" or "1.2.3.4:port" ("" and ":port" mean this
     *     machine).
     * @param default_port Used when `text` gives no port.
     * @param[out] out Receives the address.
     * @return false if the name does not resolve.
     */
    bool plib_net_resolve(const char *text, unsigned short default_port, plib_net_address_t *out);

    bool plib_net_address_equal(plib_net_address_t a, plib_net_address_t b);

    /**
     * @brief Formats an address like "1.2.3.4:27960".
     * @param address Address to format.
     * @param[out] buffer Receives the text.
     * @param buffer_size Size of `buffer` in bytes.
     */
    void plib_net_address_text(plib_net_address_t address, char *buffer, int buffer_size);

    /**
     * @brief The machine's own IPv4 addresses on the local network (loopback left out).
     *
     * For a host's "tell your friends to join ..." line.
     * @param[out] out Receives the addresses; their ports are 0.
     * @param capacity Capacity of `out`.
     * @return How many were written.
     */
    int plib_net_local_addresses(plib_net_address_t *out, int capacity);

    /**
     * @brief Monotonic wall clock.
     *
     * Unlike raylib's GetTime it works in headless programs, which have no window.
     * @return The time in seconds.
     */
    double plib_net_time_seconds(void);

    /**
     * @brief Sleeps.
     *
     * Unlike raylib's WaitTime it works in headless programs, which have no window.
     * @param seconds Time to sleep in seconds.
     */
    void plib_net_sleep_seconds(double seconds);

#ifndef PETELIB_NET_NO_PACKET_API

#define PLIB_PACKET_MAX_DATAGRAM 1200 /**< stays under every common MTU */
#define PLIB_PACKET_MAX_STRING 255    /**< strings carry a one byte length */
#define PLIB_RELIABLE_CAPACITY 64     /**< unacknowledged messages kept */
#define PLIB_RELIABLE_MAX_BYTES 255   /**< payload of one message */

    /* ====================================================================== */
    /* Packet writer and reader                                               */
    /* ====================================================================== */

    typedef struct plib_writer_s
    {
        unsigned char *data;
        int size;
        int capacity;
        bool overflow;
    } plib_writer_t;

    typedef struct plib_reader_s
    {
        const unsigned char *data;
        int size;
        int at;
        bool overflow;
    } plib_reader_t;

    void plib_writer_init(plib_writer_t *writer, unsigned char *buffer, int capacity);
    void plib_reader_init(plib_reader_t *reader, const unsigned char *data, int size);

    void plib_write_bytes(plib_writer_t *writer, const void *bytes, int count);
    void plib_write_u8(plib_writer_t *writer, unsigned int value);
    void plib_write_u16(plib_writer_t *writer, unsigned int value);
    void plib_write_u32(plib_writer_t *writer, unsigned int value);
    void plib_write_i8(plib_writer_t *writer, int value);
    void plib_write_i16(plib_writer_t *writer, int value);
    void plib_write_f32(plib_writer_t *writer, float value);
    void plib_write_unit(plib_writer_t *writer, float value, float max_value);
    void plib_write_signed(plib_writer_t *writer, float value, float max_value);
    void plib_write_angle(plib_writer_t *writer, float radians);
    void plib_write_vec3(plib_writer_t *writer, Vector3 value);
    void plib_write_vec3_fixed(plib_writer_t *writer, Vector3 value, float scale);
    void plib_write_color(plib_writer_t *writer, Color color);
    void plib_write_string(plib_writer_t *writer, const char *text, int max_length);

    const unsigned char *plib_read_take(plib_reader_t *reader, int count);
    unsigned int plib_read_u8(plib_reader_t *reader);
    unsigned int plib_read_u16(plib_reader_t *reader);
    unsigned int plib_read_u32(plib_reader_t *reader);
    int plib_read_i8(plib_reader_t *reader);
    int plib_read_i16(plib_reader_t *reader);
    float plib_read_f32(plib_reader_t *reader);
    float plib_read_unit(plib_reader_t *reader, float max_value);
    float plib_read_signed(plib_reader_t *reader, float max_value);
    float plib_read_angle(plib_reader_t *reader);
    Vector3 plib_read_vec3(plib_reader_t *reader);
    Vector3 plib_read_vec3_fixed(plib_reader_t *reader, float scale);
    Color plib_read_color(plib_reader_t *reader);
    void plib_read_string(plib_reader_t *reader, char *out, int out_size);

    /* ====================================================================== */
    /* Datagram batch                                                         */
    /* ====================================================================== */

    typedef void (*plib_batch_send_fn)(const unsigned char *data, int size, void *user);

    typedef struct plib_batch_s
    {
        unsigned char buffer[PLIB_PACKET_MAX_DATAGRAM];
        plib_writer_t packet;
        unsigned char header[32];
        int header_size;
        int capacity;
        plib_batch_send_fn send;
        void *user;
        int datagrams;
    } plib_batch_t;

    void plib_batch_begin(plib_batch_t *batch, const void *header, int header_size, int capacity,
                        plib_batch_send_fn send, void *user);
    void plib_batch_add(plib_batch_t *batch, const plib_writer_t *chunk);
    void plib_batch_flush(plib_batch_t *batch);
    int plib_batch_max_chunk(const plib_batch_t *batch);

    /* ====================================================================== */
    /* Reliable channel                                                       */
    /* ====================================================================== */

    typedef struct plib_reliable_message_s
    {
        unsigned int id;
        unsigned char kind;
        int length;
        unsigned char data[PLIB_RELIABLE_MAX_BYTES];
    } plib_reliable_message_t;

    typedef struct plib_reliable_outbox_s
    {
        plib_reliable_message_t messages[PLIB_RELIABLE_CAPACITY];
        unsigned int next_id;
        unsigned int acked_id;
    } plib_reliable_outbox_t;

    typedef struct plib_reliable_inbox_s
    {
        unsigned int done_id;
    } plib_reliable_inbox_t;

    void plib_reliable_outbox_init(plib_reliable_outbox_t *outbox);
    bool plib_reliable_push(plib_reliable_outbox_t *outbox, unsigned int kind, const void *data,
                          int length);
    void plib_reliable_ack(plib_reliable_outbox_t *outbox, unsigned int acked_id);
    int plib_reliable_pending(const plib_reliable_outbox_t *outbox, const plib_reliable_message_t **out,
                            int max_out);
    void plib_reliable_inbox_init(plib_reliable_inbox_t *inbox);
    bool plib_reliable_accept(plib_reliable_inbox_t *inbox, unsigned int id);

#endif /* PETELIB_NET_NO_PACKET_API */

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_NET_H */
