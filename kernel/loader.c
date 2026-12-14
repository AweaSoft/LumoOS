#include <stdint.h>
#include "loader.h"
#include "clipboard.h"
#include "fs.h"
#include "../apps/lunsole.h"
#include "../gui/gui.h"
#include "../drivers/timer.h"

extern void lxe_call(uint32_t address, const struct LxeApi *api, const char *argument);
extern void fileman_builtin_main(const struct LxeApi *api, const char *argument);

static uint8_t http_download_scratch[65536];
static uint32_t program_depth;
static uint8_t *browser_workspace(void) { return (uint8_t *)0x01E00000; }
int32_t program_spawn(const char *name, const char *argument);

static int32_t list_name(uint32_t index, char *name, uint32_t capacity)
{
    const Directory *directory = fs_list("/");
    uint32_t i = 0;
    if (directory == 0 || name == 0 || capacity == 0) return FS_INVALID;
    if (index >= directory->file_count) return FS_NOT_FOUND;
    while (directory->files[index].name[i] != '\0') {
        if (i + 1 >= capacity) return FS_INVALID;
        name[i] = directory->files[index].name[i];
        i++;
    }
    name[i] = '\0';
    return (int32_t)i;
}

static int32_t list_entry(const char *path, uint32_t index, char *name, uint32_t capacity, uint32_t *is_directory)
{
    const Directory *directory = fs_list(path);
    uint32_t i = 0;
    if (!directory) return FS_NOT_FOUND;
    if (!name || !capacity || !is_directory) return FS_INVALID;
    if (index >= directory->file_count) return FS_NOT_FOUND;
    while (directory->files[index].name[i]) {
        if (i + 1 >= capacity) return FS_INVALID;
        name[i] = directory->files[index].name[i];
        i++;
    }
    name[i] = 0;
    *is_directory = directory->files[index].is_directory;
    return (int32_t)i;
}

static uint8_t *http_scratch(uint32_t *content_kind)
{
    if (content_kind) *content_kind = net_http_content_kind();
    return http_download_scratch;
}

static const struct LxeApi program_api = {
    lunsole_program_write,
    gui_app_rect,
    gui_app_draw_text,
    gui_get_mouse_x,
    gui_get_mouse_y,
    gui_app_present,
    gui_app_wait_click,
    gui_app_get_key,
    program_spawn,
    list_name,
    fs_read,
    fs_write,
    gui_app_get_click,
    gui_app_idle,
    gui_app_get_mouse_event,
    gui_app_clear,
    gui_app_mouse_buttons,
    net_http_get_into,
    timer_get_ticks,
    fs_create,
    fs_remove,
    fs_mkdir,
    list_entry,
    fs_rmdir,
    fs_move,
    fs_copy,
    lunsole_run_script,
    net_http_get_location,
    http_scratch,
    clipboard_set,
    clipboard_get,
    fs_stat,
    gui_clock_status,
    gui_clock_alarm,
    gui_clock_timer,
    gui_clock_ack,
    net_config_get,
    net_config_set,
    net_config_validate,
    gui_screen_size,
    browser_workspace
};

static uint32_t read_u32(const uint8_t *bytes)
{
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8) |
           ((uint32_t)bytes[2] << 16) | ((uint32_t)bytes[3] << 24);
}

static uint8_t lxe_name(const char *name)
{
    uint32_t length = 0;
    if (name == 0) return 0;
    while (name[length] != '\0') length++;
    if (length < 5) return 0;
    return name[length - 4] == '.' &&
           (name[length - 3] == 'l' || name[length - 3] == 'L') &&
           (name[length - 2] == 'x' || name[length - 2] == 'X') &&
           (name[length - 1] == 'e' || name[length - 1] == 'E');
}

static int32_t run_internal(const char *name, const char *argument)
{
    uint8_t header[12];
    uint8_t extra;
    uint32_t size;
    uint32_t address;
    int32_t result;

    if (!lxe_name(name)) return LXE_BAD_FORMAT;
    result = fs_read(name, header, sizeof(header));
    if (result == FS_NOT_FOUND) return LXE_NOT_FOUND;
    if (result < 0) return LXE_READ_ERROR;
    if (result != (int32_t)sizeof(header)) return LXE_BAD_FORMAT;
    if (header[0] != 'L' || header[1] != 'X' || header[2] != 'E' || header[3] != 0) return LXE_BAD_FORMAT;
    size = read_u32(header + 4);
    address = read_u32(header + 8);
    if (size == 0 || size > LXE_MAX_CODE_SIZE) return LXE_BAD_FORMAT;
    if (address != LXE_LOAD_ADDRESS) return LXE_BAD_ADDRESS;
    result = fs_read_at(name, 12 + size, &extra, 1);
    if (result < 0) return LXE_READ_ERROR;
    if (result != 0) return LXE_BAD_FORMAT;
    result = fs_read_at(name, 12, (void *)(uintptr_t)address, size);
    if (result < 0) return LXE_READ_ERROR;
    if ((uint32_t)result != size) return LXE_BAD_FORMAT;
    gui_invalidate_console();
    gui_app_begin();
    lxe_call(address, &program_api, argument);
    gui_app_end();
    return LXE_OK;
}

static int32_t copy_name(char *destination, const char *source)
{
    uint32_t i = 0;
    if (source == 0) {
        destination[0] = '\0';
        return 0;
    }
    while (source[i] != '\0') {
        if (i >= FS_PATH_MAX) return -1;
        destination[i] = source[i];
        i++;
    }
    destination[i] = '\0';
    return 0;
}

int32_t program_spawn(const char *name, const char *argument)
{
    char name_copy[FS_PATH_MAX + 1];
    char argument_copy[FS_PATH_MAX + 1];
    uint8_t *code = (uint8_t *)(uintptr_t)LXE_LOAD_ADDRESS;
    uint8_t *saved = (uint8_t *)0x01500000;
    int32_t result;
    if (program_depth != 1) return LXE_NESTING_LIMIT;
    if (name == 0 || copy_name(name_copy, name) != 0 || copy_name(argument_copy, argument) != 0) return LXE_BAD_FORMAT;
    for (uint32_t i = 0; i < LXE_MAX_CODE_SIZE; i++) saved[i] = code[i];
    gui_app_suspend();
    program_depth = 2;
    result = run_internal(name_copy, argument == 0 ? 0 : argument_copy);
    program_depth = 1;
    for (uint32_t i = 0; i < LXE_MAX_CODE_SIZE; i++) code[i] = saved[i];
    gui_app_resume();
    return result;
}

int32_t program_run_builtin_fileman(void)
{
    if (program_depth != 0) return LXE_NESTING_LIMIT;
    program_depth = 1;
    gui_invalidate_console();
    gui_app_begin();
    fileman_builtin_main(&program_api, 0);
    gui_app_end();
    program_depth = 0;
    return LXE_OK;
}

int32_t program_run_with_argument(const char *name, const char *argument)
{
    int32_t result;
    if (program_depth != 0) return LXE_NESTING_LIMIT;
    program_depth = 1;
    result = run_internal(name, argument);
    program_depth = 0;
    return result;
}

int32_t program_run(const char *name)
{
    return program_run_with_argument(name, 0);
}
