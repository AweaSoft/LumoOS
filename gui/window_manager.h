#ifndef LUMO_WINDOW_MANAGER_H
#define LUMO_WINDOW_MANAGER_H

#include <stdint.h>

#define WM_LIMIT 5
#define WM_TITLE_MAX 31
#define WM_NONE 0U

typedef uint32_t WmHandle;

struct WmWindow {
    WmHandle handle;
    int32_t x;
    int32_t y;
    int32_t width;
    int32_t height;
    uint8_t minimized;
    char title[WM_TITLE_MAX + 1];
};

struct WindowManager {
    struct WmWindow windows[WM_LIMIT];
    uint8_t order[WM_LIMIT];
    uint8_t count;
    WmHandle focused;
    WmHandle next_handle;
};

void wm_init(struct WindowManager *wm);
WmHandle wm_open(struct WindowManager *wm, int32_t x, int32_t y, int32_t width, int32_t height, const char *title);
int wm_close(struct WindowManager *wm, WmHandle handle);
int wm_focus(struct WindowManager *wm, WmHandle handle);
int wm_minimize(struct WindowManager *wm, WmHandle handle);
int wm_restore(struct WindowManager *wm, WmHandle handle);
int wm_move(struct WindowManager *wm, WmHandle handle, int32_t x, int32_t y);
WmHandle wm_hit_test(const struct WindowManager *wm, int32_t x, int32_t y);
WmHandle wm_click(struct WindowManager *wm, int32_t x, int32_t y);
const struct WmWindow *wm_get(const struct WindowManager *wm, WmHandle handle);
const struct WmWindow *wm_at_z(const struct WindowManager *wm, uint32_t z);

#endif
