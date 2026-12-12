#ifndef LUMO_PCI_H
#define LUMO_PCI_H

#include <stdint.h>

struct PciDevice {
    uint8_t bus;
    uint8_t slot;
    uint8_t function;
};

int32_t pci_find(uint16_t vendor, uint16_t device, struct PciDevice *result);
uint32_t pci_read32(const struct PciDevice *device, uint8_t offset);
void pci_write16(const struct PciDevice *device, uint8_t offset, uint16_t value);

#endif
