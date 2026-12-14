#ifndef LUMO_CRYPTO_H
#define LUMO_CRYPTO_H
#include <stdint.h>
struct Sha256 {
    uint32_t h[8];
    uint32_t count_lo;
    uint32_t count_hi;
    uint32_t used;
    uint8_t block[64];
};
void sha256_init(struct Sha256 *ctx);
void sha256_update(struct Sha256 *ctx, const void *data, uint32_t length);
void sha256_final(struct Sha256 *ctx, uint8_t digest[32]);
int32_t aes128_gcm_encrypt(const uint8_t key[16], const uint8_t iv[12], const uint8_t *aad, uint32_t aad_length, const uint8_t *in, uint8_t *out, uint32_t length, uint8_t tag[16]);
int32_t aes128_gcm_decrypt(const uint8_t key[16], const uint8_t iv[12], const uint8_t *aad, uint32_t aad_length, const uint8_t *in, uint8_t *out, uint32_t length, const uint8_t tag[16]);
void crypto_wipe(void *data, uint32_t size);
int32_t crypto_random(uint8_t *buffer, uint32_t length);
int32_t x25519_public(uint8_t out[32], const uint8_t secret[32]);
int32_t x25519_shared(uint8_t out[32], const uint8_t secret[32], const uint8_t peer[32]);
int32_t x25519_keypair(uint8_t public_key[32], uint8_t secret_key[32]);
int32_t tls12_prf_sha256(const uint8_t *key, uint32_t key_len, const uint8_t *label, uint32_t label_len, const uint8_t *seed, uint32_t seed_len, uint8_t *out, uint32_t out_len);
#endif
