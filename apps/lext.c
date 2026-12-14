#include <stdint.h>
#include "app_window.h"
#include "text_edit.h"

#define INK 0x00132218U
#define GREEN 0x002B5735U
#define CREAM 0x00F5F5DEU
#define GOLD 0x00FFD700U
#define WHITE 0x00FFFDF0U
#define LIGHT_GREEN 0x00BDD9A9U
#define LIMIT 8192
#define COLUMNS 49
#define ROWS 20

static const struct LxeApi *api;
static struct AppWindow window;
static char filename[256];
static char text[LIMIT + 1];
static uint32_t length;
static uint8_t dirty;
static uint8_t readonly;
static uint8_t confirm_close;
static const char *message;
static struct TextEdit editor;
static uint8_t clipboard_available;

static void draw(void)
{
    uint32_t cursor_row, cursor_col, first, row = 0, col = 0;
    uint32_t begin = edit_min(editor.cursor, editor.anchor), end = edit_max(editor.cursor, editor.anchor);
    edit_position(&editor, editor.cursor, COLUMNS, &cursor_row, &cursor_col);
    first = cursor_row >= ROWS ? cursor_row - ROWS + 1 : 0;
    int32_t x = window.x;
    int32_t y = window.y;
    api->gui_rect(x + 5, y + 5, 640, 555, INK);
    api->gui_rect(x, y, 640, 555, GOLD);
    api->gui_rect(x + 4, y + 4, 632, 547, CREAM);
    api->gui_rect(x + 8, y + 8, 624, 38, GREEN);
    api->gui_draw_text(x + 18, y + 20, "Lext -", WHITE);
    {
        const char *display = filename;
        for (uint32_t i = 0; filename[i]; i++) if (filename[i] == '/') display = filename + i + 1;
        api->gui_draw_text(x + 102, y + 20, filename[0] ? display : "NO FILE", WHITE);
    }
    api->gui_rect(x + 592, y + 13, 34, 28, GOLD);
    api->gui_draw_text(x + 604, y + 20, "X", INK);
    api->gui_rect(x + 14, y + 58, 612, 378, WHITE);
    for (uint32_t i = 0; i <= length; i++) {
        if (row >= first && row < first + ROWS) {
            int32_t px = x + 20 + (int32_t)col * 12;
            int32_t py = y + 64 + (int32_t)(row - first) * 18;
            if (i < length && i >= begin && i < end) api->gui_rect(px, py, 12, 16, LIGHT_GREEN);
            if (i < length && text[i] != '\n') {
                char one[2] = {text[i], 0};
                api->gui_draw_text(px, py, one, INK);
            }
            if (i == editor.cursor) api->gui_rect(px, py + 15, 10, 2, GREEN);
        }
        if (i == length) break;
        if (text[i] == '\n') { row++; col = 0; }
        else if (++col == COLUMNS) { row++; col = 0; }
    }
    api->gui_draw_text(x + 14, y + 450, readonly ? "READ ONLY" : (dirty ? "UNSAVED" : "SAVED"), GREEN);
    api->gui_draw_text(x + 14, y + 475, message, GREEN);
    api->gui_draw_text(x + 14, y + 500, "F2 OR CTRL+S SAVE  ESC CLOSE", GREEN);
    api->gui_present();
}

void app_main(const struct LxeApi *functions, const char *argument)
{
    int32_t x;
    int32_t y;
    int32_t result;
    uint32_t buttons;
    uint32_t i = 0;
    api = functions;
    window = (struct AppWindow){ 200, 80, 640, 555, 592, 13, 34, 28, 0, 0, api->gui_get_mouse_buttons(), 0 };
    filename[0] = '\0';
    length = 0;
    dirty = 0;
    readonly = 0;
    confirm_close = 0;
    message = "READY";
    if (argument != 0) {
        while (i < 255 && argument[i]) {
            filename[i] = argument[i];
            i++;
        }
        filename[i] = '\0';
        if (argument[i]) {
            readonly = 1;
            message = "PATH TOO LONG";
        }
    }
    if (filename[0] && !readonly) {
        result = api->fs_read(filename, text, LIMIT + 1);
        if (result < 0) {
            readonly = 1;
            message = "FILE NOT FOUND";
        } else if (result > LIMIT) {
            readonly = 1;
            message = "FILE TOO LARGE - READ ONLY";
        } else {
            length = (uint32_t)result;
            for (i = 0; i < length; i++) {
                if (text[i] != '\n' && (text[i] < 32 || text[i] > 126)) {
                    readonly = 1;
                    length = 0;
                    message = "UNSUPPORTED TEXT - READ ONLY";
                    break;
                }
            }
        }
    } else if (!filename[0]) {
        readonly = 1;
        message = "RUN LEXT WITH A FILE NAME";
    }
    text[length] = 0;
    editor = (struct TextEdit){text, &length, LIMIT, length, length};
    clipboard_available = api->http_get(0, 0, 0, 0) == NET_LOCATION_API &&
        api->http_get_location(0, 0, 0, 0, 0, 1) == NET_EDIT_API;
    draw();
    for (;;) {
        int32_t key = api->gui_get_key();
        int close = key == 27;
        while (api->gui_get_mouse_event(&x, &y, &buttons)) {
            int press = (buttons & 1U) && !(window.previous_buttons & 1U);
            if (window_mouse(&window, api, x, y, buttons)) draw();
            if (press && window_close_hit(&window, x, y)) close = 1;
        }
        if (close) {
            if (!dirty || confirm_close) break;
            confirm_close = 1;
            message = "UNSAVED - CLOSE AGAIN TO DISCARD";
            draw();
        } else if (key != 0) {
            confirm_close = 0;
            if (key == 19) {
                if (!readonly) {
                    result = api->fs_write(filename, text, length);
                    if (result == 0) {
                        dirty = 0;
                        message = "SAVED TO RAM DISK";
                    } else message = "SAVE FAILED - ORIGINAL PRESERVED";
                }
            } else if (!readonly || (key != 8 && key != KEY_DELETE && key != KEY_CTRL_V && key != 10 && (key < 32 || key > 126))) {
                int32_t changed = text_edit_key(&editor, key, COLUMNS,
                    clipboard_available ? api->clipboard_set : 0,
                    clipboard_available ? api->clipboard_get : 0);
                if (changed == 2) { dirty = 1; message = "EDITING"; }
            }
            draw();
        }
        api->gui_idle();
    }
}
