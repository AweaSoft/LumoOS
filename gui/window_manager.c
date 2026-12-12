#include "window_manager.h"

static int find_slot(const struct WindowManager *wm, WmHandle handle)
{
    if (!wm || handle == WM_NONE) return -1;
    for (uint32_t i = 0; i < WM_LIMIT; i++) {
        if (wm->windows[i].handle == handle) return (int)i;
    }
    return -1;
}

static void focus_top(struct WindowManager *wm)
{
    wm->focused = WM_NONE;
    for (uint32_t z = wm->count; z > 0; z--) {
        struct WmWindow *window = &wm->windows[wm->order[z - 1]];
        if (!window->minimized) {
            wm->focused = window->handle;
            return;
        }
    }
}

void wm_init(struct WindowManager *wm)
{
    if (!wm) return;
    for (uint32_t i = 0; i < WM_LIMIT; i++) {
        wm->windows[i].handle = WM_NONE;
        wm->order[i] = 0;
    }
    wm->count = 0;
    wm->focused = WM_NONE;
    wm->next_handle = 1;
}

WmHandle wm_open(struct WindowManager *wm, int32_t x, int32_t y, int32_t width, int32_t height, const char *title)
{
    uint32_t slot = 0;
    uint32_t i = 0;
    WmHandle handle;
    struct WmWindow *window;
    if (!wm || !title || width <= 0 || height <= 0 || wm->count >= WM_LIMIT) return WM_NONE;
    while (slot < WM_LIMIT && wm->windows[slot].handle != WM_NONE) slot++;
    if (slot == WM_LIMIT) return WM_NONE;
    do {
        handle = wm->next_handle++;
        if (wm->next_handle == WM_NONE) wm->next_handle = 1;
    } while (handle == WM_NONE || find_slot(wm, handle) >= 0);
    window = &wm->windows[slot];
    window->handle = handle;
    window->x = x;
    window->y = y;
    window->width = width;
    window->height = height;
    window->minimized = 0;
    while (i < WM_TITLE_MAX && title[i]) {
        window->title[i] = title[i];
        i++;
    }
    window->title[i] = '\0';
    wm->order[wm->count++] = (uint8_t)slot;
    wm->focused = handle;
    return handle;
}

int wm_close(struct WindowManager *wm, WmHandle handle)
{
    int slot = find_slot(wm, handle);
    uint32_t z;
    if (slot < 0) return 0;
    for (z = 0; z < wm->count && wm->order[z] != (uint8_t)slot; z++) {}
    if (z == wm->count) return 0;
    for (uint32_t i = z + 1; i < wm->count; i++) wm->order[i - 1] = wm->order[i];
    wm->count--;
    wm->windows[slot].handle = WM_NONE;
    focus_top(wm);
    return 1;
}

int wm_focus(struct WindowManager *wm, WmHandle handle)
{
    int slot = find_slot(wm, handle);
    uint32_t z;
    if (slot < 0 || wm->windows[slot].minimized) return 0;
    for (z = 0; z < wm->count && wm->order[z] != (uint8_t)slot; z++) {}
    if (z == wm->count) return 0;
    for (uint32_t i = z + 1; i < wm->count; i++) wm->order[i - 1] = wm->order[i];
    wm->order[wm->count - 1] = (uint8_t)slot;
    wm->focused = handle;
    return 1;
}

int wm_minimize(struct WindowManager *wm, WmHandle handle)
{
    int slot = find_slot(wm, handle);
    if (slot < 0) return 0;
    wm->windows[slot].minimized = 1;
    focus_top(wm);
    return 1;
}

int wm_restore(struct WindowManager *wm, WmHandle handle)
{
    int slot = find_slot(wm, handle);
    if (slot < 0) return 0;
    wm->windows[slot].minimized = 0;
    return wm_focus(wm, handle);
}

int wm_move(struct WindowManager *wm, WmHandle handle, int32_t x, int32_t y)
{
    int slot = find_slot(wm, handle);
    if (slot < 0) return 0;
    wm->windows[slot].x = x;
    wm->windows[slot].y = y;
    return 1;
}

WmHandle wm_hit_test(const struct WindowManager *wm, int32_t x, int32_t y)
{
    if (!wm) return WM_NONE;
    for (uint32_t z = wm->count; z > 0; z--) {
        const struct WmWindow *window = &wm->windows[wm->order[z - 1]];
        if (!window->minimized && (int64_t)x >= window->x && (int64_t)y >= window->y &&
            (int64_t)x < (int64_t)window->x + window->width &&
            (int64_t)y < (int64_t)window->y + window->height) return window->handle;
    }
    return WM_NONE;
}

WmHandle wm_click(struct WindowManager *wm, int32_t x, int32_t y)
{
    WmHandle handle = wm_hit_test(wm, x, y);
    if (handle != WM_NONE) wm_focus(wm, handle);
    return handle;
}

const struct WmWindow *wm_get(const struct WindowManager *wm, WmHandle handle)
{
    int slot = find_slot(wm, handle);
    return slot < 0 ? 0 : &wm->windows[slot];
}

const struct WmWindow *wm_at_z(const struct WindowManager *wm, uint32_t z)
{
    if (!wm || z >= wm->count) return 0;
    return &wm->windows[wm->order[z]];
}
