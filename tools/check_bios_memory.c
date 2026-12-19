#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#define BIOS_MEMORY_HOST_TEST
#include "../kernel/bios_memory.c"
int main(void){
 struct bios_memory_entry a[]={ {0x100000,0x3f00000,1,1},{0,0xa0000,1,1},{0x1800000,0x1000,2,1} };
 uint64_t total;
 assert(map_total(a,3,&total)&&total==0x3f00000+0xa0000-0x1000);
 assert(!map_usable(a,3,0x1800000,0x1880000));
 assert(map_described(a,3,0x1800000,0x1880000));
 a[2].attributes=0;
 assert(map_usable(a,3,0x1800000,0x1880000));
 struct bios_memory_entry b[]={ {0x1800000,0x40000,1,1},{0x1840000,0x40000,1,1},{0x1820000,0x40000,1,1} };
 assert(map_usable(b,3,0x1800000,0x1880000));
 assert(map_total(b,3,&total)&&total==0x80000);
 b[1].base++;assert(!map_usable(b,2,0x1800000,0x1880000));
 b[0].base=UINT64_MAX-1;b[0].length=8;assert(!map_total(b,3,&total));
 struct bios_memory_entry c[]={{0x100000000ull,0x80000000ull,1,1},{0x140000000ull,0x100000ull,2,1}};
 assert(map_total(c,2,&total)&&total==0x7ff00000ull);
 assert(!map_total(c,0,&total));assert(!map_usable(c,2,2,1));
 puts("PASS E820 usable RAM sum, overlaps, holes, overflow and above 4 GiB");
}
