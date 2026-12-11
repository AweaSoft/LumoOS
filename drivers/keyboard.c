#include <stdint.h>
#include "keyboard.h"


static const char normal_map[128] = {
    [0x02] = '1', [0x03] = '2', [0x04] = '3', [0x05] = '4',
    [0x06] = '5', [0x07] = '6', [0x08] = '7', [0x09] = '8',
    [0x0A] = '9', [0x0B] = '0', [0x0C] = '-', [0x0D] = '=',
    [0x10] = 'q', [0x11] = 'w', [0x12] = 'e', [0x13] = 'r',
    [0x14] = 't', [0x15] = 'y', [0x16] = 'u', [0x17] = 'i',
    [0x18] = 'o', [0x19] = 'p', [0x1A] = '[', [0x1B] = ']',
    [0x1E] = 'a', [0x1F] = 's', [0x20] = 'd', [0x21] = 'f',
    [0x22] = 'g', [0x23] = 'h', [0x24] = 'j', [0x25] = 'k',
    [0x26] = 'l', [0x27] = ';', [0x28] = '\'', [0x29] = '`',
    [0x2B] = '\\', [0x2C] = 'z', [0x2D] = 'x', [0x2E] = 'c',
    [0x2F] = 'v', [0x30] = 'b', [0x31] = 'n', [0x32] = 'm',
    [0x33] = ',', [0x34] = '.', [0x35] = '/', [0x39] = ' '
};

static const char shifted_map[128] = {
    [0x02] = '!', [0x03] = '@', [0x04] = '#', [0x05] = '$',
    [0x06] = '%', [0x07] = '^', [0x08] = '&', [0x09] = '*',
    [0x0A] = '(', [0x0B] = ')', [0x0C] = '_', [0x0D] = '+',
    [0x1A] = '{', [0x1B] = '}', [0x27] = ':', [0x28] = '"',
    [0x29] = '~', [0x2B] = '|', [0x33] = '<', [0x34] = '>',
    [0x35] = '?'
};

static uint8_t left_shift;
static uint8_t right_shift;
static uint8_t caps_lock;
static uint8_t control;
static uint8_t extended;
static uint8_t pause_bytes;
static volatile char queue[64];
static volatile uint8_t queue_head;
static volatile uint8_t queue_tail;

static uint8_t inb(uint16_t port)
{
    uint8_t value;
    __asm__ volatile ("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static void enqueue(char character)
{
    uint8_t next = (uint8_t)((queue_head + 1) & 63);
    if (next != queue_tail) {
        queue[queue_head] = character;
        queue_head = next;
    }
}

void keyboard_init(void)
{
    left_shift = 0;
    right_shift = 0;
    caps_lock = 0;
    control = 0;
    extended = 0;
    pause_bytes = 0;
    queue_head = 0;
    queue_tail = 0;
}

uint8_t keyboard_pop_char(char *character)
{
    uint8_t available = 0;
    __asm__ volatile ("cli" : : : "memory");
    if (queue_tail != queue_head) {
        *character = queue[queue_tail];
        queue_tail = (uint8_t)((queue_tail + 1) & 63);
        available = 1;
    }
    __asm__ volatile ("sti" : : : "memory");
    return available;
}

void keyboard_handle_irq(void)
{
    uint8_t status = inb(0x64);
    uint8_t code;
    uint8_t released;
    uint8_t shift;
    char character;

    if ((status & 0x01) == 0) {
        return;
    }

    code = inb(0x60);
    if ((status & 0x20) != 0) {
        return;
    }
    if (pause_bytes != 0) {
        pause_bytes--;
        return;
    }
    if (code == 0xE1) {
        extended = 0;
        pause_bytes = 5;
        return;
    }
    if (code == 0xE0) {
        extended = 1;
        return;
    }
    if (extended != 0) {
        extended = 0;
        if ((code & 0x7F) == 0x1D) control = (code & 0x80) == 0;
        return;
    }

    released = code & 0x80;
    code &= 0x7F;
    if (code == 0x2A) {
        left_shift = released == 0;
        return;
    }
    if (code == 0x36) {
        right_shift = released == 0;
        return;
    }
    if (code == 0x1D) {
        control = released == 0;
        return;
    }
    if (released != 0) {
        return;
    }
    if (code == 0x3C || (control && code == 0x1F)) {
        enqueue('\x13');
        return;
    }
    if (code == 0x01) {
        enqueue('\x1b');
        return;
    }
    if (code == 0x3A) {
        caps_lock ^= 1;
        return;
    }
    if (code == 0x0E) {
        enqueue('\b');
        return;
    }
    if (code == 0x1C) {
        enqueue('\n');
        return;
    }

    shift = left_shift || right_shift;
    character = normal_map[code];
    if (character >= 'a' && character <= 'z') {
        if (shift ^ caps_lock) {
            character = (char)(character - 'a' + 'A');
        }
    } else if (shift && shifted_map[code] != 0) {
        character = shifted_map[code];
    }

    if (character != 0) {
        enqueue(character);
    }
}

int32_t keyboard_reboot(void)
{
    for (uint32_t i = 0; i < 1000000U; i++) {
        if ((inb(0x64) & 0x02) == 0) {
            __asm__ volatile ("outb %0, %1" : : "a"((uint8_t)0xFE), "Nd"((uint16_t)0x64));
            for (volatile uint32_t wait = 0; wait < 1000000U; wait++) {}
            return -1;
        }
    }
    return -1;
}
