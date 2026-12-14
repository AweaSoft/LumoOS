#include <stdint.h>
#include "fs.h"

static uint8_t file_pool[FS_POOL_SIZE] __attribute__((section(".fs_pool")));
static File nodes[FS_MAX_FILES];
static uint8_t used[FS_MAX_FILES];
static Directory listing;
static uint32_t pool_used;

static int valid_char(char ch)
{
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
           (ch >= '0' && ch <= '9') || ch == '.' || ch == '_' || ch == '-';
}

static int32_t find_child(uint32_t parent, const char *name)
{
    for (uint32_t i = 0; i < FS_MAX_FILES; i++) {
        uint32_t j = 0;
        if (!used[i] || nodes[i].parent_id != parent) continue;
        while (nodes[i].name[j] && nodes[i].name[j] == name[j]) j++;
        if (nodes[i].name[j] == name[j]) return (int32_t)i;
    }
    return FS_NOT_FOUND;
}

static int32_t parse_path(const char *path, uint32_t *parent, char *name, uint8_t allow_root)
{
    uint32_t pos = 0;
    uint32_t directory = 0;
    if (!path) return FS_INVALID;
    if (path[pos] == '/') pos++;
    if (!path[pos]) {
        if (!allow_root || pos == 0) return FS_INVALID;
        *parent = 0;
        name[0] = 0;
        return FS_OK;
    }
    for (;;) {
        uint32_t length = 0;
        int32_t index;
        while (path[pos] && path[pos] != '/') {
            if (pos >= FS_PATH_MAX || length >= FS_NAME_MAX || !valid_char(path[pos])) return FS_INVALID;
            name[length++] = path[pos++];
        }
        name[length] = 0;
        if (!length || (length == 1 && name[0] == '.') ||
            (length == 2 && name[0] == '.' && name[1] == '.')) return FS_INVALID;
        if (!path[pos]) {
            if (pos + (path[0] == '/' ? 0U : 1U) > FS_PATH_MAX) return FS_INVALID;
            *parent = directory;
            return FS_OK;
        }
        if (pos >= FS_PATH_MAX || !path[pos + 1]) return FS_INVALID;
        index = find_child(directory, name);
        if (index < 0) return FS_NOT_FOUND;
        if (!nodes[index].is_directory) return FS_NOT_DIR;
        directory = (uint32_t)index + 1;
        pos++;
    }
}

static int32_t lookup(const char *path)
{
    char name[FS_NAME_MAX + 1];
    uint32_t parent;
    int32_t result = parse_path(path, &parent, name, 0);
    if (result != FS_OK) return result;
    return find_child(parent, name);
}

static int32_t create_node(const char *path, uint8_t directory)
{
    char name[FS_NAME_MAX + 1];
    uint32_t parent;
    uint32_t i;
    int32_t result = parse_path(path, &parent, name, 0);
    if (result != FS_OK) return result;
    if (find_child(parent, name) >= 0) return FS_EXISTS;
    for (i = 0; i < FS_MAX_FILES && used[i]; i++) {}
    if (i == FS_MAX_FILES) return FS_TOO_MANY_FILES;
    for (uint32_t j = 0; j <= FS_NAME_MAX; j++) {
        nodes[i].name[j] = name[j];
        if (!name[j]) break;
    }
    nodes[i].parent_id = parent;
    nodes[i].is_directory = directory;
    nodes[i].size = 0;
    nodes[i].data = 0;
    used[i] = 1;
    return FS_OK;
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
    if (!length) {
        file->data = 0;
        return;
    }
    start = (uint32_t)(file->data - file_pool);
    for (uint32_t i = start + length; i < pool_used; i++) file_pool[i - length] = file_pool[i];
    for (uint32_t i = 0; i < FS_MAX_FILES; i++) {
        File *other = &nodes[i];
        if (used[i] && other->data && (uint32_t)(other->data - file_pool) > start) other->data -= length;
    }
    pool_used -= length;
    file->size = 0;
    file->data = 0;
}

void fs_init(void)
{
    for (uint32_t i = 0; i < FS_MAX_FILES; i++) used[i] = 0;
    pool_used = 0;
}

uint32_t fs_used_bytes(void) { return pool_used; }

int32_t fs_create(const char *path) { return create_node(path, 0); }
int32_t fs_mkdir(const char *path) { return create_node(path, 1); }

int32_t fs_write(const char *path, const void *data, uint32_t size)
{
    int32_t index = lookup(path);
    const uint8_t *bytes = (const uint8_t *)data;
    File *file;
    if (index < 0) return index;
    file = &nodes[index];
    if (file->is_directory) return FS_IS_DIR;
    if (size && !data) return FS_INVALID;
    if (overlaps_pool(data, size)) return FS_INVALID;
    if (size > FS_POOL_SIZE - pool_used + file->size) return FS_NO_SPACE;
    remove_contents(file);
    if (size) {
        file->data = file_pool + pool_used;
        for (uint32_t i = 0; i < size; i++) file->data[i] = bytes[i];
        file->size = size;
        pool_used += size;
    }
    return FS_OK;
}

int32_t fs_read_at(const char *path, uint32_t offset, void *buffer, uint32_t size)
{
    int32_t index = lookup(path);
    uint8_t *bytes = (uint8_t *)buffer;
    const File *file;
    uint32_t count;
    if (index < 0) return index;
    file = &nodes[index];
    if (file->is_directory) return FS_IS_DIR;
    if (size && !buffer) return FS_INVALID;
    if (offset >= file->size) return 0;
    count = file->size - offset;
    if (count > size) count = size;
    if (overlaps_pool(buffer, count)) return FS_INVALID;
    for (uint32_t i = 0; i < count; i++) bytes[i] = file->data[offset + i];
    return (int32_t)count;
}

int32_t fs_read(const char *path, void *buffer, uint32_t size) { return fs_read_at(path, 0, buffer, size); }

int32_t fs_stat(const char *path, uint32_t *size, uint32_t *is_directory)
{
    int32_t index;
    if (!size || !is_directory) return FS_INVALID;
    index = lookup(path);
    if (index < 0) return index;
    *size = nodes[index].size;
    *is_directory = nodes[index].is_directory;
    return FS_OK;
}

int32_t fs_remove(const char *path)
{
    int32_t index = lookup(path);
    if (index < 0) return index;
    if (nodes[index].is_directory) return FS_IS_DIR;
    remove_contents(&nodes[index]);
    used[index] = 0;
    return FS_OK;
}

const Directory *fs_list(const char *path)
{
    char name[FS_NAME_MAX + 1];
    uint32_t parent;
    uint32_t id;
    int32_t result = parse_path(path, &parent, name, 1);
    if (result != FS_OK) return 0;
    if (!name[0]) {
        id = 0;
        listing.name[0] = '/';
        listing.name[1] = 0;
    } else {
        result = find_child(parent, name);
        if (result < 0 || !nodes[result].is_directory) return 0;
        id = (uint32_t)result + 1;
        for (uint32_t i = 0; i <= FS_NAME_MAX; i++) {
            listing.name[i] = name[i];
            if (!name[i]) break;
        }
    }
    listing.id = id;
    listing.file_count = 0;
    for (uint32_t i = 0; i < FS_MAX_FILES; i++) {
        if (used[i] && nodes[i].parent_id == id) listing.files[listing.file_count++] = nodes[i];
    }
    return &listing;
}

static void snapshot_put32(uint8_t *p, uint32_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16);
    p[3] = (uint8_t)(value >> 24);
}

static uint32_t snapshot_get32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

int32_t fs_snapshot_export(uint8_t *buffer, uint32_t size)
{
    uint32_t offset = 0;
    if (!buffer || size != 1536U + FS_POOL_SIZE || overlaps_pool(buffer, size)) return FS_INVALID;
    for (uint32_t i = 0; i < size; i++) buffer[i] = 0;
    for (uint32_t i = 0; i < FS_MAX_FILES; i++) {
        uint8_t *entry = buffer + i * 48;
        if (!used[i]) continue;
        for (uint32_t j = 0; j < 32; j++) {
            entry[j] = (uint8_t)nodes[i].name[j];
            if (!nodes[i].name[j]) break;
        }
        snapshot_put32(entry + 32, nodes[i].parent_id);
        snapshot_put32(entry + 36, nodes[i].size);
        snapshot_put32(entry + 40, nodes[i].is_directory ? 0 : offset);
        snapshot_put32(entry + 44, nodes[i].is_directory ? 2 : 1);
        if (!nodes[i].is_directory) {
            for (uint32_t j = 0; j < nodes[i].size; j++) buffer[1536U + offset + j] = nodes[i].data[j];
            offset += nodes[i].size;
        }
    }
    return FS_OK;
}

int32_t fs_snapshot_import(const uint8_t *buffer, uint32_t size)
{
    uint32_t total = 0;
    if (!buffer || size != 1536U + FS_POOL_SIZE || overlaps_pool(buffer, size)) return FS_INVALID;
    for (uint32_t i = 0; i < FS_MAX_FILES; i++) {
        const uint8_t *entry = buffer + i * 48;
        uint32_t type = snapshot_get32(entry + 44);
        uint32_t parent = snapshot_get32(entry + 32);
        uint32_t length = snapshot_get32(entry + 36);
        uint32_t offset = snapshot_get32(entry + 40);
        uint32_t name_length = 0;
        uint32_t path_length = 0;
        uint32_t ancestor;
        if (!type) {
            for (uint32_t j = 0; j < 48; j++) if (entry[j]) return FS_INVALID;
            continue;
        }
        if (type > 2 || parent > FS_MAX_FILES) return FS_INVALID;
        while (name_length < 32 && entry[name_length]) {
            if (!valid_char((char)entry[name_length])) return FS_INVALID;
            name_length++;
        }
        if (!name_length || name_length > FS_NAME_MAX ||
            (name_length == 1 && entry[0] == '.') ||
            (name_length == 2 && entry[0] == '.' && entry[1] == '.')) return FS_INVALID;
        for (uint32_t j = name_length; j < 32; j++) if (entry[j]) return FS_INVALID;
        if (type == 2) {
            if (length || offset) return FS_INVALID;
        } else {
            if (offset != total || length > FS_POOL_SIZE - total) return FS_INVALID;
            total += length;
        }
        for (uint32_t j = 0; j < i; j++) {
            const uint8_t *other = buffer + j * 48;
            uint32_t k = 0;
            if (!snapshot_get32(other + 44) || snapshot_get32(other + 32) != parent) continue;
            while (k < 32 && entry[k] == other[k] && entry[k]) k++;
            if (k < 32 && entry[k] == other[k]) return FS_INVALID;
        }
        path_length = name_length + 1;
        ancestor = parent;
        for (uint32_t depth = 0; ancestor; depth++) {
            const uint8_t *record;
            uint32_t j = 0;
            if (depth >= FS_MAX_FILES || ancestor > FS_MAX_FILES || ancestor == i + 1) return FS_INVALID;
            record = buffer + (ancestor - 1) * 48;
            if (snapshot_get32(record + 44) != 2) return FS_INVALID;
            while (j < 32 && record[j]) j++;
            if (!j || j > FS_NAME_MAX) return FS_INVALID;
            path_length += j + 1;
            if (path_length > FS_PATH_MAX) return FS_INVALID;
            ancestor = snapshot_get32(record + 32);
        }
    }
    for (uint32_t i = 0; i < FS_MAX_FILES; i++) {
        const uint8_t *entry = buffer + i * 48;
        uint32_t type = snapshot_get32(entry + 44);
        used[i] = type != 0;
        if (!type) continue;
        for (uint32_t j = 0; j < 32; j++) nodes[i].name[j] = (char)entry[j];
        nodes[i].parent_id = snapshot_get32(entry + 32);
        nodes[i].size = snapshot_get32(entry + 36);
        nodes[i].is_directory = type == 2;
        nodes[i].data = nodes[i].size ? file_pool + snapshot_get32(entry + 40) : 0;
    }
    for (uint32_t i = 0; i < total; i++) file_pool[i] = buffer[1536U + i];
    pool_used = total;
    return FS_OK;
}

int32_t fs_rmdir(const char *path)
{
    int32_t index = lookup(path);
    if (index < 0) return index;
    if (!nodes[index].is_directory) return FS_NOT_DIR;
    for (uint32_t i = 0; i < FS_MAX_FILES; i++) {
        if (used[i] && nodes[i].parent_id == (uint32_t)index + 1) return FS_NOT_EMPTY;
    }
    used[index] = 0;
    return FS_OK;
}

int32_t fs_move(const char *source, const char *target)
{
    int32_t index = lookup(source);
    char name[FS_NAME_MAX + 1];
    uint32_t parent;
    uint32_t destination_length = 0;
    int32_t result;
    if (index < 0) return index;
    result = parse_path(target, &parent, name, 0);
    if (result != FS_OK) return result;
    result = find_child(parent, name);
    if (result >= 0) return result == index ? FS_OK : FS_EXISTS;
    for (uint32_t p = parent; p; p = nodes[p - 1].parent_id) {
        if (p == (uint32_t)index + 1) return FS_BAD_MOVE;
    }
    while (target[destination_length]) destination_length++;
    if (target[0] != '/') destination_length++;
    if (nodes[index].is_directory) {
        for (uint32_t i = 0; i < FS_MAX_FILES; i++) {
            uint32_t p;
            uint32_t suffix = 0;
            if (!used[i] || i == (uint32_t)index) continue;
            p = i + 1;
            while (p && p != (uint32_t)index + 1) {
                uint32_t j = 0;
                while (nodes[p - 1].name[j]) j++;
                suffix += 1 + j;
                p = nodes[p - 1].parent_id;
            }
            if (p && suffix > FS_PATH_MAX - destination_length) return FS_INVALID;
        }
    }
    nodes[index].parent_id = parent;
    for (uint32_t i = 0; i <= FS_NAME_MAX; i++) {
        nodes[index].name[i] = name[i];
        if (!name[i]) break;
    }
    return FS_OK;
}

int32_t fs_copy(const char *source, const char *target)
{
    int32_t index = lookup(source);
    char name[FS_NAME_MAX + 1];
    uint32_t parent;
    uint32_t slot;
    int32_t result;
    if (index < 0) return index;
    if (nodes[index].is_directory) return FS_IS_DIR;
    result = parse_path(target, &parent, name, 0);
    if (result != FS_OK) return result;
    if (find_child(parent, name) >= 0) return FS_EXISTS;
    if (nodes[index].size > FS_POOL_SIZE - pool_used) return FS_NO_SPACE;
    for (slot = 0; slot < FS_MAX_FILES && used[slot]; slot++) {}
    if (slot == FS_MAX_FILES) return FS_TOO_MANY_FILES;
    for (uint32_t i = 0; i <= FS_NAME_MAX; i++) {
        nodes[slot].name[i] = name[i];
        if (!name[i]) break;
    }
    nodes[slot].parent_id = parent;
    nodes[slot].size = nodes[index].size;
    nodes[slot].is_directory = 0;
    nodes[slot].data = nodes[slot].size ? file_pool + pool_used : 0;
    for (uint32_t i = 0; i < nodes[slot].size; i++) nodes[slot].data[i] = nodes[index].data[i];
    pool_used += nodes[slot].size;
    used[slot] = 1;
    return FS_OK;
}
