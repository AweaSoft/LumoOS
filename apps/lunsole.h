#ifndef LUMO_LUNSOLE_H
#define LUMO_LUNSOLE_H

#include <stdint.h>

void lunsole_init(void);
int32_t lunsole_run_script(const char *path);
void lunsole_input(char character);
void lunsole_keyboard_debug_service(void);
void lunsole_program_write(const char *text);
void lunsole_notify(const char *text);
void lunsole_draw(int x, int y);
uint32_t lunsole_cursor_row(void);
uint32_t lunsole_cursor_column(void);

#endif
