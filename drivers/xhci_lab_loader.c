/* Experimental USB HID xHCI loader. */
#include <stdint.h>
#include "../kernel/fs.h"
#include "../kernel/bios_memory.h"
#include "../gui/gui.h"
#include "keyboard.h"
#include "timer.h"
struct xhci_lab_api { uint32_t magic; int32_t (*init)(void (*)(uint8_t), uint32_t (*)(void)); int32_t (*poll)(void); volatile int32_t *dx; volatile int32_t *dy; volatile uint32_t *buttons; };
static const struct xhci_lab_api *api;
int32_t xhci_lab_load(void) {
    uint8_t *p=(uint8_t *)0x01800000; uint32_t n=0,kind=0;
    api=0;
    if(!bios_memory_region_usable(0x01800000u,0x01880000u))return -1;
    if(fs_stat("/Programs/xhcilab.mod",&n,&kind)!=0 || kind || n<24 || n>65536)return -1;
    for(uint32_t i=0;i<0x80000;i++)p[i]=0;
    if(fs_read("/Programs/xhcilab.mod",p,n)!=(int32_t)n)return -1;
    const struct xhci_lab_api *candidate=(const struct xhci_lab_api *)p;
    if(candidate->magic!=0x314c4858u)return -1;
    int32_t capabilities=candidate->init(keyboard_feed_scancode,timer_get_ticks);
    if(capabilities<0)return -1;
    api=candidate;return capabilities;
}
void xhci_lab_tick(void) {
    int32_t event;
    while(api && (event=api->poll())>0) {
        if(event!=1)continue;
        int32_t x=*api->dx,y=*api->dy;*api->dx=0;*api->dy=0;
        gui_mouse_event(x,y,(uint8_t)*api->buttons);
    }
}
