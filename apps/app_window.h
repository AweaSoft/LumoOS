#ifndef LUMO_APP_WINDOW_H
#define LUMO_APP_WINDOW_H

#include <stdint.h>
#include "../kernel/loader.h"

struct AppWindow {
    int32_t x;
    int32_t y;
    int32_t width;
    int32_t height;
    int32_t close_x;
    int32_t close_y;
    int32_t close_width;
    int32_t close_height;
    int32_t drag_offset_x;
    int32_t drag_offset_y;
    uint32_t previous_buttons;
    uint8_t is_dragging;
};

static int window_inside(int32_t x, int32_t y, int32_t left, int32_t top, int32_t width, int32_t height)
{
    return x >= left && x < left + width && y >= top && y < top + height;
}

static int window_close_hit(const struct AppWindow *window, int32_t x, int32_t y)
{
    return window_inside(x, y, window->x + window->close_x, window->y + window->close_y,
                         window->close_width, window->close_height);
}

static void window_screen_size(const struct LxeApi *api, uint32_t *width, uint32_t *height)
{
    *width = 1024; *height = 768;
    if (api && api->http_get && api->http_get(0, 0, 0, 0) == NET_LOCATION_API &&
        api->http_get_location(0, 0, 0, 0, 0, 5) == NET_SCREEN_SIZE_API) {
        uint32_t w = 0, h = 0;
        if (api->gui_screen_size(&w, &h) == 0 && w >= 320 && w <= 1280 && h >= 200 && h <= 768) {
            *width = w; *height = h;
        }
    }
}

static int window_mouse(struct AppWindow *window, const struct LxeApi *api, int32_t x, int32_t y, uint32_t buttons)
{
    uint8_t left = (buttons & 1U) != 0;
    uint8_t was_left = (window->previous_buttons & 1U) != 0;
    int changed = 0;
    if (window->is_dragging && was_left) {
        int32_t new_x = x - window->drag_offset_x;
        int32_t new_y = y - window->drag_offset_y;
        uint32_t width, height;
        int32_t max_x, max_y;
        window_screen_size(api, &width, &height);
        max_x = (int32_t)width - window->width - 5;
        max_y = (int32_t)height - 50 - window->height - 5;
        if (max_x < 0) max_x = 0;
        if (max_y < 40) max_y = 40;
        if (new_x < 0) new_x = 0;
        if (new_x > max_x) new_x = max_x;
        if (new_y < 40) new_y = 40;
        if (new_y > max_y) new_y = max_y;
        if (new_x != window->x || new_y != window->y) {
            api->gui_clear(window->x, window->y, window->width + 5, window->height + 5);
            window->x = new_x;
            window->y = new_y;
            changed = 1;
        }
    }
    if (left && !was_left && !window_close_hit(window, x, y) &&
        window_inside(x, y, window->x + 8, window->y + 8, window->width - 16, 38)) {
        window->is_dragging = 1;
        window->drag_offset_x = x - window->x;
        window->drag_offset_y = y - window->y;
    }
    if (!left) window->is_dragging = 0;
    window->previous_buttons = buttons;
    return changed;
}

#endif
