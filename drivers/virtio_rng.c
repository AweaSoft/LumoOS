#include <stdint.h>
#include "virtio_rng.h"
#include "rdrand.h"
#include "pci.h"
#include "timer.h"
#include "../net/crypto.h"

#define VQ_ALIGN 4096U
#define VQ_MAX 1024U
#define RANDOM_BLOCK 256U
#define RANDOM_MAX 4096U

struct VirtqDescriptor {
    uint32_t address_low;
    uint32_t address_high;
    uint32_t length;
    uint16_t flags;
    uint16_t next;
} __attribute__((packed));

static volatile uint8_t virtqueue[32768] __attribute__((aligned(VQ_ALIGN)));
static volatile uint8_t entropy[RANDOM_BLOCK] __attribute__((aligned(16)));
static struct PciDevice device;
static uint16_t port;
static uint16_t queue_size;
static uint32_t used_offset;
static uint16_t available_idx;
static uint16_t used_idx;
static uint8_t ready;
static volatile uint8_t busy;

static uint8_t in8(uint16_t p) { uint8_t v; __asm__ volatile ("inb %1,%0" : "=a"(v) : "Nd"(p)); return v; }
static uint16_t in16(uint16_t p) { uint16_t v; __asm__ volatile ("inw %1,%0" : "=a"(v) : "Nd"(p)); return v; }
static uint32_t in32(uint16_t p) { uint32_t v; __asm__ volatile ("inl %1,%0" : "=a"(v) : "Nd"(p)); return v; }
static void out8(uint16_t p, uint8_t v) { __asm__ volatile ("outb %0,%1" : : "a"(v), "Nd"(p)); }
static void out16(uint16_t p, uint16_t v) { __asm__ volatile ("outw %0,%1" : : "a"(v), "Nd"(p)); }
static void out32(uint16_t p, uint32_t v) { __asm__ volatile ("outl %0,%1" : : "a"(v), "Nd"(p)); }
static void barrier(void) { __sync_synchronize(); }

static void stop_device(void)
{
    if (port) {
        uint16_t command;
        out8((uint16_t)(port + 18), 0);
        command = (uint16_t)pci_read32(&device, 4);
        pci_write16(&device, 4, (uint16_t)(command & (uint16_t)~4U));
    }
    ready = 0;
}

static int32_t initialize(void)
{
    uint32_t bar;
    uint16_t command;
    port = 0;
    if (pci_find(0x1AF4, 0x1005, &device) != 0) return RANDOM_UNAVAILABLE;
    bar = pci_read32(&device, 0x10);
    if (!(bar & 1U) || (bar & 0xFFFF0000U) || (bar & 0xFFFCU) == 0 || (bar & 0xFFFCU) > 0xFFE0U) return RANDOM_UNAVAILABLE;
    port = (uint16_t)(bar & 0xFFFCU);
    command = (uint16_t)pci_read32(&device, 4);
    pci_write16(&device, 4, (uint16_t)(command | 0x0405U));
    if ((pci_read32(&device, 4) & 0x0405U) != 0x0405U) { stop_device(); return RANDOM_UNAVAILABLE; }
    out8((uint16_t)(port + 18), 0);
    if (in8((uint16_t)(port + 18)) != 0) { stop_device(); return RANDOM_UNAVAILABLE; }
    out8((uint16_t)(port + 18), 1);
    out8((uint16_t)(port + 18), 3);
    out32((uint16_t)(port + 4), 0);
    out16((uint16_t)(port + 14), 0);
    queue_size = in16((uint16_t)(port + 12));
    if (!queue_size || queue_size > VQ_MAX || (queue_size & (queue_size - 1)) || in32((uint16_t)(port + 8))) {
        stop_device(); return RANDOM_UNAVAILABLE;
    }
    used_offset = (18U * queue_size + 6U + VQ_ALIGN - 1U) & ~(VQ_ALIGN - 1U);
    if (used_offset + 6U + 8U * queue_size > sizeof(virtqueue)) { stop_device(); return RANDOM_UNAVAILABLE; }
    for (uint32_t i = 0; i < sizeof(virtqueue); i++) virtqueue[i] = 0;
    available_idx = 0; used_idx = 0;
    *(volatile uint16_t *)(virtqueue + 16U * queue_size) = 1;
    barrier();
    out32((uint16_t)(port + 8), (uint32_t)(uintptr_t)virtqueue >> 12);
    if (in32((uint16_t)(port + 8)) != ((uint32_t)(uintptr_t)virtqueue >> 12)) { stop_device(); return RANDOM_UNAVAILABLE; }
    out8((uint16_t)(port + 18), 7);
    if ((in8((uint16_t)(port + 18)) & 7U) != 7U) { stop_device(); return RANDOM_UNAVAILABLE; }
    ready = 1;
    return RANDOM_OK;
}

static int32_t read_block(uint32_t requested, uint32_t *received)
{
    volatile struct VirtqDescriptor *descriptor = (volatile struct VirtqDescriptor *)virtqueue;
    volatile uint16_t *available = (volatile uint16_t *)(virtqueue + 16U * queue_size);
    volatile uint16_t *used = (volatile uint16_t *)(virtqueue + used_offset);
    volatile uint32_t *element = (volatile uint32_t *)(virtqueue + used_offset + 4U + 8U * (used_idx % queue_size));
    uint32_t start = timer_get_ticks();
    descriptor[0].address_low = (uint32_t)(uintptr_t)entropy;
    descriptor[0].address_high = 0;
    descriptor[0].length = requested;
    descriptor[0].flags = 2;
    descriptor[0].next = 0;
    available[2 + (available_idx % queue_size)] = 0;
    barrier();
    available[1] = ++available_idx;
    barrier();
    out16((uint16_t)(port + 16), 0);
    for (uint32_t guard = 0; guard < 100000000U; guard++) {
        if (used[1] != used_idx) {
            barrier();
            if (used[1] != (uint16_t)(used_idx + 1) || element[0] != 0 || !element[1] || element[1] > requested) return RANDOM_UNAVAILABLE;
            *received = element[1];
            used_idx++;
            return RANDOM_OK;
        }
        if ((uint32_t)(timer_get_ticks() - start) >= 200) break;
        __asm__ volatile ("pause");
    }
    return RANDOM_UNAVAILABLE;
}

int32_t crypto_random(uint8_t *buffer, uint32_t length)
{
    uint32_t flags, offset = 0;
    int32_t result = RANDOM_OK;
    if ((!buffer && length) || length > RANDOM_MAX) return RANDOM_INVALID;
    if (!length) return RANDOM_OK;
    __asm__ volatile ("pushfl; popl %0; cli" : "=r"(flags) : : "memory");
    if (busy) { __asm__ volatile ("pushl %0; popfl" : : "r"(flags) : "memory", "cc"); return RANDOM_BUSY; }
    busy = 1;
    __asm__ volatile ("pushl %0; popfl" : : "r"(flags) : "memory", "cc");
    if (!ready) result = initialize();
    while (result == RANDOM_OK && offset < length) {
        uint32_t count = 0, requested = length - offset;
        if (requested > RANDOM_BLOCK) requested = RANDOM_BLOCK;
        result = read_block(requested, &count);
        if (result != RANDOM_OK) break;
        for (uint32_t i = 0; i < count; i++) buffer[offset + i] = entropy[i];
        offset += count;
    }
    if (result != RANDOM_OK) {
        stop_device();
        crypto_wipe(buffer, length);
        /* Do not treat RTC or timing as a substitute for cryptographic RNG. */
        result = rdrand_fill(buffer, length) == 0 ? RANDOM_OK : RANDOM_UNAVAILABLE;
    }
    crypto_wipe((void *)entropy, sizeof(entropy));
    busy = 0;
    return result;
}
