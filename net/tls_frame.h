#ifndef LUMO_TLS_FRAME_H
#define LUMO_TLS_FRAME_H
#include <stdint.h>

#define TLS_FRAME_RECORD 1U
#define TLS_FRAME_HANDSHAKE 2U
#define TLS_FRAME_MORE 0
#define TLS_FRAME_COMPLETE 1
#define TLS_FRAME_INVALID (-1)
#define TLS_FRAME_STATE (-2)
#define TLS_FRAME_TOO_LARGE (-3)
#define TLS_FRAME_RECORD_MAX 16413U
#define TLS_FRAME_HANDSHAKE_MAX 65567U

struct Tls12Frame {
    uint8_t *buffer;
    uint32_t capacity;
    uint32_t have;
    uint32_t want;
    uint8_t kind;
    uint8_t state;
};

int32_t tls12_frame_init(struct Tls12Frame *frame, uint8_t kind, uint8_t *buffer, uint32_t capacity);
int32_t tls12_frame_feed(struct Tls12Frame *frame, const uint8_t *input, uint32_t length, uint32_t *consumed);
int32_t tls12_frame_release(struct Tls12Frame *frame);
void tls12_frame_clear(struct Tls12Frame *frame);

#endif
