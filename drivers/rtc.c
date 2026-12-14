#include "rtc.h"

static uint8_t in8(uint16_t port)
{
    uint8_t value;
    __asm__ volatile ("inb %1,%0" : "=a"(value) : "Nd"(port));
    return value;
}

static void out8(uint16_t port, uint8_t value)
{
    __asm__ volatile ("outb %0,%1" : : "a"(value), "Nd"(port));
}

static uint8_t cmos_read(uint8_t index)
{
    out8(0x70, index);
    return in8(0x71);
}

static int32_t capture(struct RtcSnapshot *s)
{
    uint32_t flags;
    uint8_t a, b;
    __asm__ volatile ("pushfl; popl %0; cli" : "=r"(flags) : : "memory");
    a = cmos_read(0x0A);
    b = cmos_read(0x0B);
    s->status_b = b;
    s->status_d = cmos_read(0x0D);
    s->second = cmos_read(0x00);
    s->minute = cmos_read(0x02);
    s->hour = cmos_read(0x04);
    s->day = cmos_read(0x07);
    s->month = cmos_read(0x08);
    s->year = cmos_read(0x09);
    a |= cmos_read(0x0A);
    if (b != cmos_read(0x0B)) a |= 0x80U;
    __asm__ volatile ("pushl %0; popfl" : : "r"(flags) : "memory", "cc");
    return (a & 0x80U) ? -1 : 0;
}

static int32_t same(const struct RtcSnapshot *a, const struct RtcSnapshot *b)
{
    return a->second == b->second && a->minute == b->minute &&
        a->hour == b->hour && a->day == b->day &&
        a->month == b->month && a->year == b->year &&
        a->status_b == b->status_b && a->status_d == b->status_d;
}

int32_t rtc_read_utc(struct RtcUtc *out)
{
    struct RtcSnapshot a, b;
    if (!out) return -1;
    for (uint32_t i = 0; i < 10000U; i++) {
        if (capture(&a) || capture(&b) || !same(&a, &b)) continue;
        return rtc_decode_snapshot(&a, out);
    }
    return -1;
}
