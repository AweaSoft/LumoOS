#include <stdint.h>
#include "storage.h"
#include "../drivers/timer.h"

#define ATA_DATA 0x1F0
#define ATA_COUNT 0x1F2
#define ATA_LBA0 0x1F3
#define ATA_LBA1 0x1F4
#define ATA_LBA2 0x1F5
#define ATA_DRIVE 0x1F6
#define ATA_STATUS 0x1F7
#define ATA_COMMAND 0x1F7
#define ATA_ALT 0x3F6
#define IMAGE_SECTORS 4105U

static uint8_t ready;
static uint32_t device_sectors;
static uint16_t identify[256];
static uint16_t sector_buffer[256];

static uint8_t inb(uint16_t port)
{
    uint8_t result;
    __asm__ volatile ("inb %1, %0" : "=a"(result) : "Nd"(port));
    return result;
}

static uint16_t inw(uint16_t port)
{
    uint16_t result;
    __asm__ volatile ("inw %1, %0" : "=a"(result) : "Nd"(port));
    return result;
}

static void outb(uint16_t port, uint8_t value)
{
    __asm__ volatile ("outb %0, %1" : : "a"(value), "Nd"(port));
}

static void outw(uint16_t port, uint16_t value)
{
    __asm__ volatile ("outw %0, %1" : : "a"(value), "Nd"(port));
}

static void delay_400ns(void)
{
    for (uint32_t i = 0; i < 4; i++) (void)inb(ATA_ALT);
}

static int wait_status(uint8_t require_drq)
{
    uint32_t start = timer_get_ticks();
    for (uint32_t i = 0; i < 4000000U; i++) {
        uint8_t status = inb(ATA_STATUS);
        if (status == 0 || status == 0xFF) return -1;
        if (!(status & 0x80)) {
            if (status & 0x21) return -1;
            if (!require_drq || (status & 0x08)) return 0;
        }
        if ((uint32_t)(timer_get_ticks() - start) >= 300U) return -1;
    }
    return -1;
}

static int command(uint32_t lba, uint8_t opcode)
{
    if (lba > IMAGE_SECTORS || lba >= device_sectors) return -1;
    outb(ATA_DRIVE, (uint8_t)(0xF0U | (lba >> 24)));
    delay_400ns();
    if (wait_status(0)) return -1;
    outb(ATA_COUNT, 1);
    outb(ATA_LBA0, (uint8_t)lba);
    outb(ATA_LBA1, (uint8_t)(lba >> 8));
    outb(ATA_LBA2, (uint8_t)(lba >> 16));
    outb(ATA_COMMAND, opcode);
    delay_400ns();
    return wait_status(1);
}

int32_t storage_read(uint32_t sector, void *buffer)
{
    uint8_t *bytes = (uint8_t *)buffer;
    if (!ready || !buffer || command(sector, 0x20)) return -1;
    for (uint32_t i = 0; i < 256; i++) {
        uint16_t word = inw(ATA_DATA);
        bytes[i * 2] = (uint8_t)word;
        bytes[i * 2 + 1] = (uint8_t)(word >> 8);
    }
    delay_400ns();
    return wait_status(0);
}

int32_t storage_write(uint32_t sector, const void *buffer)
{
    const uint8_t *bytes = (const uint8_t *)buffer;
    if (!ready || !buffer || sector == 0 || command(sector, 0x30)) return -1;
    for (uint32_t i = 0; i < 256; i++) {
        uint16_t word = (uint16_t)bytes[i * 2] | (uint16_t)((uint16_t)bytes[i * 2 + 1] << 8);
        outw(ATA_DATA, word);
    }
    delay_400ns();
    return wait_status(0);
}

int32_t storage_flush(void)
{
    if (!ready) return -1;
    outb(ATA_DRIVE, 0xF0);
    delay_400ns();
    if (wait_status(0)) return -1;
    outb(ATA_COMMAND, 0xE7);
    delay_400ns();
    return wait_status(0);
}

int32_t storage_init(void)
{
    static const uint8_t signature[16] = { 'L','U','M','O','D','A','T','A',1,0,0,0,9,16,0,0 };
    const uint8_t *bytes = (const uint8_t *)sector_buffer;
    uint32_t sectors;
    ready = 0;
    device_sectors = 0;
    outb(ATA_DRIVE, 0xB0);
    delay_400ns();
    outb(ATA_COUNT, 0);
    outb(ATA_LBA0, 0);
    outb(ATA_LBA1, 0);
    outb(ATA_LBA2, 0);
    outb(ATA_COMMAND, 0xEC);
    delay_400ns();
    if (wait_status(1)) return -1;
    for (uint32_t i = 0; i < 256; i++) identify[i] = inw(ATA_DATA);
    if (!(identify[49] & (1U << 9))) return -1;
    sectors = (uint32_t)identify[60] | ((uint32_t)identify[61] << 16);
    if (sectors < IMAGE_SECTORS) return -1;
    device_sectors = sectors;
    ready = 1;
    if (storage_read(0, sector_buffer)) { ready = 0; return -1; }
    for (uint32_t i = 0; i < sizeof(signature); i++) {
        if (bytes[i] != signature[i]) { ready = 0; return -1; }
    }
    return 0;
}

static int32_t resolution_read(uint8_t *mode, uint8_t data[512])
{
    static const uint8_t magic[8] = {'L','U','M','O','R','E','S','1'};
    uint8_t blank = 1;
    if (!mode || storage_read(IMAGE_SECTORS, data) != 0) return -1;
    for (uint32_t i = 0; i < 512; i++) if (data[i]) blank = 0;
    if (blank) { *mode = 0; return 0; }
    for (uint32_t i = 0; i < 8; i++) if (data[i] != magic[i]) return -1;
    if (data[8] > 1 || data[9] != (uint8_t)(data[8] ^ 0xFFU)) return -1;
    for (uint32_t i = 10; i < 512; i++) if (data[i]) return -1;
    *mode = data[8]; return 0;
}
int32_t storage_resolution_get(uint8_t *mode)
{
    uint8_t data[512];
    return resolution_read(mode, data);
}
int32_t storage_resolution_set(uint8_t mode)
{
    uint8_t data[512], old;
    if (mode > 1 || resolution_read(&old, data) != 0) return -1;
    data[0]='L';data[1]='U';data[2]='M';data[3]='O';
    data[4]='R';data[5]='E';data[6]='S';data[7]='1';
    data[8]=mode;data[9]=(uint8_t)(mode ^ 0xFFU);
    if (storage_write(IMAGE_SECTORS, data) != 0 || storage_flush() != 0) return -1;
    return 0;
}
