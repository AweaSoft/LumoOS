#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../kernel/fs.h"
#include "../kernel/snapshot.h"
#include "../kernel/system_files.h"

static uint8_t before[FS_SNAPSHOT_SIZE];
static uint8_t after[FS_SNAPSHOT_SIZE];
static int imports;

int32_t fat12_import_as(const char *name, const char *target)
{
    (void)name;
    imports++;
    return fs_create(target);
}

static void setting(const char *text)
{
    assert(fs_write("/System/settings.SF", text, (uint32_t)strlen(text)) == FS_OK);
}

int main(void)
{
    uint32_t color = 0;
    fs_init();
    assert(system_files_init(1) == 1);
    assert(imports == 8);
    assert(fs_list("/Home/docs"));
    assert(fs_list("/Programs")->file_count == 8);
    assert(system_wallpaper(&color) && color == 0x16301e);
    {uint8_t w=0,t=0;assert(system_desktop_save(2,1)==FS_OK);assert(system_desktop_load(&w,&t)==FS_OK && w==2 && t==1);
     assert(system_desktop_save(5,1)==FS_INVALID);assert(fs_write("/System/desktop.cfg","USER",4)==FS_OK);
     assert(system_desktop_save(1,1)==FS_INVALID);char b[5]={0};assert(fs_read("/System/desktop.cfg",b,5)==4 && !strcmp(b,"USER"));}
    setting("ignored=1\r\nwallpaper=0x00FFD700\r\n");
    assert(system_wallpaper(&color) && color == 0xffd700);
    setting("wallpaper=0x01FFD700\n");
    assert(!system_wallpaper(&color));
    setting("wallpaper=0x00FFFFFG\n");
    assert(!system_wallpaper(&color));
    assert(fs_snapshot_export(before, sizeof(before)) == FS_OK);
    assert(system_files_init(0) == 0);
    assert(fs_snapshot_export(after, sizeof(after)) == FS_OK);
    assert(memcmp(before, after, sizeof(before)) == 0);
    fs_init();
    assert(system_files_init(-2) == 0);
    assert(fs_list("/")->file_count == 0);
    fs_init();
    assert(fs_create("/user.txt") == FS_OK);
    assert(fs_write("/user.txt", "safe", 4) == FS_OK);
    assert(fs_snapshot_export(before, sizeof(before)) == FS_OK);
    assert(system_files_init(0) == 0);
    assert(fs_snapshot_export(after, sizeof(after)) == FS_OK);
    assert(memcmp(before, after, sizeof(before)) == 0);
    puts("system files: PASS");
    return 0;
}
