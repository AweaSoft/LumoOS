#ifndef LUMO_TLS_HANDSHAKE_H
#define LUMO_TLS_HANDSHAKE_H
#include <stdint.h>
#include "crypto.h"
#include "x509_verify.h"

#define TLS_HS_OK 0
#define TLS_HS_INVALID (-1)
#define TLS_HS_RANDOM (-2)
#define TLS_HS_CERTIFICATE (-3)
#define TLS_HS_SIGNATURE (-4)
#define TLS_HS_CRYPTO (-5)
#define TLS_HS_STATE (-6)
#define TLS_HS_FINISHED (-7)
#define TLS_HS_STATE_FAILED 255
#define TLS_HS_STATE_CLIENT_FLIGHT 5
#define TLS_HS_STATE_READY 7
#define TLS_HS_STATE_WAIT_CCS 6

struct Tls12Handshake {
    uint8_t state;
    uint8_t records_started;
    uint16_t suite;
    char hostname[254];
    uint8_t client_random[32];
    uint8_t server_random[32];
    uint8_t peer_ephemeral[32];
    uint8_t master[48];
    uint8_t client_key[16];
    uint8_t server_key[16];
    uint8_t client_iv[4];
    uint8_t server_iv[4];
    struct X509PublicKey peer_key;
    struct Sha256 transcript;
};

int32_t tls12_handshake_start(struct Tls12Handshake *ctx, const char *hostname,
    uint8_t *message, uint32_t capacity, uint32_t *length);
int32_t tls12_handshake_server_message(struct Tls12Handshake *ctx,
    const uint8_t *message, uint32_t length, int32_t *certificate_detail);
int32_t tls12_handshake_client_flight(struct Tls12Handshake *ctx,
    uint8_t cke[37], uint8_t finished[16]);
int32_t tls12_handshake_server_ccs(struct Tls12Handshake *ctx, const uint8_t *message, uint32_t length);
void tls12_handshake_clear(struct Tls12Handshake *ctx);

#endif
