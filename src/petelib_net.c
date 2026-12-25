/**
 * @file petelib_net.c
 * @brief UDP sockets for Windows (Winsock 2) and everything else (BSD
 * sockets).
 *
 * The socket implementation does not need the packet API or raylib types from
 * petelib_net.h.
 */

#if !defined(_WIN32) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE /* getaddrinfo, getifaddrs under -std=c99 */
#endif

#define PETELIB_NET_NO_PACKET_API
#include "petelib_net.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOGDI
#define NOUSER
#include <winsock2.h>
#include <ws2tcpip.h>
typedef int socklen_t;
#define CLOSE_SOCKET closesocket
#else
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>
#define INVALID_SOCKET (-1)
#define CLOSE_SOCKET close
#endif

#if defined(_WIN32)
static bool started = false;

static bool startup(void)
{
    if (!started)
    {
        WSADATA data;
        if (WSAStartup(MAKEWORD(2, 2), &data) != 0)
        {
            return false;
        }
        started = true;
    }
    return true;
}
#else
static bool startup(void)
{
    return true;
}
#endif

bool plib_net_socket_open(plib_net_socket_t *const sock, const unsigned short port)
{
    memset(sock, 0, sizeof(*sock));
    if (!startup())
    {
        return false;
    }
#if defined(_WIN32)
    const SOCKET handle = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (handle == INVALID_SOCKET)
    {
        return false;
    }
#else
    const int handle = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (handle < 0)
    {
        return false;
    }
#endif

    struct sockaddr_in address;
    memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    address.sin_port = htons(port);
    if (bind(handle, (const struct sockaddr *)&address, sizeof(address)) != 0)
    {
        CLOSE_SOCKET(handle);
        return false;
    }

    /* Bigger buffers: a snapshot is a burst of several datagrams. */
    const int buffer_size = 1 << 20;
    setsockopt(handle, SOL_SOCKET, SO_RCVBUF, (const char *)&buffer_size, sizeof(buffer_size));
    setsockopt(handle, SOL_SOCKET, SO_SNDBUF, (const char *)&buffer_size, sizeof(buffer_size));

#if defined(_WIN32)
    u_long non_blocking = 1;
    if (ioctlsocket(handle, FIONBIO, &non_blocking) != 0)
    {
        CLOSE_SOCKET(handle);
        return false;
    }
#else
    const int flags = fcntl(handle, F_GETFL, 0);
    if (flags < 0 || fcntl(handle, F_SETFL, flags | O_NONBLOCK) != 0)
    {
        CLOSE_SOCKET(handle);
        return false;
    }
#endif
    sock->handle = (unsigned long long)handle;
    sock->open = true;
    return true;
}

void plib_net_socket_close(plib_net_socket_t *const sock)
{
    if (sock->open)
    {
#if defined(_WIN32)
        CLOSE_SOCKET((SOCKET)sock->handle);
#else
        CLOSE_SOCKET((int)sock->handle);
#endif
    }
    sock->open = false;
}

static struct sockaddr_in to_sockaddr(const plib_net_address_t *const address)
{
    struct sockaddr_in out;
    memset(&out, 0, sizeof(out));
    out.sin_family = AF_INET;
    out.sin_addr.s_addr = htonl(address->host);
    out.sin_port = htons(address->port);
    return out;
}

bool plib_net_send(plib_net_socket_t *const sock, const plib_net_address_t *const to,
                 const void *const data, const int size)
{
    if (!sock->open || size <= 0)
    {
        return false;
    }
    const struct sockaddr_in address = to_sockaddr(to);
#if defined(_WIN32)
    const int sent = sendto((SOCKET)sock->handle, (const char *)data, size, 0,
                            (const struct sockaddr *)&address, sizeof(address));
#else
    const int sent = (int)sendto((int)sock->handle, data, (size_t)size, 0,
                                 (const struct sockaddr *)&address, sizeof(address));
#endif
    return sent == size;
}

int plib_net_receive(plib_net_socket_t *const sock, plib_net_address_t *const from, void *const buffer,
                   const int capacity)
{
    if (!sock->open)
    {
        return -1;
    }
    struct sockaddr_in address;
    socklen_t length = sizeof(address);
#if defined(_WIN32)
    const int received = recvfrom((SOCKET)sock->handle, (char *)buffer, capacity, 0,
                                  (struct sockaddr *)&address, &length);
#else
    const int received = (int)recvfrom((int)sock->handle, buffer, (size_t)capacity, 0,
                                       (struct sockaddr *)&address, &length);
#endif
    if (received <= 0)
    {
        /* Nothing waiting, or (on Windows) the ICMP "port unreachable" a
         * vanished peer leaves behind.  Either way: nothing to read. */
        return -1;
    }
    from->host = ntohl(address.sin_addr.s_addr);
    from->port = ntohs(address.sin_port);
    return received;
}

bool plib_net_resolve(const char *const text, const unsigned short default_port,
                    plib_net_address_t *const out)
{
    if (text == NULL || !startup())
    {
        return false;
    }
    char name[256];
    snprintf(name, sizeof(name), "%s", text);
    unsigned short port = default_port;
    char *const colon = strrchr(name, ':');
    if (colon != NULL)
    {
        *colon = '\0';
        const long value = strtol(colon + 1, NULL, 10);
        if (value <= 0 || value > 65535)
        {
            return false;
        }
        port = (unsigned short)value;
    }
    if (name[0] == '\0')
    {
        snprintf(name, sizeof(name), "127.0.0.1");
    }

    struct addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    struct addrinfo *result = NULL;
    if (getaddrinfo(name, NULL, &hints, &result) != 0 || result == NULL)
    {
        return false;
    }
    const struct sockaddr_in *const address = (const struct sockaddr_in *)result->ai_addr;
    out->host = ntohl(address->sin_addr.s_addr);
    out->port = port;
    freeaddrinfo(result);
    return true;
}

bool plib_net_address_equal(const plib_net_address_t a, const plib_net_address_t b)
{
    return a.host == b.host && a.port == b.port;
}

void plib_net_address_text(const plib_net_address_t address, char *const buffer, const int buffer_size)
{
    snprintf(buffer, (size_t)buffer_size, "%u.%u.%u.%u:%u", (address.host >> 24) & 255u,
             (address.host >> 16) & 255u, (address.host >> 8) & 255u, address.host & 255u,
             (unsigned int)address.port);
}

int plib_net_local_addresses(plib_net_address_t *const out, const int capacity)
{
    int count = 0;
    if (!startup())
    {
        return 0;
    }
#if defined(_WIN32)
    char name[256];
    if (gethostname(name, sizeof(name)) != 0)
    {
        return 0;
    }
    struct addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    struct addrinfo *result = NULL;
    if (getaddrinfo(name, NULL, &hints, &result) != 0)
    {
        return 0;
    }
    for (const struct addrinfo *entry = result; entry != NULL && count < capacity;
         entry = entry->ai_next)
    {
        const struct sockaddr_in *const address = (const struct sockaddr_in *)entry->ai_addr;
        const unsigned int host = ntohl(address->sin_addr.s_addr);
        if ((host >> 24) != 127u)
        {
            out[count].host = host;
            out[count].port = 0;
            ++count;
        }
    }
    freeaddrinfo(result);
#else
    struct ifaddrs *list = NULL;
    if (getifaddrs(&list) != 0)
    {
        return 0;
    }
    for (const struct ifaddrs *entry = list; entry != NULL && count < capacity;
         entry = entry->ifa_next)
    {
        if (entry->ifa_addr == NULL || entry->ifa_addr->sa_family != AF_INET)
        {
            continue;
        }
        const struct sockaddr_in *const address = (const struct sockaddr_in *)entry->ifa_addr;
        const unsigned int host = ntohl(address->sin_addr.s_addr);
        if ((host >> 24) != 127u)
        {
            out[count].host = host;
            out[count].port = 0;
            ++count;
        }
    }
    freeifaddrs(list);
#endif
    return count;
}

double plib_net_time_seconds(void)
{
#if defined(_WIN32)
    static LARGE_INTEGER frequency;
    LARGE_INTEGER now;
    if (frequency.QuadPart == 0)
    {
        QueryPerformanceFrequency(&frequency);
    }
    QueryPerformanceCounter(&now);
    return (double)now.QuadPart / (double)frequency.QuadPart;
#else
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (double)now.tv_sec + (double)now.tv_nsec * 1.0e-9;
#endif
}

void plib_net_sleep_seconds(const double seconds)
{
    if (seconds <= 0.0)
    {
        return;
    }
#if defined(_WIN32)
    Sleep((DWORD)(seconds * 1000.0));
#else
    struct timespec wait;
    wait.tv_sec = (time_t)seconds;
    wait.tv_nsec = (long)((seconds - (double)wait.tv_sec) * 1.0e9);
    nanosleep(&wait, NULL);
#endif
}
