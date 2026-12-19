#include "bios_memory.h"
#include <stdint.h>
#define MAP_MAX 128u
static int valid(const struct bios_memory_entry *e,uint32_t count){
 if(!e||!count||count>MAP_MAX)return 0;
 for(uint32_t i=0;i<count;i++)if((e[i].attributes&1)&&e[i].length && e[i].base>UINT64_MAX-e[i].length)return 0;
 return 1;
}
/* Sum the union of type-1 RAM, subtracting every overlapping reserved range.
   Segment sweep avoids double-counting unsorted or overlapping firmware entries. */
static int map_total(const struct bios_memory_entry *e,uint32_t count,uint64_t *out){
 if(!out||!valid(e,count))return 0;
 uint64_t p=UINT64_MAX,total=0;
 for(uint32_t i=0;i<count;i++)if((e[i].attributes&1)&&e[i].length&&e[i].base<p)p=e[i].base;
 if(p==UINT64_MAX){*out=0;return 1;}
 for(;;){
  uint64_t next=UINT64_MAX;int ram=0,reserved=0,found=0;
  for(uint32_t i=0;i<count;i++){
   if(!(e[i].attributes&1)||!e[i].length)continue;
   uint64_t a=e[i].base,b=a+e[i].length;
   if(a<=p&&p<b){if(e[i].type==1 && e[i].attributes==1)ram=1;else reserved=1;}
   if(a>p&&a<next){next=a;found=1;}
   if(b>p&&b<next){next=b;found=1;}
   if(b==UINT64_MAX&&b>p)found=1;
  }
  if(!found)break;
  if(ram&&!reserved)total+=next-p;
  if(next==UINT64_MAX)break;
  p=next;
 }
 *out=total;return 1;
}
static int map_usable(const struct bios_memory_entry *e,uint32_t count,uint64_t start,uint64_t end){
 if(!valid(e,count)||start>=end)return 0;
 for(uint32_t i=0;i<count;i++){
  if(!(e[i].attributes&1)||!e[i].length)continue;
  uint64_t a=e[i].base,b=a+e[i].length;
  if((e[i].type!=1||e[i].attributes!=1)&&a<end&&b>start)return 0;
 }
 while(start<end){
  uint64_t furthest=start;
  for(uint32_t i=0;i<count;i++){
   if(e[i].attributes!=1||e[i].type!=1||!e[i].length)continue;
   uint64_t a=e[i].base,b=a+e[i].length;
   if(a<=start&&b>furthest)furthest=b;
  }
  if(furthest==start)return 0;
  start=furthest;
 }
 return 1;
}
/* ACPI tables may live in BIOS-reserved RAM. Reject bad/unknown ranges and
   require the whole interval to occur in the firmware map. */
static int map_described(const struct bios_memory_entry *e,uint32_t count,uint64_t start,uint64_t end){
 if(!valid(e,count)||start>=end)return 0;
 for(uint32_t i=0;i<count;i++)if((e[i].attributes&1)&&e[i].length){
  uint64_t a=e[i].base,b=a+e[i].length;
  if((e[i].type<1||e[i].type>4)&&a<end&&b>start)return 0;
 }
 while(start<end){uint64_t far=start;
  for(uint32_t i=0;i<count;i++)if((e[i].attributes&1)&&e[i].length&&e[i].type>=1&&e[i].type<=4){
   uint64_t a=e[i].base,b=a+e[i].length;if(a<=start&&b>far)far=b;
  }
  if(far==start)return 0;
  start=far;
 }
 return 1;
}
#ifndef BIOS_MEMORY_HOST_TEST
static const struct bios_memory_entry *bios_entries(uint32_t *n){
 if(*(volatile uint32_t *)(uintptr_t)0x4ff0u!=0x30323845u)return 0;
 *n=*(volatile uint16_t *)(uintptr_t)0x4ff4u;
 if(!*n||*n>MAP_MAX)return 0;
 return (const struct bios_memory_entry *)(uintptr_t)0x5100u;
}
int bios_memory_mib(uint32_t *mib){
 uint32_t n;uint64_t bytes;const struct bios_memory_entry *e=bios_entries(&n);
 if(!mib||!e||!map_total(e,n,&bytes))return 0;
 bytes>>=20;*mib=bytes>UINT32_MAX?UINT32_MAX:(uint32_t)bytes;return 1;
}
int bios_memory_region_usable(uint64_t start,uint64_t end){
 uint32_t n;const struct bios_memory_entry *e=bios_entries(&n);
 return e&&map_usable(e,n,start,end);
}
int bios_memory_region_described(uint64_t start,uint64_t end){
 uint32_t n;const struct bios_memory_entry *e=bios_entries(&n);
 return e&&map_described(e,n,start,end);
}
#endif
