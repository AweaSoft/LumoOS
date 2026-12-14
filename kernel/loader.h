#ifndef LUMO_LOADER_H
#define LUMO_LOADER_H

#include <stdint.h>
#include "../net/net.h"
#include "../gui/alarms.h"

#define LXE_LOAD_ADDRESS 0x01000000U
#define LXE_MAX_CODE_SIZE 65536U

#define LXE_OK 0
#define LXE_NOT_FOUND (-1)
#define LXE_BAD_FORMAT (-2)
#define LXE_BAD_ADDRESS (-3)
#define LXE_READ_ERROR (-4)
#define LXE_NESTING_LIMIT (-5)

struct LxeApi {
    void (*write)(const char *text);
    void (*gui_rect)(int32_t x, int32_t y, int32_t width, int32_t height, uint32_t color);
    void (*gui_draw_text)(int32_t x, int32_t y, const char *text, uint32_t color);
    int32_t (*gui_get_mouse_x)(void);
    int32_t (*gui_get_mouse_y)(void);
    void (*gui_present)(void);
    void (*gui_wait_click)(void);
    int32_t (*gui_get_key)(void);
    int32_t (*program_spawn)(const char *name, const char *argument);
    int32_t (*fs_list_name)(uint32_t index, char *name, uint32_t capacity);
    int32_t (*fs_read)(const char *name, void *buffer, uint32_t size);
    int32_t (*fs_write)(const char *name, const void *buffer, uint32_t size);
    int32_t (*gui_get_click)(int32_t *x, int32_t *y);
    void (*gui_idle)(void);
    int32_t (*gui_get_mouse_event)(int32_t *x, int32_t *y, uint32_t *buttons);
    void (*gui_clear)(int32_t x, int32_t y, int32_t width, int32_t height);
    uint32_t (*gui_get_mouse_buttons)(void);
    int32_t (*http_get)(const char *url, struct NetHttpResult *result, uint8_t *body, uint32_t capacity);
    uint32_t (*get_ticks)(void);
    int32_t (*fs_create)(const char *name);
    int32_t (*fs_remove)(const char *name);
    int32_t (*fs_mkdir)(const char *path);
    int32_t (*fs_list_entry)(const char *path, uint32_t index, char *name, uint32_t capacity, uint32_t *is_directory);
    int32_t (*fs_rmdir)(const char *path);
    int32_t (*fs_move)(const char *source, const char *target);
    int32_t (*fs_copy)(const char *source, const char *target);
    int32_t (*run_script)(const char *path);
    int32_t (*http_get_location)(const char *url, struct NetHttpResult *result, uint8_t *body, uint32_t capacity, char *location, uint32_t location_capacity);
    uint8_t *(*http_scratch)(uint32_t *content_kind);
    int32_t (*clipboard_set)(const char *text, uint32_t length);
    const char *(*clipboard_get)(uint32_t *length);
    int32_t (*fs_stat)(const char *path, uint32_t *size, uint32_t *is_directory);
    int32_t (*clock_status)(struct ClockStatus *out);
    int32_t (*clock_alarm)(uint32_t target);
    int32_t (*clock_timer)(uint32_t seconds);
    void (*clock_ack)(uint32_t flags);
    int32_t (*net_config_get)(struct NetConfig *config);
    int32_t (*net_config_set)(const struct NetConfig *config);
    int32_t (*net_config_validate)(const struct NetConfig *config);
    int32_t (*gui_screen_size)(uint32_t *width, uint32_t *height);
    uint8_t *(*browser_workspace)(void);
};

int32_t program_spawn(const char *name, const char *argument);
int32_t program_run_builtin_fileman(void);
int32_t program_run(const char *name);
int32_t program_run_with_argument(const char *name, const char *argument);

#endif
