#include <stdint.h>
#include "app_window.h"

#define INK 0x00132218U
#define GREEN 0x002B5735U
#define CREAM 0x00F5F5DEU
#define GOLD 0x00FFD700U
#define WHITE 0x00FFFDF0U
#define LIGHT 0x00BDD9A9U

static const struct LxeApi *api;
static struct AppWindow window;
static char names[32][32];
static uint32_t count;
static uint32_t page;
static const char *message;

static char lower(char ch)
{
    if (ch >= 'A' && ch <= 'Z') return (char)(ch + 'a' - 'A');
    return ch;
}

static int suffix(const char *name, const char *ext)
{
    uint32_t n = 0;
    uint32_t e = 0;
    while (name[n]) n++;
    while (ext[e]) e++;
    if (n < e) return 0;
    for (uint32_t i = 0; i < e; i++) {
        if (lower(name[n - e + i]) != ext[i]) return 0;
    }
    return 1;
}

static const char *editor_name(void)
{
    for (uint32_t i = 0; i < count; i++) {
        const char *target = "lext.lxe";
        uint32_t j = 0;
        while (names[i][j] && target[j] && lower(names[i][j]) == target[j]) j++;
        if (names[i][j] == '\0' && target[j] == '\0') return names[i];
    }
    return 0;
}

static void refresh(void)
{
    count = 0;
    while (count < 32 && api->fs_list_name(count, names[count], 32) >= 0) count++;
    if (page != 0 && page >= count) page = count ? ((count - 1) / 16) * 16 : 0;
}

static void draw(void)
{
    int32_t x = window.x;
    int32_t y = window.y;
    api->gui_rect(x + 5, y + 5, 660, 550, INK);
    api->gui_rect(x, y, 660, 550, GOLD);
    api->gui_rect(x + 4, y + 4, 652, 542, CREAM);
    api->gui_rect(x + 8, y + 8, 644, 38, GREEN);
    api->gui_draw_text(x + 22, y + 20, "File Manager", WHITE);
    api->gui_rect(x + 614, y + 13, 32, 28, GOLD);
    api->gui_draw_text(x + 624, y + 20, "X", INK);
    api->gui_draw_text(x + 22, y + 60, "RAM DISK - CLICK TO OPEN", GREEN);
    if (count == 0) api->gui_draw_text(x + 22, y + 95, "NO FILES", INK);
    for (uint32_t i = 0; i < 16 && page + i < count; i++) {
        int32_t row_y = y + 86 + (int32_t)i * 24;
        api->gui_rect(x + 18, row_y, 620, 22, LIGHT);
        api->gui_draw_text(x + 28, row_y + 4, names[page + i], INK);
    }
    api->gui_rect(x + 18, y + 482, 120, 28, LIGHT);
    api->gui_draw_text(x + 28, y + 489, "PREVIOUS", INK);
    api->gui_rect(x + 150, y + 482, 90, 28, LIGHT);
    api->gui_draw_text(x + 160, y + 489, "NEXT", INK);
    api->gui_draw_text(x + 18, y + 521, message, GREEN);
    api->gui_present();
}

void app_main(const struct LxeApi *functions, const char *argument)
{
    int32_t x;
    int32_t y;
    uint32_t buttons;
    (void)argument;
    api = functions;
    window = (struct AppWindow){ 180, 90, 660, 550, 614, 13, 32, 28, 0, 0, api->gui_get_mouse_buttons(), 0 };
    page = 0;
    message = "ESC TO CLOSE";
    refresh();
    draw();
    for (;;) {
        int32_t key = api->gui_get_key();
        if (key == 27) break;
        while (api->gui_get_mouse_event(&x, &y, &buttons)) {
            int press = (buttons & 1U) && !(window.previous_buttons & 1U);
            int32_t local_x;
            int32_t local_y;
            if (window_mouse(&window, api, x, y, buttons)) draw();
            if (!press) continue;
            if (window_close_hit(&window, x, y)) return;
            local_x = x - window.x;
            local_y = y - window.y;
            if (local_y >= 482 && local_y < 510) {
                if (local_x >= 18 && local_x < 138 && page >= 16) page -= 16;
                if (local_x >= 150 && local_x < 240 && page + 16 < count) page += 16;
                message = "ESC TO CLOSE";
                draw();
            } else if (local_x >= 18 && local_x < 638 && local_y >= 86 && local_y < 470) {
                uint32_t index = page + (uint32_t)(local_y - 86) / 24;
                if (index < count) {
                    int32_t result;
                    if (suffix(names[index], ".lxe")) {
                        result = api->program_spawn(names[index], 0);
                    } else if (suffix(names[index], ".txt")) {
                        const char *editor = editor_name();
                        result = editor ? api->program_spawn(editor, names[index]) : -1;
                    } else {
                        message = "ONLY LXE AND TXT FILES CAN BE OPENED";
                        draw();
                        continue;
                    }
                    window.previous_buttons = api->gui_get_mouse_buttons();
                    window.is_dragging = 0;
                    refresh();
                    message = result == 0 ? "RETURNED TO FILE MANAGER" : "LAUNCH FAILED - LOAD LEXT.LXE FIRST";
                    draw();
                }
            }
        }
        api->gui_idle();
    }
}
