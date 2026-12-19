#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#define XHCI_LAB_HOST_TEST
#include "../xhci_lab/xhci_lab.c"
static uint32_t mmio_words[1024];
int main(void){
 /* All write-one-to-act bits must be zero, even if they read as one. */
 uint32_t v=power_port_value(0xffffffffu);
 assert(v&(1u<<9));
 assert(!(v&(0xfe0000u|2u|(1u<<4)|(1u<<16)|(1u<<31))));
 assert((v&(7u<<25))==(7u<<25));
 mmio=(volatile uint8_t *)mmio_words;op=0x20;
 /* PP=0 in a simulated controller, independent of its PPC capability. */
 uint32_t off=(op+0x400)/4;
 mmio_words[off]=0;
 mmio_words[off+4]=1u<<9; /* already powered */
 power_root_ports(2);
 assert(mmio_words[off]&(1u<<9));
 assert(mmio_words[off+4]==(1u<<9));
 puts("PASS root-port PP assertion and write-one-to-clear safety mask");
}
