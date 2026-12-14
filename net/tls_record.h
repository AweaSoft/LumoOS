#ifndef LUMO_TLS_RECORD_H
#define LUMO_TLS_RECORD_H
#include <stdint.h>
#include "tls_handshake.h"

#define TLS_RECORD_OK 0
#define TLS_RECORD_INVALID (-1)
#define TLS_RECORD_STATE (-2)
#define TLS_RECORD_LIMIT (-3)
#define TLS_RECORD_AUTH (-4)
#define TLS_RECORD_CRYPTO (-5)
#define TLS_RECORD_PLAINTEXT_MAX 16384U
#define TLS_RECORD_WIRE_MAX 16413U
#define TLS_RECORD_MAX_RECORDS 1048576U

struct Tls12Record {
    uint8_t state;
    uint32_t write_sequence;
    uint32_t read_sequence;
    uint8_t write_key[16];
    uint8_t read_key[16];
    uint8_t write_iv[4];
    uint8_t read_iv[4];
};

int32_t tls12_record_init(struct Tls12Record *record, struct Tls12Handshake *handshake);
int32_t tls12_record_seal(struct Tls12Record *record, uint8_t type,
    const uint8_t *plaintext, uint32_t length, uint8_t *wire, uint32_t capacity, uint32_t *wire_length);
int32_t tls12_record_open(struct Tls12Record *record, const uint8_t *wire, uint32_t wire_length,
    uint8_t *type, uint8_t *plaintext, uint32_t capacity, uint32_t *length);
void tls12_record_clear(struct Tls12Record *record);

#endif
