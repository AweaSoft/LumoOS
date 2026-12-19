#include <stdint.h>
#include "floppy.h"
#include "timer.h"

#define FDC_DOR 0x3F2
#define FDC_STATUS 0x3F4
#define FDC_FIFO 0x3F5
#define FDC_RATE 0x3F7
#define FLOPPY_SECTORS 2880U

static uint8_t dma_buffer[512] __attribute__((section(".dma_buffer"), aligned(65536)));
static volatile uint32_t irq_count;
static uint8_t initialized;
static uint8_t motor_on;
static int32_t current_cylinder;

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

static uint8_t send_byte(uint8_t value)
{
    uint32_t start = timer_get_ticks();
    for (uint32_t i = 0; i < 2000000U; i++) {
        if ((inb(FDC_STATUS) & 0xC0) == 0x80) {
            outb(FDC_FIFO, value);
            return 1;
        }
        if ((uint32_t)(timer_get_ticks() - start) >= 100) return 0;
    }
    return 0;
}

static uint8_t receive_byte(uint8_t *value)
{
    uint32_t start = timer_get_ticks();
    for (uint32_t i = 0; i < 2000000U; i++) {
        if ((inb(FDC_STATUS) & 0xC0) == 0xC0) {
            *value = inb(FDC_FIFO);
            return 1;
        }
        if ((uint32_t)(timer_get_ticks() - start) >= 100) return 0;
    }
    return 0;
}

static uint8_t wait_irq(uint32_t previous, uint32_t timeout)
{
    uint32_t start = timer_get_ticks();
    while (irq_count == previous) {
        if ((uint32_t)(timer_get_ticks() - start) >= timeout) return 0;
        __asm__ volatile ("hlt");
    }
    return 1;
}

static void wait_ticks(uint32_t ticks)
{
    uint32_t start = timer_get_ticks();
    while ((uint32_t)(timer_get_ticks() - start) < ticks) {
        __asm__ volatile ("hlt");
    }
}

static uint8_t sense_interrupt(uint8_t *status, uint8_t *cylinder)
{
    return send_byte(0x08) && receive_byte(status) && receive_byte(cylinder);
}

static void dma_prepare(void)
{
    uint32_t address = (uint32_t)(uintptr_t)dma_buffer;
    outb(0x0A, 0x06);
    outb(0x0C, 0x00);
    outb(0x0B, 0x46);
    outb(0x04, (uint8_t)address);
    outb(0x04, (uint8_t)(address >> 8));
    outb(0x81, (uint8_t)(address >> 16));
    outb(0x0C, 0x00);
    outb(0x05, 0xFF);
    outb(0x05, 0x01);
    outb(0x0A, 0x02);
}

void floppy_handle_irq(void)
{
    irq_count++;
}

static uint8_t usb_pack_ready(void)
{
    return *(volatile uint32_t *)0x6810U == 0x4253554cU;
}

void floppy_stop(void)
{
    if (usb_pack_ready()) return;
    outb(FDC_DOR, 0x0C);
    motor_on = 0;
}

static int32_t start_motor(void)
{
    if (!motor_on) {
        outb(FDC_DOR, 0x1C);
        motor_on = 1;
        wait_ticks(50);
    }
    return FLOPPY_OK;
}

static int32_t recalibrate(void)
{
    uint8_t status;
    uint8_t cylinder;
    uint32_t previous = irq_count;
    if (!send_byte(0x07) || !send_byte(0x00)) return FLOPPY_IO_ERROR;
    if (!wait_irq(previous, 200)) return FLOPPY_TIMEOUT;
    if (!sense_interrupt(&status, &cylinder)) return FLOPPY_IO_ERROR;
    if ((status & 0xC0) != 0 || cylinder != 0) return FLOPPY_IO_ERROR;
    current_cylinder = 0;
    return FLOPPY_OK;
}

static int32_t initialize(void)
{
    uint8_t status;
    uint8_t cylinder;
    uint32_t previous;
    int32_t result;

    if (initialized) return start_motor();
    motor_on = 0;
    current_cylinder = -1;
    outb(FDC_DOR, 0x00);
    outb(0x80, 0);
    outb(0x80, 0);
    previous = irq_count;
    outb(FDC_DOR, 0x0C);
    if (!wait_irq(previous, 200)) return FLOPPY_TIMEOUT;
    for (uint32_t i = 0; i < 4; i++) {
        if (!sense_interrupt(&status, &cylinder)) return FLOPPY_IO_ERROR;
    }
    outb(FDC_RATE, 0x00);
    if (!send_byte(0x03) || !send_byte(0xDF) || !send_byte(0x02)) return FLOPPY_IO_ERROR;
    result = start_motor();
    if (result != FLOPPY_OK) return result;
    result = recalibrate();
    if (result != FLOPPY_OK) {
        floppy_stop();
        return result;
    }
    initialized = 1;
    return FLOPPY_OK;
}

static int32_t seek(uint8_t cylinder, uint8_t head)
{
    uint8_t status;
    uint8_t actual;
    uint32_t previous;

    if (current_cylinder == cylinder) return FLOPPY_OK;
    previous = irq_count;
    if (!send_byte(0x0F) || !send_byte((uint8_t)(head << 2)) || !send_byte(cylinder)) return FLOPPY_IO_ERROR;
    if (!wait_irq(previous, 200)) return FLOPPY_TIMEOUT;
    if (!sense_interrupt(&status, &actual)) return FLOPPY_IO_ERROR;
    if ((status & 0xC0) != 0 || actual != cylinder) return FLOPPY_IO_ERROR;
    current_cylinder = cylinder;
    return FLOPPY_OK;
}

int32_t floppy_read_sector(uint32_t lba, uint8_t *buffer)
{
    uint8_t cylinder;
    uint8_t head;
    uint8_t sector;
    uint8_t response[7];
    uint32_t previous;
    int32_t result;

    if (buffer == 0 || lba >= FLOPPY_SECTORS) return FLOPPY_IO_ERROR;
    if (usb_pack_ready()) {
        uint32_t sectors = *(volatile uint16_t *)0x6814U;
        if (sectors < 33U || sectors > 640U) return FLOPPY_IO_ERROR;
        const uint8_t *source = (const uint8_t *)(uintptr_t)(0x40000U + lba * 512U);
        for (uint32_t i = 0; i < 512; i++) buffer[i] = lba < sectors ? source[i] : 0;
        return FLOPPY_OK;
    }
    result = initialize();
    if (result != FLOPPY_OK) return result;
    cylinder = (uint8_t)(lba / 36);
    head = (uint8_t)((lba / 18) % 2);
    sector = (uint8_t)((lba % 18) + 1);
    result = seek(cylinder, head);
    if (result != FLOPPY_OK) {
        initialized = 0;
        floppy_stop();
        return result;
    }

    dma_prepare();
    previous = irq_count;
    if (!send_byte(0x46) || !send_byte((uint8_t)(head << 2)) ||
        !send_byte(cylinder) || !send_byte(head) || !send_byte(sector) ||
        !send_byte(2) || !send_byte(sector) || !send_byte(0x1B) || !send_byte(0xFF)) {
        initialized = 0;
        floppy_stop();
        return FLOPPY_IO_ERROR;
    }
    if (!wait_irq(previous, 200)) {
        initialized = 0;
        floppy_stop();
        return FLOPPY_TIMEOUT;
    }
    for (uint32_t i = 0; i < 7; i++) {
        if (!receive_byte(&response[i])) {
            initialized = 0;
            floppy_stop();
            return FLOPPY_IO_ERROR;
        }
    }
    if ((response[0] & 0xC0) != 0 || response[1] != 0 || response[2] != 0) {
        initialized = 0;
        floppy_stop();
        return FLOPPY_IO_ERROR;
    }
    for (uint32_t i = 0; i < 512; i++) buffer[i] = dma_buffer[i];
    return FLOPPY_OK;
}
