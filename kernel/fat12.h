#ifndef LUMO_FAT12_H
#define LUMO_FAT12_H

#include <stdint.h>

int32_t fat12_import(const char *name);
int32_t fat12_import_as(const char *name, const char *target);
int32_t fat12_list(int32_t (*visit)(const char *name));

#endif
