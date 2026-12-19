#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#define XHCI_LAB_HOST_TEST
#include "../xhci_lab/xhci_lab.c"
static uint8_t keys[16];static unsigned nkeys;
static void record(uint8_t x){assert(nkeys<sizeof keys);keys[nkeys++]=x;}
int main(void){
 struct hid_pipe h={0};
 key_emit=record;h.protocol=1;h.pending=42;
 const uint8_t held[8]={8,0,4};
 keyboard_report(&h,held);
 assert(nkeys==3 && keys[0]==0xe0 && keys[1]==0x5b && keys[2]==0x1e);
 assert(retire_pipe(&h)==2 && h.pending==0);
 assert(nkeys==6 && keys[3]==0x9e && keys[4]==0xe0 && keys[5]==0xdb);
 h.protocol=2;h.pending=123;xhci_lab_buttons=3;xhci_lab_dx=5;xhci_lab_dy=-5;
 assert(retire_pipe(&h)==1 && h.pending==0 && xhci_lab_buttons==0 && xhci_lab_dx==0 && xhci_lab_dy==0);
 h.protocol=9;h.pending=1;assert(retire_pipe(&h)==0 && !h.pending);
 puts("PASS endpoint failure releases held USB mouse buttons and keyboard keys");
}
