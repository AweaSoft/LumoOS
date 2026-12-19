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
static uint8_t super_pressed;
static uint8_t super_t_down;
static uint8_t enter_break;
static uint8_t pause_bytes;
static volatile char queue[64];
static volatile uint8_t queue_head;
static volatile uint8_t queue_tail;
static volatile uint32_t irq_count;
static volatile uint32_t drop_count;
static volatile uint32_t debug_drop_count;
static volatile uint8_t debug_enabled;
static volatile uint8_t debug_head;
static volatile uint8_t debug_tail;
static volatile uint8_t debug_status[64];
static volatile uint8_t debug_code[64];
static uint8_t init_stage;

#ifdef LUMO_KEYBOARD_TEST
extern uint8_t keyboard_test_inb(uint16_t port);
extern void keyboard_test_outb(uint16_t port, uint8_t value);
static uint8_t inb(uint16_t port) { return keyboard_test_inb(port); }
static void outb(uint16_t port, uint8_t value) { keyboard_test_outb(port, value); }
static uint32_t lock_irq(void) { return 0; }
static void unlock_irq(uint32_t flags) { (void)flags; }
#else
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

static uint32_t lock_irq(void)
{
    uint32_t flags;
    __asm__ volatile ("pushfl; popl %0; cli" : "=r"(flags) : : "memory");
    return flags;
}

static void unlock_irq(uint32_t flags)
{
    __asm__ volatile ("pushl %0; popfl" : : "r"(flags) : "memory", "cc");
}
#endif

static uint8_t wait_input(void)
{
    for (uint32_t i = 0; i < 1000000U; i++) if (!(inb(0x64) & 2U)) return 1;
    return 0;
}

static uint8_t command(uint8_t value)
{
    if (!wait_input()) return 0;
    outb(0x64, value);
    return 1;
}

static uint8_t data_write(uint8_t value)
{
    if (!wait_input()) return 0;
    outb(0x60, value);
    return 1;
}

static uint8_t read_keyboard_byte(uint8_t *value)
{
    for (uint32_t i = 0; i < 1000000U; i++) {
        uint8_t status = inb(0x64);
        if (status & 1U) {
            uint8_t data = inb(0x60);
            if (!(status & 0xE0U)) { *value = data; return 1; }
        }
    }
    return 0;
}

static uint8_t device_command(uint8_t value)
{
    uint8_t response;
    for (uint32_t attempt = 0; attempt < 3; attempt++) {
        if (!data_write(value) || !read_keyboard_byte(&response)) return 0;
        if (response == 0xFA) return 1;
        if (response != 0xFE) return 0;
    }
    return 0;
}

static void enqueue(char character)
{
    uint8_t next = (uint8_t)((queue_head + 1) & 63);
    if (next != queue_tail) {
        queue[queue_head] = character;
        queue_head = next;
    } else drop_count++;
}

uint8_t keyboard_init(void)
{
    uint8_t config;
    uint8_t ok = 1;
    left_shift = 0;
    right_shift = 0;
    caps_lock = 0;
    control = 0;
    extended = 0;
    super_pressed = 0;
    super_t_down = 0;
    enter_break = 0;
    pause_bytes = 0;
    queue_head = 0; queue_tail = 0;
    irq_count = 0; drop_count = 0; debug_drop_count = 0;
    debug_enabled = 0; debug_head = 0; debug_tail = 0;
    init_stage = 1;
    if (!command(0xAD)) return 0;
    for (uint32_t i = 0; i < 64 && (inb(0x64) & 1U); i++) (void)inb(0x60);
    init_stage = 2;
    if (!command(0x20) || !read_keyboard_byte(&config)) { (void)command(0xAE); return 0; }
    config = (uint8_t)((config | 0x41U) & (uint8_t)~0x10U);
    init_stage = 3;
    if (!command(0x60) || !data_write(config) || !command(0xAE)) { (void)command(0xAE); return 0; }
    init_stage = 4;
    if (!device_command(0xF5)) ok = 0;
    if (!device_command(0xF0) || !device_command(0x02)) ok = 0;
    if (!device_command(0xF4)) ok = 0;
    init_stage = ok ? 0 : 4;
    return ok;
}

uint32_t keyboard_irq_count(void) { return irq_count; }
uint32_t keyboard_drop_count(void) { return drop_count; }
uint32_t keyboard_debug_drop_count(void) { return debug_drop_count; }
uint8_t keyboard_init_stage(void) { return init_stage; }
uint8_t keyboard_debug_enabled(void) { return debug_enabled; }

void keyboard_debug_set(uint8_t enabled)
{
    uint32_t flags = lock_irq();
    debug_enabled = enabled != 0;
    debug_head = 0; debug_tail = 0; debug_drop_count = 0;
    unlock_irq(flags);
}

uint8_t keyboard_debug_take(uint8_t *status, uint8_t *code)
{
    uint8_t available = 0;
    uint32_t flags = lock_irq();
    if (status && code && debug_head != debug_tail) {
        *status = debug_status[debug_tail];
        *code = debug_code[debug_tail];
        debug_tail = (uint8_t)((debug_tail + 1) & 63);
        available = 1;
    }
    unlock_irq(flags);
    return available;
}

uint8_t keyboard_pop_char(char *character)
{
    uint8_t available = 0;
    uint32_t flags = lock_irq();
    if (character && queue_tail != queue_head) {
        *character = queue[queue_tail];
        queue_tail = (uint8_t)((queue_tail + 1) & 63);
        available = 1;
    }
    unlock_irq(flags);
    return available;
}

static void keyboard_decode_scancode(uint8_t code);

void keyboard_handle_irq(void)
{
    uint8_t status = inb(0x64);
    uint8_t code;
    irq_count++;
    if ((status & 0x01) == 0 || (status & 0x20) != 0) return;
    code = inb(0x60);
    if (debug_enabled) {
        uint8_t next = (uint8_t)((debug_head + 1) & 63);
        if (next == debug_tail) debug_drop_count++;
        else { debug_status[debug_head] = status; debug_code[debug_head] = code; debug_head = next; }
    }
    if (status & 0xC0U) return;
    keyboard_decode_scancode(code);
}

/* Also used by the QEMU-only USB-HID experiment, outside the IRQ handler. */
void keyboard_feed_scancode(uint8_t code)
{
    uint32_t flags = lock_irq();
    keyboard_decode_scancode(code);
    unlock_irq(flags);
}

static void keyboard_decode_scancode(uint8_t code)
{
    uint8_t released;
    uint8_t shift;
    char character;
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
    if (code == 0xF0) { enter_break = 1; return; }
    if (enter_break) {
        enter_break = 0;
        if (code == 0x5A) { extended = 0; return; }
    }
    if (extended != 0) {
        uint8_t key = 0;
        extended = 0;
        if ((code & 0x7F) == 0x1D) { control = (code & 0x80) == 0; return; }
        if ((code & 0x7F) == 0x5B || (code & 0x7F) == 0x5C) {
            uint8_t bit = (code & 0x7F) == 0x5B ? 1U : 2U;
            if (code & 0x80) super_pressed &= (uint8_t)~bit;
            else if (!(super_pressed & bit)) { super_pressed |= bit; enqueue((char)KEY_SUPER); }
            return;
        }
        if (code & 0x80) return;
        if (code == 0x1C || code == 0x5A) { enqueue('\n'); return; }
        if (code == 0x4B) key = KEY_LEFT;
        else if (code == 0x4D) key = KEY_RIGHT;
        else if (code == 0x48) key = KEY_UP;
        else if (code == 0x50) key = KEY_DOWN;
        else if (code == 0x47) key = KEY_HOME;
        else if (code == 0x4F) key = KEY_END;
        else if (code == 0x53) key = KEY_DELETE;
        if (key) {
            if ((left_shift || right_shift) && key != KEY_DELETE) key = (uint8_t)(key + 8);
            enqueue((char)key);
        }
        return;
    }

    released = code & 0x80;
    code &= 0x7F;
    if (code == 0x14) { /* T on PS/2 Set 1; the controller translates Set 2. */
        if (released) { super_t_down = 0; return; }
        if (super_t_down) return;
        if (super_pressed) { super_t_down = 1; enqueue((char)KEY_SUPER_T); return; }
    }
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
    if (control && (code == 0x1E || code == 0x2E || code == 0x2F)) {
        enqueue((char)(code == 0x1E ? KEY_CTRL_A : (code == 0x2E ? KEY_CTRL_C : KEY_CTRL_V)));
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
    if (code == 0x1C || code == 0x5A) {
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
