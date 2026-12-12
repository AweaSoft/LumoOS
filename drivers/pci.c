#include <stdint.h>
#include "pci.h"

static void outl(uint16_t port, uint32_t value)
{
    __asm__ volatile ("outl %0, %1" : : "a"(value), "Nd"(port));
}

static void outw(uint16_t port, uint16_t value)
{
    __asm__ volatile ("outw %0, %1" : : "a"(value), "Nd"(port));
}

static uint32_t inl(uint16_t port)
{
    uint32_t value;
    __asm__ volatile ("inl %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static uint32_t address(const struct PciDevice *device, uint8_t offset)
{
    return 0x80000000U | ((uint32_t)device->bus << 16) |
           ((uint32_t)device->slot << 11) | ((uint32_t)device->function << 8) |
           (offset & 0xFCU);
}

uint32_t pci_read32(const struct PciDevice *device, uint8_t offset)
{
    outl(0xCF8, address(device, offset));
    return inl(0xCFC);
}

void pci_write16(const struct PciDevice *device, uint8_t offset, uint16_t value)
{
    outl(0xCF8, address(device, offset));
    outw((uint16_t)(0xCFC + (offset & 2U)), value);
}

int32_t pci_find(uint16_t vendor, uint16_t device, struct PciDevice *result)
{
    struct PciDevice current;
    if (result == 0) return -1;
    for (uint32_t bus = 0; bus < 256; bus++) {
        current.bus = (uint8_t)bus;
        for (uint32_t slot = 0; slot < 32; slot++) {
            uint32_t first;
            uint32_t functions;
            current.slot = (uint8_t)slot;
            current.function = 0;
            first = pci_read32(&current, 0);
            if ((first & 0xFFFFU) == 0xFFFFU) continue;
            functions = (pci_read32(&current, 0x0C) & 0x00800000U) ? 8 : 1;
            for (uint32_t function = 0; function < functions; function++) {
                uint32_t id;
                current.function = (uint8_t)function;
                id = function == 0 ? first : pci_read32(&current, 0);
                if ((uint16_t)id == vendor && (uint16_t)(id >> 16) == device) {
                    *result = current;
                    return 0;
                }
            }
        }
    }
    return -1;
}
