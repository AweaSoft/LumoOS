#include <stdint.h>
#include "fs.h"
#include "fat12.h"
#include "system_files.h"

static int32_t put_file(const char *path, const char *text)
{
    uint32_t n = 0;
    int32_t result = fs_create(path);
    if (result != FS_OK) return result;
    while (text[n]) n++;
    result = fs_write(path, text, n);
    if (result != FS_OK) fs_remove(path);
    return result;
}

int32_t system_files_init(int32_t snapshot_result)
{
    static const char *const dirs[] = {"/System", "/Programs", "/Scripts", "/Home", "/Temp", "/Home/docs", "/Home/games", "/Home/backgrounds"};
    static const char *const paths[] = {"/System/settings.SF", "/System/version.SF", "/System/users.SF", "/Scripts/startup.SH", "/Scripts/cleanup.SH", "/Scripts/game.SH", "/Temp/temp.txt"};
    static const char *const texts[] = {"wallpaper=0x0016301E\n", "version=Lumo OS v1.0\n", "user=root\n", "echo Welcome to Lumo OS\n", "rm /Temp/temp.txt\n", "echo Start Mines from Programs\n", ""};
    static const char *const names[] = {"FILEMAN.LXE", "LEXT.LXE", "LUMTAB.LXE", "MINES.LXE", "LIBO.LXE", "CALC.LXE", "CLOCK.LXE", "NETCFG.LXE", "VIEWER.LXE", "IMGDEC.MOD", "NETRTL.MOD", "XHCILAB.MOD"};
    static const char *const targets[] = {"/Programs/fileman.lxe", "/Programs/lext.lxe", "/Programs/lumtab.lxe", "/Programs/mines.lxe", "/Programs/libo.lxe", "/Programs/calc.lxe", "/Programs/clock.lxe", "/Programs/netcfg.lxe", "/Programs/viewer.lxe", "/Programs/imgdec.mod", "/Programs/netrtl.mod", "/Programs/xhcilab.mod"};
    const Directory *root = fs_list("/");
    int32_t errors = 0;
    /* A USB boot pack can initialize a temporary RAM FS when no data disk is
       available. Never treat an explicitly corrupt snapshot as an empty one. */
    if ((snapshot_result < 0 && !(snapshot_result == -1 && *(volatile uint32_t *)0x6810U == 0x4253554cU)) || !root || root->file_count) return 0;
    for (uint32_t i = 0; i < sizeof(dirs) / sizeof(dirs[0]); i++) if (fs_mkdir(dirs[i]) != FS_OK) errors++;
    for (uint32_t i = 0; i < sizeof(paths) / sizeof(paths[0]); i++) if (put_file(paths[i], texts[i]) != FS_OK) errors++;
    for (uint32_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) if (fat12_import_as(names[i], targets[i]) != FS_OK) errors++;
    return errors ? -1 : 1;
}

int32_t system_wallpaper(uint32_t *color)
{
    char data[513];
    int32_t count;
    if (!color) return 0;
    count = fs_read("/System/settings.SF", data, 512);
    if (count < 0 || fs_read_at("/System/settings.SF", 512, data + 512, 1) != 0) return 0;
    data[count] = 0;
    for (int32_t i = 0; i < count;) {
        int32_t start = i, end;
        uint32_t value = 0;
        static const char key[] = "wallpaper=0x";
        while (i < count && data[i] != '\n') i++;
        end = i;
        if (i < count) i++;
        if (end > start && data[end - 1] == '\r') end--;
        if (end - start != 20) continue;
        uint32_t j;
        for (j = 0; j < sizeof(key) - 1 && data[start + (int32_t)j] == key[j]; j++) {}
        if (j != sizeof(key) - 1) continue;
        for (; j < 20; j++) {
            char c = data[start + (int32_t)j];
            uint32_t digit;
            if (c >= '0' && c <= '9') digit = (uint32_t)(c - '0');
            else if (c >= 'a' && c <= 'f') digit = (uint32_t)(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') digit = (uint32_t)(c - 'A' + 10);
            else break;
            value = (value << 4) | digit;
        }
        if (j == 20 && value <= 0xFFFFFFU) { *color = value; return 1; }
    }
    return 0;
}

int32_t system_desktop_load(uint8_t *wallpaper, uint8_t *theme)
{
    uint8_t data[9];
    int32_t n = fs_read("/System/desktop.cfg", data, sizeof(data));
    if (!wallpaper || !theme || n != 8 || data[0] != 'L' || data[1] != 'D' || data[2] != '0' || data[3] != '1' || data[4] > 4 || data[5] > 2 || data[6] || data[7]) return FS_INVALID;
    *wallpaper = data[4]; *theme = data[5];
    return FS_OK;
}
int32_t system_desktop_save(uint8_t wallpaper, uint8_t theme)
{
    uint8_t old_wall, old_theme, data[8] = {'L','D','0','1',0,0,0,0};
    uint8_t created = 0;
    uint32_t size, kind;
    int32_t n;
    if (wallpaper > 4 || theme > 2) return FS_INVALID;
    n = fs_stat("/System/desktop.cfg", &size, &kind);
    if (n == FS_NOT_FOUND) { n = fs_create("/System/desktop.cfg"); if (n != FS_OK) return n; created = 1; }
    else if (n != FS_OK || kind || system_desktop_load(&old_wall, &old_theme) != FS_OK) return FS_INVALID;
    data[4] = wallpaper; data[5] = theme;
    n = fs_write("/System/desktop.cfg", data, sizeof(data));
    if (n != FS_OK && created) (void)fs_remove("/System/desktop.cfg");
    return n;
}
