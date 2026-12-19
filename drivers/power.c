#include "power.h"
#include "keyboard.h"
#include "timer.h"
#include "../kernel/bios_memory.h"
#include <stddef.h>
#include <stdint.h>
#define MAX_TABLE 1048576u
static uint32_t get32(const uint8_t *p){return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);}
static uint64_t get64(const uint8_t *p){return get32(p)|((uint64_t)get32(p+4)<<32);}
static int match(const uint8_t *p,const char *s,uint32_t n){while(n--)if(*p++!=(uint8_t)*s++)return 0;return 1;}
static int checksum(const uint8_t *p,uint32_t n){uint8_t sum=0;while(n--)sum=(uint8_t)(sum+*p++);return !sum;}
struct power_info {uint16_t pm1a,pm1b,smi,reset_port;uint8_t enable,slpa,slpb,reset_value,reset_ok,shutdown_ok;};
/* Accept only literal integer package elements; no AML methods or evaluated objects. */
static int aml_integer(const uint8_t *d,uint32_t end,uint32_t *pos,uint32_t *value){
 if(*pos>=end)return 0;
 uint8_t op=d[(*pos)++];uint32_t n=0;
 if(op==0||op==1){*value=op;return 1;}
 if(op==0x0a)n=1;else if(op==0x0b)n=2;else if(op==0x0c)n=4;else return 0;
 if(n>end-*pos)return 0;
 uint32_t v=0;for(uint32_t i=0;i<n;i++)v|=(uint32_t)d[(*pos)++]<<(i*8);
 *value=v;return 1;
}
static int parse_s5(const uint8_t *d,uint32_t len,uint8_t *a,uint8_t *b){
 int found=0;uint8_t aa=0,bb=0;
 if(!d||!a||!b||len<7)return 0;
 for(uint32_t i=1;i+5<len;i++){
  if(!match(d+i,"_S5_",4)||d[i+4]!=0x12)continue;
  if(d[i-1]!=8 && !(i>=2&&d[i-2]==8&&d[i-1]==0x5c))continue;
  uint32_t pos=i+5,start=pos;if(pos>=len)continue;
  uint8_t lead=d[pos++],follow=lead>>6;uint32_t size=follow?(lead&15u):(lead&63u);
  if(follow>3||follow>len-pos)continue;
  for(uint32_t k=0;k<follow;k++)size|=(uint32_t)d[pos++]<<(4+8*k);
  if(size>len-start||size<pos-start+1)continue;
  uint32_t end=start+size;if(pos>=end||d[pos++]<2)continue;
  uint32_t x,y;if(!aml_integer(d,end,&pos,&x)||!aml_integer(d,end,&pos,&y)||x>7||y>7)continue;
  if(found)return 0;
  found=1;aa=(uint8_t)x;bb=(uint8_t)y;
 }
 if(!found)return 0;
 *a=aa;*b=bb;return 1;
}
#ifndef LUMO_POWER_HOST_TEST
static inline void out8(uint16_t p,uint8_t v){__asm__ volatile("outb %0,%1"::"a"(v),"Nd"(p));}
static inline void out16(uint16_t p,uint16_t v){__asm__ volatile("outw %0,%1"::"a"(v),"Nd"(p));}
static inline uint16_t in16(uint16_t p){uint16_t v;__asm__ volatile("inw %1,%0":"=a"(v):"Nd"(p));return v;}
static int delay_ms100(void){uint32_t t=timer_get_ticks();for(uint32_t i=0;i<50000000u;i++){if((uint32_t)(timer_get_ticks()-t)>=10u)return 1;__asm__ volatile("pause");}return 0;}
/* E820 includes ACPI reserved regions. Do not probe arbitrary high MMIO. */
static const uint8_t *table(uint64_t address,const char *sig,uint32_t *length){
 if(!address||address>=0xc0000000u||address+36u>0xc0000000u||!bios_memory_region_described(address,address+36u))return 0;
 const uint8_t *p=(const uint8_t *)(uintptr_t)address;
 if(!match(p,sig,4))return 0;
 uint32_t n=get32(p+4);
 if(n<36||n>MAX_TABLE||address+n>0xc0000000u||!bios_memory_region_described(address,address+n)||!checksum(p,n))return 0;
 *length=n;return p;
}
static const uint8_t *rsdp_range(uint32_t start,uint32_t end){
 start=(start+15u)&~15u;
 for(uint32_t a=start;a+20<=end;a+=16){
  const uint8_t *p=(const uint8_t *)(uintptr_t)a;
  if(!match(p,"RSD PTR ",8)||!checksum(p,20))continue;
  if(p[15]>=2){if(a+36>end)return 0;uint32_t n=get32(p+20);if(n<36||n>64||a+n>end||!checksum(p,n))continue;}
  return p;
 }
 return 0;
}
static const uint8_t *find_rsdp(void){
 uint16_t ebda_segment;
 __asm__ volatile("movw 0x40e,%0":"=r"(ebda_segment));
 uint32_t ebda=(uint32_t)ebda_segment<<4;
 const uint8_t *p=0;
 if(ebda>=0x80000&&ebda+1024<=0xa0000)p=rsdp_range(ebda,ebda+1024);
 return p?p:rsdp_range(0xe0000,0x100000);
}
static uint16_t io_port(uint32_t p){return p>=0x80&&p<=0xfffe?(uint16_t)p:0;}
static uint16_t gas_port(const uint8_t *g){
 uint64_t a=get64(g+4);return g[0]==1&&g[1]>=16&&g[1]<=32&&g[2]==0&&a<=0xfffe?io_port((uint32_t)a):0;
}
int power_probe_info(struct power_info *info){
 const uint8_t *r=find_rsdp(),*root,*f=0,*dsdt;uint32_t root_n,f_n=0,dsdt_n;uint32_t stride=4;
 if(!r||!info)return 0;
 uint64_t root_addr=get32(r+16);
 if(!root_addr&&r[15]>=2){root_addr=get64(r+24);stride=8;}
 root=table(root_addr,stride==4?"RSDT":"XSDT",&root_n);
 if(!root||(root_n-36)%stride)return 0;
 for(uint32_t i=36;i+stride<=root_n;i+=stride){uint64_t addr=stride==4?get32(root+i):get64(root+i);uint32_t n;
  const uint8_t *candidate=table(addr,"FACP",&n);if(candidate){if(f)return 0;f=candidate;f_n=n;}
 }
 if(!f||f_n<116)return 0;
 info->pm1a=io_port(get32(f+64));info->pm1b=io_port(get32(f+68));
 if(f_n>=196){uint16_t a=gas_port(f+172),b=gas_port(f+184);if(a)info->pm1a=a;if(b)info->pm1b=b;}
 info->smi=io_port(get32(f+48));info->enable=f[52];info->reset_ok=info->shutdown_ok=0;
 if(f_n>=129&&(get32(f+112)&(1u<<10))&&f[116]==1&&f[117]==8&&f[118]==0){uint64_t p=get64(f+120);if(p>=0x100&&p<=0xffff){info->reset_port=(uint16_t)p;info->reset_value=f[128];info->reset_ok=1;}}
 if((get32(f+112)&(1u<<20))||!info->pm1a||f[89]<2)return 1;
 uint64_t dsdt_addr=get32(f+40);if(f_n>=148&&get64(f+140))dsdt_addr=get64(f+140);
 dsdt=table(dsdt_addr,"DSDT",&dsdt_n);
 if(dsdt&&parse_s5(dsdt+36,dsdt_n-36,&info->slpa,&info->slpb))info->shutdown_ok=1;
 return 1;
}
int32_t power_shutdown(void){
 struct power_info info={0};
 if(!power_probe_info(&info)||!info.shutdown_ok)return -1;
 if(!(in16(info.pm1a)&1u)){
  if(!info.smi||!info.enable)return -1;
  out8(info.smi,info.enable);
  for(unsigned i=0;i<30&&!(in16(info.pm1a)&1u);i++)if(!delay_ms100())return -1;
  if(!(in16(info.pm1a)&1u))return -1;
 }
 /* Preserve unrelated PM1 control bits, set SLP_TYP and SLP_EN. */
 if(info.pm1b){uint16_t b=in16(info.pm1b);out16(info.pm1b,(uint16_t)((b&~(7u<<10))|((uint16_t)info.slpb<<10)|(1u<<13)));}
 uint16_t a=in16(info.pm1a);out16(info.pm1a,(uint16_t)((a&~(7u<<10))|((uint16_t)info.slpa<<10)|(1u<<13)));
 (void)delay_ms100();return -1;
}
int32_t power_reboot(void){
 struct power_info info={0};
 if(power_probe_info(&info)&&info.reset_ok){out8(info.reset_port,info.reset_value);(void)delay_ms100();}
 (void)keyboard_reboot();
 /* Last resort resets the CPU; not guaranteed to reinitialize all hardware. */
 struct {uint16_t limit;uint32_t base;} __attribute__((packed)) null_idt={0,0};
 __asm__ volatile("cli; lidt %0; int $3"::"m"(null_idt):"memory");
 return -1;
}
#endif
