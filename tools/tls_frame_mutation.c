#include <stdint.h>
#include <stdio.h>
#include "../net/tls_frame.h"

static uint8_t storage[TLS_FRAME_HANDSHAKE_MAX];
static uint8_t input[1200];
static uint32_t seed = 0x92b31ac4;
static uint32_t next(void) { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; }

int main(void)
{
    struct Tls12Frame frame;
    for (uint32_t i=0; i<20000U; i++) {
        uint32_t n=next()%sizeof(input), used=0, pos=0;
        uint8_t kind = (next() & 1U) ? TLS_FRAME_RECORD : TLS_FRAME_HANDSHAKE;
        for (uint32_t j=0; j<n; j++) input[j]=(uint8_t)next();
        if (n>=5 && kind==TLS_FRAME_RECORD && (i&1U)) { input[0]=22;input[1]=3;input[2]=3; }
        if (tls12_frame_init(&frame,kind,storage,sizeof(storage))) return 1;
        while (pos<n) {
            uint32_t part=1U+next()%23U;
            if (part>n-pos) part=n-pos;
            int32_t r=tls12_frame_feed(&frame,input+pos,part,&used);
            if (r<0) break;
            pos+=used;
            if (r==TLS_FRAME_COMPLETE) {
                if (tls12_frame_release(&frame)) return 2;
            } else if (used!=part) return 3;
        }
        tls12_frame_clear(&frame);
    }
    puts("PASS ASan/UBSan: 20000 fragmented malformed frames");
    return 0;
}
