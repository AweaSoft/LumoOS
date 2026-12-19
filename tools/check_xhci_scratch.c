#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#define XHCI_LAB_HOST_TEST
#include "../xhci_lab/xhci_lab.c"
int main(void){
 assert(supported_controller(0x22b58086u,0x0c033000u));
 assert(supported_controller(0x000d1b36u,0x0c033001u));
 assert(!supported_controller(0x22b58086u,0x01060100u));
 assert(!supported_controller(0x12348086u,0x0c033000u));
 assert(scratch_setup(0) && dcbaa[0]==0);
 assert(scratch_setup(64));
 assert(dcbaa[0]==(uintptr_t)scratch_ptrs && !(dcbaa[0]&4095));
 for(unsigned i=0;i<64;i++){
  assert(scratch_ptrs[i]==(uintptr_t)&scratch_pages[i][0]);
  assert(!(scratch_ptrs[i]&4095));
  if(i)assert(scratch_ptrs[i]-scratch_ptrs[i-1]==4096);
 }
 assert(!scratch_setup(65));
 puts("PASS xHCI controller ID gating, scratchpad pointer count and page alignment");
}
