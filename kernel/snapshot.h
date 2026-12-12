#ifndef LUMO_SNAPSHOT_H
#define LUMO_SNAPSHOT_H

#include <stdint.h>

#define FS_SNAPSHOT_SIZE (1536U + 1048576U)

int32_t fs_snapshot_export(uint8_t *buffer, uint32_t size);
int32_t fs_snapshot_import(const uint8_t *buffer, uint32_t size);
int32_t snapshot_startup(void);
int32_t snapshot_save(void);

#endif
