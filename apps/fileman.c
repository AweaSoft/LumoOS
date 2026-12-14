#include <stdint.h>
#include "app_window.h"
#include "text_edit.h"
#include "trash.h"

#define INK 0x00132218U
#define GREEN 0x002B5735U
#define CREAM 0x00F5F5DEU
#define GOLD 0x00FFD700U
#define WHITE 0x00FFFDF0U
#define LIGHT 0x00BDD9A9U
#define PATH_MAX 255
#define NAME_MAX 31
#define VISIBLE_ROWS 14
#define NO_SELECTION 0xFFFFFFFFU

static const struct LxeApi *api;
static struct AppWindow window;
static char names[32][32];
static char real_names[32][32];
static uint32_t sizes[32];
static uint8_t size_valid[32];
static uint8_t stat_available;
static uint32_t kinds[32];
static uint32_t count;
static uint32_t page;
static char path[PATH_MAX + 1];
static char input[NAME_MAX + 1];
static uint32_t input_length;
static struct TextEdit input_editor;
static uint8_t text_clipboard_available;
static uint8_t input_mode;
static const char *message;
static char selected[PATH_MAX + 1];
static uint32_t selected_index;
static uint8_t selected_kind;
static char clipboard[PATH_MAX + 1];
static uint8_t clipboard_mode;
static uint8_t delete_pending;
#ifdef LUMO_BUILTIN
static uint8_t script_pending;
static char script_target[PATH_MAX + 1];
#endif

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
    for (uint32_t i = 0; i < e; i++) if (lower(name[n - e + i]) != ext[i]) return 0;
    return 1;
}

static int equal_lower(const char *a, const char *b)
{
    while (*a && *b && lower(*a) == lower(*b)) { a++; b++; }
    return *a == 0 && *b == 0;
}

static int program_path(char *output, const char *program)
{
    static const char *const folders[] = {"/", "/Programs"};
    char name[32];
    uint32_t kind;
    for (uint32_t f = 0; f < 2; f++) for (uint32_t i = 0; i < 32; i++) {
        if (api->fs_list_entry(folders[f], i, name, sizeof(name), &kind) < 0) break;
        if (!kind && equal_lower(name, program)) {
            uint32_t j = 0, k = 0;
            while (folders[f][j]) { output[j] = folders[f][j]; j++; }
            if (j > 1) output[j++] = '/';
            do { output[j++] = name[k]; } while (name[k++]);
            return 1;
        }
    }
    return 0;
}

static int joined(char *output, const char *name)
{
    uint32_t n = 0;
    uint32_t i = 0;
    while (path[n]) { output[n] = path[n]; n++; }
    if (n > 1) {
        if (n >= PATH_MAX) return 0;
        output[n++] = '/';
    }
    while (name[i]) {
        if (n >= PATH_MAX) return 0;
        output[n++] = name[i++];
    }
    output[n] = 0;
    return 1;
}

static void refresh(void)
{
    uint32_t index = 0;
    char entry[32], full[PATH_MAX + 1], original[256], pair[PATH_MAX + 1];
    uint32_t kind, size, actual_kind;
    count = 0;
    while (index < 32 && count < 32 && api->fs_list_entry(path, index++, entry, sizeof(entry), &kind) >= 0) {
        if (!joined(full, entry)) continue;
        if (stat_available && trash_owned(api) && trash_same(path, TRASH_PATH) && trash_same(entry, ".LUMO-OWNER")) continue;
        if (stat_available && trash_owned(api) && trash_same(path, TRASH_PATH) && entry[0] == 'M') {
            uint32_t i = 0;
            while (full[i] && i < PATH_MAX) { pair[i] = full[i]; i++; }
            pair[i] = 0;
            if (i > 7) pair[7] = 'D';
            if (trash_original(api, pair, original) == FS_OK && api->fs_stat(pair, &size, &actual_kind) == FS_OK) continue;
        }
        for (uint32_t i = 0; i < 32; i++) { real_names[count][i] = entry[i]; if (!entry[i]) break; }
        if (stat_available && trash_same(path, TRASH_PATH) && trash_original(api, full, original) == FS_OK) {
            const char *base = original;
            for (uint32_t i = 0; original[i]; i++) if (original[i] == '/') base = original + i + 1;
            for (uint32_t i = 0; i < 32; i++) { names[count][i] = base[i]; if (!base[i]) break; }
        } else {
            for (uint32_t i = 0; i < 32; i++) { names[count][i] = entry[i]; if (!entry[i]) break; }
        }
        kinds[count] = kind;
        size_valid[count] = stat_available && api->fs_stat(full, &size, &actual_kind) == FS_OK && !actual_kind;
        sizes[count] = size_valid[count] ? size : 0;
        count++;
    }
    if (page && page >= count) page = count ? ((count - 1) / VISIBLE_ROWS) * VISIBLE_ROWS : 0;
}

static void size_text(uint32_t value, char out[12])
{
    char reverse[10];
    uint32_t n = 0, i = 0;
    do { reverse[n++] = (char)('0' + value % 10U); value /= 10U; } while (value);
    while (n) out[i++] = reverse[--n];
    out[i++] = 'B'; out[i] = 0;
}

static void draw(void)
{
    int32_t x = window.x;
    int32_t y = window.y;
    uint32_t length = 0;
    while (path[length]) length++;
    api->gui_rect(x + 5, y + 5, 660, 550, INK);
    api->gui_rect(x, y, 660, 550, GOLD);
    api->gui_rect(x + 4, y + 4, 652, 542, CREAM);
    api->gui_rect(x + 8, y + 8, 644, 38, GREEN);
    api->gui_draw_text(x + 22, y + 20, "File Manager", WHITE);
    api->gui_rect(x + 614, y + 13, 32, 28, GOLD);
    api->gui_draw_text(x + 624, y + 20, "X", INK);
    api->gui_draw_text(x + 22, y + 60, length > 48 ? path + length - 48 : path, GREEN);
    if (!count) api->gui_draw_text(x + 22, y + 95, "EMPTY FOLDER", INK);
    for (uint32_t i = 0; i < VISIBLE_ROWS && page + i < count; i++) {
        int32_t row_y = y + 86 + (int32_t)i * 24;
        api->gui_rect(x + 18, row_y, 620, 22, page + i == selected_index ? GOLD : LIGHT);
        api->gui_draw_text(x + 28, row_y + 4, kinds[page + i] ? "[DIR]" : "[FILE]", GREEN);
        api->gui_draw_text(x + 112, row_y + 4, names[page + i], INK);
        if (size_valid[page + i]) { char text[12]; size_text(sizes[page + i], text); api->gui_draw_text(x + 520, row_y + 4, text, GREEN); }
    }
    api->gui_rect(x + 18, y + 438, 92, 28, LIGHT);
    api->gui_draw_text(x + 24, y + 445, "DELETE", INK);
    api->gui_rect(x + 118, y + 438, 100, 28, LIGHT);
    api->gui_draw_text(x + 124, y + 445, "RENAME", INK);
    api->gui_rect(x + 226, y + 438, 78, 28, LIGHT);
    api->gui_draw_text(x + 232, y + 445, "COPY", INK);
    api->gui_rect(x + 312, y + 438, 66, 28, LIGHT);
    api->gui_draw_text(x + 318, y + 445, "CUT", INK);
    api->gui_rect(x + 386, y + 438, 90, 28, LIGHT);
    api->gui_draw_text(x + 392, y + 445, "PASTE", INK);
    api->gui_rect(x + 484, y + 438, 140, 28, LIGHT);
    api->gui_draw_text(x + 490, y + 445, "RESTORE", INK);
    api->gui_rect(x + 18, y + 482, 50, 28, LIGHT);
    api->gui_draw_text(x + 27, y + 489, "UP", INK);
    api->gui_rect(x + 76, y + 482, 146, 28, LIGHT);
    api->gui_draw_text(x + 82, y + 489, "NEW FOLDER", INK);
    api->gui_rect(x + 230, y + 482, 114, 28, LIGHT);
    api->gui_draw_text(x + 236, y + 489, "NEW FILE", INK);
    api->gui_rect(x + 352, y + 482, 100, 28, LIGHT);
    api->gui_draw_text(x + 358, y + 489, "PREV", INK);
    api->gui_rect(x + 460, y + 482, 100, 28, LIGHT);
    api->gui_draw_text(x + 466, y + 489, "NEXT", INK);
    api->gui_rect(x + 568, y + 482, 70, 28, LIGHT);
    api->gui_draw_text(x + 578, y + 489, "BIN", INK);
    if (input_mode) {
        api->gui_draw_text(x + 18, y + 521, input_mode == 1 ? "FOLDER:" : (input_mode == 2 ? "FILE:" : "RENAME:"), GREEN);
        for (uint32_t i = 0; i <= input_length; i++) {
            int32_t px = x + 114 + (int32_t)i * 12;
            if (i < input_length && i >= edit_min(input_editor.cursor,input_editor.anchor) && i < edit_max(input_editor.cursor,input_editor.anchor)) api->gui_rect(px, y + 521, 12, 16, LIGHT);
            if (i < input_length) { char one[2] = {input[i], 0}; api->gui_draw_text(px, y + 521, one, INK); }
            if (i == input_editor.cursor) api->gui_rect(px, y + 536, 10, 2, GREEN);
        }
    } else api->gui_draw_text(x + 18, y + 521, message, GREEN);
    api->gui_present();
}

static void go_up(void)
{
    uint32_t n = 0;
    while (path[n]) n++;
    if (n <= 1) return;
    while (n > 1 && path[n - 1] != '/') n--;
    path[n > 1 ? n - 1 : 1] = 0;
    page = 0;
    selected_index = NO_SELECTION;
    selected[0] = 0;
    delete_pending = 0;
    refresh();
}

static void input_key(int32_t key)
{
    if (key == 27) {
        input_mode = 0;
        message = "CANCELLED";
    } else if (key == 10) {
        char target[PATH_MAX + 1];
        int32_t result;
        if (!input_length || !joined(target, input)) message = "INVALID NAME OR PATH TOO LONG";
        else {
            if (input_mode == 1) result = api->fs_mkdir(target);
            else if (input_mode == 2) result = api->fs_create(target);
            else result = api->fs_move(selected, target);
            if (result == 0) {
                message = input_mode == 3 ? "RENAMED" : "CREATED";
                if (input_mode == 3) {
                    clipboard_mode = 0;
                    selected_index = NO_SELECTION;
                    selected[0] = 0;
                }
            } else if (result == -2) message = "NAME ALREADY EXISTS";
            else if (result == -5) message = "RAM DISK ENTRY LIMIT";
            else message = "INVALID NAME OR OPERATION FAILED";
        }
        input_mode = 0;
        refresh();
    } else {
        uint8_t allowed = 1;
        if (key == KEY_CTRL_V && text_clipboard_available) {
            uint32_t length = 0;
            const char *clip = api->clipboard_get(&length);
            for (uint32_t i = 0; i < length; i++) if (clip[i] == '\n') allowed = 0;
        }
        if (allowed) (void)text_edit_key(&input_editor, key, NAME_MAX + 1U,
            text_clipboard_available ? api->clipboard_set : 0,
            text_clipboard_available ? api->clipboard_get : 0);
    }
    draw();
}

static void open_entry(uint32_t index)
{
    char target[PATH_MAX + 1];
    int32_t result;
    if (!joined(target, real_names[index])) { message = "PATH TOO LONG"; draw(); return; }
    if (stat_available && trash_owned(api) && trash_same(path, TRASH_PATH)) { message = "RIGHT CLICK ITEM TO RESTORE OR DELETE"; draw(); return; }
    if (kinds[index]) {
        uint32_t i = 0;
        do { path[i] = target[i]; } while (target[i++]);
        page = 0;
        selected_index = NO_SELECTION;
        selected[0] = 0;
        delete_pending = 0;
        refresh();
        message = "RIGHT CLICK TO SELECT";
        draw();
        return;
    }
    if (suffix(names[index], ".lxe")) result = api->program_spawn(target, 0);
    else if (suffix(names[index], ".sh")) {
#ifdef LUMO_BUILTIN
        uint32_t i = 0;
        do { script_target[i] = target[i]; } while (target[i++]);
        script_pending = 1;
        message = "RUN SCRIPT? Y YES / N NO";
#else
        message = "USE BUILT-IN FILEMAN TO RUN SCRIPT";
#endif
        draw();
        return;
    } else if (suffix(names[index], ".txt") || suffix(names[index], ".sf")) {
        char editor[PATH_MAX + 1];
        result = program_path(editor, "lext.lxe") ? api->program_spawn(editor, target) : -1;
    } else if (suffix(names[index], ".jpg") || suffix(names[index], ".jpeg") || suffix(names[index], ".png") || suffix(names[index], ".webp") || suffix(names[index], ".bmp")) {
        char viewer[PATH_MAX + 1];
        result = program_path(viewer, "viewer.lxe") ? api->program_spawn(viewer, target) : -1;
    } else { message = "CANNOT OPEN THIS FILE TYPE"; draw(); return; }
    window.previous_buttons = api->gui_get_mouse_buttons();
    window.is_dragging = 0;
    selected_index = NO_SELECTION;
    selected[0] = 0;
    clipboard_mode = 0;
    delete_pending = 0;
    refresh();
    message = result == 0 ? "RETURNED TO FILE MANAGER" : "LAUNCH FAILED - LOAD LEXT.LXE";
    draw();
}

static void copy_string(char *destination, const char *source)
{
    uint32_t i = 0;
    do { destination[i] = source[i]; } while (source[i++]);
}

static void action(int32_t x)
{
    int32_t result;
    if (x >= 386 && x < 476) {
        char target[PATH_MAX + 1];
        const char *name = clipboard;
        if (stat_available && trash_owned(api) && trash_inside(path)) { message = "TRASH IS READ ONLY"; return; }
        if (!clipboard_mode) { message = "CLIPBOARD EMPTY"; return; }
        for (uint32_t i = 0; clipboard[i]; i++) if (clipboard[i] == '/') name = clipboard + i + 1;
        if (!joined(target, name)) { message = "PATH TOO LONG"; return; }
        result = clipboard_mode == 1 ? api->fs_copy(clipboard, target) : api->fs_move(clipboard, target);
        if (result == 0) {
            message = clipboard_mode == 1 ? "COPIED" : "MOVED";
            if (clipboard_mode == 2) clipboard_mode = 0;
            selected_index = NO_SELECTION;
            selected[0] = 0;
            refresh();
        } else if (result == -2) message = "NAME ALREADY EXISTS";
        else if (result == -4) message = "RAM DISK FULL";
        else if (result == -5) message = "RAM DISK ENTRY LIMIT";
        else if (result == -9) message = "CANNOT MOVE INTO ITSELF";
        else message = "PASTE FAILED";
        delete_pending = 0;
        return;
    }
    if (selected_index == NO_SELECTION) { message = "RIGHT CLICK AN ENTRY FIRST"; return; }
    if (x >= 484 && x < 624) {
        if (!stat_available || !trash_same(path, TRASH_PATH)) { message = "OPEN BIN AND SELECT AN ITEM"; return; }
        result = trash_restore(api, selected);
        if (result == FS_OK) { selected_index = NO_SELECTION; selected[0] = 0; refresh(); message = "RESTORED - USE SAVEFS TO KEEP"; }
        else message = result == FS_EXISTS ? "ORIGINAL EXISTS - NOT OVERWRITTEN" : "RESTORE FAILED - CHECK ORIGINAL FOLDER";
        delete_pending = 0;
        return;
    }
    if (stat_available && trash_owned(api) && trash_inside(selected) && !trash_same(path, TRASH_PATH)) { message = "CANNOT MODIFY TRASH FOLDER"; return; }
    if (stat_available && trash_owned(api) && trash_same(path, TRASH_PATH) && !(x >= 18 && x < 110)) { message = "TRASH IS READ ONLY"; return; }
    if (x >= 18 && x < 110) {
        if (!stat_available) { message = "UPDATE KERNEL TO USE TRASH"; return; }
        if (!delete_pending) { delete_pending = 1; message = trash_same(path, TRASH_PATH) ? "DELETE PERMANENTLY? DELETE AGAIN" : "MOVE TO BIN? DELETE AGAIN"; return; }
        result = trash_same(path, TRASH_PATH) ? trash_purge(api, selected) : trash_move(api, selected);
        if (result == FS_OK) {
            selected_index = NO_SELECTION;
            selected[0] = 0;
            clipboard_mode = 0;
            refresh();
            message = trash_same(path, TRASH_PATH) ? "DELETED PERMANENTLY" : "MOVED TO BIN - USE SAVEFS";
        } else if (result == FS_NOT_EMPTY) message = "RESTORE NONEMPTY FOLDER FIRST";
        else if (result == FS_TOO_MANY_FILES || result == FS_NO_SPACE) message = "BIN FULL - ORIGINAL KEPT";
        else if (result == FS_EXISTS) message = "TRASH PATH IS IN USE - ORIGINAL KEPT";
        else message = "OPERATION FAILED - CHECK ITEM";
        delete_pending = 0;
    } else if (x >= 118 && x < 218) {
        input_mode = 3;
        input_length = 0;
        input[0] = 0;
        input_editor.cursor = input_editor.anchor = 0;
        delete_pending = 0;
    } else if ((x >= 226 && x < 304) || (x >= 312 && x < 378)) {
        if (x < 304 && selected_kind) message = "COPY SUPPORTS FILES ONLY";
        else {
            copy_string(clipboard, selected);
            clipboard_mode = x < 304 ? 1 : 2;
            message = clipboard_mode == 1 ? "COPIED - OPEN FOLDER AND PASTE" : "CUT - OPEN FOLDER AND PASTE";
        }
        delete_pending = 0;
    }
}

void app_main(const struct LxeApi *functions, const char *argument)
{
    int32_t x, y;
    uint32_t buttons;
    (void)argument;
    api = functions;
    window = (struct AppWindow){ 180, 90, 660, 550, 614, 13, 32, 28, 0, 0, api->gui_get_mouse_buttons(), 0 };
    path[0] = '/'; path[1] = 0;
    page = 0; input_mode = 0; input_length = 0; input[0] = 0;
    input_editor = (struct TextEdit){input, &input_length, NAME_MAX, 0, 0};
    text_clipboard_available = api->http_get(0, 0, 0, 0) == NET_LOCATION_API &&
        api->http_get_location(0, 0, 0, 0, 0, 1) == NET_EDIT_API;
    stat_available = api->http_get(0, 0, 0, 0) == NET_LOCATION_API &&
        api->http_get_location(0, 0, 0, 0, 0, 2) == NET_FS_STAT_API;
    selected[0] = 0; selected_index = NO_SELECTION; clipboard_mode = 0; delete_pending = 0;
    message = "RIGHT CLICK TO SELECT";
#ifdef LUMO_BUILTIN
    script_pending = 0;
#endif
    refresh();
    draw();
    for (;;) {
        int32_t key = api->gui_get_key();
#ifdef LUMO_BUILTIN
        if (script_pending && key) {
            if (key == 'y' || key == 'Y') {
                script_pending = 0;
                message = api->run_script(script_target) == 0 ? "SCRIPT COMPLETED - SEE LUNSOLE" : "SCRIPT FAILED - SEE LUNSOLE";
                refresh();
                draw();
            } else if (key == 'n' || key == 'N' || key == 27) {
                script_pending = 0;
                message = "SCRIPT CANCELLED";
                draw();
            }
        } else
#endif
        if (input_mode && key) input_key(key);
        else if (key == 27) break;
        else if (key) delete_pending = 0;
        while (api->gui_get_mouse_event(&x, &y, &buttons)) {
            int press = (buttons & 1U) && !(window.previous_buttons & 1U);
            int right_press = (buttons & 2U) && !(window.previous_buttons & 2U);
            int32_t local_x, local_y;
            if (window_mouse(&window, api, x, y, buttons)) draw();
            if (!press && !right_press) continue;
            if (press && window_close_hit(&window, x, y)) return;
            if (input_mode) continue;
#ifdef LUMO_BUILTIN
            if (script_pending) continue;
#endif
            local_x = x - window.x; local_y = y - window.y;
            if (right_press) {
                if (local_x >= 18 && local_x < 638 && local_y >= 86 && local_y < 86 + VISIBLE_ROWS * 24) {
                    uint32_t index = page + (uint32_t)(local_y - 86) / 24;
                    if (index < count && joined(selected, real_names[index])) {
                        selected_index = index;
                        selected_kind = (uint8_t)kinds[index];
                        delete_pending = 0;
                        message = "ENTRY SELECTED";
                        draw();
                    }
                }
                continue;
            }
            if (!(local_y >= 438 && local_y < 466 && local_x >= 18 && local_x < 110)) delete_pending = 0;
            if (local_y >= 438 && local_y < 466) {
                action(local_x);
                draw();
            } else if (local_y >= 482 && local_y < 510) {
                if (local_x >= 18 && local_x < 68) { go_up(); message = "ESC TO CLOSE"; }
                else if (local_x >= 568 && local_x < 638) {
                    uint32_t size, kind;
                    if (!stat_available) message = "UPDATE KERNEL TO USE TRASH";
                    else if (api->fs_stat(TRASH_PATH, &size, &kind) != FS_OK) message = "BIN IS EMPTY";
                    else if (!kind || !trash_owned(api)) message = "TRASH PATH IS IN USE";
                    else { copy_string(path, TRASH_PATH); page = 0; selected_index = NO_SELECTION; selected[0] = 0; refresh(); message = "RIGHT CLICK ITEM TO RESTORE"; }
                }
                else if (local_x >= 352 && local_x < 452 && page >= VISIBLE_ROWS) page -= VISIBLE_ROWS;
                else if (local_x >= 460 && local_x < 560 && page + VISIBLE_ROWS < count) page += VISIBLE_ROWS;
                else if (stat_available && trash_owned(api) && trash_inside(path)) message = "TRASH IS READ ONLY";
                else if (local_x >= 76 && local_x < 222) { input_mode = 1; input_length = 0; input[0] = 0; input_editor.cursor = input_editor.anchor = 0; }
                else if (local_x >= 230 && local_x < 344) { input_mode = 2; input_length = 0; input[0] = 0; input_editor.cursor = input_editor.anchor = 0; }
                draw();
            } else if (local_x >= 18 && local_x < 638 && local_y >= 86 && local_y < 86 + VISIBLE_ROWS * 24) {
                uint32_t index = page + (uint32_t)(local_y - 86) / 24;
                if (index < count) open_entry(index);
            }
        }
        api->gui_idle();
    }
}
