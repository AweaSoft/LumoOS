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
#define NET_TLS_UNAVAILABLE (-11)
#define NET_BUSY (-12)
#define NET_TCP_CLOSED (-13)
#define NET_RANDOM_UNAVAILABLE (-14)
#define NET_INVALID (-15)
#define NET_TLS_ERROR (-16)
#define NET_LOCATION_API (-17)
#define NET_DOWNLOAD_API (-18)
#define NET_EDIT_API (-19)
#define NET_FS_STAT_API (-20)
#define NET_CLOCK_API (-21)
#define NET_CONFIG_API (-22)
#define NET_SCREEN_SIZE_API (-23)
#define NET_BROWSER_WORKSPACE_API (-24)
#define NET_IMAGE_CODEC_API (-25)

#define NET_CONTENT_UNKNOWN 0U
#define NET_CONTENT_HTML 1U
#define NET_CONTENT_BINARY 2U
#define NET_CONTENT_AMBIGUOUS 3U

struct NetConfig {
    uint32_t ip, mask, gateway, dns;
};
int32_t net_config_validate(const struct NetConfig *config);
int32_t net_config_get(struct NetConfig *config);
int32_t net_config_set(const struct NetConfig *config);
void net_config_load(void);

struct NetHttpResult {
    char status[80];
    uint8_t body[256];
    uint32_t body_length;
    uint32_t body_total;
    uint32_t response_bytes;
    uint8_t truncated;
};

uint32_t net_http_content_kind(void);
int32_t net_http_get_location(const char *url, struct NetHttpResult *result, uint8_t *body, uint32_t capacity, char *location, uint32_t location_capacity);
int32_t net_http_get(const char *url, struct NetHttpResult *result);
int32_t net_http_get_into(const char *url, struct NetHttpResult *result, uint8_t *body, uint32_t capacity);

#endif
