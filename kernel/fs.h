#ifndef LUMO_FS_H
#define LUMO_FS_H

#include <stdint.h>

#define FS_NAME_MAX 31
#define FS_PATH_MAX 255
#define FS_MAX_FILES 32
#define FS_POOL_SIZE (1024U * 1024U)

#define FS_OK 0
#define FS_NOT_FOUND (-1)
#define FS_EXISTS (-2)
#define FS_INVALID (-3)
#define FS_NO_SPACE (-4)
#define FS_TOO_MANY_FILES (-5)
#define FS_IS_DIR (-6)
#define FS_NOT_DIR (-7)
#define FS_NOT_EMPTY (-8)
#define FS_BAD_MOVE (-9)

struct File {
    char name[FS_NAME_MAX + 1];
    uint32_t size;
    uint8_t *data;
    uint32_t parent_id;
    uint8_t is_directory;
};

typedef struct File File;

struct Directory {
    char name[FS_NAME_MAX + 1];
    uint32_t id;
    uint32_t file_count;
    File files[FS_MAX_FILES];
};

typedef struct Directory Directory;

void fs_init(void);
uint32_t fs_used_bytes(void);
int32_t fs_create(const char *path);
int32_t fs_mkdir(const char *path);
int32_t fs_write(const char *path, const void *data, uint32_t size);
int32_t fs_read(const char *path, void *buffer, uint32_t size);
int32_t fs_read_at(const char *path, uint32_t offset, void *buffer, uint32_t size);
int32_t fs_stat(const char *path, uint32_t *size, uint32_t *is_directory);
int32_t fs_remove(const char *path);
int32_t fs_rmdir(const char *path);
int32_t fs_move(const char *source, const char *target);
int32_t fs_copy(const char *source, const char *target);
const Directory *fs_list(const char *path);

#endif
