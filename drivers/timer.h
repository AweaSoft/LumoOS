#ifndef LUMO_TIMER_H
#define LUMO_TIMER_H

#include <stdint.h>

void timer_init(void);
void timer_tick(void);
uint32_t timer_get_ticks(void);
uint32_t timer_get_seconds(void);

#endif
