#include <stdint.h>
#include "mouse.h"


#define WAIT_LIMIT 1000000U

static uint8_t packet[3];
static uint8_t packet_index;
static volatile struct mouse_event events[64];
static volatile uint8_t event_head;
static volatile uint8_t event_tail;
static volatile uint8_t latest_buttons;
static uint8_t delivered_buttons;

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

static uint8_t wait_input_empty(void)
{
    for (uint32_t i = 0; i < WAIT_LIMIT; i++) {
        if ((inb(0x64) & 0x02) == 0) {
            return 1;
        }
    }
    return 0;
}

static uint8_t read_controller_byte(uint8_t *value)
{
    for (uint32_t i = 0; i < WAIT_LIMIT; i++) {
        uint8_t status = inb(0x64);
        if (status & 0x01) {
            uint8_t data = inb(0x60);
            if ((status & 0x20) == 0) {
                *value = data;
                return 1;
            }
        }
    }
    return 0;
}

static uint8_t read_mouse_byte(uint8_t *value)
{
    for (uint32_t i = 0; i < WAIT_LIMIT; i++) {
        uint8_t status = inb(0x64);
        if (status & 0x01) {
            uint8_t data = inb(0x60);
            if (status & 0x20) {
                *value = data;
                return 1;
            }
        }
    }
    return 0;
}

static uint8_t controller_command(uint8_t command)
{
    if (!wait_input_empty()) return 0;
    outb(0x64, command);
    return 1;
}

static uint8_t controller_data(uint8_t data)
{
    if (!wait_input_empty()) return 0;
    outb(0x60, data);
    return 1;
}

static uint8_t mouse_command(uint8_t command)
{
    uint8_t response;
    if (!controller_command(0xD4)) return 0;
    if (!controller_data(command)) return 0;
    if (!read_mouse_byte(&response)) return 0;
    return response == 0xFA;
}

uint8_t mouse_init(void)
{
    uint8_t config;

    packet_index = 0;
    event_head = 0;
    event_tail = 0;
    latest_buttons = 0;
    delivered_buttons = 0;
    if (!controller_command(0xA8)) return 0;
    if (!controller_command(0x20)) return 0;
    if (!read_controller_byte(&config)) return 0;
    config = (uint8_t)((config | 0x02) & (uint8_t)~0x20);
    if (!controller_command(0x60)) return 0;
    if (!controller_data(config)) return 0;
    if (!mouse_command(0xF6)) return 0;
    if (!mouse_command(0xF4)) return 0;
    return 1;
}

void mouse_handle_irq(void)
{
    uint8_t status = inb(0x64);
    uint8_t value;
    int32_t dx;
    int32_t dy;

    if ((status & 0x01) == 0 || (status & 0x20) == 0) {
        return;
    }
    value = inb(0x60);
    if (packet_index == 0 && (value & 0x08) == 0) {
        return;
    }
    packet[packet_index++] = value;
    if (packet_index != 3) {
        return;
    }
    packet_index = 0;
    if (packet[0] & 0xC0) {
        return;
    }

    dx = (int32_t)packet[1] - ((packet[0] & 0x10) ? 256 : 0);
    dy = (int32_t)packet[2] - ((packet[0] & 0x20) ? 256 : 0);
    latest_buttons = packet[0] & 0x07;
    uint8_t next = (uint8_t)((event_head + 1) & 63);
    if (next != event_tail) {
        events[event_head].dx = (int16_t)dx;
        events[event_head].dy = (int16_t)-dy;
        events[event_head].buttons = packet[0] & 0x07;
        event_head = next;
    }
}

uint8_t mouse_pop_event(struct mouse_event *event)
{
    uint8_t available = 0;
    __asm__ volatile ("cli" : : : "memory");
    if (event_tail != event_head) {
        event->dx = events[event_tail].dx;
        event->dy = events[event_tail].dy;
        event->buttons = events[event_tail].buttons;
        delivered_buttons = event->buttons;
        event_tail = (uint8_t)((event_tail + 1) & 63);
        available = 1;
    } else if (latest_buttons != delivered_buttons) {
        event->dx = 0;
        event->dy = 0;
        event->buttons = latest_buttons;
        delivered_buttons = latest_buttons;
        available = 1;
    }
    __asm__ volatile ("sti" : : : "memory");
    return available;
}
