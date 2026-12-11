#ifndef LUMO_SCREEN_H
#define LUMO_SCREEN_H

#include <stdint.h>

void screen_write(uint32_t row, uint32_t column, const char *text);
void screen_set_cursor(uint32_t row, uint32_t column);
void screen_write_u32(uint32_t row, uint32_t column, uint32_t value);

#endif
