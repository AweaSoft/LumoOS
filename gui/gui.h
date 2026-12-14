#ifndef LUMO_GUI_H
#define LUMO_GUI_H

#include <stdint.h>
#include "alarms.h"

int32_t gui_screen_size(uint32_t *width, uint32_t *height);
int32_t gui_clock_status(struct ClockStatus *out);
int32_t gui_clock_alarm(uint32_t target);
int32_t gui_clock_timer(uint32_t seconds);
void gui_clock_ack(uint32_t flags);
void gui_splash_begin(void);
void gui_splash_progress(uint32_t completed);
void gui_init(void);
void gui_update(uint32_t ticks, uint32_t seconds);
void gui_mouse_event(int32_t dx, int32_t dy, uint8_t buttons);
void gui_key_event(char character);
void gui_mouse_error(void);
void gui_keyboard_error(void);
void gui_invalidate_console(void);
void gui_rect(int32_t x, int32_t y, int32_t width, int32_t height, uint32_t color);
void gui_draw_text(int32_t x, int32_t y, const char *text, uint32_t color);
void gui_app_begin(void);
void gui_app_end(void);
void gui_app_rect(int32_t x, int32_t y, int32_t width, int32_t height, uint32_t color);
void gui_app_draw_text(int32_t x, int32_t y, const char *text, uint32_t color);
int32_t gui_get_mouse_x(void);
int32_t gui_get_mouse_y(void);
void gui_app_present(void);
void gui_app_wait_click(void);
int32_t gui_app_get_key(void);
int32_t gui_app_get_click(int32_t *x, int32_t *y);
void gui_app_idle(void);
int32_t gui_app_get_mouse_event(int32_t *x, int32_t *y, uint32_t *buttons);
void gui_app_clear(int32_t x, int32_t y, int32_t width, int32_t height);
uint32_t gui_app_mouse_buttons(void);
void gui_app_suspend(void);
void gui_app_resume(void);

#endif
