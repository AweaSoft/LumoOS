#ifndef LUMO_SYSTEM_FILES_H
#define LUMO_SYSTEM_FILES_H
#include <stdint.h>
int32_t system_files_init(int32_t snapshot_result);
int32_t system_wallpaper(uint32_t *color);
int32_t system_desktop_load(uint8_t *wallpaper, uint8_t *theme);
int32_t system_desktop_save(uint8_t wallpaper, uint8_t theme);
#endif
