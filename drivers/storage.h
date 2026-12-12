#ifndef LUMO_STORAGE_H
#define LUMO_STORAGE_H

#include <stdint.h>

int32_t storage_init(void);
int32_t storage_read(uint32_t sector, void *buffer);
int32_t storage_write(uint32_t sector, const void *buffer);
int32_t storage_flush(void);

#endif
