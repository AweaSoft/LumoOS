#include <stdint.h>
#include "interrupts.h"
#include "../drivers/timer.h"
#include "../drivers/keyboard.h"
#include "../drivers/mouse.h"
#include "../drivers/floppy.h"
#include "../drivers/e1000.h"

struct idt_entry {
    uint16_t offset_low;
    uint16_t selector;
    uint8_t zero;
    uint8_t flags;
    uint16_t offset_high;
} __attribute__((packed));

struct idt_pointer {
    uint16_t limit;
    uint32_t base;
} __attribute__((packed));

static struct idt_entry idt[256];

extern void interrupt_default(void);
extern void interrupt_timer(void);
extern void interrupt_keyboard(void);
extern void interrupt_mouse(void);
extern void interrupt_floppy(void);
extern void interrupt_e1000(void);

static void outb(uint16_t port, uint8_t value)
{
    __asm__ volatile ("outb %0, %1" : : "a"(value), "Nd"(port));
}

static uint8_t inb(uint16_t port)
{
    uint8_t value;
    __asm__ volatile ("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static void io_wait(void)
{
    outb(0x80, 0);
}

static void idt_set_gate(uint8_t vector, void (*handler)(void))
{
    uint32_t address = (uint32_t)(uintptr_t)handler;
    idt[vector].offset_low = (uint16_t)address;
    idt[vector].selector = 0x08;
    idt[vector].zero = 0;
    idt[vector].flags = 0x8E;
    idt[vector].offset_high = (uint16_t)(address >> 16);
}

static void pic_remap(void)
{
    outb(0x21, 0xFF);
    outb(0xA1, 0xFF);
    outb(0x20, 0x11);
    io_wait();
    outb(0xA0, 0x11);
    io_wait();
    outb(0x21, 0x20);
    io_wait();
    outb(0xA1, 0x28);
    io_wait();
    outb(0x21, 0x04);
    io_wait();
    outb(0xA1, 0x02);
    io_wait();
    outb(0x21, 0x01);
    io_wait();
    outb(0xA1, 0x01);
    io_wait();
    outb(0x21, 0xFE);
    outb(0xA1, 0xFF);
}

void interrupts_init(void)
{
    struct idt_pointer pointer;

    for (uint32_t i = 0; i < 256; i++) {
        idt_set_gate((uint8_t)i, interrupt_default);
    }
    idt_set_gate(0x20, interrupt_timer);
    idt_set_gate(0x21, interrupt_keyboard);
    idt_set_gate(0x26, interrupt_floppy);
    idt_set_gate(0x2C, interrupt_mouse);
    idt_set_gate(0x2A, interrupt_e1000);
    idt_set_gate(0x2B, interrupt_e1000);

    pointer.limit = sizeof(idt) - 1;
    pointer.base = (uint32_t)(uintptr_t)idt;
    __asm__ volatile ("lidt %0" : : "m"(pointer) : "memory");
    pic_remap();
}

uint8_t interrupts_keyboard_masked(void)
{
    return (inb(0x21) & 2U) != 0;
}

void interrupts_unmask_devices(void)
{
    outb(0xA1, (uint8_t)(inb(0xA1) & (uint8_t)~(1U << 4)));
    outb(0x21, (uint8_t)(inb(0x21) & (uint8_t)~((1U << 1) | (1U << 2) | (1U << 6))));
}

void interrupts_unmask_e1000(uint8_t irq)
{
    if (irq != 10 && irq != 11) return;
    outb(0xA1, (uint8_t)(inb(0xA1) & (uint8_t)~(1U << (irq - 8))));
    outb(0x21, (uint8_t)(inb(0x21) & (uint8_t)~(1U << 2)));
}

void interrupts_enable(void)
{
    __asm__ volatile ("sti" : : : "memory");
}

void interrupt_timer_dispatch(void)
{
    timer_tick();
    outb(0x20, 0x20);
}

void interrupt_keyboard_dispatch(void)
{
    keyboard_handle_irq();
    outb(0x20, 0x20);
}

void interrupt_mouse_dispatch(void)
{
    mouse_handle_irq();
    outb(0xA0, 0x20);
    outb(0x20, 0x20);
}

void interrupt_floppy_dispatch(void)
{
    floppy_handle_irq();
    outb(0x20, 0x20);
}

void interrupt_e1000_dispatch(void)
{
    e1000_handle_irq();
    outb(0xA0, 0x20);
    outb(0x20, 0x20);
}
