#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../drivers/rdrand.h"
static int present, calls, fail_after;
uint8_t cpu_has_rdrand(void) { return present; }
uint8_t cpu_rdrand(uint32_t *out) { calls++; if (fail_after && calls >= fail_after) return 0; *out = 0x12345678U; return 1; }
int main(void) {
    uint8_t b[9];
    assert(rdrand_fill(0,0)==0); assert(rdrand_fill(0,1)==-1);
    memset(b,0xaa,sizeof b); present=0; assert(rdrand_fill(b,sizeof b)==-1);
    for (unsigned i=0;i<sizeof b;i++) assert(b[i]==0);
    present=1; calls=0; fail_after=0; assert(rdrand_fill(b,sizeof b)==0);
    assert(calls==3 && b[0]==0x78 && b[1]==0x56 && b[2]==0x34 && b[3]==0x12 && b[8]==0x78);
    memset(b,0xaa,sizeof b); calls=0; fail_after=2; assert(rdrand_fill(b,sizeof b)==-1);
    assert(calls==11); for (unsigned i=0;i<sizeof b;i++) assert(b[i]==0);
    puts("PASS RDRAND: unsupported CPU, partial words, retry exhaustion, output wipe");
}
