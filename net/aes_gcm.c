#include "crypto.h"

static uint8_t gf_mul(uint8_t a, uint8_t b)
{
    uint8_t r = 0;
    for (uint32_t i = 0; i < 8; i++) {
        r ^= a & (uint8_t)(0U - (b & 1U));
        a = (uint8_t)((a << 1) ^ (0x1bU & (0U - (a >> 7))));
        b >>= 1;
    }
    return r;
}

static uint8_t rot8(uint8_t v, uint32_t n) { return (uint8_t)((v << n) | (v >> (8U - n))); }

static uint8_t sbox(uint8_t x)
{
    uint8_t x2 = gf_mul(x, x);
    uint8_t x4 = gf_mul(x2, x2);
    uint8_t x8 = gf_mul(x4, x4);
    uint8_t x16 = gf_mul(x8, x8);
    uint8_t x32 = gf_mul(x16, x16);
    uint8_t x64 = gf_mul(x32, x32);
    uint8_t x128 = gf_mul(x64, x64);
    uint8_t y = gf_mul(gf_mul(gf_mul(x2, x4), gf_mul(x8, x16)), gf_mul(gf_mul(x32, x64), x128));
    return (uint8_t)(y ^ rot8(y, 1) ^ rot8(y, 2) ^ rot8(y, 3) ^ rot8(y, 4) ^ 0x63U);
}

static void aes_expand(const uint8_t key[16], uint8_t rounds[176])
{
    uint8_t rcon = 1;
    for (uint32_t i = 0; i < 16; i++) rounds[i] = key[i];
    for (uint32_t i = 16; i < 176; i += 4) {
        uint8_t t[4];
        for (uint32_t j = 0; j < 4; j++) t[j] = rounds[i - 4 + j];
        if ((i & 15U) == 0) {
            uint8_t v = t[0];
            t[0] = (uint8_t)(sbox(t[1]) ^ rcon);
            t[1] = sbox(t[2]); t[2] = sbox(t[3]); t[3] = sbox(v);
            rcon = gf_mul(rcon, 2);
        }
        for (uint32_t j = 0; j < 4; j++) rounds[i + j] = rounds[i - 16 + j] ^ t[j];
        crypto_wipe(t, sizeof(t));
    }
}

static void aes_block(const uint8_t rounds[176], const uint8_t in[16], uint8_t out[16])
{
    uint8_t s[16], t[16];
    for (uint32_t i = 0; i < 16; i++) s[i] = in[i] ^ rounds[i];
    for (uint32_t r = 1; r <= 10; r++) {
        for (uint32_t row = 0; row < 4; row++)
            for (uint32_t col = 0; col < 4; col++) t[4 * col + row] = sbox(s[4 * ((col + row) & 3U) + row]);
        if (r < 10) for (uint32_t col = 0; col < 4; col++) {
            uint32_t i = 4 * col;
            uint8_t a = t[i], b = t[i + 1], c = t[i + 2], d = t[i + 3];
            s[i] = gf_mul(a, 2) ^ gf_mul(b, 3) ^ c ^ d;
            s[i + 1] = a ^ gf_mul(b, 2) ^ gf_mul(c, 3) ^ d;
            s[i + 2] = a ^ b ^ gf_mul(c, 2) ^ gf_mul(d, 3);
            s[i + 3] = gf_mul(a, 3) ^ b ^ c ^ gf_mul(d, 2);
        } else for (uint32_t i = 0; i < 16; i++) s[i] = t[i];
        for (uint32_t i = 0; i < 16; i++) s[i] ^= rounds[r * 16 + i];
    }
    for (uint32_t i = 0; i < 16; i++) out[i] = s[i];
    crypto_wipe(s, sizeof(s)); crypto_wipe(t, sizeof(t));
}

static void ghash_mul(uint8_t x[16], const uint8_t h[16])
{
    uint8_t z[16] = {0}, v[16];
    for (uint32_t i = 0; i < 16; i++) v[i] = h[i];
    for (uint32_t i = 0; i < 128; i++) {
        uint8_t mask = (uint8_t)(0U - ((x[i / 8] >> (7 - (i & 7U))) & 1U));
        uint8_t low = v[15] & 1U;
        for (uint32_t j = 0; j < 16; j++) z[j] ^= v[j] & mask;
        for (uint32_t j = 15; j > 0; j--) v[j] = (uint8_t)((v[j] >> 1) | (v[j - 1] << 7));
        v[0] = (uint8_t)((v[0] >> 1) ^ (0xe1U & (0U - low)));
    }
    for (uint32_t i = 0; i < 16; i++) x[i] = z[i];
    crypto_wipe(z, sizeof(z)); crypto_wipe(v, sizeof(v));
}

static void ghash_data(uint8_t state[16], const uint8_t h[16], const uint8_t *data, uint32_t length)
{
    while (length) {
        uint32_t n = length < 16 ? length : 16;
        for (uint32_t i = 0; i < n; i++) state[i] ^= data[i];
        ghash_mul(state, h);
        data += n; length -= n;
    }
}

static void put32(uint8_t *p, uint32_t x) { p[0] = (uint8_t)(x >> 24); p[1] = (uint8_t)(x >> 16); p[2] = (uint8_t)(x >> 8); p[3] = (uint8_t)x; }

static void auth_tag(const uint8_t rounds[176], const uint8_t iv[12], const uint8_t *aad, uint32_t aad_length, const uint8_t *data, uint32_t length, uint8_t tag[16])
{
    uint8_t zero[16] = {0}, h[16], s[16] = {0}, j[16] = {0}, mask[16], lengths[16];
    aes_block(rounds, zero, h);
    ghash_data(s, h, aad, aad_length);
    ghash_data(s, h, data, length);
    put32(lengths, aad_length >> 29); put32(lengths + 4, aad_length << 3);
    put32(lengths + 8, length >> 29); put32(lengths + 12, length << 3);
    for (uint32_t i = 0; i < 16; i++) s[i] ^= lengths[i];
    ghash_mul(s, h);
    for (uint32_t i = 0; i < 12; i++) j[i] = iv[i];
    j[15] = 1;
    aes_block(rounds, j, mask);
    for (uint32_t i = 0; i < 16; i++) tag[i] = s[i] ^ mask[i];
    crypto_wipe(h, sizeof(h)); crypto_wipe(s, sizeof(s)); crypto_wipe(mask, sizeof(mask)); crypto_wipe(j, sizeof(j));
}

static void crypt_data(const uint8_t rounds[176], const uint8_t iv[12], const uint8_t *in, uint8_t *out, uint32_t length)
{
    uint8_t counter[16] = {0}, stream[16];
    uint32_t value = 1;
    for (uint32_t i = 0; i < 12; i++) counter[i] = iv[i];
    while (length) {
        uint32_t n = length < 16 ? length : 16;
        put32(counter + 12, ++value);
        aes_block(rounds, counter, stream);
        for (uint32_t i = 0; i < n; i++) out[i] = in[i] ^ stream[i];
        in += n; out += n; length -= n;
    }
    crypto_wipe(counter, sizeof(counter)); crypto_wipe(stream, sizeof(stream));
}

int32_t aes128_gcm_encrypt(const uint8_t key[16], const uint8_t iv[12], const uint8_t *aad, uint32_t aad_length, const uint8_t *in, uint8_t *out, uint32_t length, uint8_t tag[16])
{
    uint8_t rounds[176];
    if (!key || !iv || !tag || (aad_length && !aad) || (length && (!in || !out))) return -1;
    aes_expand(key, rounds);
    crypt_data(rounds, iv, in, out, length);
    auth_tag(rounds, iv, aad, aad_length, out, length, tag);
    crypto_wipe(rounds, sizeof(rounds));
    return 0;
}

int32_t aes128_gcm_decrypt(const uint8_t key[16], const uint8_t iv[12], const uint8_t *aad, uint32_t aad_length, const uint8_t *in, uint8_t *out, uint32_t length, const uint8_t tag[16])
{
    uint8_t rounds[176], expected[16], diff = 0;
    if (!key || !iv || !tag || (aad_length && !aad) || (length && (!in || !out))) return -1;
    aes_expand(key, rounds);
    auth_tag(rounds, iv, aad, aad_length, in, length, expected);
    for (uint32_t i = 0; i < 16; i++) diff |= expected[i] ^ tag[i];
    if (!diff) crypt_data(rounds, iv, in, out, length);
    crypto_wipe(rounds, sizeof(rounds)); crypto_wipe(expected, sizeof(expected));
    return diff ? -1 : 0;
}
