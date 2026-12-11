#ifndef LUMO_KEYBOARD_H
#define LUMO_KEYBOARD_H

#include <stdint.h>

void keyboard_init(void);
void keyboard_handle_irq(void);
int32_t keyboard_reboot(void);
uint8_t keyboard_pop_char(char *character);

#endif
