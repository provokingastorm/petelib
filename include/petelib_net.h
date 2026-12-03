/*
 * petelib_net.h
 * ----------------------------------------------------------------------------
 * The thinnest possible UDP layer: non-blocking datagram sockets on Winsock
 * or BSD sockets, IPv4 addresses, and a wall clock that works without a
 * window.
 *
 * This module does not depend on raylib, and must not: windows.h (pulled in
 * by winsock2.h) clashes with raylib names such as Rectangle, CloseWindow
 * and DrawText, so the two can never meet in one translation unit.  Packing
 * data into datagrams is petelib_packet.h's job.
 *
 * Programs that use it link ws2_32 on Windows; petelib's CMake does that.
 * ----------------------------------------------------------------------------
 */

#ifndef PETELIB_NET_H
#define PETELIB_NET_H

#include <stdbool.h>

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

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_NET_H */
