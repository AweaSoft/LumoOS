#include "tls_record.h"
#include "crypto.h"

#define RECORD_ACTIVE 1U
#define RECORD_FAILED 255U

static void copy(uint8_t *to, const uint8_t *from, uint32_t n)
{
    for (uint32_t i = 0; i < n; i++) to[i] = from[i];
}

static void put16(uint8_t *p, uint32_t n)
{
    p[0] = (uint8_t)(n >> 8);
    p[1] = (uint8_t)n;
}

static void sequence64(uint8_t *p, uint32_t n)
{
    p[0] = 0; p[1] = 0; p[2] = 0; p[3] = 0;
    p[4] = (uint8_t)(n >> 24); p[5] = (uint8_t)(n >> 16);
    p[6] = (uint8_t)(n >> 8); p[7] = (uint8_t)n;
}

static void make_aad(uint8_t aad[13], uint32_t seq, uint8_t type, uint32_t length)
{
    sequence64(aad, seq);
    aad[8] = type; aad[9] = 3; aad[10] = 3;
    put16(aad + 11, length);
}

void tls12_record_clear(struct Tls12Record *record)
{
    if (record) crypto_wipe(record, sizeof(*record));
}

static int32_t fail(struct Tls12Record *record, int32_t result)
{
    if (record) {
        tls12_record_clear(record);
        record->state = RECORD_FAILED;
    }
    return result;
}

int32_t tls12_record_init(struct Tls12Record *record, struct Tls12Handshake *handshake)
{
    if (!record) return TLS_RECORD_INVALID;
    if (!handshake) return fail(record, TLS_RECORD_INVALID);
    tls12_record_clear(record);
    if (handshake->state != TLS_HS_STATE_WAIT_CCS || handshake->records_started) {
        tls12_handshake_clear(handshake);
        handshake->state = TLS_HS_STATE_FAILED;
        return fail(record, TLS_RECORD_STATE);
    }
    copy(record->write_key, handshake->client_key, 16);
    copy(record->read_key, handshake->server_key, 16);
    copy(record->write_iv, handshake->client_iv, 4);
    copy(record->read_iv, handshake->server_iv, 4);
    crypto_wipe(handshake->client_key, 16); crypto_wipe(handshake->server_key, 16);
    crypto_wipe(handshake->client_iv, 4); crypto_wipe(handshake->server_iv, 4);
    handshake->records_started = 1;
    record->state = RECORD_ACTIVE;
    return TLS_RECORD_OK;
}

int32_t tls12_record_seal(struct Tls12Record *record, uint8_t type,
    const uint8_t *plaintext, uint32_t length, uint8_t *wire, uint32_t capacity, uint32_t *wire_length)
{
    uint8_t nonce[12], aad[13];
    int32_t result;
    if (wire_length) *wire_length = 0;
    if (!record) return TLS_RECORD_INVALID;
    if (record->state != RECORD_ACTIVE) return fail(record, TLS_RECORD_STATE);
    if (!wire || !wire_length || (length && !plaintext) || (type != 21U && type != 22U && type != 23U) ||
        length > TLS_RECORD_PLAINTEXT_MAX || capacity < length + 29U) return fail(record, TLS_RECORD_INVALID);
    if (record->write_sequence >= TLS_RECORD_MAX_RECORDS) return fail(record, TLS_RECORD_LIMIT);
    wire[0] = type; wire[1] = 3; wire[2] = 3; put16(wire + 3, length + 24U);
    sequence64(wire + 5, record->write_sequence);
    copy(nonce, record->write_iv, 4); copy(nonce + 4, wire + 5, 8);
    make_aad(aad, record->write_sequence, type, length);
    result = aes128_gcm_encrypt(record->write_key, nonce, aad, 13, plaintext, wire + 13, length, wire + 13 + length);
    crypto_wipe(nonce, sizeof(nonce)); crypto_wipe(aad, sizeof(aad));
    if (result) { crypto_wipe(wire, length + 29U); return fail(record, TLS_RECORD_CRYPTO); }
    record->write_sequence++;
    *wire_length = length + 29U;
    return TLS_RECORD_OK;
}

int32_t tls12_record_open(struct Tls12Record *record, const uint8_t *wire, uint32_t wire_length,
    uint8_t *type, uint8_t *plaintext, uint32_t capacity, uint32_t *length)
{
    uint8_t nonce[12], aad[13];
    uint32_t payload_length, plain_length;
    int32_t result;
    if (length) *length = 0;
    if (type) *type = 0;
    if (plaintext && capacity) crypto_wipe(plaintext, capacity < TLS_RECORD_PLAINTEXT_MAX ? capacity : TLS_RECORD_PLAINTEXT_MAX);
    if (!record) return TLS_RECORD_INVALID;
    if (record->state != RECORD_ACTIVE) return fail(record, TLS_RECORD_STATE);
    if (!wire || !type || !length || wire_length < 29U || wire_length > TLS_RECORD_WIRE_MAX ||
        (wire[0] != 21U && wire[0] != 22U && wire[0] != 23U) || wire[1] != 3U || wire[2] != 3U) return fail(record, TLS_RECORD_INVALID);
    payload_length = ((uint32_t)wire[3] << 8) | wire[4];
    if (payload_length != wire_length - 5U || payload_length < 24U) return fail(record, TLS_RECORD_INVALID);
    plain_length = payload_length - 24U;
    if (plain_length > TLS_RECORD_PLAINTEXT_MAX || capacity < plain_length || (plain_length && !plaintext)) return fail(record, TLS_RECORD_INVALID);
    if (record->read_sequence >= TLS_RECORD_MAX_RECORDS) return fail(record, TLS_RECORD_LIMIT);
    copy(nonce, record->read_iv, 4); copy(nonce + 4, wire + 5, 8);
    make_aad(aad, record->read_sequence, wire[0], plain_length);
    result = aes128_gcm_decrypt(record->read_key, nonce, aad, 13, wire + 13, plaintext, plain_length, wire + 13 + plain_length);
    crypto_wipe(nonce, sizeof(nonce)); crypto_wipe(aad, sizeof(aad));
    if (result) {
        if (plaintext && plain_length) crypto_wipe(plaintext, plain_length);
        return fail(record, TLS_RECORD_AUTH);
    }
    record->read_sequence++;
    *type = wire[0]; *length = plain_length;
    return TLS_RECORD_OK;
}
