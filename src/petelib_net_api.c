/**
 * @file petelib_net_api.c
 * @brief UDP sockets as a plugin (see petelib_net_api.h).
 */

#include <limits.h>

#include "petelib_internal.h"
#include "petelib_net_api.h"

#define ADDRESS_TEXT_SIZE 22 /* "255.255.255.255:65535" */

struct plib_net_port_s
{
    const plib_core_api_t *core;
    plib_net_socket_t socket;
};

static plib_result_t port_open(const plib_core_api_t *const core, const uint16_t port, plib_net_port_t **const out_port)
{
    if (out_port != NULL)
    {
        *out_port = NULL;
    }

    if (core == NULL || out_port == NULL)
    {
        return plib_internal_bad_call(core, PLIB_NET_API_NAME, "port_open: a pointer is NULL");
    }

    plib_net_port_t *const opened = (plib_net_port_t *)plib_internal_allocate(core, PLIB_NET_API_NAME, sizeof(*opened));

    if (opened == NULL)
    {
        return PLIB_ERROR_OUT_OF_MEMORY;
    }

    opened->core = core;

    if (!plib_net_socket_open(&opened->socket, port))
    {
        core->release(opened);
        return PLIB_ERROR_PLATFORM;
    }

    *out_port = opened;
    return PLIB_OK;
}

static void port_close(plib_net_port_t *const port)
{
    if (port != NULL)
    {
        plib_net_socket_close(&port->socket);
        port->core->release(port);
    }
}

static plib_result_t send_datagram(plib_net_port_t *const port, const plib_net_address_t *const to, const void *const data, const size_t size)
{
    if (port == NULL || to == NULL || data == NULL || size == 0 || size > INT_MAX)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    return plib_net_send(&port->socket, to, data, (int)size) ? PLIB_OK : PLIB_ERROR_PLATFORM;
}

static plib_result_t receive_datagram(plib_net_port_t *const port, plib_net_address_t *const out_from, void *const out_data, const size_t capacity, size_t *const out_size)
{
    if (out_size != NULL)
    {
        *out_size = 0;
    }

    if (port == NULL || out_from == NULL || out_data == NULL || capacity == 0 || out_size == NULL)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    const int received = plib_net_receive(&port->socket, out_from, out_data, (capacity > INT_MAX) ? INT_MAX : (int)capacity);

    if (received < 0)
    {
        return PLIB_ERROR_WOULD_BLOCK;
    }

    *out_size = (size_t)received;
    return PLIB_OK;
}

static plib_result_t resolve(const char *const text, const uint16_t default_port, plib_net_address_t *const out_address)
{
    if (out_address == NULL)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    memset(out_address, 0, sizeof(*out_address));

    if (text == NULL)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    return plib_net_resolve(text, default_port, out_address) ? PLIB_OK : PLIB_ERROR_NOT_FOUND;
}

static plib_result_t format_address(const plib_net_address_t *const address, char *const out_text, const size_t capacity)
{
    char text[ADDRESS_TEXT_SIZE];

    if (out_text == NULL || capacity == 0)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    out_text[0] = '\0';

    if (address == NULL)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    plib_net_address_text(*address, text, (int)sizeof(text));

    const size_t length = strlen(text);

    if (length >= capacity)
    {
        return PLIB_ERROR_CAPACITY;
    }

    memcpy(out_text, text, length + 1);
    return PLIB_OK;
}

static int32_t get_local_addresses(plib_net_address_t *const out_addresses, const int32_t capacity)
{
    return (out_addresses != NULL && capacity > 0) ? plib_net_local_addresses(out_addresses, capacity) : 0;
}

static const plib_net_api_t net_api = {
    .struct_size = sizeof(plib_net_api_t),
    .port_open = port_open,
    .port_close = port_close,
    .send = send_datagram,
    .receive = receive_datagram,
    .resolve = resolve,
    .format_address = format_address,
    .get_local_addresses = get_local_addresses,
};

PLIB_INTERNAL_DEFINE_PLUGIN(net, NET, net_api, NULL, 0)
