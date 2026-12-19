#ifndef LUMO_KEYBOARD_H
#define LUMO_KEYBOARD_H

#include <stdint.h>

#define KEY_LEFT 128
#define KEY_RIGHT 129
#define KEY_UP 130
#define KEY_DOWN 131
#define KEY_HOME 132
#define KEY_END 133
#define KEY_DELETE 134
#define KEY_SHIFT_LEFT 136
#define KEY_SHIFT_RIGHT 137
#define KEY_SHIFT_UP 138
#define KEY_SHIFT_DOWN 139
#define KEY_SHIFT_HOME 140
#define KEY_SHIFT_END 141
#define KEY_SUPER 142
#define KEY_SUPER_T 143
#define KEY_CTRL_A 1
#define KEY_CTRL_C 3
#define KEY_CTRL_V 22

uint8_t keyboard_init(void);
void keyboard_debug_set(uint8_t enabled);
uint8_t keyboard_debug_take(uint8_t *status, uint8_t *code);
uint32_t keyboard_irq_count(void);
uint32_t keyboard_drop_count(void);
uint32_t keyboard_debug_drop_count(void);
uint8_t keyboard_init_stage(void);
uint8_t keyboard_debug_enabled(void);
void keyboard_handle_irq(void);
void keyboard_feed_scancode(uint8_t code);
int32_t keyboard_reboot(void);
uint8_t keyboard_pop_char(char *character);

#endif
