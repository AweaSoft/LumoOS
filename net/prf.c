#include "crypto.h"

static void hmac(const uint8_t *key, uint32_t klen, const uint8_t *a, uint32_t alen, const uint8_t *b, uint32_t blen, const uint8_t *c, uint32_t clen, uint8_t out[32])
{
    uint8_t pad[64], digest[32];
    struct Sha256 s;
    if (klen > 64) {
        sha256_init(&s);
        sha256_update(&s, key, klen);
        sha256_final(&s, digest);
        key = digest;
        klen = 32;
    }
    for (uint32_t i = 0; i < 64; i++) pad[i] = (i < klen ? key[i] : 0) ^ 0x36;
    sha256_init(&s);
    sha256_update(&s, pad, 64);
    sha256_update(&s, a, alen);
    sha256_update(&s, b, blen);
    sha256_update(&s, c, clen);
    sha256_final(&s, out);
    for (uint32_t i = 0; i < 64; i++) pad[i] ^= 0x6a;
    sha256_init(&s);
    sha256_update(&s, pad, 64);
    sha256_update(&s, out, 32);
    sha256_final(&s, out);
    crypto_wipe(pad, sizeof(pad));
    crypto_wipe(digest, sizeof(digest));
}

int32_t tls12_prf_sha256(const uint8_t *key, uint32_t klen, const uint8_t *label, uint32_t llen, const uint8_t *seed, uint32_t slen, uint8_t *out, uint32_t n)
{
    uint8_t a[32], block[32];
    if ((!key && klen) || (!label && llen) || (!seed && slen) || (!out && n) || n > 4096) return -1;
    if (!n) return 0;
    hmac(key,klen,label,llen,seed,slen,0,0,a);
    while (n) {
        hmac(key,klen,a,32,label,llen,seed,slen,block);
        uint32_t count = n < 32 ? n : 32;
        for (uint32_t i=0; i<count; i++) out[i]=block[i];
        out += count;
        n -= count;
        hmac(key,klen,a,32,0,0,0,0,a);
    }
    crypto_wipe(a,sizeof(a));
    crypto_wipe(block,sizeof(block));
    return 0;
}
