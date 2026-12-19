#include <stdint.h>
#include "gui.h"
#include "font.h"
#include "clock_display.h"
#include "window_manager.h"
#include "wallpaper.h"
#include "../kernel/system_files.h"
#include "../apps/lunsole.h"
#include "../drivers/mouse.h"
#include "../drivers/keyboard.h"
#include "../drivers/power.h"
#include "../drivers/timer.h"
#include "../drivers/storage.h"
#include "../drivers/e1000.h"
#include "../kernel/loader.h"
#include "../kernel/fs.h"
#include "../kernel/interrupts.h"

#define WIDTH screen_width
#define HEIGHT screen_height
#define FRAME_PIXELS ((uint32_t)WIDTH * (uint32_t)HEIGHT)
#define TASKBAR_Y (HEIGHT - 50)
#define TASK_BUTTON_Y (TASKBAR_Y + 9)
#define TASK_TEXT_Y (TASKBAR_Y + 17)
#define NET_X (WIDTH - 118)
#define CLOCK_X (WIDTH - 86)
#define ALARM_X (WIDTH - 362)
#define WINDOW_WIDTH 600
#define WINDOW_HEIGHT 400
#define CURSOR_RADIUS 3
#define MAX_DIRTY 24
#define APP_TOP 40
#define MENU_X 16
#define MENU_Y (TASKBAR_Y - 280)
#define MENU_WIDTH 258
#define MENU_HEIGHT 280
#define MENU_ROW_Y (MENU_Y + 24)
#define MENU_ROW_HEIGHT 44
#define MENU_ROW_STEP 50
#define APP_TRANSPARENT 0xFF000000U

#define INK 0x00132218U
#define DEEP_GREEN (theme_dark[theme_choice])
#define GREEN (theme_mid[theme_choice])
#define CREAM 0x00F5F5DEU
#define LIGHT_GREEN 0x00BDD9A9U
#define GOLD (theme_accent[theme_choice])
#define WHITE 0x00FFFDF0U
#define RED 0x00D54C3EU

static int32_t screen_width = 1024;
static int32_t screen_height = 768;
static uint8_t theme_choice;
static const uint32_t theme_dark[3] = {0x0011261CU, 0x00112649U, 0x0030183CU};
static const uint32_t theme_mid[3] = {0x002B5735U, 0x002F5988U, 0x00613E72U};
static const uint32_t theme_accent[3] = {0x00FFD700U, 0x008CD8FFU, 0x00FFB9DEU};

struct video_info {
    uint32_t address;
    uint32_t pitch;
    uint8_t wide;
};

static uint32_t *const frame = (uint32_t *)0x02000000;
static uint32_t *const wallpaper = (uint32_t *)0x02400000;
static uint32_t *const app_layer = (uint32_t *)0x02800000;
static volatile uint8_t *video;
static uint32_t video_pitch;
static uint8_t video_wide;
static uint8_t resolution_choice;
static uint8_t resolution_available;
static const char *resolution_status;
static int32_t cursor_x;
static int32_t cursor_y;
static struct WindowManager native_wm;
static WmHandle console_window;
static WmHandle settings_window;
static WmHandle dragging_window;
static int32_t drag_dx;
static int32_t drag_dy;
static uint8_t previous_buttons;
static uint8_t menu_open;
static uint8_t dragging;
static uint8_t mouse_failed;
static uint8_t keyboard_failed;
static uint8_t wallpaper_choice;
static uint32_t custom_wallpaper;
static uint32_t clock_display_offset;
static struct AlarmState alarm_state;
static uint32_t shown_alarm_flags;
static uint32_t alarm_offset;
static uint8_t speaker_enabled;
static uint8_t last_icon;
static uint8_t icon_click_valid;
static uint32_t icon_click_tick;
struct rectangle {
    int32_t left;
    int32_t top;
    int32_t right;
    int32_t bottom;
};

static struct rectangle dirty_rects[MAX_DIRTY];
static uint32_t dirty_count;
static struct rectangle clip;
static uint32_t shown_minute;
static uint32_t network_checked_tick;
static uint8_t network_link;
static uint8_t network_known;
static uint32_t shown_keyboard_irq;
static uint32_t shown_keyboard_drop;
static uint8_t app_active;
static uint8_t native_over_app;
static uint8_t app_layer_ready;
static uint8_t app_has_pixels;
static uint8_t app_exit_requested;
static struct rectangle app_bounds;
static char app_keys[64];
static uint8_t app_key_head;
static uint8_t app_key_tail;
static int32_t app_click_x;
static int32_t app_click_y;
static uint8_t app_click_pending;
struct app_mouse_event {
    int32_t x;
    int32_t y;
    uint32_t buttons;
};
static struct app_mouse_event app_mouse_events[128];
static uint8_t app_mouse_head;
static uint8_t app_mouse_tail;
static uint8_t saved_layer_ready;
static uint8_t saved_has_pixels;
static struct rectangle saved_bounds;

static const uint32_t image_palette[16] = {
    0x0008100CU, 0x00103420U, 0x00246430U, 0x0010442CU,
    0x00B43020U, 0x003C7C3CU, 0x00686424U, 0x00E4ECCC,
    0x00687864U, 0x0098C07CU, 0x0068AC40U, 0x00C0E0A8U,
    0x00F07440U, 0x00D4AC28U, 0x00F8DC48U, 0x00FCFCECU
};

static void copy_pixels(void *destination, const void *source, uint32_t count)
{
    __asm__ volatile ("cld; rep movsl" : "+D"(destination), "+S"(source), "+c"(count) : : "memory");
}

static uint8_t intersects(struct rectangle a, struct rectangle b)
{
    return a.left < b.right && a.right > b.left && a.top < b.bottom && a.bottom > b.top;
}

static struct rectangle rectangle_union(struct rectangle a, struct rectangle b)
{
    struct rectangle result;
    result.left = a.left < b.left ? a.left : b.left;
    result.top = a.top < b.top ? a.top : b.top;
    result.right = a.right > b.right ? a.right : b.right;
    result.bottom = a.bottom > b.bottom ? a.bottom : b.bottom;
    return result;
}

static uint32_t rectangle_area(struct rectangle r)
{
    return (uint32_t)(r.right - r.left) * (uint32_t)(r.bottom - r.top);
}

static void invalidate(int32_t x, int32_t y, int32_t width, int32_t height)
{
    struct rectangle next;
    if (width <= 0 || height <= 0) return;
    next.left = x < 0 ? 0 : x;
    next.top = y < 0 ? 0 : y;
    next.right = x + width > WIDTH ? WIDTH : x + width;
    next.bottom = y + height > HEIGHT ? HEIGHT : y + height;
    if (next.left >= next.right || next.top >= next.bottom) return;

    for (uint32_t i = 0; i < dirty_count;) {
        if (intersects(next, dirty_rects[i])) {
            next = rectangle_union(next, dirty_rects[i]);
            dirty_rects[i] = dirty_rects[--dirty_count];
            i = 0;
        } else {
            i++;
        }
    }
    if (dirty_count < MAX_DIRTY) {
        dirty_rects[dirty_count++] = next;
    } else {
        uint32_t best = 0;
        uint32_t best_growth = 0xFFFFFFFFU;
        for (uint32_t i = 0; i < dirty_count; i++) {
            struct rectangle merged = rectangle_union(next, dirty_rects[i]);
            uint32_t growth = rectangle_area(merged) - rectangle_area(dirty_rects[i]);
            if (growth < best_growth) {
                best_growth = growth;
                best = i;
            }
        }
        dirty_rects[best] = rectangle_union(next, dirty_rects[best]);
    }
}

static void invalidate_cursor(int32_t x, int32_t y)
{
    invalidate(x - CURSOR_RADIUS, y - CURSOR_RADIUS, CURSOR_RADIUS * 2 + 1, CURSOR_RADIUS * 2 + 1);
}

static void invalidate_window(WmHandle handle)
{
    const struct WmWindow *window = wm_get(&native_wm, handle);
    if (window && !window->minimized) invalidate(window->x, window->y, window->width + 5, window->height + 5);
}

static void invalidate_windows(void)
{
    invalidate(0, APP_TOP, WIDTH, HEIGHT - APP_TOP);
}

static void open_system_window(uint8_t kind)
{
    WmHandle *handle = kind == 1 ? &console_window : &settings_window;
    if (wm_get(&native_wm, *handle)) wm_restore(&native_wm, *handle);
    else *handle = wm_open(&native_wm, kind == 1 ? 212 : 280, kind == 1 ? 110 : 170,
                           WINDOW_WIDTH, WINDOW_HEIGHT, kind == 1 ? "Lunsole" : "Settings");
    invalidate_windows();
}

static void pixel(int32_t x, int32_t y, uint32_t color)
{
    if (x >= clip.left && x < clip.right && y >= clip.top && y < clip.bottom) {
        frame[(uint32_t)y * WIDTH + (uint32_t)x] = color;
    }
}

void gui_rect(int32_t x, int32_t y, int32_t width, int32_t height, uint32_t color)
{
    int32_t left = x < clip.left ? clip.left : x;
    int32_t top = y < clip.top ? clip.top : y;
    int32_t right = x + width > clip.right ? clip.right : x + width;
    int32_t bottom = y + height > clip.bottom ? clip.bottom : y + height;
    if (left >= right || top >= bottom) return;
    for (int32_t py = top; py < bottom; py++) {
        uint32_t *row = frame + (uint32_t)py * WIDTH;
        for (int32_t px = left; px < right; px++) row[px] = color;
    }
}

void gui_draw_text(int32_t x, int32_t y, const char *text, uint32_t color)
{
    if (y >= clip.bottom || y + 14 <= clip.top) return;
    while (*text != '\0' && x < clip.right) {
        if (x + 10 > clip.left) {
            for (uint32_t row = 0; row < 7; row++) {
                uint8_t bits = font_row(*text, row);
                for (uint32_t col = 0; col < 5; col++) {
                    if (bits & (1U << (4 - col))) {
                        gui_rect(x + (int32_t)col * 2, y + (int32_t)row * 2, 2, 2, color);
                    }
                }
            }
        }
        x += 12;
        text++;
    }
}

static uint8_t app_clip_rectangle(int64_t x, int64_t y, int64_t width, int64_t height, struct rectangle *result)
{
    int64_t right;
    int64_t bottom;
    if (width <= 0 || height <= 0) return 0;
    right = x + width;
    bottom = y + height;
    if (right <= 0 || x >= WIDTH || bottom <= APP_TOP || y >= TASKBAR_Y) return 0;
    result->left = x < 0 ? 0 : (int32_t)x;
    result->top = y < APP_TOP ? APP_TOP : (int32_t)y;
    result->right = right > WIDTH ? WIDTH : (int32_t)right;
    result->bottom = bottom > TASKBAR_Y ? TASKBAR_Y : (int32_t)bottom;
    return result->left < result->right && result->top < result->bottom;
}

static void app_prepare_layer(void)
{
    if (app_layer_ready) return;
    for (uint32_t i = 0; i < FRAME_PIXELS; i++) app_layer[i] = APP_TRANSPARENT;
    app_layer_ready = 1;
}

static void app_fill(struct rectangle rect, uint32_t color)
{
    for (int32_t y = rect.top; y < rect.bottom; y++) {
        uint32_t *row = app_layer + (uint32_t)y * WIDTH;
        for (int32_t x = rect.left; x < rect.right; x++) row[x] = color & 0x00FFFFFFU;
    }
}

static void app_mark(struct rectangle rect)
{
    if (app_has_pixels) app_bounds = rectangle_union(app_bounds, rect);
    else {
        app_bounds = rect;
        app_has_pixels = 1;
    }
    invalidate(rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top);
}

void gui_app_begin(void)
{
    app_active = 1;
    native_over_app = 0;
    app_layer_ready = 0;
    app_has_pixels = 0;
    app_exit_requested = 0;
    app_key_head = 0;
    app_key_tail = 0;
    app_click_pending = 0;
    app_mouse_head = 0;
    app_mouse_tail = 0;
    dragging = 0;
    invalidate(160, TASK_BUTTON_Y, 310, 32);
}

void gui_app_end(void)
{
    if (app_has_pixels) {
        invalidate(app_bounds.left, app_bounds.top, app_bounds.right - app_bounds.left, app_bounds.bottom - app_bounds.top);
    }
    app_active = 0;
    native_over_app = 0;
    if (menu_open) { menu_open = 0; invalidate(MENU_X, MENU_Y, MENU_WIDTH, MENU_HEIGHT); }
    app_layer_ready = 0;
    app_has_pixels = 0;
    app_exit_requested = 0;
    invalidate(160, TASK_BUTTON_Y, 310, 32);
}

void gui_app_rect(int32_t x, int32_t y, int32_t width, int32_t height, uint32_t color)
{
    struct rectangle rect;
    if (!app_active || !app_clip_rectangle(x, y, width, height, &rect)) return;
    app_prepare_layer();
    app_fill(rect, color);
    app_mark(rect);
}

void gui_app_draw_text(int32_t x, int32_t y, const char *text, uint32_t color)
{
    struct rectangle glyph;
    struct rectangle drawn;
    uint8_t has_glyph = 0;
    int64_t cursor = x;

    if (!app_active || text == 0 || y >= TASKBAR_Y || (int64_t)y + 14 <= APP_TOP) return;
    for (uint32_t i = 0; i < 256 && text[i] != '\0'; i++, cursor += 12) {
        if (cursor >= WIDTH) break;
        if (cursor + 10 <= 0) continue;
        for (uint32_t row = 0; row < 7; row++) {
            uint8_t bits = font_row(text[i], row);
            for (uint32_t column = 0; column < 5; column++) {
                if ((bits & (1U << (4 - column))) &&
                    app_clip_rectangle(cursor + (int64_t)column * 2, (int64_t)y + (int64_t)row * 2, 2, 2, &glyph)) {
                    app_prepare_layer();
                    app_fill(glyph, color);
                    if (has_glyph) drawn = rectangle_union(drawn, glyph);
                    else {
                        drawn = glyph;
                        has_glyph = 1;
                    }
                }
            }
        }
    }
    if (has_glyph) app_mark(drawn);
}

static void draw_app_layer(struct rectangle rect)
{
    if (rect.top < APP_TOP) rect.top = APP_TOP;
    if (rect.bottom > TASKBAR_Y) rect.bottom = TASKBAR_Y;
    for (int32_t y = rect.top; y < rect.bottom; y++) {
        uint32_t offset = (uint32_t)y * WIDTH;
        for (int32_t x = rect.left; x < rect.right; x++) {
            uint32_t color = app_layer[offset + (uint32_t)x];
            if (color != APP_TRANSPARENT) frame[offset + (uint32_t)x] = color;
        }
    }
}

static void draw_small_text(int32_t x, int32_t y, const char *text, uint32_t color)
{
    while (*text != '\0') {
        for (uint32_t row = 0; row < 7; row++) {
            uint8_t bits = font_row(*text, row);
            for (uint32_t col = 0; col < 5; col++) {
                if (bits & (1U << (4 - col))) gui_rect(x + (int32_t)col, y + (int32_t)row, 1, 1, color);
            }
        }
        x += 6;
        text++;
    }
}

static void draw_lemon(int32_t left, int32_t top, int32_t scale)
{
    for (uint32_t y = 0; y < 80; y++) {
        for (uint32_t x = 0; x < 80; x++) {
            uint8_t packed = wallpaper_lemon[(y * 80 + x) / 2];
            uint8_t color = (x & 1) ? packed & 0x0F : packed >> 4;
            if (color != 3) gui_rect(left + (int32_t)x * scale, top + (int32_t)y * scale, scale, scale, image_palette[color]);
        }
    }
}

static void draw_wallpaper(void)
{
    if (wallpaper_choice == 4) gui_rect(0, 0, WIDTH, HEIGHT, custom_wallpaper);
    else if (wallpaper_choice != 0) {
        static const uint32_t colors[] = { 0, 0x00122F49U, 0x00090C0AU, 0x0016301EU };
        gui_rect(0, 0, WIDTH, HEIGHT, colors[wallpaper_choice]);
        if (wallpaper_choice == 3) {
            for (int32_t y = 70; y < TASKBAR_Y; y += 100) {
                for (int32_t x = 100; x < WIDTH; x += 160) {
                    gui_rect(x, y, 28, 14, GOLD);
                    gui_rect(x + 5, y - 4, 18, 22, GOLD);
                    gui_rect(x + 10, y - 8, 8, 4, GREEN);
                }
            }
        }
    } else for (int32_t y = 0; y < HEIGHT; y++) {
        uint32_t red = 12U + (uint32_t)y * 10U / HEIGHT;
        uint32_t green = 57U + (uint32_t)y * 23U / HEIGHT;
        uint32_t blue = 35U + (uint32_t)y * 13U / HEIGHT;
        gui_rect(0, y, WIDTH, 1, (red << 16) | (green << 8) | blue);
    }
    if (wallpaper_choice == 0) draw_lemon((WIDTH - 400) / 2, 155, 5);
    {
        static const char *const labels[] = { "FileMan", "Lext", "Mines", "LumTab" };
        static const char *const marks[] = { "F", "E", "M", "T" };
        for (uint32_t i = 0; i < 4; i++) {
            int32_t y = 64 + (int32_t)i * 105;
            gui_rect(24, y, 48, 48, INK);
            gui_rect(27, y + 3, 42, 42, GOLD);
            gui_draw_text(43, y + 17, marks[i], DEEP_GREEN);
            draw_small_text(24, y + 55, labels[i], WHITE);
        }
    }
    gui_rect(0, 0, WIDTH, 40, DEEP_GREEN);
    gui_rect(0, 38, WIDTH, 2, GOLD);
    gui_rect(0, TASKBAR_Y, WIDTH, 50, DEEP_GREEN);
    gui_rect(0, TASKBAR_Y, WIDTH, 2, GOLD);
    gui_rect(16, TASK_BUTTON_Y, 128, 32, INK);
    gui_rect(18, TASK_BUTTON_Y, 124, 30, GOLD);
    gui_draw_text(56, TASK_TEXT_Y, "LUMO", DEEP_GREEN);
    draw_small_text(WIDTH - 194, TASKBAR_Y + 22, "LuCore v0.1", LIGHT_GREEN);
}

static void restore_background(struct rectangle rect)
{
    uint32_t width = (uint32_t)(rect.right - rect.left);
    for (int32_t y = rect.top; y < rect.bottom; y++) {
        uint32_t offset = (uint32_t)y * WIDTH + (uint32_t)rect.left;
        copy_pixels(frame + offset, wallpaper + offset, width);
    }
}

static void present_rect(struct rectangle rect)
{
    uint32_t width = (uint32_t)(rect.right - rect.left);
    for (int32_t y = rect.top; y < rect.bottom; y++) {
        uint32_t source_offset = (uint32_t)y * WIDTH + (uint32_t)rect.left;
        uint32_t video_offset = (uint32_t)y * video_pitch + (uint32_t)rect.left * 4;
        copy_pixels((void *)(video + video_offset), frame + source_offset, width);
    }
}

static void splash_title(int32_t x, int32_t y, const char *text)
{
    while (*text != '\0') {
        for (uint32_t row = 0; row < 7; row++) {
            uint8_t bits = font_row(*text, row);
            for (uint32_t column = 0; column < 5; column++) {
                if (bits & (1U << (4 - column))) gui_rect(x + (int32_t)column * 4, y + (int32_t)row * 4, 4, 4, CREAM);
            }
        }
        x += 24;
        text++;
    }
}

void gui_splash_begin(void)
{
    const volatile struct video_info *info = (const volatile struct video_info *)0x6800;
    struct rectangle screen;
    video = (volatile uint8_t *)(uintptr_t)info->address;
    video_pitch = info->pitch;
    video_wide = info->wide == 1;
    screen_width = video_wide ? 1280 : 1024;
    screen_height = video_wide ? 720 : 768;
    screen = (struct rectangle){0, 0, WIDTH, HEIGHT};
    clip = screen;
    gui_rect(0, 0, WIDTH, HEIGHT, DEEP_GREEN);
    draw_lemon((WIDTH - 400) / 2, (HEIGHT - 400) / 2, 5);
    splash_title((WIDTH - (7 * 24 - 4)) / 2, 600, "Lumo OS");
    gui_draw_text((WIDTH - (22 * 12 - 2)) / 2, 645, "Loading LuCore v0.1...", LIGHT_GREEN);
    gui_rect((WIDTH - 320) / 2, 692, 320, 18, LIGHT_GREEN);
    gui_rect((WIDTH - 316) / 2, 694, 316, 14, DEEP_GREEN);
    present_rect(screen);
}

void gui_splash_progress(uint32_t completed)
{
    struct rectangle bar = {(WIDTH - 316) / 2, 694, (WIDTH + 316) / 2, 708};
    if (completed > 3) completed = 3;
    gui_rect(bar.left, bar.top, 316, 14, DEEP_GREEN);
    gui_rect(bar.left, bar.top, (int32_t)(316U * completed / 3U), 14, GOLD);
    present_rect(bar);
}

static uint32_t cursor_color(int32_t dx, int32_t dy, uint32_t background)
{
    uint32_t outer = 0;
    uint32_t inner = 0;
    for (int32_t sy = 0; sy < 4; sy++) {
        for (int32_t sx = 0; sx < 4; sx++) {
            int32_t x = dx * 8 + sx * 2 - 3;
            int32_t y = dy * 8 + sy * 2 - 3;
            int32_t distance = x * x + y * y;
            if (distance <= 28 * 28) {
                outer++;
                if (distance <= 20 * 20) inner++;
            }
        }
    }
    if (!outer) return background;
    uint32_t outline = outer - inner;
    uint32_t behind = 16 - outer;
    uint32_t red = (inner * 255 + outline * 12 + behind * ((background >> 16) & 255) + 8) / 16;
    uint32_t green = (inner * 253 + outline * 27 + behind * ((background >> 8) & 255) + 8) / 16;
    uint32_t blue = (inner * 240 + outline * 16 + behind * (background & 255) + 8) / 16;
    return (red << 16) | (green << 8) | blue;
}

static void draw_cursor(void)
{
    for (int32_t y = -CURSOR_RADIUS; y <= CURSOR_RADIUS; y++) {
        for (int32_t x = -CURSOR_RADIUS; x <= CURSOR_RADIUS; x++) {
            int32_t px = cursor_x + x;
            int32_t py = cursor_y + y;
            if (px >= clip.left && px < clip.right && py >= clip.top && py < clip.bottom) {
                uint32_t background = frame[(uint32_t)py * WIDTH + (uint32_t)px];
                pixel(px, py, cursor_color(x, y, background));
            }
        }
    }
}

static void speaker(uint8_t on)
{
    uint8_t value;
    if (speaker_enabled == on) return;
    if (on) {
        __asm__ volatile ("outb %0, %1" : : "a"((uint8_t)0xB6), "Nd"((uint16_t)0x43));
        __asm__ volatile ("outb %0, %1" : : "a"((uint8_t)(1193U & 255U)), "Nd"((uint16_t)0x42));
        __asm__ volatile ("outb %0, %1" : : "a"((uint8_t)(1193U >> 8)), "Nd"((uint16_t)0x42));
    }
    __asm__ volatile ("inb %1, %0" : "=a"(value) : "Nd"((uint16_t)0x61));
    value = on ? (uint8_t)(value | 3U) : (uint8_t)(value & ~3U);
    __asm__ volatile ("outb %0, %1" : : "a"(value), "Nd"((uint16_t)0x61));
    speaker_enabled = on;
}

int32_t gui_screen_size(uint32_t *width, uint32_t *height)
{
    if (!width || !height) return -1;
    *width = (uint32_t)WIDTH;
    *height = (uint32_t)HEIGHT;
    return 0;
}

int32_t gui_clock_status(struct ClockStatus *out)
{
    if (!out) return -1;
    alarms_status(&alarm_state, timer_get_ticks(), display_clock_seconds(timer_get_seconds(), clock_display_offset), out);
    return 0;
}
int32_t gui_clock_alarm(uint32_t target)
{
    alarm_offset = clock_display_offset;
    return alarms_set_alarm(&alarm_state, target, display_clock_seconds(timer_get_seconds(), clock_display_offset), timer_get_ticks());
}
int32_t gui_clock_timer(uint32_t seconds)
{
    return alarms_set_timer(&alarm_state, seconds, timer_get_ticks());
}
void gui_clock_ack(uint32_t flags)
{
    alarms_ack(&alarm_state, flags);
}

static void draw_network_icon(void)
{
    uint32_t color = network_known && network_link ? LIGHT_GREEN : RED;
    gui_rect(NET_X, TASKBAR_Y + 18, 18, 12, color);
    gui_rect(NET_X + 2, TASKBAR_Y + 20, 14, 8, DEEP_GREEN);
    gui_rect(NET_X + 7, TASKBAR_Y + 30, 4, 3, color);
    gui_rect(NET_X + 4, TASKBAR_Y + 33, 10, 2, color);
    if (!network_known || !network_link) {
        for (int32_t i = 0; i < 14; i++) gui_rect(NET_X + 1 + i, TASKBAR_Y + 33 - i, 2, 2, RED);
    }
}

static void draw_clock(uint32_t seconds)
{
    char clock[6];
    display_clock_format(display_clock_seconds(seconds, clock_display_offset), clock);
    gui_draw_text(CLOCK_X, TASK_TEXT_Y, clock, WHITE);
}

static void draw_menu(void)
{
    static const char *const labels[5] = { "Lunsole", "Lext", "FileMan", "Settings", "Shutdown" };
    static const uint32_t colors[5] = { 0x00FFD700U, 0x00E0A644U, 0x0066A778U, 0x007C9EB2U, 0x00D56B55U };
    gui_rect(MENU_X, MENU_Y, MENU_WIDTH, MENU_HEIGHT, INK);
    gui_rect(MENU_X + 2, MENU_Y + 2, MENU_WIDTH - 4, MENU_HEIGHT - 4, CREAM);
    gui_rect(MENU_X + 6, MENU_Y + 6, MENU_WIDTH - 12, 20, GREEN);
    draw_small_text(MENU_X + 14, MENU_Y + 12, "APPLICATIONS", WHITE);
    for (uint32_t i = 0; i < 5; i++) {
        int32_t y = MENU_ROW_Y + (int32_t)i * MENU_ROW_STEP;
        gui_rect(24, y, 242, MENU_ROW_HEIGHT, LIGHT_GREEN);
        gui_rect(32, y + 10, 24, 24, INK);
        gui_rect(34, y + 12, 20, 20, colors[i]);
        gui_draw_text(68, y + 15, labels[i], DEEP_GREEN);
    }
}

static void draw_keyboard_status(int32_t x, int32_t y)
{
    const char *labels[] = {"IRQ ", " DROP ", " INIT ", " MASK "};
    uint32_t values[] = {keyboard_irq_count(), keyboard_drop_count(), keyboard_init_stage(), interrupts_keyboard_masked()};
    char text[64], digits[11];
    uint32_t pos = 0;
    for (uint32_t i = 0; i < 4; i++) {
        uint32_t n = values[i], count = 0;
        for (uint32_t j = 0; labels[i][j]; j++) text[pos++] = labels[i][j];
        do { digits[count++] = (char)('0' + n % 10); n /= 10; } while (n);
        while (count) text[pos++] = digits[--count];
    }
    text[pos] = 0;
    gui_draw_text(x, y, text, GREEN);
}

static void draw_window(const struct WmWindow *window)
{
    int32_t window_x = window->x;
    int32_t window_y = window->y;
    uint8_t is_console = window->handle == console_window;
    gui_rect(window_x + 5, window_y + 5, WINDOW_WIDTH, WINDOW_HEIGHT, INK);
    gui_rect(window_x, window_y, WINDOW_WIDTH, WINDOW_HEIGHT, CREAM);
    gui_rect(window_x + 4, window_y + 4, WINDOW_WIDTH - 8, 34, window->handle == native_wm.focused ? GREEN : DEEP_GREEN);
    gui_draw_text(window_x + 14, window_y + 14, is_console ? "Lunsole" : "Settings", WHITE);
    gui_rect(window_x + WINDOW_WIDTH - 64, window_y + 9, 24, 24, LIGHT_GREEN);
    gui_draw_text(window_x + WINDOW_WIDTH - 58, window_y + 14, "_", INK);
    gui_rect(window_x + WINDOW_WIDTH - 34, window_y + 9, 24, 24, GOLD);
    gui_draw_text(window_x + WINDOW_WIDTH - 28, window_y + 14, "X", INK);
    if (is_console) {
        gui_rect(window_x + 12, window_y + 46, WINDOW_WIDTH - 24, WINDOW_HEIGHT - 58, DEEP_GREEN);
        lunsole_draw(window_x + 22, window_y + 56);
    } else {
        static const char *const names[] = { "DARK GREEN", "BLUE", "BLACK", "LEMON PATTERN" };
        static const uint32_t colors[] = { 0x000C3923U, 0x00122F49U, 0x00090C0AU, 0x00FFD700U };
        gui_draw_text(window_x + 22, window_y + 62, "WALLPAPER", GREEN);
        for (uint32_t i = 0; i < 4; i++) {
            int32_t y = window_y + 100 + (int32_t)i * 58;
            gui_rect(window_x + 22, y, 410, 44, LIGHT_GREEN);
            gui_rect(window_x + 28, y + 6, 32, 32, colors[i]);
            gui_draw_text(window_x + 72, y + 15, names[i], INK);
            if (i == wallpaper_choice) gui_draw_text(window_x + 360, y + 15, "*", GREEN);
        }
        char clock[6];
        display_clock_format(display_clock_seconds(timer_get_seconds(), clock_display_offset), clock);
        gui_draw_text(window_x + 446, window_y + 62, "CLOCK", GREEN);
        gui_draw_text(window_x + 446, window_y + 86, clock, INK);
        gui_rect(window_x + 446, window_y + 112, 50, 32, LIGHT_GREEN);
        gui_rect(window_x + 514, window_y + 112, 50, 32, LIGHT_GREEN);
        gui_draw_text(window_x + 452, window_y + 121, "H-", INK);
        gui_draw_text(window_x + 520, window_y + 121, "H+", INK);
        gui_rect(window_x + 446, window_y + 158, 50, 32, LIGHT_GREEN);
        gui_rect(window_x + 514, window_y + 158, 50, 32, LIGHT_GREEN);
        gui_draw_text(window_x + 452, window_y + 167, "M-", INK);
        gui_draw_text(window_x + 520, window_y + 167, "M+", INK);
        gui_rect(window_x + 446, window_y + 204, 118, 32, LIGHT_GREEN);
        gui_draw_text(window_x + 454, window_y + 213, "RESET", INK);
        gui_draw_text(window_x + 446, window_y + 253, "THEME", GREEN);
        for (uint32_t i = 0; i < 3; i++) {
            int32_t tx = window_x + 446 + (int32_t)i * 40;
            gui_rect(tx, window_y + 280, 32, 32, theme_accent[i]);
            if (i == theme_choice) gui_draw_text(tx + 9, window_y + 289, "*", INK);
        }
        gui_rect(window_x + 22, window_y + 334, 148, 32, LIGHT_GREEN);
        gui_draw_text(window_x + 28, window_y + 342, keyboard_debug_enabled() ? "KBD ON" : "KBD OFF", INK);
        gui_rect(window_x + 176, window_y + 334, 164, 32, LIGHT_GREEN);
        gui_draw_text(window_x + 182, window_y + 342, resolution_choice ? "1280x720" : "1024x768", INK);
        gui_rect(window_x + 350, window_y + 334, 220, 32, LIGHT_GREEN);
        gui_draw_text(window_x + 357, window_y + 342, "WIRED NETWORK", INK);
        if (resolution_status) gui_draw_text(window_x + 22, window_y + 377, resolution_status, GREEN);
        else draw_keyboard_status(window_x + 22, window_y + 377);
    }
}

static void render_rect(struct rectangle rect, uint32_t seconds)
{
    struct rectangle menu_bounds = { MENU_X, MENU_Y, MENU_X + MENU_WIDTH, MENU_Y + MENU_HEIGHT };
    struct rectangle clock_bounds = { CLOCK_X, TASK_TEXT_Y, CLOCK_X + 60, TASK_TEXT_Y + 14 };
    struct rectangle network_bounds = { NET_X, TASKBAR_Y + 18, NET_X + 18, TASKBAR_Y + 35 };
    struct rectangle alarm_bounds = { ALARM_X, TASK_BUTTON_Y, ALARM_X + 232, TASK_BUTTON_Y + 32 };
    struct rectangle error_bounds = { 24, 52, 156, 66 };
    struct rectangle key_error_bounds = { 24, 70, 200, 84 };
    struct rectangle cursor_bounds = { cursor_x - CURSOR_RADIUS, cursor_y - CURSOR_RADIUS, cursor_x + CURSOR_RADIUS + 1, cursor_y + CURSOR_RADIUS + 1 };
    clip = rect;
    restore_background(rect);
    for (uint32_t z = 0; z < native_wm.count; z++) {
        const struct WmWindow *window = wm_at_z(&native_wm, z);
        struct rectangle bounds = { window->x, window->y, window->x + window->width + 5, window->y + window->height + 5 };
        if (!window->minimized && intersects(rect, bounds)) draw_window(window);
    }
    if (mouse_failed && intersects(rect, error_bounds)) gui_draw_text(24, 52, "Mouse error", RED);
    if (keyboard_failed && intersects(rect, key_error_bounds)) gui_draw_text(24, 70, "Keyboard error", RED);
    if (app_active && app_layer_ready) draw_app_layer(rect);
    if (app_active && native_over_app) {
        const struct WmWindow *window = wm_get(&native_wm, native_wm.focused);
        if (window && !window->minimized) draw_window(window);
    }
    if (menu_open && intersects(rect, menu_bounds)) draw_menu();
    for (uint32_t i = 0; i < 2; i++) {
        WmHandle handle = i ? settings_window : console_window;
        const struct WmWindow *window = wm_get(&native_wm, handle);
        int32_t x = 160 + (int32_t)i * 160;
        if (!window || app_active) continue;
        gui_rect(x, TASK_BUTTON_Y, 150, 32, window->handle == native_wm.focused && !window->minimized ? GOLD : GREEN);
        gui_draw_text(x + 8, TASKBAR_Y + 18, i ? "Settings" : "Lunsole", window->handle == native_wm.focused && !window->minimized ? INK : WHITE);
    }
    if ((alarm_state.flags & (CLOCK_ALARM_RING | CLOCK_TIMER_RING)) && intersects(rect, alarm_bounds)) {
        gui_rect(ALARM_X, TASK_BUTTON_Y, 232, 32, GOLD);
        gui_draw_text(ALARM_X + 6, TASKBAR_Y + 18, "ALERT - CLICK", INK);
    }
    if (intersects(rect, clock_bounds)) draw_clock(seconds);
    if (intersects(rect, network_bounds)) draw_network_icon();
    if (intersects(rect, cursor_bounds)) draw_cursor();
    present_rect(rect);
}

void gui_init(void)
{
    const volatile struct video_info *info = (const volatile struct video_info *)0x6800;
    video = (volatile uint8_t *)(uintptr_t)info->address;
    video_pitch = info->pitch;
    video_wide = info->wide == 1;
    resolution_choice = video_wide;
    resolution_available = storage_resolution_get(&resolution_choice) == 0;
    resolution_status = !resolution_available ? "MODE LOCKED - OLD DATA IMAGE OR RESERVED SECTOR" :
        (resolution_choice && !video_wide ? "1280x720 UNAVAILABLE - USING 1024x768" : 0);
    cursor_x = WIDTH / 2;
    cursor_y = HEIGHT / 2;
    wm_init(&native_wm);
    console_window = WM_NONE;
    settings_window = WM_NONE;
    dragging_window = WM_NONE;
    previous_buttons = 0;
    menu_open = 0;
    dragging = 0;
    mouse_failed = 0;
    keyboard_failed = 0;
    wallpaper_choice = system_wallpaper(&custom_wallpaper) ? 4 : 0;
    theme_choice = 0;
    {
        uint8_t saved_wallpaper, saved_theme;
        if (system_desktop_load(&saved_wallpaper, &saved_theme) == FS_OK) {
            if (saved_wallpaper != 4 || system_wallpaper(&custom_wallpaper)) wallpaper_choice = saved_wallpaper;
            theme_choice = saved_theme;
        }
    }
    clock_display_offset = DISPLAY_CLOCK_DEFAULT_OFFSET;
    icon_click_valid = 0;
    app_active = 0;
    app_layer_ready = 0;
    app_has_pixels = 0;
    app_exit_requested = 0;
    dirty_count = 0;
    shown_minute = 0xFFFFFFFFU;
    network_known = 0;
    network_link = 0;
    network_checked_tick = 0;
    shown_keyboard_irq = 0xFFFFFFFFU;
    shown_keyboard_drop = 0xFFFFFFFFU;
    clip.left = 0;
    clip.top = 0;
    clip.right = WIDTH;
    clip.bottom = HEIGHT;
    lunsole_init();
    draw_wallpaper();
    copy_pixels(wallpaper, frame, FRAME_PIXELS);
    invalidate(0, 0, WIDTH, HEIGHT);
}

void gui_mouse_error(void)
{
    mouse_failed = 1;
    invalidate(24, 52, 132, 14);
}

void gui_keyboard_error(void)
{
    keyboard_failed = 1;
    invalidate(24, 70, 176, 14);
}

void gui_invalidate_console(void)
{
    const struct WmWindow *window = wm_get(&native_wm, console_window);
    if (window && !window->minimized) invalidate(window->x + 12, window->y + 46, WINDOW_WIDTH - 24, WINDOW_HEIGHT - 58);
}

static uint8_t inside(int32_t x, int32_t y, int32_t left, int32_t top, int32_t width, int32_t height)
{
    return x >= left && x < left + width && y >= top && y < top + height;
}

static uint8_t same_name_ignore_case(const char *left, const char *right)
{
    while (*left != '\0' && *right != '\0') {
        char a = *left++;
        char b = *right++;
        if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
        if (a != b) return 0;
    }
    return *left == *right;
}

static const char *menu_program(const char *name)
{
    static char path[FS_PATH_MAX + 1];
    const Directory *root = fs_list("/");
    if (root) for (uint32_t i = 0; i < root->file_count; i++) {
        if (!root->files[i].is_directory && same_name_ignore_case(root->files[i].name, name)) return root->files[i].name;
    }
    root = fs_list("/Programs");
    if (!root) return 0;
    for (uint32_t i = 0; i < root->file_count; i++) {
        if (!root->files[i].is_directory && same_name_ignore_case(root->files[i].name, name)) {
            uint32_t j = 0;
            const char prefix[] = "/Programs/";
            while (prefix[j]) { path[j] = prefix[j]; j++; }
            for (uint32_t k = 0; (path[j++] = root->files[i].name[k++]) != 0;) {}
            return path;
        }
    }
    return 0;
}

static void menu_error(const char *message)
{
    if (app_active) native_over_app = 1;
    open_system_window(1);
    lunsole_notify(message);
    invalidate_window(console_window);
}

static void menu_launch(uint32_t item)
{
    const char *program;
    int32_t result;
    uint8_t created = 0;
    if (item == 2) {
        if (app_active) {
            program = menu_program("fileman.lxe");
            if (!program || program_spawn(program, 0) != LXE_OK) menu_error("Error: cannot start FileMan");
        } else if (program_run_builtin_fileman() != LXE_OK) menu_error("Error: cannot start FileMan");
        return;
    }
    program = menu_program("lext.lxe");
    if (!program) {
        menu_error("Error: File not found: lext.lxe");
        return;
    }
    result = fs_create("untitled.txt");
    if (result == FS_OK) created = 1;
    else if (result != FS_EXISTS) {
        menu_error("Error: cannot create untitled.txt");
        return;
    }
    result = app_active ? program_spawn(program, "untitled.txt") : program_run_with_argument(program, "untitled.txt");
    if (result != LXE_OK && created) fs_remove("untitled.txt");
    if (result != LXE_OK) menu_error("Error: could not run LXE");
}

static void select_wallpaper(uint8_t choice)
{
    struct rectangle previous_clip = clip;
    wallpaper_choice = choice;
    clip.left = 0;
    clip.top = 0;
    clip.right = WIDTH;
    clip.bottom = HEIGHT;
    draw_wallpaper();
    copy_pixels(wallpaper, frame, FRAME_PIXELS);
    clip = previous_clip;
    invalidate(0, 0, WIDTH, HEIGHT);
}

static void desktop_launch(uint32_t icon)
{
    static const char *const names[] = { "fileman.lxe", "lext.lxe", "mines.lxe", "lumtab.lxe" };
    const char *program;
    int32_t result;
    if (icon == 0) {
        if (program_run_builtin_fileman() != LXE_OK) menu_error("Error: cannot start FileMan");
        return;
    }
    program = menu_program(names[icon]);
    if (!program) {
        menu_error("Error: load the LXE from floppy first");
        return;
    }
    if (icon == 1) {
        result = fs_create("untitled.txt");
        if (result != FS_OK && result != FS_EXISTS) {
            menu_error("Error: cannot create untitled.txt");
            return;
        }
        result = program_run_with_argument(program, "untitled.txt");
    } else result = program_run(program);
    if (result != LXE_OK) menu_error("Error: could not run LXE");
}

void gui_mouse_event(int32_t dx, int32_t dy, uint8_t buttons)
{
    uint8_t left = buttons & 1;
    uint8_t was_left = previous_buttons & 1;
    int32_t old_x = cursor_x;
    int32_t old_y = cursor_y;
    cursor_x += dx;
    cursor_y += dy;
    if (cursor_x < 0) cursor_x = 0;
    if (cursor_x >= WIDTH) cursor_x = WIDTH - 1;
    if (cursor_y < 0) cursor_y = 0;
    if (cursor_y >= HEIGHT) cursor_y = HEIGHT - 1;
    if (cursor_x != old_x || cursor_y != old_y) {
        invalidate_cursor(old_x, old_y);
        invalidate_cursor(cursor_x, cursor_y);
    }
    if (app_active && !native_over_app && !menu_open) {
        uint8_t next;
        next = (uint8_t)((app_mouse_head + 1) & 127);
        if (next == app_mouse_tail) app_mouse_tail = (uint8_t)((app_mouse_tail + 1) & 127);
        app_mouse_events[app_mouse_head].x = cursor_x;
        app_mouse_events[app_mouse_head].y = cursor_y;
        app_mouse_events[app_mouse_head].buttons = buttons;
        app_mouse_head = next;
        if (left && !was_left) {
            app_exit_requested = 1;
            app_click_x = cursor_x;
            app_click_y = cursor_y;
            app_click_pending = 1;
        }
        previous_buttons = buttons;
        return;
    }

    if (dragging && left) {
        const struct WmWindow *window = wm_get(&native_wm, dragging_window);
        if (window && !window->minimized) {
            int32_t new_x = cursor_x - drag_dx;
            int32_t new_y = cursor_y - drag_dy;
            if (new_x < 0) new_x = 0;
            if (new_x > WIDTH - WINDOW_WIDTH) new_x = WIDTH - WINDOW_WIDTH;
            if (new_y < APP_TOP) new_y = APP_TOP;
            if (new_y > TASKBAR_Y - WINDOW_HEIGHT) new_y = TASKBAR_Y - WINDOW_HEIGHT;
            if (new_x != window->x || new_y != window->y) {
                invalidate_window(dragging_window);
                wm_move(&native_wm, dragging_window, new_x, new_y);
                invalidate_window(dragging_window);
            }
        }
    }
    if (!left) { dragging = 0; dragging_window = WM_NONE; }
    if (left && !was_left) {
        if ((alarm_state.flags & (CLOCK_ALARM_RING | CLOCK_TIMER_RING)) && inside(cursor_x, cursor_y, ALARM_X, TASK_BUTTON_Y, 232, 32)) {
            gui_clock_ack(CLOCK_ALARM_RING | CLOCK_TIMER_RING);
            invalidate(ALARM_X, TASK_BUTTON_Y, 232, 32);
        } else if (inside(cursor_x, cursor_y, 16, TASK_BUTTON_Y, 128, 32)) {
            menu_open ^= 1;
            invalidate(MENU_X, MENU_Y, MENU_WIDTH, MENU_HEIGHT);
        } else if (menu_open) {
            int32_t item = -1;
            if (cursor_x >= 24 && cursor_x < 266 && cursor_y >= MENU_ROW_Y) {
                int32_t relative = cursor_y - MENU_ROW_Y;
                int32_t index = relative / MENU_ROW_STEP;
                if (index < 5 && relative % MENU_ROW_STEP < MENU_ROW_HEIGHT) item = index;
            }
            menu_open = 0;
            invalidate(MENU_X, MENU_Y, MENU_WIDTH, MENU_HEIGHT);
            if (item == 0 || item == 3) {
                if (app_active) native_over_app = 1;
                open_system_window(item == 0 ? 1 : 2);
            } else if (item == 1 || item == 2) {
                previous_buttons = buttons;
                gui_update(timer_get_ticks(), timer_get_seconds());
                native_over_app = 0;
                menu_launch((uint32_t)item);
                return;
            } else if (item == 4) {
                if (power_shutdown() != 0) menu_error("Shutdown failed: ACPI unsupported");
            }
        } else if (inside(cursor_x, cursor_y, 160, TASK_BUTTON_Y, 310, 32)) {
            uint32_t index = (uint32_t)(cursor_x - 160) / 160;
            WmHandle handle = index == 0 ? console_window : settings_window;
            if (wm_get(&native_wm, handle)) {
                wm_restore(&native_wm, handle);
                invalidate_windows();
            }
        } else {
            WmHandle hit = wm_hit_test(&native_wm, cursor_x, cursor_y);
            const struct WmWindow *window = wm_get(&native_wm, hit);
            if (window) {
                int32_t wx = window->x;
                int32_t wy = window->y;
                wm_focus(&native_wm, hit);
                invalidate_windows();
                if (inside(cursor_x, cursor_y, wx + WINDOW_WIDTH - 34, wy + 9, 24, 24)) {
                    wm_close(&native_wm, hit);
                    if (app_active) native_over_app = 0;
                    if (hit == console_window) console_window = WM_NONE;
                    if (hit == settings_window) settings_window = WM_NONE;
                    invalidate_windows();
                } else if (inside(cursor_x, cursor_y, wx + WINDOW_WIDTH - 64, wy + 9, 24, 24)) {
                    wm_minimize(&native_wm, hit);
                    invalidate_windows();
                } else if (inside(cursor_x, cursor_y, wx + 4, wy + 4, WINDOW_WIDTH - 8, 34)) {
                    dragging = 1;
                    dragging_window = hit;
                    drag_dx = cursor_x - wx;
                    drag_dy = cursor_y - wy;
                } else if (hit == settings_window && inside(cursor_x, cursor_y, wx + 22, wy + 100, 410, 218)) {
                    int32_t relative = cursor_y - (wy + 100);
                    if (relative % 58 < 44) {
                        select_wallpaper((uint8_t)(relative / 58));
                        lunsole_notify(system_desktop_save(wallpaper_choice, theme_choice) == FS_OK ? "Desktop changed: use savefs" : "Desktop changed for session only");
                    }
                } else if (hit == settings_window && inside(cursor_x, cursor_y, wx + 446, wy + 112, 50, 32)) {
                    clock_display_offset = display_clock_adjust(clock_display_offset, -60);
                    invalidate(CLOCK_X, TASK_TEXT_Y, 60, 14);
                } else if (hit == settings_window && inside(cursor_x, cursor_y, wx + 514, wy + 112, 50, 32)) {
                    clock_display_offset = display_clock_adjust(clock_display_offset, 60);
                    invalidate(CLOCK_X, TASK_TEXT_Y, 60, 14);
                } else if (hit == settings_window && inside(cursor_x, cursor_y, wx + 446, wy + 158, 50, 32)) {
                    clock_display_offset = display_clock_adjust(clock_display_offset, -1);
                    invalidate(CLOCK_X, TASK_TEXT_Y, 60, 14);
                } else if (hit == settings_window && inside(cursor_x, cursor_y, wx + 514, wy + 158, 50, 32)) {
                    clock_display_offset = display_clock_adjust(clock_display_offset, 1);
                    invalidate(CLOCK_X, TASK_TEXT_Y, 60, 14);
                } else if (hit == settings_window && inside(cursor_x, cursor_y, wx + 446, wy + 204, 118, 32)) {
                    clock_display_offset = DISPLAY_CLOCK_DEFAULT_OFFSET;
                    invalidate(CLOCK_X, TASK_TEXT_Y, 60, 14);
                } else if (hit == settings_window && inside(cursor_x, cursor_y, wx + 446, wy + 280, 112, 32)) {
                    uint32_t choice = (uint32_t)(cursor_x - (wx + 446)) / 40U;
                    if (choice < 3 && (cursor_x - (wx + 446)) % 40 < 32) {
                        theme_choice = (uint8_t)choice;
                        select_wallpaper(wallpaper_choice);
                        lunsole_notify(system_desktop_save(wallpaper_choice, theme_choice) == FS_OK ? "Desktop changed: use savefs" : "Desktop changed for session only");
                    }
                } else if (hit == settings_window && inside(cursor_x, cursor_y, wx + 350, wy + 334, 220, 32)) {
                    const char *program = menu_program("netcfg.lxe");
                    if (!program) menu_error("Error: File not found: netcfg.lxe");
                    else {
                        previous_buttons = buttons;
                        gui_update(timer_get_ticks(), timer_get_seconds());
                        if (program_run(program) != LXE_OK) menu_error("Error: cannot start network settings");
                        return;
                    }
                } else if (hit == settings_window && inside(cursor_x, cursor_y, wx + 176, wy + 334, 164, 32)) {
                    uint8_t next = (uint8_t)(resolution_choice ^ 1U);
                    if (!resolution_available || storage_resolution_set(next) != 0) resolution_status = "MODE NOT SAVED - DATA IMAGE TOO OLD/IN USE";
                    else { resolution_choice = next; resolution_status = "MODE SAVED - REBOOT TO APPLY"; }
                    invalidate_window(settings_window);
                } else if (hit == settings_window && inside(cursor_x, cursor_y, wx + 22, wy + 334, 148, 32)) {
                    keyboard_debug_set(!keyboard_debug_enabled());
                    lunsole_notify(keyboard_debug_enabled() ? "Keyboard debug ON" : "Keyboard debug OFF");
                    invalidate_window(settings_window);
                }
            } else if (!app_active) {
                uint8_t found = 0;
                for (uint32_t i = 0; i < 4; i++) {
                    if (inside(cursor_x, cursor_y, 20, 64 + (int32_t)i * 105, 70, 70)) {
                        uint32_t now = timer_get_ticks();
                        found = 1;
                        if (icon_click_valid && last_icon == i && (uint32_t)(now - icon_click_tick) <= 50U) {
                            icon_click_valid = 0;
                            previous_buttons = buttons;
                            gui_update(now, timer_get_seconds());
                            desktop_launch(i);
                            return;
                        }
                        last_icon = (uint8_t)i;
                        icon_click_tick = now;
                        icon_click_valid = 1;
                        break;
                    }
                }
                if (!found) icon_click_valid = 0;
            }
        }
    }
    previous_buttons = buttons;
}

void gui_key_event(char character)
{
    if ((uint8_t)character == KEY_SUPER_T) {
        if (menu_open) { menu_open = 0; invalidate(MENU_X, MENU_Y, MENU_WIDTH, MENU_HEIGHT); }
        if (app_active) native_over_app = 1;
        open_system_window(1);
        return;
    }
    if ((uint8_t)character == KEY_SUPER) {
        menu_open ^= 1;
        invalidate(MENU_X, MENU_Y, MENU_WIDTH, MENU_HEIGHT);
        return;
    }
    const struct WmWindow *window = wm_get(&native_wm, console_window);
    if (window && !window->minimized && native_wm.focused == console_window && !menu_open) {
        lunsole_input(character);
        invalidate(window->x + 12, window->y + 46, WINDOW_WIDTH - 24, WINDOW_HEIGHT - 58);
    }
}

void gui_update(uint32_t ticks, uint32_t seconds)
{
    uint32_t minute = seconds / 60;
    uint32_t flags;
    if ((alarm_state.flags & CLOCK_ALARM_ARMED) && alarm_offset != clock_display_offset) {
        alarm_offset = clock_display_offset;
        (void)alarms_set_alarm(&alarm_state, alarm_state.alarm_target, display_clock_seconds(seconds, clock_display_offset), ticks);
    }
    flags = alarms_update(&alarm_state, ticks);
    if (flags != shown_alarm_flags) { shown_alarm_flags = flags; invalidate(ALARM_X, TASK_BUTTON_Y, 232, 32); }
    speaker((uint8_t)((flags & (CLOCK_ALARM_RING | CLOCK_TIMER_RING)) && ((ticks / 50U) & 1U) == 0));
    if (!network_known || (uint32_t)(ticks - network_checked_tick) >= 500U) {
        uint8_t link = e1000_link_up();
        if (!network_known || link != network_link) invalidate(NET_X, TASKBAR_Y + 18, 18, 17);
        network_link = link;
        network_known = 1;
        network_checked_tick = ticks;
    }
    if (shown_keyboard_irq != keyboard_irq_count() || shown_keyboard_drop != keyboard_drop_count()) {
        shown_keyboard_irq = keyboard_irq_count();
        shown_keyboard_drop = keyboard_drop_count();
        invalidate_window(settings_window);
    }
    if (minute != shown_minute) {
        shown_minute = minute;
        invalidate(CLOCK_X, TASK_TEXT_Y, 60, 14);
        invalidate_window(settings_window);
    }
    while (dirty_count) {
        struct rectangle rect = dirty_rects[--dirty_count];
        render_rect(rect, seconds);
    }
}

void xhci_lab_tick(void);
static void app_poll(void)
{
    xhci_lab_tick();
    struct mouse_event event;
    char character;
    while (mouse_pop_event(&event)) gui_mouse_event(event.dx, event.dy, event.buttons);
    while (keyboard_pop_char(&character)) {
        if ((uint8_t)character == KEY_SUPER || (uint8_t)character == KEY_SUPER_T) { gui_key_event(character); continue; }
        if (native_over_app && !menu_open) {
            if (character == '\x1b') { native_over_app = 0; invalidate(0, 0, WIDTH, HEIGHT); }
            else gui_key_event(character);
            continue;
        }
        if (menu_open) {
            if (character == '\x1b') { menu_open = 0; invalidate(MENU_X, MENU_Y, MENU_WIDTH, MENU_HEIGHT); }
            continue;
        }
        uint8_t next = (uint8_t)((app_key_head + 1) & 63);
        if (character == '\x1b') app_exit_requested = 1;
        if (next != app_key_tail) {
            app_keys[app_key_head] = character;
            app_key_head = next;
        }
    }
    lunsole_keyboard_debug_service();
    gui_update(timer_get_ticks(), timer_get_seconds());
}

int32_t gui_get_mouse_x(void)
{
    if (app_active) app_poll();
    return cursor_x;
}

int32_t gui_get_mouse_y(void)
{
    if (app_active) app_poll();
    return cursor_y;
}

void gui_app_present(void)
{
    if (app_active) app_poll();
}

void gui_app_wait_click(void)
{
    while (app_active && !app_exit_requested) {
        app_poll();
        if (!app_exit_requested) __asm__ volatile ("hlt");
    }
}

int32_t gui_app_get_key(void)
{
    int32_t result;
    if (!app_active) return 0;
    app_poll();
    if (app_key_tail == app_key_head) return 0;
    result = (uint8_t)app_keys[app_key_tail];
    app_key_tail = (uint8_t)((app_key_tail + 1) & 63);
    return result;
}

int32_t gui_app_get_click(int32_t *x, int32_t *y)
{
    if (!app_active || x == 0 || y == 0) return 0;
    app_poll();
    if (!app_click_pending) return 0;
    *x = app_click_x;
    *y = app_click_y;
    app_click_pending = 0;
    return 1;
}

void gui_app_idle(void)
{
    if (app_active) {
        app_poll();
        __asm__ volatile ("hlt");
    }
}

void gui_app_suspend(void)
{
    saved_layer_ready = app_layer_ready;
    saved_has_pixels = app_has_pixels;
    saved_bounds = app_bounds;
    if (app_layer_ready) copy_pixels((void *)0x02C00000, app_layer, FRAME_PIXELS);
    if (app_has_pixels) invalidate(app_bounds.left, app_bounds.top, app_bounds.right - app_bounds.left, app_bounds.bottom - app_bounds.top);
}

void gui_app_resume(void)
{
    if (saved_layer_ready) copy_pixels(app_layer, (const void *)0x02C00000, FRAME_PIXELS);
    app_active = 1;
    app_layer_ready = saved_layer_ready;
    app_has_pixels = saved_has_pixels;
    app_bounds = saved_bounds;
    app_exit_requested = 0;
    app_key_head = 0;
    app_key_tail = 0;
    app_click_pending = 0;
    app_mouse_head = 0;
    app_mouse_tail = 0;
    if (app_has_pixels) invalidate(app_bounds.left, app_bounds.top, app_bounds.right - app_bounds.left, app_bounds.bottom - app_bounds.top);
}

int32_t gui_app_get_mouse_event(int32_t *x, int32_t *y, uint32_t *buttons)
{
    struct app_mouse_event event;
    if (!app_active || x == 0 || y == 0 || buttons == 0) return 0;
    app_poll();
    if (app_mouse_head == app_mouse_tail) return 0;
    event = app_mouse_events[app_mouse_tail];
    app_mouse_tail = (uint8_t)((app_mouse_tail + 1) & 127);
    *x = event.x;
    *y = event.y;
    *buttons = event.buttons;
    return 1;
}

void gui_app_clear(int32_t x, int32_t y, int32_t width, int32_t height)
{
    struct rectangle rect;
    if (!app_active || !app_layer_ready || !app_clip_rectangle(x, y, width, height, &rect)) return;
    for (int32_t py = rect.top; py < rect.bottom; py++) {
        uint32_t *row = app_layer + (uint32_t)py * WIDTH;
        for (int32_t px = rect.left; px < rect.right; px++) row[px] = APP_TRANSPARENT;
    }
    invalidate(rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top);
}

uint32_t gui_app_mouse_buttons(void)
{
    return previous_buttons;
}
