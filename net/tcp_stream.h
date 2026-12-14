#ifndef LUMO_TCP_STREAM_H
#define LUMO_TCP_STREAM_H
#include <stdint.h>
#include "net.h"

int32_t net_stream_open_ipv4(uint32_t address, uint16_t port);
/* Internal: caller holds net_owner until stream is aborted and request completes. */
int32_t net_stream_open_ipv4_owned(uint32_t address, uint16_t port);
int32_t net_stream_write(const uint8_t *data, uint32_t length);
int32_t net_stream_read(uint8_t *data, uint32_t capacity, uint32_t timeout_ticks);
void net_stream_abort(void);

#endif
