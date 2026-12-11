#include <stdint.h>
#include "fs.h"

static uint8_t file_pool[FS_POOL_SIZE] __attribute__((section(".fs_pool")));
static Directory root;
static uint32_t pool_used;

static int32_t valid_name(const char *path, const char **name)
{
    uint32_t length = 0;
    const char *current;

    if (path == 0) return FS_INVALID;
    current = path;
    if (*current == '/') current++;
    if (*current == '\0') return FS_INVALID;

    while (current[length] != '\0') {
        char ch = current[length];
        if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
              (ch >= '0' && ch <= '9') || ch == '.' || ch == '_' || ch == '-')) {
            return FS_INVALID;
        }
        length++;
        if (length > FS_NAME_MAX) return FS_INVALID;
    }
    if ((length == 1 && current[0] == '.') ||
        (length == 2 && current[0] == '.' && current[1] == '.')) return FS_INVALID;
    *name = current;
    return FS_OK;
}

static uint8_t same_name(const char *left, const char *right)
{
    while (*left != '\0' && *left == *right) {
        left++;
        right++;
    }
    return *left == *right;
}

static int32_t find_file(const char *name)
{
    for (uint32_t i = 0; i < root.file_count; i++) {
        if (same_name(root.files[i].name, name)) return (int32_t)i;
    }
    return FS_NOT_FOUND;
}

static uint8_t overlaps_pool(const void *data, uint32_t size)
{
    uintptr_t begin = (uintptr_t)data;
    uintptr_t pool_begin = (uintptr_t)file_pool;
    uintptr_t pool_end = pool_begin + FS_POOL_SIZE;

    if (size == 0) return 0;
    if (begin > UINTPTR_MAX - size) return 1;
    return begin < pool_end && begin + size > pool_begin;
}

static void remove_contents(File *file)
{
    uint32_t start;
    uint32_t length = file->size;

    if (length == 0) {
        file->data = 0;
        return;
    }

    start = (uint32_t)(file->data - file_pool);
    for (uint32_t i = start + length; i < pool_used; i++) {
        file_pool[i - length] = file_pool[i];
    }
    for (uint32_t i = 0; i < root.file_count; i++) {
        File *other = &root.files[i];
        if (other->data != 0 && (uint32_t)(other->data - file_pool) > start) {
            other->data -= length;
        }
    }
    pool_used -= length;
    file->size = 0;
    file->data = 0;
}

void fs_init(void)
{
    root.name[0] = '/';
    root.name[1] = '\0';
    root.file_count = 0;
    pool_used = 0;
}

int32_t fs_create(const char *path)
{
    const char *name;
    File *file;
    uint32_t i;

    if (valid_name(path, &name) != FS_OK) return FS_INVALID;
    if (find_file(name) >= 0) return FS_EXISTS;
    if (root.file_count == FS_MAX_FILES) return FS_TOO_MANY_FILES;

    file = &root.files[root.file_count];
    i = 0;
    while (name[i] != '\0') {
        file->name[i] = name[i];
        i++;
    }
    file->name[i] = '\0';
    file->size = 0;
    file->data = 0;
    root.file_count++;
    return FS_OK;
}

int32_t fs_write(const char *path, const void *data, uint32_t size)
{
    const char *name;
    const uint8_t *bytes = (const uint8_t *)data;
    File *file;
    int32_t index;

    if (valid_name(path, &name) != FS_OK) return FS_INVALID;
    index = find_file(name);
    if (index < 0) return FS_NOT_FOUND;
    if (size != 0 && data == 0) return FS_INVALID;
    if (overlaps_pool(data, size)) return FS_INVALID;

    file = &root.files[index];
    if (size > FS_POOL_SIZE - pool_used + file->size) return FS_NO_SPACE;
    remove_contents(file);
    if (size != 0) {
        file->data = file_pool + pool_used;
        for (uint32_t i = 0; i < size; i++) file->data[i] = bytes[i];
        file->size = size;
        pool_used += size;
    }
    return FS_OK;
}

int32_t fs_read_at(const char *path, uint32_t offset, void *buffer, uint32_t size)
{
    const char *name;
    uint8_t *bytes = (uint8_t *)buffer;
    const File *file;
    int32_t index;
    uint32_t count;

    if (valid_name(path, &name) != FS_OK) return FS_INVALID;
    index = find_file(name);
    if (index < 0) return FS_NOT_FOUND;
    if (size != 0 && buffer == 0) return FS_INVALID;
    file = &root.files[index];
    if (offset >= file->size) return 0;
    count = file->size - offset;
    if (count > size) count = size;
    if (overlaps_pool(buffer, count)) return FS_INVALID;
    for (uint32_t i = 0; i < count; i++) bytes[i] = file->data[offset + i];
    return (int32_t)count;
}

int32_t fs_read(const char *path, void *buffer, uint32_t size)
{
    return fs_read_at(path, 0, buffer, size);
}

int32_t fs_remove(const char *path)
{
    const char *name;
    int32_t index;

    if (valid_name(path, &name) != FS_OK) return FS_INVALID;
    index = find_file(name);
    if (index < 0) return FS_NOT_FOUND;
    remove_contents(&root.files[index]);
    for (uint32_t i = (uint32_t)index + 1; i < root.file_count; i++) {
        root.files[i - 1] = root.files[i];
    }
    root.file_count--;
    return FS_OK;
}

const Directory *fs_list(const char *path)
{
    if (path == 0) return 0;
    if (path[0] == '/' && path[1] == '\0') return &root;
    return 0;
}
