#include <stdint.h>
#include "screen.h"

static volatile uint16_t *const video = (volatile uint16_t *)0xB8000;
static const uint16_t attribute = 0x0F00;

void screen_write(uint32_t row, uint32_t column, const char *text)
{
    if (row >= 25 || column >= 80) {
        return;
    }

    while (*text != '\0' && column < 80) {
        video[row * 80 + column] = attribute | (uint8_t)*text;
        text++;
        column++;
    }
}

void screen_write_u32(uint32_t row, uint32_t column, uint32_t value)
{
    char buffer[11];
    uint32_t position = 10;

    buffer[position] = '\0';
    do {
        buffer[--position] = (char)('0' + value % 10);
        value /= 10;
    } while (value != 0);

    screen_write(row, column, &buffer[position]);
}

static void outb(uint16_t port, uint8_t value)
{
    __asm__ volatile ("outb %0, %1" : : "a"(value), "Nd"(port));
}

void screen_set_cursor(uint32_t row, uint32_t column)
{
    uint16_t position;

    if (row >= 25 || column >= 80) {
        return;
    }

    position = (uint16_t)(row * 80 + column);
    outb(0x3D4, 0x0F);
    outb(0x3D5, (uint8_t)position);
    outb(0x3D4, 0x0E);
    outb(0x3D5, (uint8_t)(position >> 8));
}
