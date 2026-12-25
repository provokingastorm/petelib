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

    /**
     * @brief Closes a socket.  Does nothing if it is not open.
     * @param socket Socket to close.
     */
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

    /**
     * @brief Compares two addresses.
     * @param left First address.
     * @param right Second address.
     * @return true if host and port both match.
     */
    bool plib_net_address_equal(plib_net_address_t left, plib_net_address_t right);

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

    /**
     * @brief Starts writing a packet into a buffer.
     *
     * A write that does not fit is dropped and sets plib_writer_s::overflow, so check it once at
     * the end.  Integers are stored little-endian.
     * @param[out] writer Writer to initialize.
     * @param buffer Receives the packet.  Must outlive the writer.
     * @param capacity Size of `buffer` in bytes.
     */
    void plib_writer_init(plib_writer_t *writer, unsigned char *buffer, int capacity);

    /**
     * @brief Starts reading a packet.
     *
     * Reading past the end sets plib_reader_s::overflow and gives zeros, so check it once at the
     * end.
     * @param[out] reader Reader to initialize.
     * @param data The packet.  Must outlive the reader.
     * @param size Size of `data` in bytes.
     */
    void plib_reader_init(plib_reader_t *reader, const unsigned char *data, int size);

    /**
     * @brief Writes raw bytes.
     * @param writer Writer to append to.
     * @param bytes Bytes to copy.
     * @param count Number of bytes.  Nothing is written when <= 0.
     */
    void plib_write_bytes(plib_writer_t *writer, const void *bytes, int count);

    /**
     * @brief Writes an unsigned 8-bit integer.
     * @param writer Writer to append to.
     * @param value Value to write.  Higher bits are dropped.
     */
    void plib_write_u8(plib_writer_t *writer, unsigned int value);

    /**
     * @brief Writes an unsigned 16-bit integer.
     * @param writer Writer to append to.
     * @param value Value to write.  Higher bits are dropped.
     */
    void plib_write_u16(plib_writer_t *writer, unsigned int value);

    /**
     * @brief Writes an unsigned 32-bit integer.
     * @param writer Writer to append to.
     * @param value Value to write.
     */
    void plib_write_u32(plib_writer_t *writer, unsigned int value);

    /**
     * @brief Writes a signed 8-bit integer.
     * @param writer Writer to append to.
     * @param value Value to write.  Clamped to -128 .. 127.
     */
    void plib_write_i8(plib_writer_t *writer, int value);

    /**
     * @brief Writes a signed 16-bit integer.
     * @param writer Writer to append to.
     * @param value Value to write.  Clamped to -32768 .. 32767.
     */
    void plib_write_i16(plib_writer_t *writer, int value);

    /**
     * @brief Writes a 32-bit float.
     * @param writer Writer to append to.
     * @param value Value to write.
     */
    void plib_write_f32(plib_writer_t *writer, float value);

    /**
     * @brief Writes a value in 0 .. `max_value` as one byte.
     * @param writer Writer to append to.
     * @param value Value to write.  Clamped to the range.
     * @param max_value Top of the range.  Pass the same to plib_read_unit.
     */
    void plib_write_unit(plib_writer_t *writer, float value, float max_value);

    /**
     * @brief Writes a value in -`max_value` .. `max_value` as one byte.
     * @param writer Writer to append to.
     * @param value Value to write.  Clamped to the range.
     * @param max_value Top of the range.  Pass the same to plib_read_signed.
     */
    void plib_write_signed(plib_writer_t *writer, float value, float max_value);

    /**
     * @brief Writes an angle as 16 bits.
     * @param writer Writer to append to.
     * @param radians Angle in radians.  Wrapped to one turn.
     */
    void plib_write_angle(plib_writer_t *writer, float radians);

    /**
     * @brief Writes a vector as three 32-bit floats.
     * @param writer Writer to append to.
     * @param value Vector to write.
     */
    void plib_write_vec3(plib_writer_t *writer, Vector3 value);

    /**
     * @brief Writes a vector as three 16-bit fixed point numbers.
     * @param writer Writer to append to.
     * @param value Vector to write.  Each component times `scale` is rounded and clamped to -32768
     *     .. 32767.
     * @param scale Steps per unit.  Pass the same to plib_read_vec3_fixed.
     */
    void plib_write_vec3_fixed(plib_writer_t *writer, Vector3 value, float scale);

    /**
     * @brief Writes a color as four bytes (RGBA).
     * @param writer Writer to append to.
     * @param color Color to write.
     */
    void plib_write_color(plib_writer_t *writer, Color color);

    /**
     * @brief Writes a string as a length byte and its characters.
     * @param writer Writer to append to.
     * @param text String to write.  NULL writes an empty string.
     * @param max_length Longest length to write; longer strings are cut.  At most
     *     #PLIB_PACKET_MAX_STRING; negative counts as 0.
     */
    void plib_write_string(plib_writer_t *writer, const char *text, int max_length);

    /**
     * @brief Takes raw bytes from the packet without copying them.
     * @param reader Reader to advance.
     * @param count Number of bytes.
     * @return The bytes, inside the packet's own buffer, or NULL when fewer than `count` are left.
     */
    const unsigned char *plib_read_take(plib_reader_t *reader, int count);

    /**
     * @brief Reads an unsigned 8-bit integer.
     * @param reader Reader to advance.
     * @return The value, or 0 past the end.
     */
    unsigned int plib_read_u8(plib_reader_t *reader);

    /**
     * @brief Reads an unsigned 16-bit integer.
     * @param reader Reader to advance.
     * @return The value, or 0 past the end.
     */
    unsigned int plib_read_u16(plib_reader_t *reader);

    /**
     * @brief Reads an unsigned 32-bit integer.
     * @param reader Reader to advance.
     * @return The value, or 0 past the end.
     */
    unsigned int plib_read_u32(plib_reader_t *reader);

    /**
     * @brief Reads a signed 8-bit integer.
     * @param reader Reader to advance.
     * @return The value, or 0 past the end.
     */
    int plib_read_i8(plib_reader_t *reader);

    /**
     * @brief Reads a signed 16-bit integer.
     * @param reader Reader to advance.
     * @return The value, or 0 past the end.
     */
    int plib_read_i16(plib_reader_t *reader);

    /**
     * @brief Reads a 32-bit float.
     * @param reader Reader to advance.
     * @return The value, or 0 past the end or when it is not finite.
     */
    float plib_read_f32(plib_reader_t *reader);

    /**
     * @brief Reads a value written by plib_write_unit.
     * @param reader Reader to advance.
     * @param max_value Top of the range, as given to plib_write_unit.
     * @return The value, in 0 .. `max_value`.
     */
    float plib_read_unit(plib_reader_t *reader, float max_value);

    /**
     * @brief Reads a value written by plib_write_signed.
     * @param reader Reader to advance.
     * @param max_value Top of the range, as given to plib_write_signed.
     * @return The value.
     */
    float plib_read_signed(plib_reader_t *reader, float max_value);

    /**
     * @brief Reads an angle written by plib_write_angle.
     * @param reader Reader to advance.
     * @return The angle in radians, 0 .. 2 pi.
     */
    float plib_read_angle(plib_reader_t *reader);

    /**
     * @brief Reads a vector written by plib_write_vec3.
     * @param reader Reader to advance.
     * @return The vector.
     */
    Vector3 plib_read_vec3(plib_reader_t *reader);

    /**
     * @brief Reads a vector written by plib_write_vec3_fixed.
     * @param reader Reader to advance.
     * @param scale Steps per unit, as given to plib_write_vec3_fixed.  Must not be 0.
     * @return The vector.
     */
    Vector3 plib_read_vec3_fixed(plib_reader_t *reader, float scale);

    /**
     * @brief Reads a color written by plib_write_color.
     * @param reader Reader to advance.
     * @return The color.
     */
    Color plib_read_color(plib_reader_t *reader);

    /**
     * @brief Reads a string written by plib_write_string.
     * @param reader Reader to advance.
     * @param[out] out Receives the string, cut to fit and always terminated.  Empty when the
     *     packet is too short.
     * @param out_size Size of `out` in bytes.
     */
    void plib_read_string(plib_reader_t *reader, char *out, int out_size);

    /* ====================================================================== */
    /* Datagram batch                                                         */
    /* ====================================================================== */

    /**
     * @brief Sends one finished datagram of a batch.
     * @param data The datagram.  Only valid during the call.
     * @param size Size of `data` in bytes.
     * @param user The pointer given to plib_batch_begin.
     */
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

    /**
     * @brief Starts a batch, which packs chunks into as few datagrams as their order allows.
     *
     * Every datagram is the header, whole chunks, and a zero end byte.
     * @param[out] batch Batch to initialize.
     * @param header Copied to the start of every datagram.
     * @param header_size Size of `header` in bytes.  Cut to 32.
     * @param capacity Largest datagram in bytes.  <= 0 or too large means
     *     #PLIB_PACKET_MAX_DATAGRAM.
     * @param send Called with each finished datagram.
     * @param user Passed through to `send`.
     */
    void plib_batch_begin(plib_batch_t *batch, const void *header, int header_size, int capacity,
                        plib_batch_send_fn send, void *user);

    /**
     * @brief Adds a chunk, first sending the current datagram if the chunk does not fit in it.
     *
     * Chunks that are empty, overflowed or larger than plib_batch_max_chunk are silently dropped.
     * @param batch Batch to add to.
     * @param chunk Writer holding the chunk.  Its bytes are copied.
     */
    void plib_batch_add(plib_batch_t *batch, const plib_writer_t *chunk);

    /**
     * @brief Sends the current datagram if it holds any chunk.  Call after the last
     * plib_batch_add.
     * @param batch Batch to flush.
     */
    void plib_batch_flush(plib_batch_t *batch);

    /**
     * @brief Largest chunk that fits in one datagram.
     * @param batch Batch to query.
     * @return The size in bytes.
     */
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

    /**
     * @brief Empties an outbox.  The first message gets id 1.
     * @param[out] outbox Outbox to initialize.
     */
    void plib_reliable_outbox_init(plib_reliable_outbox_t *outbox);

    /**
     * @brief Queues a message until the receiver acknowledges it.
     *
     * This only stores the message: send what plib_reliable_pending returns, repeatedly, until it
     * is acknowledged.
     * @param outbox Outbox to add to.
     * @param kind Message type, chosen by the game.  Only the low 8 bits are kept.
     * @param data The payload.  Copied.
     * @param length Size of `data` in bytes, at most #PLIB_RELIABLE_MAX_BYTES.
     * @return false if the length is invalid or #PLIB_RELIABLE_CAPACITY messages are already
     *     waiting.
     */
    bool plib_reliable_push(plib_reliable_outbox_t *outbox, unsigned int kind, const void *data,
                          int length);

    /**
     * @brief Drops every message up to and including `acked_id`.
     *
     * Old ids and ids that were never sent are ignored.
     * @param outbox Outbox to update.
     * @param acked_id The receiver's plib_reliable_inbox_s::done_id.
     */
    void plib_reliable_ack(plib_reliable_outbox_t *outbox, unsigned int acked_id);

    /**
     * @brief Lists the unacknowledged messages, oldest first.
     * @param outbox Outbox to query.
     * @param[out] out Receives pointers into the outbox.
     * @param max_out Capacity of `out`.
     * @return How many were written.
     */
    int plib_reliable_pending(const plib_reliable_outbox_t *outbox, const plib_reliable_message_t **out,
                            int max_out);

    /**
     * @brief Initializes an inbox that expects message id 1.
     * @param[out] inbox Inbox to initialize.
     */
    void plib_reliable_inbox_init(plib_reliable_inbox_t *inbox);

    /**
     * @brief Decides whether to handle a received message, so each is handled once and in order.
     * @param inbox Inbox to update.
     * @param id Id of the received message.
     * @return true if it is the next message.  false for duplicates and for messages that arrived
     *     too early, which the sender will send again.
     */
    bool plib_reliable_accept(plib_reliable_inbox_t *inbox, unsigned int id);

#endif /* PETELIB_NET_NO_PACKET_API */

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_NET_H */
