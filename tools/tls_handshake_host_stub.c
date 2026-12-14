#include <stdint.h>
#include <sys/random.h>
#include "../net/tls_handshake.h"
#include "../net/tls_record.h"

static struct Tls12Handshake ctx;
static struct Tls12Record record;
struct RtcUtc test_rtc_value;
int32_t test_rtc_status;
int32_t test_rng_status;

int32_t rtc_read_utc(struct RtcUtc *out)
{
    if (test_rtc_status) return -1;
    *out = test_rtc_value;
    return 0;
}

int32_t crypto_random(uint8_t *out, uint32_t length)
{
    if (test_rng_status) return -1;
    while (length) {
        long n = getrandom(out, length, 0);
        if (n <= 0) return -1;
        out += (uint32_t)n;
        length -= (uint32_t)n;
    }
    return 0;
}

struct Tls12Handshake *test_context(void) { return &ctx; }
struct Tls12Record *test_record(void) { return &record; }
uint32_t test_state(void) { return ctx.state; }
const uint8_t *test_client_key(void) { return ctx.client_key; }
const uint8_t *test_server_key(void) { return ctx.server_key; }
const uint8_t *test_client_iv(void) { return ctx.client_iv; }
const uint8_t *test_server_iv(void) { return ctx.server_iv; }
const uint8_t *test_master(void) { return ctx.master; }
