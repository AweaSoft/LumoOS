#ifndef LUMO_FS_H
#define LUMO_FS_H

#include <stdint.h>

#define FS_NAME_MAX 31
#define FS_MAX_FILES 32
#define FS_POOL_SIZE (1024U * 1024U)

#define FS_OK 0
#define FS_NOT_FOUND (-1)
#define FS_EXISTS (-2)
#define FS_INVALID (-3)
#define FS_NO_SPACE (-4)
#define FS_TOO_MANY_FILES (-5)

struct File {
    char name[FS_NAME_MAX + 1];
    uint32_t size;
    uint8_t *data;
};

typedef struct File File;

struct Directory {
    char name[2];
    uint32_t file_count;
    File files[FS_MAX_FILES];
};

typedef struct Directory Directory;

void fs_init(void);
int32_t fs_create(const char *path);
int32_t fs_write(const char *path, const void *data, uint32_t size);
int32_t fs_read(const char *path, void *buffer, uint32_t size);
int32_t fs_read_at(const char *path, uint32_t offset, void *buffer, uint32_t size);
int32_t fs_remove(const char *path);
const Directory *fs_list(const char *path);

#endif
