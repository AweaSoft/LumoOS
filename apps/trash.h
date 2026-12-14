#ifndef LUMO_TRASH_H
#define LUMO_TRASH_H
#include <stdint.h>
#include "../kernel/loader.h"
#include "../kernel/fs.h"
#define TRASH_PATH "/Trash"
#define TRASH_OWNER_PATH "/Trash/.LUMO-OWNER"
#define TRASH_MAGIC "LUMO-TRASH-1\n"
#define TRASH_MAGIC_LENGTH 13U

static uint8_t trash_same(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}
static uint8_t trash_inside(const char *path)
{
    static const char prefix[] = TRASH_PATH;
    uint32_t i = 0;
    while (prefix[i] && path[i] == prefix[i]) i++;
    return prefix[i] == 0 && (path[i] == 0 || path[i] == '/');
}
static uint8_t trash_owned(const struct LxeApi *api)
{
    char marker[TRASH_MAGIC_LENGTH];
    uint32_t size, kind;
    if (api->fs_stat(TRASH_OWNER_PATH, &size, &kind) != FS_OK || kind || size != TRASH_MAGIC_LENGTH) return 0;
    if (api->fs_read(TRASH_OWNER_PATH, marker, sizeof(marker)) != (int32_t)sizeof(marker)) return 0;
    for (uint32_t i = 0; i < sizeof(marker); i++) if (marker[i] != TRASH_MAGIC[i]) return 0;
    return 1;
}
static int32_t trash_prepare(const struct LxeApi *api)
{
    uint32_t size, kind;
    int32_t result = api->fs_stat(TRASH_PATH, &size, &kind);
    if (result == FS_OK) return kind && trash_owned(api) ? FS_OK : FS_EXISTS;
    if (result != FS_NOT_FOUND) return result;
    result = api->fs_mkdir(TRASH_PATH);
    if (result != FS_OK) return result;
    result = api->fs_create(TRASH_OWNER_PATH);
    if (result == FS_OK) {
        result = api->fs_write(TRASH_OWNER_PATH, TRASH_MAGIC, TRASH_MAGIC_LENGTH);
        if (result != FS_OK) (void)api->fs_remove(TRASH_OWNER_PATH);
    }
    if (result != FS_OK) (void)api->fs_rmdir(TRASH_PATH);
    return result;
}
static void trash_paths(uint32_t id, char data[16], char meta[16])
{
    static const char hex[] = "0123456789ABCDEF";
    const char *prefix = "/Trash/D";
    for (uint32_t i = 0; i < 8; i++) data[i] = meta[i] = prefix[i];
    meta[7] = 'M';
    for (uint32_t i = 0; i < 7; i++) {
        data[8 + i] = meta[8 + i] = hex[(id >> (24U - 4U * i)) & 15U];
    }
    data[15] = meta[15] = 0;
}
static uint8_t trash_pair_path(const char *data, char meta[16])
{
    static const char prefix[] = "/Trash/D";
    uint32_t i = 0;
    while (i < 8 && data[i] && data[i] == prefix[i]) { meta[i] = data[i]; i++; }
    if (i != 8) return 0;
    for (; i < 15; i++) {
        char c = data[i];
        if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F'))) return 0;
        meta[i] = c;
    }
    if (data[15]) return 0;
    meta[7] = 'M'; meta[15] = 0;
    return 1;
}
static int32_t trash_original(const struct LxeApi *api, const char *data, char path[256])
{
    char meta[16], stored[TRASH_MAGIC_LENGTH + FS_PATH_MAX + 1U];
    uint32_t size, kind;
    int32_t result;
    if (!trash_owned(api) || !trash_pair_path(data, meta)) return FS_INVALID;
    result = api->fs_stat(meta, &size, &kind);
    if (result != FS_OK || kind || size <= TRASH_MAGIC_LENGTH || size > TRASH_MAGIC_LENGTH + FS_PATH_MAX) return FS_INVALID;
    result = api->fs_read(meta, stored, size);
    if (result != (int32_t)size) return FS_INVALID;
    for (uint32_t i = 0; i < TRASH_MAGIC_LENGTH; i++) if (stored[i] != TRASH_MAGIC[i]) return FS_INVALID;
    for (uint32_t i = TRASH_MAGIC_LENGTH; i < size; i++) {
        uint8_t c = (uint8_t)stored[i];
        if (!c || c < 32U || c > 126U) return FS_INVALID;
        path[i - TRASH_MAGIC_LENGTH] = (char)c;
    }
    path[size - TRASH_MAGIC_LENGTH] = 0;
    if (path[0] != '/' || trash_inside(path)) return FS_INVALID;
    return FS_OK;
}
static int32_t trash_move(const struct LxeApi *api, const char *source)
{
    char data[16], meta[16], stored[TRASH_MAGIC_LENGTH + FS_PATH_MAX];
    uint32_t size, kind, n = 0;
    int32_t result;
    if (!source || source[0] != '/' || trash_inside(source)) return FS_INVALID;
    while (source[n]) { if (n >= FS_PATH_MAX) return FS_INVALID; n++; }
    if (n < 2) return FS_INVALID;
    result = api->fs_stat(source, &size, &kind);
    if (result != FS_OK) return result;
    result = trash_prepare(api);
    if (result != FS_OK) return result;
    for (uint32_t id = 0; id < 1024U; id++) {
        trash_paths(id, data, meta);
        result = api->fs_stat(data, &size, &kind);
        if (result == FS_OK) continue;
        if (result != FS_NOT_FOUND) return result;
        result = api->fs_create(meta);
        if (result == FS_EXISTS) continue;
        if (result != FS_OK) return result;
        for (uint32_t i = 0; i < TRASH_MAGIC_LENGTH; i++) stored[i] = TRASH_MAGIC[i];
        for (uint32_t i = 0; i < n; i++) stored[TRASH_MAGIC_LENGTH + i] = source[i];
        result = api->fs_write(meta, stored, TRASH_MAGIC_LENGTH + n);
        if (result == FS_OK) result = api->fs_move(source, data);
        if (result != FS_OK) (void)api->fs_remove(meta);
        return result;
    }
    return FS_TOO_MANY_FILES;
}
static int32_t trash_restore(const struct LxeApi *api, const char *data)
{
    char meta[16], original[256];
    int32_t result = trash_original(api, data, original);
    if (result != FS_OK || !trash_pair_path(data, meta)) return FS_INVALID;
    result = api->fs_move(data, original);
    if (result != FS_OK) return result;
    return api->fs_remove(meta);
}
static int32_t trash_purge(const struct LxeApi *api, const char *data)
{
    char meta[16], original[256];
    uint32_t size, kind;
    int32_t result = trash_original(api, data, original);
    if (result != FS_OK || !trash_pair_path(data, meta)) return FS_INVALID;
    result = api->fs_stat(data, &size, &kind);
    if (result != FS_OK) return result;
    result = kind ? api->fs_rmdir(data) : api->fs_remove(data);
    if (result != FS_OK) return result;
    return api->fs_remove(meta);
}
#endif
