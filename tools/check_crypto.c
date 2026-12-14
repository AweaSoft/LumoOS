#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include "../net/crypto.h"

static void random_bytes(uint8_t *data, uint32_t n)
{
    if (n) assert(RAND_bytes(data, (int)n) == 1);
}

int main(void)
{
    uint8_t key[16], iv[12], aad[80], plain[320], actual[320], expected[320], back[320];
    uint8_t tag[16], reference_tag[16], bad_tag[16], digest[32], reference_digest[32];
    struct Sha256 sha;
    EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
    assert(ctx);
    for (uint32_t test = 0; test < 200; test++) {
        uint32_t size = test < 35 ? test : (test * 37U) % sizeof(plain);
        uint32_t alen = test < 19 ? test : (test * 19U) % sizeof(aad);
        unsigned digest_len = 0;
        int outlen = 0, final_len = 0;
        random_bytes(key, sizeof(key)); random_bytes(iv, sizeof(iv)); random_bytes(aad, alen); random_bytes(plain, size);
        sha256_init(&sha);
        for (uint32_t p = 0; p < size;) {
            uint32_t n = size - p < 13 ? size - p : 13;
            sha256_update(&sha, plain + p, n);
            p += n;
        }
        sha256_final(&sha, digest);
        assert(EVP_Digest(plain, size, reference_digest, &digest_len, EVP_sha256(), 0) == 1);
        assert(digest_len == 32 && !memcmp(digest, reference_digest, 32));
        assert(EVP_EncryptInit_ex(ctx, EVP_aes_128_gcm(), 0, 0, 0) == 1);
        assert(EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_IVLEN, 12, 0) == 1);
        assert(EVP_EncryptInit_ex(ctx, 0, 0, key, iv) == 1);
        if (alen) assert(EVP_EncryptUpdate(ctx, 0, &outlen, aad, (int)alen) == 1);
        assert(EVP_EncryptUpdate(ctx, expected, &outlen, plain, (int)size) == 1 && outlen == (int)size);
        assert(EVP_EncryptFinal_ex(ctx, expected + outlen, &final_len) == 1 && final_len == 0);
        assert(EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_GET_TAG, 16, reference_tag) == 1);
        assert(aes128_gcm_encrypt(key, iv, aad, alen, plain, actual, size, tag) == 0);
        assert(!memcmp(actual, expected, size) && !memcmp(tag, reference_tag, 16));
        assert(aes128_gcm_decrypt(key, iv, aad, alen, actual, back, size, tag) == 0);
        assert(!memcmp(back, plain, size));
        memcpy(back, actual, size);
        assert(aes128_gcm_decrypt(key, iv, aad, alen, back, back, size, tag) == 0);
        assert(!memcmp(back, plain, size));
        memset(back, 0xa5, size);
        memcpy(bad_tag, tag, 16); bad_tag[test % 16] ^= 1;
        assert(aes128_gcm_decrypt(key, iv, aad, alen, actual, back, size, bad_tag) == -1);
        for (uint32_t i = 0; i < size; i++) assert(back[i] == 0xa5);
    }
    {
        static const uint8_t expected_million[32] = {0xcd,0xc7,0x6e,0x5c,0x99,0x14,0xfb,0x92,0x81,0xa1,0xc7,0xe2,0x84,0xd7,0x3e,0x67,0xf1,0x80,0x9a,0x48,0xa4,0x97,0x20,0x0e,0x04,0x6d,0x39,0xcc,0xc7,0x11,0x2c,0xd0};
        uint8_t chunk[1000];
        memset(chunk, 'a', sizeof(chunk));
        sha256_init(&sha);
        for (uint32_t i = 0; i < 1000; i++) sha256_update(&sha, chunk, sizeof(chunk));
        sha256_final(&sha, digest);
        assert(!memcmp(digest, expected_million, 32));
    }
    memset(key, 0, sizeof(key)); memset(iv, 0, sizeof(iv));
    assert(aes128_gcm_encrypt(key, iv, 0, 0, 0, 0, 0, tag) == 0);
    { const uint8_t known[16] = {0x58,0xe2,0xfc,0xce,0xfa,0x7e,0x30,0x61,0x36,0x7f,0x1d,0x57,0xa4,0xe7,0x45,0x5a}; assert(!memcmp(tag, known, 16)); }
    assert(aes128_gcm_encrypt(0, iv, 0, 0, 0, 0, 0, tag) == -1);
    EVP_CIPHER_CTX_free(ctx);
    puts("SHA-256 and AES-128-GCM: PASS (OpenSSL cross-check)");
    return 0;
}
