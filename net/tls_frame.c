#include "tls_frame.h"
#include "crypto.h"

#define FRAME_ACTIVE 1U
#define FRAME_COMPLETE 2U
#define FRAME_FAILED 255U

void tls12_frame_clear(struct Tls12Frame *frame)
{
    if (!frame) return;
    if (frame->buffer && frame->have <= frame->capacity) crypto_wipe(frame->buffer, frame->have);
    crypto_wipe(frame, sizeof(*frame));
}

static int32_t fail(struct Tls12Frame *frame, int32_t error)
{
    tls12_frame_clear(frame);
    if (frame) frame->state = FRAME_FAILED;
    return error;
}

int32_t tls12_frame_init(struct Tls12Frame *frame, uint8_t kind, uint8_t *buffer, uint32_t capacity)
{
    uint32_t header;
    if (!frame) return TLS_FRAME_INVALID;
    crypto_wipe(frame, sizeof(*frame));
    if (kind == TLS_FRAME_RECORD) header = 5;
    else if (kind == TLS_FRAME_HANDSHAKE) header = 4;
    else return fail(frame, TLS_FRAME_INVALID);
    if (!buffer || capacity < header) return fail(frame, TLS_FRAME_INVALID);
    frame->buffer = buffer; frame->capacity = capacity;
    frame->kind = kind; frame->want = header; frame->state = FRAME_ACTIVE;
    return TLS_FRAME_MORE;
}

int32_t tls12_frame_feed(struct Tls12Frame *frame, const uint8_t *input, uint32_t length, uint32_t *consumed)
{
    uint32_t used = 0, header, maximum;
    if (consumed) *consumed = 0;
    if (!frame) return TLS_FRAME_INVALID;
    if (frame->state != FRAME_ACTIVE) return fail(frame, TLS_FRAME_STATE);
    if (!consumed || (length && !input)) return fail(frame, TLS_FRAME_INVALID);
    header = frame->kind == TLS_FRAME_RECORD ? 5U : 4U;
    maximum = frame->kind == TLS_FRAME_RECORD ? TLS_FRAME_RECORD_MAX : TLS_FRAME_HANDSHAKE_MAX;
    while (used < length && frame->have < frame->want) {
        frame->buffer[frame->have++] = input[used++];
        if (frame->have == header && frame->want == header) {
            uint32_t total;
            if (frame->kind == TLS_FRAME_RECORD) {
                uint8_t type = frame->buffer[0];
                if ((type != 20U && type != 21U && type != 22U && type != 23U) || frame->buffer[1] != 3U || frame->buffer[2] != 3U)
                    return fail(frame, TLS_FRAME_INVALID);
                total = 5U + ((uint32_t)frame->buffer[3] << 8) + frame->buffer[4];
            } else {
                total = 4U + ((uint32_t)frame->buffer[1] << 16) + ((uint32_t)frame->buffer[2] << 8) + frame->buffer[3];
            }
            if (total > maximum || total > frame->capacity) return fail(frame, TLS_FRAME_TOO_LARGE);
            frame->want = total;
        }
    }
    *consumed = used;
    if (frame->have == frame->want && frame->have >= header) {
        frame->state = FRAME_COMPLETE;
        return TLS_FRAME_COMPLETE;
    }
    return TLS_FRAME_MORE;
}

int32_t tls12_frame_release(struct Tls12Frame *frame)
{
    if (!frame) return TLS_FRAME_INVALID;
    if (frame->state != FRAME_COMPLETE) return fail(frame, TLS_FRAME_STATE);
    crypto_wipe(frame->buffer, frame->have);
    frame->have = 0;
    frame->want = frame->kind == TLS_FRAME_RECORD ? 5U : 4U;
    frame->state = FRAME_ACTIVE;
    return TLS_FRAME_MORE;
}
