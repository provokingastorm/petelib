/**
 * @file petelib_net_api.h
 * @brief UDP sockets as a function table.
 *
 * One thread per socket.  Turning a name into an address can take seconds.
 */

#ifndef PETELIB_NET_API_H
#define PETELIB_NET_API_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "petelib_core.h"
#include "petelib_plugin.h"

/* Only the addresses: petelib_packet.h needs raylib. */
#ifndef PETELIB_NET_NO_PACKET_API
#define PETELIB_NET_NO_PACKET_API
#include "petelib_net.h"
#undef PETELIB_NET_NO_PACKET_API
#else
#include "petelib_net.h"
#endif

#ifdef __cplusplus
extern "C"
{
#endif

#define PLIB_NET_API_NAME "plib.net"
#define PLIB_NET_API_MAJOR 1
#define PLIB_NET_API_MINOR 0

    /** @brief An open socket. */
    typedef struct plib_net_port_s plib_net_port_t;

    typedef struct plib_net_api_s
    {
        uint32_t struct_size;
        /** @brief Opens a non-blocking UDP socket.  Port 0 lets the system choose. */
        plib_result_t (*port_open)(const plib_core_api_t *core, uint16_t port, plib_net_port_t **out_port);
        void (*port_close)(plib_net_port_t *port);
        plib_result_t (*send)(plib_net_port_t *port, const plib_net_address_t *to, const void *data, size_t size);
        /**
         * @brief Reads one datagram.
         * @return PLIB_ERROR_WOULD_BLOCK when nothing is waiting.
         */
        plib_result_t (*receive)(plib_net_port_t *port, plib_net_address_t *out_from, void *out_data, size_t capacity, size_t *out_size);
        /** @brief Turns "host" or "host:port" into an address. */
        plib_result_t (*resolve)(const char *text, uint16_t default_port, plib_net_address_t *out_address);
        /** @brief Writes "1.2.3.4:27960". */
        plib_result_t (*format_address)(const plib_net_address_t *address, char *out_text, size_t capacity);
        /** @brief This computer's addresses in the local network.  @return How many were written. */
        int32_t (*get_local_addresses)(plib_net_address_t *out_addresses, int32_t capacity);
    } plib_net_api_t;

    /** @brief The table, for programs that don't use the plugin registry.  Never NULL. */
    const plib_net_api_t *plib_net_get_api(void);

    /** @brief The sockets as a plugin, for plib_plugin_add_static_v2. */
    const plib_plugin_desc_v2_t *plib_net_get_plugin_desc(void);

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_NET_API_H */
