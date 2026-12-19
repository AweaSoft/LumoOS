#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define XHCI_LAB_HOST_TEST
#include "../xhci_lab/xhci_lab.c"
/* Representative A4Tech-compatible composite shape, not the user's actual descriptor. */
static const uint8_t config[]={
 9,2,59,0,2,1,0,0x80,50,
 9,4,0,0,1,3,1,1,0, 9,0x21,0x11,1,0,1,0x22,133,0, 7,5,0x81,3,12,0,1,
 9,4,1,0,1,3,1,2,0, 9,0x21,0x11,1,0,1,0x22,88,0, 7,5,0x82,3,8,0,1
};
int main(void){
 struct hid_choice c[MAX_HID];uint8_t b[sizeof config];
 assert(sizeof config==59);
 int n=choose_hid(config,sizeof config,1,c);
 assert(n==2 && c[0].protocol==1 && c[0].ep==3 && c[0].interface==0 && c[0].packet==12 && c[0].interval==1);
 assert(c[1].protocol==2 && c[1].ep==5 && c[1].interface==1);
 memcpy(b,config,sizeof b);b[11]=1;b[36]=0;
 n=choose_hid(b,sizeof b,1,c);assert(n==2 && c[0].interface==1 && c[1].interface==0);
 memcpy(b,config,sizeof b);b[11]=2; /* interface index can be nonzero */
 assert(choose_hid(b,sizeof b,1,c)==2);
 memcpy(b,config,sizeof b);b[12]=1; /* alternate setting excluded */
 assert(choose_hid(b,sizeof b,1,c)==1 && c[0].protocol==2);
 memcpy(b,config,sizeof b);b[54]=0x81; /* same xHCI endpoint */
 assert(choose_hid(b,sizeof b,1,c)==-1);
 memcpy(b,config,sizeof b);b[52]=0; /* malformed descriptor */
 assert(choose_hid(b,sizeof b,1,c)==-1);
 memcpy(b,config,sizeof b);b[58]=0; /* no polling interval */
 assert(choose_hid(b,sizeof b,1,c)==-1);
 for(unsigned len=0;len<sizeof config;len++)assert(choose_hid(config,len,1,c)==-1);
 uint32_t rnd=0x12345678;
 for(unsigned i=0;i<200000;i++){
  if(i&1){
   memcpy(b,config,sizeof b);
   for(unsigned j=0;j<8;j++){rnd^=rnd<<13;rnd^=rnd>>17;rnd^=rnd<<5;b[rnd%sizeof b]^=(uint8_t)(rnd>>8);}
  }else for(unsigned j=0;j<sizeof b;j++){rnd^=rnd<<13;rnd^=rnd>>17;rnd^=rnd<<5;b[j]=(uint8_t)rnd;}
  (void)choose_hid(b,sizeof b,1,c);
 }
 puts("PASS composite boot mouse+keyboard selection, malformed descriptors and 200000 fuzz cases");
}
