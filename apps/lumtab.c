#include <stdint.h>
#include "app_window.h"
#include "text_edit.h"
#include "../kernel/fs.h"

#define INK 0x00132218U
#define GREEN 0x002B5735U
#define DEEP 0x0011261CU
#define CREAM 0x00F5F5DEU
#define GOLD 0x00FFD700U
#define WHITE 0x00FFFDF0U
#define LIGHT 0x00BDD9A9U
#define LIMIT 8192U
#define COLUMNS 52U
#define ROWS 19U
#define NAME_LIMIT 31U
#define FOCUS_TEXT 0
#define FOCUS_NAME 1
#define PENDING_NONE 0
#define PENDING_OPEN 1
#define PENDING_CLEAR 2
#define PENDING_CLOSE 3
#define PENDING_SAVE 4

static const struct LxeApi *api;
static struct AppWindow window;
static char text[LIMIT + 1];
static char staging[LIMIT + 1];
static uint16_t line_start[LIMIT + 1];
static char filename[NAME_LIMIT + 1];
static char associated_name[NAME_LIMIT + 1];
static uint32_t length;
static uint32_t filename_length;
static uint32_t line_count;
static uint32_t first_line;
static uint8_t focus;
static uint8_t name_selected;
static uint8_t dirty;
static uint8_t pending;
static uint8_t color_index;
static const char *message;
static struct TextEdit text_editor, name_editor;
static uint8_t clipboard_available;

static const uint32_t text_colors[] = { INK, 0x002B55A4U, GREEN, 0x00B3302AU };
static const char *const color_messages[] = {
    "COLOR: BLACK - DISPLAY ONLY", "COLOR: BLUE - DISPLAY ONLY",
    "COLOR: GREEN - DISPLAY ONLY", "COLOR: RED - DISPLAY ONLY"
};

static uint8_t equal(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

static void copy_name(char *destination, const char *source)
{
    uint32_t i = 0;
    while (source[i] && i < NAME_LIMIT) { destination[i] = source[i]; i++; }
    destination[i] = 0;
}

static uint8_t valid_name_char(int32_t ch)
{
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
           (ch >= '0' && ch <= '9') || ch == '.' || ch == '_' || ch == '-';
}

static void layout(uint8_t follow)
{
    uint32_t column = 0;
    line_count = 1;
    line_start[0] = 0;
    for (uint32_t i = 0; i < length; i++) {
        if (text[i] == '\n') {
            line_start[line_count++] = (uint16_t)(i + 1);
            column = 0;
        } else {
            column++;
            if (column == COLUMNS) {
                line_start[line_count++] = (uint16_t)(i + 1);
                column = 0;
            }
        }
    }
    if (follow) {
        uint32_t row, col;
        edit_position(&text_editor, text_editor.cursor, COLUMNS, &row, &col);
        if (row < first_line) first_line = row;
        else if (row >= first_line + ROWS) first_line = row - ROWS + 1;
    }
    if (first_line >= line_count) first_line = line_count ? line_count - 1 : 0;
}

static void draw(void)
{
    int32_t x = window.x;
    int32_t y = window.y;
    api->gui_rect(x + 5, y + 5, 760, 590, INK);
    api->gui_rect(x, y, 760, 590, GOLD);
    api->gui_rect(x + 4, y + 4, 752, 582, CREAM);
    api->gui_rect(x + 8, y + 8, 744, 38, GREEN);
    api->gui_draw_text(x + 20, y + 20, "Lord LumTab", WHITE);
    api->gui_rect(x + 714, y + 13, 32, 28, GOLD);
    api->gui_draw_text(x + 724, y + 20, "X", INK);
    api->gui_draw_text(x + 18, y + 65, "FILE:", GREEN);
    api->gui_rect(x + 84, y + 55, 520, 34, focus == FOCUS_NAME ? GOLD : LIGHT);
    api->gui_rect(x + 87, y + 58, 514, 28, WHITE);
    for (uint32_t i = 0; i <= filename_length; i++) {
        int32_t px = x + 94 + (int32_t)i * 12;
        if (focus == FOCUS_NAME && i < filename_length && i >= edit_min(name_editor.anchor,name_editor.cursor) && i < edit_max(name_editor.anchor,name_editor.cursor)) api->gui_rect(px, y + 65, 12, 16, LIGHT);
        if (i < filename_length) { char one[2] = {filename[i], 0}; api->gui_draw_text(px, y + 65, one, INK); }
        if (focus == FOCUS_NAME && i == name_editor.cursor) api->gui_rect(px, y + 80, 10, 2, GREEN);
    }
    api->gui_draw_text(x + 624, y + 65,
                       dirty ? "UNSAVED" : (!associated_name[0] ? "NEW" :
                       (equal(filename, associated_name) ? "SAVED" : "SAVE AS")),
                       dirty ? 0x00B3302AU : GREEN);
    api->gui_rect(x + 16, y + 100, 120, 34, GREEN);
    api->gui_rect(x + 144, y + 100, 120, 34, GREEN);
    api->gui_rect(x + 272, y + 100, 120, 34, GREEN);
    api->gui_rect(x + 400, y + 100, 130, 34, GREEN);
    api->gui_draw_text(x + 36, y + 110, "SAVE", WHITE);
    api->gui_draw_text(x + 164, y + 110, "OPEN", WHITE);
    api->gui_draw_text(x + 286, y + 110, "CLEAR", WHITE);
    api->gui_draw_text(x + 411, y + 110, "FORMAT", WHITE);
    api->gui_rect(x + 16, y + 150, 664, 356, focus == FOCUS_TEXT ? GOLD : LIGHT);
    api->gui_rect(x + 19, y + 153, 658, 350, WHITE);
    api->gui_rect(x + 690, y + 150, 54, 34, LIGHT);
    api->gui_draw_text(x + 699, y + 160, "UP", INK);
    api->gui_rect(x + 690, y + 472, 54, 34, LIGHT);
    api->gui_draw_text(x + 693, y + 482, "DOWN", INK);
    api->gui_rect(x + 710, y + 192, 12, 272, LIGHT);
    if (line_count > ROWS) {
        uint32_t thumb = 272U * ROWS / line_count;
        uint32_t offset;
        if (thumb < 12) thumb = 12;
        offset = (272U - thumb) * first_line / (line_count - ROWS);
        api->gui_rect(x + 710, y + 192 + (int32_t)offset, 12, (int32_t)thumb, GREEN);
    } else api->gui_rect(x + 710, y + 192, 12, 272, GREEN);
    for (uint32_t row = 0; row < ROWS && first_line + row < line_count; row++) {
        uint32_t index = first_line + row, pos = line_start[index], col = 0;
        uint32_t begin = edit_min(text_editor.cursor, text_editor.anchor), end = edit_max(text_editor.cursor, text_editor.anchor);
        int32_t py = y + 159 + (int32_t)row * 18;
        while (pos <= length && col < COLUMNS) {
            int32_t px = x + 24 + (int32_t)col * 12;
            if (focus == FOCUS_TEXT && pos < length && pos >= begin && pos < end) api->gui_rect(px, py, 12, 16, LIGHT);
            if (pos < length && text[pos] != '\n') { char one[2] = {text[pos], 0}; api->gui_draw_text(px, py, one, text_colors[color_index]); }
            if (focus == FOCUS_TEXT && pos == text_editor.cursor) api->gui_rect(px, py + 15, 10, 2, GREEN);
            if (pos == length || text[pos] == '\n') break;
            pos++; col++;
        }
    }
    api->gui_rect(x + 16, y + 518, 728, 28, LIGHT);
    api->gui_draw_text(x + 20, y + 525, message, INK);
    api->gui_draw_text(x + 18, y + 558, "CLICK FILE OR TEXT  |  CTRL+S SAVE  |  ESC CLOSE", GREEN);
    api->gui_present();
}

static void save_file(void)
{
    int32_t result;
    uint8_t created = 0;
    if (!filename[0]) { pending = PENDING_NONE; message = "ENTER A FILE NAME"; return; }
    result = api->fs_read(filename, staging, 0);
    if (result >= 0 && !equal(filename, associated_name) && pending != PENDING_SAVE) {
        pending = PENDING_SAVE;
        message = "FILE EXISTS - SAVE AGAIN TO OVERWRITE";
        return;
    }
    pending = PENDING_NONE;
    if (result == FS_NOT_FOUND) {
        result = api->fs_create(filename);
        if (result != FS_OK) { message = "CREATE FAILED - CHECK NAME OR SPACE"; return; }
        created = 1;
    } else if (result < 0) { message = "INVALID FILE NAME"; return; }
    result = api->fs_write(filename, text, length);
    if (result != FS_OK) {
        if (created) (void)api->fs_remove(filename);
        message = "SAVE FAILED - ORIGINAL PRESERVED";
        return;
    }
    copy_name(associated_name, filename);
    dirty = 0;
    message = "SAVED TO RAM DISK";
}

static void open_file(void)
{
    int32_t result;
    if (dirty && pending != PENDING_OPEN) {
        pending = PENDING_OPEN;
        message = "UNSAVED - OPEN AGAIN TO DISCARD";
        return;
    }
    pending = PENDING_NONE;
    if (!filename[0]) { message = "ENTER A FILE NAME"; return; }
    result = api->fs_read(filename, staging, LIMIT + 1);
    if (result == FS_NOT_FOUND) { message = "FILE NOT FOUND - TEXT KEPT"; return; }
    if (result < 0) { message = "OPEN FAILED - TEXT KEPT"; return; }
    if ((uint32_t)result > LIMIT) { message = "FILE TOO LARGE - TEXT KEPT"; return; }
    for (int32_t i = 0; i < result; i++) {
        if (staging[i] != '\n' && (staging[i] < 32 || staging[i] > 126)) {
            message = "UNSUPPORTED TEXT - TEXT KEPT";
            return;
        }
    }
    length = (uint32_t)result;
    for (uint32_t i = 0; i < length; i++) text[i] = staging[i];
    text[length] = 0;
    text_editor.cursor = text_editor.anchor = length;
    copy_name(associated_name, filename);
    dirty = 0;
    focus = FOCUS_TEXT;
    name_selected = 0;
    layout(1);
    message = "OPENED FROM RAM DISK";
}

static void clear_text(void)
{
    if (dirty && pending != PENDING_CLEAR) {
        pending = PENDING_CLEAR;
        message = "UNSAVED - CLEAR AGAIN TO DISCARD";
        return;
    }
    pending = PENDING_NONE;
    if (length) dirty = 1;
    length = 0;
    text[0] = 0;
    text_editor.cursor = text_editor.anchor = 0;
    focus = FOCUS_TEXT;
    layout(1);
    message = "TEXT CLEARED - SAVE TO KEEP";
}

static uint8_t close_requested(void)
{
    if (dirty && pending != PENDING_CLOSE) {
        pending = PENDING_CLOSE;
        message = "UNSAVED - CLOSE AGAIN TO DISCARD";
        return 0;
    }
    return 1;
}

static void edit_key(int32_t key)
{
    struct TextEdit *edit = focus == FOCUS_NAME ? &name_editor : &text_editor;
    int32_t changed;
    pending = PENDING_NONE;
    if (focus == FOCUS_NAME && key == 10) {
        focus = FOCUS_TEXT;
        name_selected = 0;
        message = "TEXT FOCUS";
        return;
    }
    if (focus == FOCUS_NAME) {
        if (key == KEY_CTRL_V && clipboard_available) {
            uint32_t n = 0;
            const char *clip = api->clipboard_get(&n);
            for (uint32_t i = 0; i < n; i++) if (!valid_name_char((uint8_t)clip[i])) { message = "INVALID FILE NAME"; return; }
        }
        if (key >= 32 && key <= 126 && !valid_name_char(key)) return;
        name_selected = 0;
    }
    changed = text_edit_key(edit, key, focus == FOCUS_NAME ? NAME_LIMIT + 1U : COLUMNS,
        clipboard_available ? api->clipboard_set : 0,
        clipboard_available ? api->clipboard_get : 0);
    if (changed == 2) {
        if (focus == FOCUS_TEXT) { dirty = 1; message = "EDITING"; }
        else message = "EDITING FILE NAME";
    }
    if (focus == FOCUS_TEXT && changed) layout(1);
}

void app_main(const struct LxeApi *functions, const char *argument)
{
    int32_t x;
    int32_t y;
    uint32_t buttons;
    (void)argument;
    api = functions;
    window = (struct AppWindow){130, 70, 760, 590, 714, 13, 32, 28, 0, 0, api->gui_get_mouse_buttons(), 0};
    copy_name(filename, "note.txt");
    associated_name[0] = 0;
    filename_length = 8;
    length = 0;
    text[0] = 0;
    text_editor = (struct TextEdit){text, &length, LIMIT, 0, 0};
    name_editor = (struct TextEdit){filename, &filename_length, NAME_LIMIT, filename_length, filename_length};
    clipboard_available = api->http_get(0, 0, 0, 0) == NET_LOCATION_API &&
        api->http_get_location(0, 0, 0, 0, 0, 1) == NET_EDIT_API;
    focus = FOCUS_TEXT;
    name_selected = 0;
    dirty = 0;
    pending = PENDING_NONE;
    color_index = 0;
    message = "READY - CLICK FILE TO CHANGE NAME";
    layout(1);
    draw();
    for (;;) {
        int32_t key = api->gui_get_key();
        if (key == 27) { if (close_requested()) break; draw(); }
        else if (key == 19) { save_file(); draw(); }
        else if (key) { edit_key(key); draw(); }
        while (api->gui_get_mouse_event(&x, &y, &buttons)) {
            uint8_t press = (buttons & 1U) && !(window.previous_buttons & 1U);
            int32_t local_x;
            int32_t local_y;
            if (window_mouse(&window, api, x, y, buttons)) draw();
            if (!press) continue;
            if (window_close_hit(&window, x, y)) { if (close_requested()) return; draw(); continue; }
            local_x = x - window.x;
            local_y = y - window.y;
            if (window_inside(local_x, local_y, 84, 55, 520, 34)) {
                focus = FOCUS_NAME; name_selected = 1; name_editor.anchor = 0; name_editor.cursor = filename_length; pending = PENDING_NONE; message = "TYPE TO REPLACE FILE NAME";
            } else if (window_inside(local_x, local_y, 16, 150, 664, 356)) {
                focus = FOCUS_TEXT; name_selected = 0; pending = PENDING_NONE; message = "TEXT FOCUS";
            } else if (window_inside(local_x, local_y, 16, 100, 120, 34)) save_file();
            else if (window_inside(local_x, local_y, 144, 100, 120, 34)) open_file();
            else if (window_inside(local_x, local_y, 272, 100, 120, 34)) clear_text();
            else if (window_inside(local_x, local_y, 400, 100, 130, 34)) {
                color_index = (uint8_t)((color_index + 1) % 4); pending = PENDING_NONE; message = color_messages[color_index];
            } else if (window_inside(local_x, local_y, 690, 150, 54, 34)) {
                if (first_line) first_line--;
                pending = PENDING_NONE;
            } else if (window_inside(local_x, local_y, 690, 472, 54, 34)) {
                if (first_line + ROWS < line_count) first_line++;
                pending = PENDING_NONE;
            }
            draw();
        }
        api->gui_idle();
    }
}
