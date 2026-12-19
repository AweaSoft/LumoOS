#include "interrupts.h"
#include "fs.h"
#include "system_files.h"
#include "snapshot.h"
#include "../apps/lunsole.h"
#include "../drivers/timer.h"
#include "../drivers/mouse.h"
#include "../drivers/keyboard.h"
#include "../drivers/e1000.h"
#include "../drivers/netrtl.h"
#include "../gui/gui.h"
#include "../net/net.h"

int32_t xhci_lab_load(void);
void xhci_lab_tick(void);
static uint8_t splash_timer_failed;

static void splash_wait(uint32_t start, uint32_t duration)
{
    if (splash_timer_failed) return;
    for (uint32_t guard = 0; guard < 1000000000U; guard++) {
        if ((uint32_t)(timer_get_ticks() - start) >= duration) return;
        __asm__ volatile ("pause");
    }
    splash_timer_failed = 1;
}

void main(void)
{
    struct mouse_event event;
    char character;
    uint32_t splash_start;
    uint8_t mouse_ready;
    uint8_t keyboard_ready;
    int32_t snapshot_result;
    int32_t defaults_result;

    gui_splash_begin();
    interrupts_init();
    timer_init();
    interrupts_enable();
    splash_start = timer_get_ticks();
    splash_wait(splash_start, 250);

    keyboard_ready = keyboard_init();
    mouse_ready = mouse_init();
    if (e1000_init() == E1000_OK) interrupts_unmask_e1000(e1000_irq_line());
    interrupts_unmask_devices();
    gui_splash_progress(1);
    splash_wait(splash_start, 500);

    fs_init();
    snapshot_result = snapshot_startup();
    defaults_result = system_files_init(snapshot_result);
    if (e1000_status() != E1000_OK) (void)netrtl_load();
    net_config_load();
    { int32_t caps=xhci_lab_load();
      if(caps>0) { if(caps&1)mouse_ready=1; if(caps&2)keyboard_ready=1; } }
    gui_splash_progress(2);
    splash_wait(splash_start, 750);

    gui_init();
    if (snapshot_result == 0) lunsole_notify("RAM disk restored from data image");
    else if (snapshot_result == 1) lunsole_notify("New data image: use savefs to save");
    else if (snapshot_result == 2) lunsole_notify("Restored backup: check data image");
    else if (snapshot_result == -2) lunsole_notify("Data image corrupt: savefs disabled");
    else lunsole_notify("Data image unavailable: savefs disabled");
    if (defaults_result < 0) lunsole_notify("Some defaults missing; check floppy");
    if (!keyboard_ready) { gui_keyboard_error(); lunsole_notify("Keyboard init failed: check PS/2"); }
    if (!mouse_ready) gui_mouse_error();
    gui_splash_progress(3);
    splash_wait(splash_start, 1000);
    gui_update(timer_get_ticks(), timer_get_seconds());

    for (;;) {
        xhci_lab_tick();
        while (mouse_pop_event(&event)) gui_mouse_event(event.dx, event.dy, event.buttons);
        while (keyboard_pop_char(&character)) gui_key_event(character);
        lunsole_keyboard_debug_service();
        gui_update(timer_get_ticks(), timer_get_seconds());
        __asm__ volatile ("hlt");
    }
}
