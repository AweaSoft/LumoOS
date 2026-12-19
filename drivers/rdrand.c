#include <stdint.h>
#include "rdrand.h"

#ifndef LUMO_RDRAND_TEST
static uint8_t cpu_has_rdrand(void)
{
    uint32_t before, after, eax, ebx, ecx, edx;
    /* Check that CPUID is implemented before executing it. */
    __asm__ volatile ("pushfl; popl %0" : "=r"(before));
    after = before ^ (1U << 21);
    __asm__ volatile ("pushl %0; popfl" : : "r"(after) : "cc", "memory");
    __asm__ volatile ("pushfl; popl %0" : "=r"(after));
    __asm__ volatile ("pushl %0; popfl" : : "r"(before) : "cc", "memory");
    if (((before ^ after) & (1U << 21)) == 0) return 0;
    __asm__ volatile ("cpuid" : "=a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx) : "a"(0), "c"(0));
    if (eax < 1) return 0;
    __asm__ volatile ("cpuid" : "=a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx) : "a"(1), "c"(0));
    return (uint8_t)((ecx >> 30) & 1U);
}
static uint8_t cpu_rdrand(uint32_t *out)
{
    uint32_t value; unsigned char ok;
    __asm__ volatile ("rdrand %0; setc %1" : "=r"(value), "=qm"(ok) : : "cc");
    *out = value;
    return ok;
}
#else
extern uint8_t cpu_has_rdrand(void);
extern uint8_t cpu_rdrand(uint32_t *out);
#endif

int32_t rdrand_fill(uint8_t *buffer, uint32_t length)
{
    uint32_t pos = 0;
    if (!buffer && length) return -1;
    if (!length) return 0;
    if (!cpu_has_rdrand()) goto fail;
    while (pos < length) {
        uint32_t value = 0, attempt;
        for (attempt = 0; attempt < 10; attempt++) if (cpu_rdrand(&value)) break;
        if (attempt == 10) goto fail;
        for (uint32_t i = 0; i < 4 && pos < length; i++, pos++) {
            buffer[pos] = (uint8_t)(value >> (8U * i));
        }
        value = 0;
    }
    return 0;
fail:
    /* Volatile stores keep partial entropy from surviving a failure. */
    for (uint32_t i = 0; i < length; i++) ((volatile uint8_t *)buffer)[i] = 0;
    return -1;
}
