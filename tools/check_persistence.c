#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../kernel/fs.h"
#include "../kernel/snapshot.h"

#define SECTORS 4105U
static uint8_t disk[SECTORS * 512U];
static uint8_t copy[FS_SNAPSHOT_SIZE];
static int fail_after = -1;
static int available = 1;

int32_t storage_init(void) { return available ? 0 : -1; }
int32_t storage_read(uint32_t sector, void *buffer)
{
    if (sector >= SECTORS) return -1;
    memcpy(buffer, disk + sector * 512U, 512);
    return 0;
}
int32_t storage_write(uint32_t sector, const void *buffer)
{
    if (sector == 0 || sector >= SECTORS || fail_after == 0) return -1;
    if (fail_after > 0) fail_after--;
    memcpy(disk + sector * 512U, buffer, 512);
    return 0;
}
int32_t storage_flush(void) { return 0; }

int main(void)
{
    char result[16];
    memset(disk, 0, sizeof(disk));
    fs_init();
    assert(snapshot_startup() == 1);
    assert(fs_mkdir("/docs") == 0);
    assert(fs_create("/docs/note.txt") == 0);
    assert(fs_write("/docs/note.txt", "first", 5) == 0);
    assert(snapshot_save() == 0);
    assert(fs_write("/docs/note.txt", "second", 6) == 0);
    assert(snapshot_save() == 0);
    fs_init();
    assert(snapshot_startup() == 0);
    assert(fs_read("/docs/note.txt", result, sizeof(result)) == 6 && !memcmp(result, "second", 6));
    disk[(2053U + 1U) * 512U + 1536] ^= 1;
    fs_init();
    assert(snapshot_startup() == 2);
    assert(fs_read("/docs/note.txt", result, sizeof(result)) == 5 && !memcmp(result, "first", 5));
    assert(fs_write("/docs/note.txt", "third", 5) == 0);
    fail_after = 900;
    assert(snapshot_save() < 0);
    fail_after = -1;
    fs_init();
    assert(snapshot_startup() == 2);
    assert(fs_read("/docs/note.txt", result, sizeof(result)) == 5 && !memcmp(result, "first", 5));
    assert(snapshot_save() == 0);
    assert(fs_snapshot_export(copy, sizeof(copy)) == 0);
    copy[32] = 1;
    assert(fs_snapshot_import(copy, sizeof(copy)) == FS_INVALID);
    assert(fs_read("/docs/note.txt", result, sizeof(result)) == 5 && !memcmp(result, "first", 5));
    disk[512] = 'X';
    disk[2053U * 512U] = 'X';
    assert(snapshot_startup() == -2);
    assert(snapshot_save() < 0);
    assert(fs_read("/docs/note.txt", result, sizeof(result)) == 5 && !memcmp(result, "first", 5));
    available = 0;
    assert(snapshot_startup() < 0);
    assert(snapshot_save() < 0);
    puts("PASS save, reboot restore, corrupt latest fallback, interrupted save, invalid tree and absent device");
}
