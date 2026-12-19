#ifndef LUMO_RDRAND_H
#define LUMO_RDRAND_H
#include <stdint.h>
/* 0: complete; -1: CPU lacks RDRAND or hardware did not return enough data.
 * On failure no partial output is retained. RTC is NOT an entropy source. */
int32_t rdrand_fill(uint8_t *buffer, uint32_t length);
#endif
