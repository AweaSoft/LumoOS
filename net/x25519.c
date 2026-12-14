#include <stdint.h>

#include "crypto.h"

typedef int64_t gf[16];
#define CURVE25519_KEY_SIZE 32
#define CURVE25519_GF_SIZE (sizeof(gf))

static void copy_bytes(void *dst, const void *src, uint32_t n)
{
    uint8_t *d = dst;
    const uint8_t *s = src;
    while (n--) *d++ = *s++;
}

static void zero_bytes(void *dst, int value, uint32_t n)
{
    uint8_t *d = dst;
    while (n--) *d++ = (uint8_t)value;
}

static const uint8_t curve25519_basepoint[CURVE25519_KEY_SIZE] = {9};
static const gf _121665_2 = {0xDB41,1};

static void curve25519_car(gf o) {
	int64_t c;

	for (uint_fast8_t i = 0; i < 16; i++) {
		o[i] += (1LL << 16);
		c = o[i] >> 16;
		o[(i + 1) * (i < 15)] += c - 1 + 37 * (c - 1) * (i == 15);
		o[i] -= c * 65536;
	}
}

static void curve25519_sel(gf p, gf q, uint_fast8_t b) {
	int64_t t;
	int64_t c = -(int64_t)b;

	for (uint_fast8_t i = 0; i < 16; i++) {
		t = c & (p[i] ^ q[i]);
		p[i] ^= t;
		q[i] ^= t;
	}
}

static void curve25519_pack(uint8_t o[static CURVE25519_KEY_SIZE], const gf n) {
	gf t;
	copy_bytes(t, n, CURVE25519_GF_SIZE);

	curve25519_car(t);
	curve25519_car(t);
	curve25519_car(t);

	for (uint_fast8_t j = 0; j < 2; j++) {
		gf m;
		m[0] = t[0] - 0xffed;
		for(uint_fast8_t i = 1; i < 15; i++) {
			m[i] = t[i] - 0xffff - ((m[i-1] >> 16) & 1);
			m[i-1] &= 0xffff;
		}
		m[15] = t[15] - 0x7fff - ((m[14] >> 16) & 1);
		uint_fast8_t b = (m[15] >> 16) & 1;
		m[14] &= 0xffff;
		curve25519_sel(t, m, 1 - b);
        crypto_wipe(m, sizeof(m));
	}

	for (uint_fast8_t i = 0; i < 16; i++) {
		o[2 * i] = t[i] & 0xff;
		o[2 * i + 1] = (uint8_t)(t[i] >> 8);
	}
    crypto_wipe(t, sizeof(t));
}

static void curve25519_unpack(gf o, const uint8_t n[static CURVE25519_KEY_SIZE]) {
	for (uint_fast8_t i = 0; i < 16; i++) {
		o[i] = n[2 * i] + ((int64_t)n[2 * i + 1] << 8);
	}
	o[15] &= 0x7fff;
}

static void curve25519_add(gf o, const gf a, const gf b) {
	for (uint_fast8_t i = 0; i < 16; i++) {
		o[i] = a[i] + b[i];
	}
}

static void curve25519_sub(gf o, const gf a, const gf b) {
	for (uint_fast8_t i = 0; i < 16; i++) {
		o[i] = a[i] - b[i];
	}
}

static void curve25519_mul(gf o, const gf a, const gf b) {
	int64_t t[31] = {0};

	for (uint_fast8_t i = 0; i < 16; i++) {
		for (uint_fast8_t j = 0; j < 16; j++) {
			t[i + j] += a[i] * b[j];
		}
	}

	for (uint_fast8_t i = 0; i < 15; i++) {
		t[i] += 38 * t[i + 16];
	}

	copy_bytes(o, t, CURVE25519_GF_SIZE);

	curve25519_car(o);
	curve25519_car(o);
    crypto_wipe(t, sizeof(t));
}

static void curve25519_square(gf o, const gf a) {
	curve25519_mul(o, a, a);
}

static void curve25519_inv(gf o, const gf i) {
	gf c;
	copy_bytes(c, i, CURVE25519_GF_SIZE);

	for (int_fast16_t a = 253; a >= 0; a--) {
		curve25519_square(c, c);
		if (a != 2 && a != 4) {
			curve25519_mul(c, c, i);
		}
	}
	copy_bytes(o, c, CURVE25519_GF_SIZE);
    crypto_wipe(c, sizeof(c));
}

static void curve25519_scalarmult(
	uint8_t result[static CURVE25519_KEY_SIZE],
	const uint8_t priv_key[static CURVE25519_KEY_SIZE],
	const uint8_t basepoint[static CURVE25519_KEY_SIZE]
) {
	uint8_t priv_key_m[CURVE25519_KEY_SIZE];
	int64_t x[80];

	gf a, b, c, d, e, f;

	copy_bytes(priv_key_m, priv_key, 32);
	priv_key_m[31] = (priv_key[31] & 127) | 64;
	priv_key_m[0] &= 248;

	curve25519_unpack(x, basepoint);

	zero_bytes(a, 0, CURVE25519_GF_SIZE);
	copy_bytes(b, x, CURVE25519_GF_SIZE);
	zero_bytes(c, 0, CURVE25519_GF_SIZE);
	zero_bytes(d, 0, CURVE25519_GF_SIZE);
	a[0] = 1;
	d[0] = 1;

	for (int_fast16_t i = 254; i >= 0; i--) {

		uint_fast8_t r = (priv_key_m[i >> 3] >> (i & 7)) & 1;

		curve25519_sel(a, b, r);
		curve25519_sel(c, d, r);

		curve25519_add(e, a, c);
		curve25519_sub(a, a, c);
		curve25519_add(c, b, d);
		curve25519_sub(b, b, d);
		curve25519_square(d, e);
		curve25519_square(f, a);
		curve25519_mul(a, c, a);
		curve25519_mul(c, b, e);
		curve25519_add(e, a, c);
		curve25519_sub(a, a, c);
		curve25519_square(b, a);
		curve25519_sub(c, d, f);
		curve25519_mul(a, c, _121665_2);
		curve25519_add(a, a, d);
		curve25519_mul(c, c, a);
		curve25519_mul(a, d, f);
		curve25519_mul(d, b, x);
		curve25519_square(b, e);

		curve25519_sel(a, b, r);
		curve25519_sel(c, d, r);
	}

	copy_bytes(x + 16, a, CURVE25519_GF_SIZE);
	copy_bytes(x + 32, c, CURVE25519_GF_SIZE);
	copy_bytes(x + 48, b, CURVE25519_GF_SIZE);
	copy_bytes(x + 64, d, CURVE25519_GF_SIZE);

	curve25519_inv(x + 32, x + 32);
	curve25519_mul(x + 16, x + 16, x + 32);
	curve25519_pack(result, x + 16);
    crypto_wipe(priv_key_m, sizeof(priv_key_m));
    crypto_wipe(x, sizeof(x));
    crypto_wipe(a, sizeof(a));
    crypto_wipe(b, sizeof(b));
    crypto_wipe(c, sizeof(c));
    crypto_wipe(d, sizeof(d));
    crypto_wipe(e, sizeof(e));
    crypto_wipe(f, sizeof(f));
}

int32_t x25519_public(uint8_t out[32], const uint8_t secret[32])
{
    if (!out || !secret) return -1;
    curve25519_scalarmult(out, secret, curve25519_basepoint);
    return 0;
}

int32_t x25519_shared(uint8_t out[32], const uint8_t secret[32], const uint8_t peer[32])
{
    uint8_t any = 0;
    if (!out || !secret || !peer) return -1;
    curve25519_scalarmult(out, secret, peer);
    for (uint32_t i = 0; i < 32; i++) any |= out[i];
    if (!any) { crypto_wipe(out, 32); return -1; }
    return 0;
}

int32_t x25519_keypair(uint8_t public_key[32], uint8_t secret_key[32])
{
    int32_t result;
    uintptr_t a = (uintptr_t)public_key, b = (uintptr_t)secret_key;
    if (!public_key || !secret_key || (a <= b ? b - a < 32 : a - b < 32)) return -1;
    result = crypto_random(secret_key, 32);
    if (result != 0) {
        crypto_wipe(secret_key, 32);
        crypto_wipe(public_key, 32);
        return result;
    }
    return x25519_public(public_key, secret_key);
}
