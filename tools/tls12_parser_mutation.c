#include <stdint.h>
#include <stdio.h>
#include "../net/tls_handshake.h"

static uint32_t rng = 0xb647d293;
static uint32_t next(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }

int main(void)
{
    struct Tls12Handshake ctx;
    uint8_t hello[512], message[256];
    uint32_t length;
    int32_t detail;
    for (uint32_t iteration = 0; iteration < 12000U; iteration++) {
        uint32_t body = 38U + next() % 160U;
        if (tls12_handshake_start(&ctx, "test.invalid", hello, sizeof(hello), &length)) return 1;
        for (uint32_t i = 0; i < body + 4U; i++) message[i] = (uint8_t)next();
        message[0] = 2; message[1] = 0; message[2] = (uint8_t)(body >> 8); message[3] = (uint8_t)body;
        message[4] = 3; message[5] = 3;
        message[38] = (uint8_t)(next() % 36U);
        tls12_handshake_server_message(&ctx, message, body + 4U, &detail);
        tls12_handshake_clear(&ctx);
    }
    puts("PASS ASan/UBSan: 12000 mutated ServerHello messages");
    return 0;
}
