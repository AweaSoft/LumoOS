#include "tls_probe.h"
#include "tls_handshake.h"
#include "tls_frame.h"
#include "tls_record.h"
#include "tcp_stream.h"
#include "../drivers/timer.h"

static volatile uint32_t probe_busy;
static struct Tls12Handshake handshake;
static struct Tls12Record cipher;
static struct Tls12Frame records;
static struct Tls12Frame messages;
static uint8_t record_buffer[TLS_FRAME_RECORD_MAX];
static uint8_t message_buffer[TLS_FRAME_HANDSHAKE_MAX];
static uint8_t plaintext[TLS_RECORD_PLAINTEXT_MAX];
static uint8_t outbound[TLS_RECORD_WIRE_MAX];
static uint8_t incoming[1400];
static uint8_t hello[512];
static uint8_t cke[37];
static uint8_t finished[16];
static uint8_t phase;
static uint8_t exchange_mode;
static uint8_t peer_closed;
static tls12_data_sink data_sink;
static void *sink_context;

static int32_t error(int32_t *detail, int32_t code, int32_t value)
{
    if (detail) *detail = value;
    return code;
}

static int32_t send_plain(uint8_t type, const uint8_t *bytes, uint32_t length, int32_t *detail)
{
    int32_t result;
    if (length > TLS_RECORD_PLAINTEXT_MAX) return error(detail, TLS_PROBE_PROTOCOL, -1);
    outbound[0] = type; outbound[1] = 3; outbound[2] = 3;
    outbound[3] = (uint8_t)(length >> 8); outbound[4] = (uint8_t)length;
    for (uint32_t i = 0; i < length; i++) outbound[5 + i] = bytes[i];
    result = net_stream_write(outbound, length + 5U);
    if (result) return error(detail, TLS_PROBE_TRANSPORT, result);
    return 0;
}

static int32_t send_client_flight(int32_t *detail)
{
    uint32_t wire_length;
    int32_t result;
    static const uint8_t ccs[1] = {1};
    result = tls12_handshake_client_flight(&handshake, cke, finished);
    if (result) return error(detail, TLS_PROBE_HANDSHAKE, result);
    result = send_plain(22, cke, sizeof(cke), detail);
    if (result) return result;
    result = send_plain(20, ccs, sizeof(ccs), detail);
    if (result) return result;
    result = tls12_record_init(&cipher, &handshake);
    if (result) return error(detail, TLS_PROBE_RECORD, result);
    result = tls12_record_seal(&cipher, 22, finished, sizeof(finished), outbound, sizeof(outbound), &wire_length);
    if (result) return error(detail, TLS_PROBE_RECORD, result);
    crypto_wipe(finished, sizeof(finished));
    result = net_stream_write(outbound, wire_length);
    if (result) return error(detail, TLS_PROBE_TRANSPORT, result);
    phase = 1;
    return 0;
}

static int32_t process_messages(const uint8_t *bytes, uint32_t length, int32_t *detail)
{
    uint32_t offset = 0;
    while (offset < length) {
        uint32_t consumed = 0;
        int32_t result, cert_detail = 0;
        result = tls12_frame_feed(&messages, bytes + offset, length - offset, &consumed);
        if (result < 0) return error(detail, TLS_PROBE_FRAMING, result);
        if (!consumed) return error(detail, TLS_PROBE_PROTOCOL, -2);
        offset += consumed;
        if (result == TLS_FRAME_COMPLETE) {
            result = tls12_handshake_server_message(&handshake, messages.buffer, messages.have, &cert_detail);
            if (result) return error(detail, TLS_PROBE_HANDSHAKE, cert_detail ? cert_detail : result);
            if (tls12_frame_release(&messages)) return error(detail, TLS_PROBE_FRAMING, -2);
            if (handshake.state == TLS_HS_STATE_CLIENT_FLIGHT) {
                if (phase != 0 || offset != length) return error(detail, TLS_PROBE_PROTOCOL, -3);
                result = send_client_flight(detail);
                if (result) return result;
            }
            if (handshake.state == TLS_HS_STATE_READY) {
                if (phase != 2 || offset != length) return error(detail, TLS_PROBE_PROTOCOL, -4);
                phase = 3;
            }
        }
    }
    return 0;
}

static int32_t process_record(int32_t *detail)
{
    uint8_t type = records.buffer[0], opened_type = 0;
    uint32_t length = records.have - 5U, plain_length = 0;
    const uint8_t *data = records.buffer + 5;
    int32_t result;
    if (phase == 0) {
        if (type == 21) return error(detail, TLS_PROBE_ALERT, 0);
        if (type != 22 || !length || length > TLS_RECORD_PLAINTEXT_MAX) return error(detail, TLS_PROBE_PROTOCOL, -5);
        return process_messages(data, length, detail);
    }
    if (phase == 1) {
        if (type == 21) return error(detail, TLS_PROBE_ALERT, 0);
        if (type != 20 || messages.have) return error(detail, TLS_PROBE_PROTOCOL, -6);
        result = tls12_handshake_server_ccs(&handshake, data, length);
        if (result) return error(detail, TLS_PROBE_HANDSHAKE, result);
        phase = 2;
        return 0;
    }
    if (phase != 2 && !(phase == 3 && exchange_mode && !peer_closed))
        return error(detail, TLS_PROBE_PROTOCOL, -7);
    result = tls12_record_open(&cipher, records.buffer, records.have, &opened_type, plaintext, sizeof(plaintext), &plain_length);
    if (result) return error(detail, TLS_PROBE_RECORD, result);
    if (phase == 3) {
        if (opened_type == 21) {
            if (plain_length == 2 && plaintext[0] == 1 && plaintext[1] == 0) {
                peer_closed = 1;
                return 0;
            }
            return error(detail, TLS_PROBE_ALERT, plain_length == 2 ? plaintext[1] : -1);
        }
        if (opened_type != 23) return error(detail, TLS_PROBE_PROTOCOL, -11);
        if (plain_length && data_sink(plaintext, plain_length, sink_context))
            return error(detail, TLS_PROBE_PROTOCOL, -12);
        return 0;
    }
    if (opened_type == 21) return error(detail, TLS_PROBE_ALERT, 0);
    if (opened_type != 22 || !plain_length) return error(detail, TLS_PROBE_PROTOCOL, -8);
    return process_messages(plaintext, plain_length, detail);
}

static int32_t run_tls(uint32_t address, uint16_t port, const char *hostname,
    const uint8_t *request, uint32_t request_length, tls12_data_sink sink, void *context,
    uint8_t exchange, int32_t *detail)
{
    uint32_t hello_length = 0, started, total = 0, pending_offset = 0, pending_length = 0;
    int32_t result = TLS_PROBE_PROTOCOL;
    uint8_t opened = 0;
    if (detail) *detail = 0;
    if (exchange && (!sink || !request || !request_length || request_length > TLS_RECORD_PLAINTEXT_MAX)) return TLS_PROBE_PROTOCOL;
    if (__sync_lock_test_and_set(&probe_busy, 1U)) return TLS_PROBE_BUSY;
    exchange_mode = exchange; peer_closed = 0; data_sink = sink; sink_context = context;
    crypto_wipe(&handshake, sizeof(handshake)); crypto_wipe(&cipher, sizeof(cipher));
    crypto_wipe(&records, sizeof(records)); crypto_wipe(&messages, sizeof(messages));
    phase = 0;
    result = tls12_handshake_start(&handshake, hostname, hello, sizeof(hello), &hello_length);
    if (result) { result = error(detail, TLS_PROBE_HANDSHAKE, result); goto done; }
    result = tls12_frame_init(&records, TLS_FRAME_RECORD, record_buffer, sizeof(record_buffer));
    if (result) { result = error(detail, TLS_PROBE_FRAMING, result); goto done; }
    result = tls12_frame_init(&messages, TLS_FRAME_HANDSHAKE, message_buffer, sizeof(message_buffer));
    if (result) { result = error(detail, TLS_PROBE_FRAMING, result); goto done; }
    result = exchange ? net_stream_open_ipv4_owned(address, port) : net_stream_open_ipv4(address, port);
    if (result) { result = error(detail, TLS_PROBE_TRANSPORT, result); goto done; }
    opened = 1; started = timer_get_ticks();
    result = send_plain(22, hello, hello_length, detail);
    if (result) goto done;
    while (phase != 3) {
        int32_t received;
        uint32_t offset = 0;
        if ((uint32_t)(timer_get_ticks() - started) >= 3000U || total >= 131072U) {
            result = error(detail, TLS_PROBE_TIMEOUT, 0); goto done;
        }
        received = net_stream_read(incoming, sizeof(incoming), 500U);
        if (received < 0) { result = error(detail, TLS_PROBE_TRANSPORT, received); goto done; }
        if ((uint32_t)received > 131072U - total) { result = error(detail, TLS_PROBE_TIMEOUT, 0); goto done; }
        total += (uint32_t)received;
        while (offset < (uint32_t)received) {
            uint32_t consumed = 0;
            result = tls12_frame_feed(&records, incoming + offset, (uint32_t)received - offset, &consumed);
            if (result < 0) { result = error(detail, TLS_PROBE_FRAMING, result); goto done; }
            if (!consumed) { result = error(detail, TLS_PROBE_PROTOCOL, -9); goto done; }
            offset += consumed;
            if (result == TLS_FRAME_COMPLETE) {
                result = process_record(detail);
                if (result) goto done;
                if (tls12_frame_release(&records)) { result = error(detail, TLS_PROBE_FRAMING, -3); goto done; }
                if (phase == 3 && offset != (uint32_t)received) {
                    if (!exchange) { result = error(detail, TLS_PROBE_PROTOCOL, -10); goto done; }
                    pending_offset = offset; pending_length = (uint32_t)received;
                    break;
                }
            }
        }
    }
    if (exchange) {
        uint32_t wire_length;
        static const uint8_t notify[2] = {1, 0};
        result = tls12_record_seal(&cipher, 23, request, request_length, outbound, sizeof(outbound), &wire_length);
        if (result) { result = error(detail, TLS_PROBE_RECORD, result); goto done; }
        result = net_stream_write(outbound, wire_length);
        if (result) { result = error(detail, TLS_PROBE_TRANSPORT, result); goto done; }
        started = timer_get_ticks(); total = 0;
        while (!peer_closed) {
            uint32_t offset, count;
            if ((uint32_t)(timer_get_ticks() - started) >= 6000U || total >= 262144U) {
                result = error(detail, TLS_PROBE_TIMEOUT, 0); goto done;
            }
            if (pending_length) {
                offset = pending_offset; count = pending_length;
                pending_length = pending_offset = 0;
            } else {
                int32_t n = net_stream_read(incoming, sizeof(incoming), 500U);
                if (n < 0) { result = error(detail, TLS_PROBE_TRANSPORT, n); goto done; }
                if (!n) { result = error(detail, TLS_PROBE_TRANSPORT, -1); goto done; }
                offset = 0; count = (uint32_t)n;
            }
            if (count - offset > 262144U - total) { result = error(detail, TLS_PROBE_TIMEOUT, 0); goto done; }
            total += count - offset;
            while (offset < count) {
                uint32_t consumed = 0;
                result = tls12_frame_feed(&records, incoming + offset, count - offset, &consumed);
                if (result < 0) { result = error(detail, TLS_PROBE_FRAMING, result); goto done; }
                if (!consumed) { result = error(detail, TLS_PROBE_PROTOCOL, -9); goto done; }
                offset += consumed;
                if (result == TLS_FRAME_COMPLETE) {
                    result = process_record(detail);
                    if (result) goto done;
                    if (tls12_frame_release(&records)) { result = error(detail, TLS_PROBE_FRAMING, -3); goto done; }
                    if (peer_closed && offset != count) { result = error(detail, TLS_PROBE_PROTOCOL, -13); goto done; }
                }
            }
        }
        /* The peer's authenticated close is mandatory; respond if TCP is still writable. */
        result = tls12_record_seal(&cipher, 21, notify, sizeof(notify), outbound, sizeof(outbound), &wire_length);
        if (result) { result = error(detail, TLS_PROBE_RECORD, result); goto done; }
        (void)net_stream_write(outbound, wire_length);
    }
    result = TLS_PROBE_OK;
done:
    if (opened) net_stream_abort();
    tls12_frame_clear(&records); tls12_frame_clear(&messages);
    tls12_handshake_clear(&handshake); tls12_record_clear(&cipher);
    crypto_wipe(record_buffer, sizeof(record_buffer)); crypto_wipe(message_buffer, sizeof(message_buffer));
    crypto_wipe(plaintext, sizeof(plaintext)); crypto_wipe(outbound, sizeof(outbound));
    crypto_wipe(incoming, sizeof(incoming)); crypto_wipe(hello, sizeof(hello));
    crypto_wipe(cke, sizeof(cke)); crypto_wipe(finished, sizeof(finished)); phase = 0;
    peer_closed = 0; exchange_mode = 0; data_sink = 0; sink_context = 0;
    __sync_lock_release(&probe_busy);
    return result;
}

int32_t tls12_probe_ipv4(uint32_t address, uint16_t port, const char *hostname, int32_t *detail)
{
    return run_tls(address, port, hostname, 0, 0, 0, 0, 0, detail);
}

int32_t tls12_exchange_ipv4_owned(uint32_t address, uint16_t port, const char *hostname,
    const uint8_t *request, uint32_t request_length, tls12_data_sink sink, void *context, int32_t *detail)
{
    return run_tls(address, port, hostname, request, request_length, sink, context, 1, detail);
}
