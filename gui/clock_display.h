#ifndef LUMO_CLOCK_DISPLAY_H
#define LUMO_CLOCK_DISPLAY_H
#include <stdint.h>
#define DISPLAY_CLOCK_DEFAULT_OFFSET 10800U
uint32_t display_clock_seconds(uint32_t utc_seconds, uint32_t offset_seconds);
uint32_t display_clock_adjust(uint32_t offset_seconds, int32_t minutes);
void display_clock_format(uint32_t seconds, char text[6]);
#endif
