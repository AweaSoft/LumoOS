#include "tls_handshake.h"
#include "bearssl.h"

#define EXPECT_SERVER_HELLO 1
#define EXPECT_CERTIFICATE 2
#define EXPECT_SKE 3
#define EXPECT_DONE 4
#define EXPECT_CLIENT_FLIGHT TLS_HS_STATE_CLIENT_FLIGHT
#define EXPECT_SERVER_CCS TLS_HS_STATE_WAIT_CCS
#define EXPECT_SERVER_FINISHED 8

static uint32_t read16(const uint8_t *p) { return ((uint32_t)p[0] << 8) | p[1]; }
static uint32_t read24(const uint8_t *p) { return ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | p[2]; }
static void put16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static void put24(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 16); p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)v; }
static void copy(uint8_t *d, const uint8_t *s, uint32_t n) { for (uint32_t i = 0; i < n; i++) d[i] = s[i]; }
static uint32_t difference(const uint8_t *a, const uint8_t *b, uint32_t n) { uint32_t x = 0; for (uint32_t i = 0; i < n; i++) x |= a[i] ^ b[i]; return x; }

void tls12_handshake_clear(struct Tls12Handshake *ctx)
{
    if (ctx) crypto_wipe(ctx, sizeof(*ctx));
}

static int32_t fail(struct Tls12Handshake *ctx, int32_t code)
{
    tls12_handshake_clear(ctx);
    if (ctx) ctx->state = TLS_HS_STATE_FAILED;
    return code;
}

static uint32_t hostname_length(const char *s)
{
    uint32_t n = 0, label = 0, alpha = 0;
    if (!s) return 0;
    while (n < 254U && s[n]) {
        uint8_t c = (uint8_t)s[n];
        if (c == '.') {
            if (!label || s[n - 1] == '-') return 0;
            label = 0;
        } else {
            if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-')) return 0;
            if (!label && c == '-') return 0;
            if (++label > 63U) return 0;
            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) alpha = 1;
        }
        n++;
    }
    return n && n <= 253U && label && s[n - 1] != '-' && alpha ? n : 0;
}

int32_t tls12_handshake_start(struct Tls12Handshake *ctx, const char *hostname,
    uint8_t *message, uint32_t capacity, uint32_t *length)
{
    uint32_t n, p, ext, total;
    static const uint8_t extensions[] = {
        0x00,0x0a,0x00,0x0a,0x00,0x08,0x00,0x1d,0x00,0x17,0x00,0x18,0x00,0x19,
        0x00,0x0b,0x00,0x02,0x01,0x00,
        0x00,0x0d,0x00,0x06,0x00,0x04,0x04,0x01,0x04,0x03
    };
    if (!ctx) return TLS_HS_INVALID;
    tls12_handshake_clear(ctx);
    if (length) *length = 0;
    n = hostname_length(hostname);
    total = 4U + 2U + 32U + 1U + 2U + 6U + 2U + 2U + 9U + n + sizeof(extensions);
    if (!message || !length || !n || capacity < total) return fail(ctx, TLS_HS_INVALID);
    if (crypto_random(ctx->client_random, 32) != 0) return fail(ctx, TLS_HS_RANDOM);
    copy((uint8_t *)ctx->hostname, (const uint8_t *)hostname, n);
    ctx->hostname[n] = 0;
    p = 0;
    message[p++] = 1; put24(message + p, total - 4U); p += 3;
    message[p++] = 3; message[p++] = 3;
    copy(message + p, ctx->client_random, 32); p += 32;
    message[p++] = 0;
    put16(message + p, 6); p += 2;
    message[p++] = 0xc0; message[p++] = 0x2f;
    message[p++] = 0xc0; message[p++] = 0x2b;
    message[p++] = 0x00; message[p++] = 0xff;
    message[p++] = 1; message[p++] = 0;
    ext = 9U + n + sizeof(extensions); put16(message + p, ext); p += 2;
    put16(message + p, 0); p += 2; put16(message + p, n + 5U); p += 2;
    put16(message + p, n + 3U); p += 2; message[p++] = 0; put16(message + p, n); p += 2;
    copy(message + p, (const uint8_t *)hostname, n); p += n;
    copy(message + p, extensions, sizeof(extensions)); p += sizeof(extensions);
    if (p != total) return fail(ctx, TLS_HS_INVALID);
    sha256_init(&ctx->transcript); sha256_update(&ctx->transcript, message, p);
    ctx->state = EXPECT_SERVER_HELLO; *length = p;
    return 0;
}

static int32_t server_hello(struct Tls12Handshake *ctx, const uint8_t *p, uint32_t n)
{
    uint32_t pos, sid, exlen, seen = 0;
    if (n < 38U || p[0] != 3 || p[1] != 3) return TLS_HS_INVALID;
    copy(ctx->server_random, p + 2, 32); pos = 34; sid = p[pos++];
    if (sid > 32U || sid > n - pos || n - pos - sid < 3U) return TLS_HS_INVALID;
    pos += sid;
    ctx->suite = (uint16_t)read16(p + pos); pos += 2;
    if ((ctx->suite != 0xc02f && ctx->suite != 0xc02b) || p[pos++] != 0) return TLS_HS_INVALID;
    if (pos == n) return 0;
    if (n - pos < 2U) return TLS_HS_INVALID;
    exlen = read16(p + pos); pos += 2;
    if (exlen != n - pos) return TLS_HS_INVALID;
    while (pos < n) {
        uint32_t type, len, bit;
        if (n - pos < 4U) return TLS_HS_INVALID;
        type = read16(p + pos); len = read16(p + pos + 2); pos += 4;
        if (len > n - pos) return TLS_HS_INVALID;
        if (type == 0) { bit = 1; if (len != 0) return TLS_HS_INVALID; }
        else if (type == 11) {
            uint32_t uncompressed = 0;
            bit = 2;
            if (len < 2U || p[pos] != len - 1U) return TLS_HS_INVALID;
            for (uint32_t i = 1; i < len; i++) if (p[pos + i] == 0) uncompressed = 1;
            if (!uncompressed) return TLS_HS_INVALID;
        }
        else if (type == 0xff01) { bit = 4; if (len != 1 || p[pos] != 0) return TLS_HS_INVALID; }
        else return TLS_HS_INVALID;
        if (seen & bit) return TLS_HS_INVALID;
        seen |= bit; pos += len;
    }
    return 0;
}

static int32_t certificate(struct Tls12Handshake *ctx, const uint8_t *p, uint32_t n, int32_t *detail)
{
    struct X509Certificate chain[8];
    uint32_t pos = 3, count = 0;
    int32_t status;
    if (n < 3U || read24(p) != n - 3U) return TLS_HS_INVALID;
    while (pos < n) {
        uint32_t len;
        if (count == 8U || n - pos < 3U) return TLS_HS_INVALID;
        len = read24(p + pos); pos += 3;
        if (!len || len > 16384U || len > n - pos) return TLS_HS_INVALID;
        chain[count].der = p + pos; chain[count].length = len;
        count++; pos += len;
    }
    if (!count || n > 65563U) return TLS_HS_INVALID;
    status = x509_verify_server_qemu_rtc(ctx->hostname, chain, count, &ctx->peer_key, detail);
    if (status != X509_VERIFY_OK) { if (detail && *detail == 0) *detail = status; return TLS_HS_CERTIFICATE; }
    if ((ctx->suite == 0xc02f && ctx->peer_key.type != X509_KEY_RSA) ||
        (ctx->suite == 0xc02b && ctx->peer_key.type != X509_KEY_EC)) return TLS_HS_CERTIFICATE;
    return 0;
}

static int32_t server_key_exchange(struct Tls12Handshake *ctx, const uint8_t *p, uint32_t n)
{
    struct Sha256 hash;
    uint8_t digest[32], recovered[32] = {0};
    uint32_t siglen, valid = 0;
    if (n < 40U || p[0] != 3 || read16(p + 1) != 29 || p[3] != 32 ||
        p[36] != 4 || p[37] != (ctx->suite == 0xc02f ? 1 : 3)) return TLS_HS_INVALID;
    siglen = read16(p + 38);
    if (!siglen || siglen != n - 40U) return TLS_HS_INVALID;
    sha256_init(&hash); sha256_update(&hash, ctx->client_random, 32);
    sha256_update(&hash, ctx->server_random, 32); sha256_update(&hash, p, 36);
    sha256_final(&hash, digest);
    if (ctx->suite == 0xc02f) {
        br_rsa_public_key pk = {ctx->peer_key.first, ctx->peer_key.first_length, ctx->peer_key.second, ctx->peer_key.second_length};
        valid = br_rsa_i31_pkcs1_vrfy(p + 40, siglen, BR_HASH_OID_SHA256, 32, &pk, recovered);
        valid &= difference(digest, recovered, 32) == 0;
    } else {
        br_ec_public_key pk = {(int)ctx->peer_key.curve, ctx->peer_key.first, ctx->peer_key.first_length};
        valid = br_ecdsa_i31_vrfy_asn1(&br_ec_prime_i31, digest, 32, &pk, p + 40, siglen);
    }
    crypto_wipe(digest, sizeof(digest)); crypto_wipe(recovered, sizeof(recovered));
    if (!valid) return TLS_HS_SIGNATURE;
    copy(ctx->peer_ephemeral, p + 4, 32);
    return 0;
}

static int32_t finished_value(struct Tls12Handshake *ctx, const char *label, uint32_t label_len, uint8_t out[12])
{
    struct Sha256 snapshot = ctx->transcript;
    uint8_t digest[32];
    int32_t result;
    sha256_final(&snapshot, digest);
    result = tls12_prf_sha256(ctx->master, 48, (const uint8_t *)label, label_len, digest, 32, out, 12);
    crypto_wipe(digest, sizeof(digest));
    return result;
}

int32_t tls12_handshake_server_message(struct Tls12Handshake *ctx,
    const uint8_t *message, uint32_t length, int32_t *certificate_detail)
{
    uint32_t body;
    int32_t result;
    if (!ctx) return TLS_HS_INVALID;
    if (certificate_detail) *certificate_detail = 0;
    if (!message || length < 4U || length > 65567U) return fail(ctx, TLS_HS_INVALID);
    body = read24(message + 1);
    if (body != length - 4U) return fail(ctx, TLS_HS_INVALID);
    if (ctx->state == EXPECT_SERVER_HELLO && message[0] == 2) {
        result = server_hello(ctx, message + 4, body); if (result) return fail(ctx, result);
        ctx->state = EXPECT_CERTIFICATE;
    } else if (ctx->state == EXPECT_CERTIFICATE && message[0] == 11) {
        result = certificate(ctx, message + 4, body, certificate_detail); if (result) return fail(ctx, result);
        ctx->state = EXPECT_SKE;
    } else if (ctx->state == EXPECT_SKE && message[0] == 12) {
        result = server_key_exchange(ctx, message + 4, body); if (result) return fail(ctx, result);
        ctx->state = EXPECT_DONE;
    } else if (ctx->state == EXPECT_DONE && message[0] == 14 && body == 0) {
        ctx->state = EXPECT_CLIENT_FLIGHT;
    } else if (ctx->state == EXPECT_SERVER_FINISHED && message[0] == 20 && body == 12) {
        uint8_t expected[12];
        result = finished_value(ctx, "server finished", 15, expected);
        if (result || difference(expected, message + 4, 12)) { crypto_wipe(expected, sizeof(expected)); return fail(ctx, TLS_HS_FINISHED); }
        crypto_wipe(expected, sizeof(expected));
        crypto_wipe(ctx->master, sizeof(ctx->master));
        ctx->state = TLS_HS_STATE_READY;
    } else return fail(ctx, TLS_HS_STATE);
    sha256_update(&ctx->transcript, message, length);
    return 0;
}

int32_t tls12_handshake_client_flight(struct Tls12Handshake *ctx, uint8_t cke[37], uint8_t finished[16])
{
    uint8_t secret[32], pub[32], shared[32], seed[64], keys[40];
    int32_t result = TLS_HS_CRYPTO;
    if (!ctx) return TLS_HS_INVALID;
    if (!cke || !finished || ctx->state != EXPECT_CLIENT_FLIGHT) return fail(ctx, TLS_HS_STATE);
    if (x25519_keypair(pub, secret)) { result = TLS_HS_RANDOM; goto done; }
    if (x25519_shared(shared, secret, ctx->peer_ephemeral)) goto done;
    copy(seed, ctx->client_random, 32); copy(seed + 32, ctx->server_random, 32);
    if (tls12_prf_sha256(shared, 32, (const uint8_t *)"master secret", 13, seed, 64, ctx->master, 48)) goto done;
    copy(seed, ctx->server_random, 32); copy(seed + 32, ctx->client_random, 32);
    if (tls12_prf_sha256(ctx->master, 48, (const uint8_t *)"key expansion", 13, seed, 64, keys, 40)) goto done;
    copy(ctx->client_key, keys, 16); copy(ctx->server_key, keys + 16, 16);
    copy(ctx->client_iv, keys + 32, 4); copy(ctx->server_iv, keys + 36, 4);
    cke[0] = 16; cke[1] = 0; cke[2] = 0; cke[3] = 33; cke[4] = 32; copy(cke + 5, pub, 32);
    sha256_update(&ctx->transcript, cke, 37);
    finished[0] = 20; finished[1] = 0; finished[2] = 0; finished[3] = 12;
    if (finished_value(ctx, "client finished", 15, finished + 4)) goto done;
    sha256_update(&ctx->transcript, finished, 16);
    ctx->state = EXPECT_SERVER_CCS; result = 0;
done:
    crypto_wipe(secret, sizeof(secret)); crypto_wipe(pub, sizeof(pub)); crypto_wipe(shared, sizeof(shared));
    crypto_wipe(seed, sizeof(seed)); crypto_wipe(keys, sizeof(keys));
    if (result) { crypto_wipe(cke, 37); crypto_wipe(finished, 16); return fail(ctx, result); }
    return 0;
}

int32_t tls12_handshake_server_ccs(struct Tls12Handshake *ctx, const uint8_t *message, uint32_t length)
{
    if (!ctx) return TLS_HS_INVALID;
    if (ctx->state != EXPECT_SERVER_CCS || !message || length != 1U || message[0] != 1) return fail(ctx, TLS_HS_STATE);
    ctx->state = EXPECT_SERVER_FINISHED;
    return 0;
}
