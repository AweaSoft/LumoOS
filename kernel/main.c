#include "interrupts.h"
#include "fs.h"
#include "../drivers/timer.h"
#include "../drivers/mouse.h"
#include "../drivers/keyboard.h"
#include "../gui/gui.h"

void main(void)
{
    struct mouse_event event;
    char character;

    fs_init();
    gui_init();
    interrupts_init();
    timer_init();
    keyboard_init();
    if (!mouse_init()) gui_mouse_error();
    interrupts_enable();

    for (;;) {
        while (mouse_pop_event(&event)) gui_mouse_event(event.dx, event.dy, event.buttons);
        while (keyboard_pop_char(&character)) gui_key_event(character);
        gui_update(timer_get_ticks(), timer_get_seconds());
        __asm__ volatile ("hlt");
    }
}
