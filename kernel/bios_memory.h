#ifndef LUMO_BIOS_MEMORY_H
#define LUMO_BIOS_MEMORY_H
#include <stdint.h>
struct bios_memory_entry { uint64_t base, length; uint32_t type, attributes; } __attribute__((packed));
/* Only complete BIOS E820 maps are accepted. MiB counts usable RAM, not installed capacity. */
int bios_memory_mib(uint32_t *mib);
int bios_memory_region_usable(uint64_t first,uint64_t end);
int bios_memory_region_described(uint64_t first,uint64_t end);
#endif
