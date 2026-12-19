#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#define XHCI_LAB_HOST_TEST
#include "../xhci_lab/xhci_lab.c"
static uint8_t result[128];
static unsigned count;
static void record(uint8_t value){assert(count<sizeof result);result[count++]=value;}
static struct hid_pipe d;
int main(void){
 key_emit=record;
 uint8_t report0[8]={0}, combo[8]={8,0,23}, roll[8]={0,0,1}, aa[8]={0,0,4};
 keyboard_report(&d,combo);
 assert(count==3&&result[0]==0xe0&&result[1]==0x5b&&result[2]==0x14);
 keyboard_report(&d,combo);assert(count==3);
 keyboard_report(&d,roll);assert(count==3 && d.previous[0]==8 && d.previous[2]==23);
 keyboard_report(&d,report0);
 assert(count==6&&result[3]==0x94&&result[4]==0xe0&&result[5]==0xdb);
 keyboard_report(&d,aa);assert(count==7&&result[6]==0x1e);
 keyboard_report(&d,report0);assert(count==8&&result[7]==0x9e);
 puts("PASS USB HID keyboard modifier/key order, rollover, release and repeat suppression");
}
