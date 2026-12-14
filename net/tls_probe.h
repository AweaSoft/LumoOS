#ifndef LUMO_TLS_PROBE_H
#define LUMO_TLS_PROBE_H
#include <stdint.h>

#define TLS_PROBE_OK 0
#define TLS_PROBE_TRANSPORT (-20)
#define TLS_PROBE_FRAMING (-21)
#define TLS_PROBE_HANDSHAKE (-22)
#define TLS_PROBE_RECORD (-23)
#define TLS_PROBE_ALERT (-24)
#define TLS_PROBE_TIMEOUT (-25)
#define TLS_PROBE_PROTOCOL (-26)
#define TLS_PROBE_BUSY (-27)

typedef int32_t (*tls12_data_sink)(const uint8_t *data, uint32_t length, void *context);
/* Internal: net_owner must already be held. Requires authenticated close_notify. */
int32_t tls12_exchange_ipv4_owned(uint32_t address, uint16_t port, const char *hostname,
    const uint8_t *request, uint32_t request_length, tls12_data_sink sink, void *context, int32_t *detail);

int32_t tls12_probe_ipv4(uint32_t address, uint16_t port, const char *hostname, int32_t *detail);

#endif
