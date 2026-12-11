#include <stdint.h>
#include "timer.h"

static volatile uint32_t ticks;
static volatile uint32_t seconds_of_day;
static uint32_t subsecond;

static uint8_t inb(uint16_t port)
{
    uint8_t value;
    __asm__ volatile ("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static void outb(uint16_t port, uint8_t value)
{
    __asm__ volatile ("outb %0, %1" : : "a"(value), "Nd"(port));
}

static uint8_t rtc_read(uint8_t reg)
{
    outb(0x70, reg);
    return inb(0x71);
}

static uint8_t bcd_to_binary(uint8_t value)
{
    return (uint8_t)((value & 0x0F) + (value >> 4) * 10);
}

static uint32_t rtc_seconds(void)
{
    uint8_t second = 0;
    uint8_t minute = 0;
    uint8_t hour = 0;
    uint8_t status;
    uint8_t pm;
    uint8_t valid = 0;

    for (uint32_t i = 0; i < 100000; i++) {
        if (rtc_read(0x0A) & 0x80) continue;
        second = rtc_read(0x00);
        minute = rtc_read(0x02);
        hour = rtc_read(0x04);
        if ((rtc_read(0x0A) & 0x80) == 0 && second == rtc_read(0x00)) {
            valid = 1;
            break;
        }
    }
    if (!valid) return 0;

    status = rtc_read(0x0B);
    pm = hour & 0x80;
    hour &= 0x7F;
    if ((status & 0x04) == 0) {
        second = bcd_to_binary(second);
        minute = bcd_to_binary(minute);
        hour = bcd_to_binary(hour);
    }
    if ((status & 0x02) == 0) {
        hour %= 12;
        if (pm) hour += 12;
    }
    if (hour >= 24 || minute >= 60 || second >= 60) return 0;
    return (uint32_t)hour * 3600 + (uint32_t)minute * 60 + second;
}

void timer_init(void)
{
    const uint16_t divisor = 11931;
    ticks = 0;
    subsecond = 0;
    seconds_of_day = rtc_seconds();
    outb(0x43, 0x36);
    outb(0x40, (uint8_t)(divisor & 0xFF));
    outb(0x40, (uint8_t)(divisor >> 8));
}

void timer_tick(void)
{
    ticks++;
    subsecond++;
    if (subsecond == 100) {
        subsecond = 0;
        seconds_of_day++;
        if (seconds_of_day == 86400) seconds_of_day = 0;
    }
}

uint32_t timer_get_ticks(void)
{
    return ticks;
}

uint32_t timer_get_seconds(void)
{
    return seconds_of_day;
}
