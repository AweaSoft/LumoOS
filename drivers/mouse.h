#ifndef LUMO_MOUSE_H
#define LUMO_MOUSE_H

#include <stdint.h>

struct mouse_event {
    int16_t dx;
    int16_t dy;
    uint8_t buttons;
};

uint8_t mouse_init(void);
void mouse_handle_irq(void);
uint8_t mouse_pop_event(struct mouse_event *event);

#endif
