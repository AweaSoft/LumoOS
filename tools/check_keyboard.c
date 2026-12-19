#include <assert.h>
#include <stdint.h>
#include <stdio.h>

static uint8_t config, output, status, pending_config, fail_input, no_ack;
static uint8_t device_commands[32];
static uint32_t device_command_count, data_reads;

uint8_t keyboard_test_inb(uint16_t port)
{
    if (port == 0x64) return (uint8_t)(status | (fail_input ? 2U : 0U));
    assert(port == 0x60);
    data_reads++;
    status &= (uint8_t)~1U;
    return output;
}

void keyboard_test_outb(uint16_t port, uint8_t value)
{
    if (port == 0x64) {
        if (value == 0xAD) config |= 0x10;
        else if (value == 0xAE) config &= (uint8_t)~0x10;
        else if (value == 0x20) { output = config; status = 1; }
        else if (value == 0x60) pending_config = 1;
    } else if (port == 0x60) {
        if (pending_config) { config = value; pending_config = 0; }
        else {
            assert(device_command_count < sizeof(device_commands));
            device_commands[device_command_count++] = value;
            if (!no_ack) { output = 0xFA; status = 1; }
        }
    }
}

#define LUMO_KEYBOARD_TEST
#include "../drivers/keyboard.c"

static void irq_byte(uint8_t code, uint8_t flags)
{
    status = (uint8_t)(1U | flags); output = code; keyboard_handle_irq();
}

static char pop(void)
{
    char c = 0;
    assert(keyboard_pop_char(&c));
    return c;
}

int main(void)
{
    uint8_t st, code;
    char ch;
    config = 0x30;
    status = 1; output = 0x99;
    assert(keyboard_init());
    assert((config & 0x51) == 0x41 && (config & 0x20));
    assert(device_command_count == 4);
    assert(device_commands[0] == 0xF5 && device_commands[1] == 0xF0 && device_commands[2] == 2 && device_commands[3] == 0xF4);
    assert(keyboard_init_stage() == 0);
    irq_byte(0x1e, 0); irq_byte(0x9e, 0);
    assert(pop() == 'a'); assert(!keyboard_pop_char(&ch));
    irq_byte(0x2a, 0); irq_byte(0x1e, 0); irq_byte(0xaa, 0);
    assert(pop() == 'A');
    irq_byte(0x3a, 0); irq_byte(0x1e, 0); assert(pop() == 'A');
    irq_byte(0x2a, 0); irq_byte(0x1e, 0); irq_byte(0xaa, 0); assert(pop() == 'a');
    irq_byte(0xe0, 0); irq_byte(0x1d, 0); irq_byte(0x1f, 0); irq_byte(0xe0, 0); irq_byte(0x9d, 0); assert(pop() == 19);
    irq_byte(0xe0, 0); irq_byte(0x4b, 0); assert((uint8_t)pop() == KEY_LEFT);
    irq_byte(0xe0, 0); irq_byte(0xcb, 0); assert(!keyboard_pop_char(&ch));
    irq_byte(0x2a, 0); irq_byte(0xe0, 0); irq_byte(0x4d, 0); irq_byte(0xaa, 0);
    assert((uint8_t)pop() == KEY_SHIFT_RIGHT);
    irq_byte(0x1d, 0); irq_byte(0x1e, 0); irq_byte(0x2e, 0); irq_byte(0x2f, 0); irq_byte(0x9d, 0);
    assert(pop() == KEY_CTRL_A && pop() == KEY_CTRL_C && pop() == KEY_CTRL_V);
    irq_byte(0xe0, 0); irq_byte(0x5b, 0); assert((uint8_t)pop() == KEY_SUPER);
    irq_byte(0xe0, 0); irq_byte(0x5b, 0); assert(!keyboard_pop_char(&ch));
    irq_byte(0xe0, 0); irq_byte(0xdb, 0); assert(!keyboard_pop_char(&ch));
    irq_byte(0xe0, 0); irq_byte(0x5c, 0); assert((uint8_t)pop() == KEY_SUPER);
    irq_byte(0xe0, 0); irq_byte(0xdc, 0);
    /* Super+T is global and typematic repeats must not emit extra events. */
    irq_byte(0xe0, 0); irq_byte(0x5b, 0); assert((uint8_t)pop() == KEY_SUPER);
    irq_byte(0x14, 0); irq_byte(0x14, 0); assert((uint8_t)pop() == KEY_SUPER_T);
    irq_byte(0xe0, 0); irq_byte(0xdb, 0); irq_byte(0x14, 0); assert(!keyboard_pop_char(&ch));
    irq_byte(0x94, 0); irq_byte(0x14, 0); assert(pop() == 'T'); irq_byte(0x94, 0);
    irq_byte(0xe0, 0); irq_byte(0x5c, 0); assert((uint8_t)pop() == KEY_SUPER);
    irq_byte(0x14, 0); assert((uint8_t)pop() == KEY_SUPER_T);
    irq_byte(0x94, 0); irq_byte(0xe0, 0); irq_byte(0xdc, 0);
    assert(!keyboard_pop_char(&ch));
    /* Standard and keypad Enter; break sequences never emit an extra newline. */
    irq_byte(0x1c, 0); irq_byte(0x9c, 0); assert(pop() == '\n'); assert(!keyboard_pop_char(&ch));
    irq_byte(0xe0, 0); irq_byte(0x1c, 0); irq_byte(0xe0, 0); irq_byte(0x9c, 0);
    assert(pop() == '\n'); assert(!keyboard_pop_char(&ch));
    irq_byte(0x5a, 0); irq_byte(0xf0, 0); irq_byte(0x5a, 0);
    assert(pop() == '\n'); assert(!keyboard_pop_char(&ch));
    irq_byte(0xe0, 0); irq_byte(0x5a, 0); irq_byte(0xe0, 0); irq_byte(0xf0, 0); irq_byte(0x5a, 0);
    assert(pop() == '\n'); assert(!keyboard_pop_char(&ch));
    keyboard_debug_set(1);
    irq_byte(0x30, 0);
    assert(keyboard_debug_take(&st, &code) && code == 0x30 && (st & 1));
    assert(pop() == 'B');
    uint32_t before = data_reads;
    irq_byte(0x7f, 0x20);
    assert(data_reads == before && (status & 1));
    status = 0;
    irq_byte(0x1e, 0x80);
    assert(!keyboard_pop_char(&ch));
    keyboard_debug_set(0);
    for (uint32_t i = 0; i < 80; i++) irq_byte(0x1e, 0);
    assert(keyboard_drop_count() == 17);
    for (uint32_t i = 0; i < 63; i++) assert(pop() == 'A');
    assert(!keyboard_pop_char(&ch));
    keyboard_debug_set(1);
    for (uint32_t i = 0; i < 80; i++) irq_byte(0x9e, 0);
    assert(keyboard_debug_drop_count() == 17);
    fail_input = 1; status = 0;
    assert(!keyboard_init() && keyboard_init_stage() == 1);
    fail_input = 0; no_ack = 1; device_command_count = 0; status = 0;
    assert(!keyboard_init() && keyboard_init_stage() == 4);
    assert(device_commands[device_command_count - 1] == 0xf4);
    puts("PASS PS/2 init, scan codes, AUX, queue, diagnostics and timeouts");
    return 0;
}
