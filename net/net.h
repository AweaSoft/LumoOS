#ifndef LUMO_NET_H
#define LUMO_NET_H

#include <stdint.h>

#define NET_OK 0
#define NET_BAD_URL (-1)
#define NET_NO_DEVICE (-2)
#define NET_LINK_DOWN (-3)
#define NET_ARP_TIMEOUT (-4)
#define NET_DNS_TIMEOUT (-5)
#define NET_DNS_ERROR (-6)
#define NET_TCP_TIMEOUT (-7)
#define NET_TCP_RESET (-8)
#define NET_IO_ERROR (-9)
#define NET_HTTP_ERROR (-10)

struct NetHttpResult {
    char status[80];
    uint8_t body[256];
    uint32_t body_length;
    uint32_t body_total;
    uint32_t response_bytes;
    uint8_t truncated;
};

int32_t net_http_get(const char *url, struct NetHttpResult *result);
int32_t net_http_get_into(const char *url, struct NetHttpResult *result, uint8_t *body, uint32_t capacity);

#endif
