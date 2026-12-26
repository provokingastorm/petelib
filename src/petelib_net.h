/**
 * @file petelib_net.h
 * @brief UDP networking.
 *
 * Non-blocking datagram sockets on Winsock or BSD sockets, IPv4 addresses and
 * a headless wall clock.  Does not need raylib.
 *
 * It also includes petelib_packet.h, which does, unless
 * `PETELIB_NET_NO_PACKET_API` is defined.
 *
 * @note Programs that use it link ws2_32 on Windows; petelib's CMake does that.
 */

#ifndef PETELIB_NET_H
#define PETELIB_NET_H

#include <stdbool.h>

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


#ifdef __cplusplus
}
#endif

#endif /* PETELIB_NET_H */

/* Outside the guard, so that the first include can leave it out. */
#ifndef PETELIB_NET_NO_PACKET_API
#include "petelib_packet.h"
#endif
