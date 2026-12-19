/* Experimental xHCI HID boot keyboard/mouse: QEMU and Intel 8086:22b5 only. */
#include <stdint.h>
#include <stddef.h>
#define N 256u
#define MAX_DEV 4u
#define MAX_HID 2u
#define MAX_SCRATCH 64u
#define TRB(t) ((uint32_t)(t)<<10)
#define IOC (1u<<5)
#define PACKED __attribute__((packed))
#define PAGE __attribute__((aligned(4096)))
struct trb {uint32_t p0,p1,status,control;};
struct segment {uint64_t address;uint32_t size,reserved;} PACKED;
struct ring {struct trb *mem;uint32_t next,cycle;};
struct hid_pipe {
 struct trb intr_mem[N] PAGE;
 uint8_t report[4096] PAGE;
 struct ring intr;
 uint32_t ep,packet,protocol,interface,interval,pending;
 uint8_t previous[8];
};
struct device {
 struct trb ctrl_mem[N] PAGE;
 uint8_t input[4096] PAGE,output[4096] PAGE,buffer[4096] PAGE;
 struct ring ctrl;
 struct hid_pipe hid[MAX_HID];
 uint32_t slot,hid_count;
};
struct hid_choice {uint32_t ep,packet,protocol,interface,interval;};
static struct trb command_mem[N] PAGE,event_mem[N] PAGE;
static uint64_t dcbaa[256] PAGE;
static struct segment erst[1] PAGE;
static uint64_t scratch_ptrs[MAX_SCRATCH] PAGE;
static uint8_t scratch_pages[MAX_SCRATCH][4096] PAGE;
static struct device devices[MAX_DEV] PAGE;
static struct ring cmd;
static uint32_t evindex,evcycle,op,rt,db,csz,device_count,caps;
static volatile uint8_t *mmio;
static struct trb complete;
static void (*key_emit)(uint8_t);
static uint32_t (*clock_ticks)(void);
volatile uint32_t xhci_lab_stage,xhci_lab_error,xhci_lab_code,xhci_lab_pci_after_abort;
volatile int32_t xhci_lab_dx,xhci_lab_dy;
volatile uint32_t xhci_lab_buttons,xhci_lab_reports,xhci_lab_keyboard_reports;
static inline void out32(uint16_t p,uint32_t v){__asm__ volatile("outl %0,%1"::"a"(v),"Nd"(p));}
static inline void out16(uint16_t p,uint16_t v){__asm__ volatile("outw %0,%1"::"a"(v),"Nd"(p));}
static inline uint32_t in32(uint16_t p){uint32_t v;__asm__ volatile("inl %1,%0":"=a"(v):"Nd"(p));return v;}
static uint32_t pread(uint8_t bus,uint8_t dev,uint8_t fun,uint8_t off){out32(0xcf8,0x80000000u|((uint32_t)bus<<16)|((uint32_t)dev<<11)|((uint32_t)fun<<8)|(off&0xfcu));return in32(0xcfc);}
static uint32_t rd(uint32_t off){return *(volatile uint32_t *)(mmio+off);}
static void wr(uint32_t off,uint32_t v){*(volatile uint32_t *)(mmio+off)=v;}
static void wr64(uint32_t off,uint64_t v){wr(off,(uint32_t)v);wr(off+4,(uint32_t)(v>>32));}
static void zero(void *p,size_t n){uint8_t *b=p;while(n--)*b++=0;}
static void copy(void *d,const void *s,size_t n){uint8_t *a=d;const uint8_t *b=s;while(n--)*a++=*b++;}
static void barrier(void){__asm__ volatile("" ::: "memory");}
static int waitreg(uint32_t off,uint32_t mask,uint32_t wanted){
 uint32_t start=clock_ticks();
 for(uint32_t i=0;i<200000000u;i++){
  if((rd(off)&mask)==wanted)return 1;
  if((uint32_t)(clock_ticks()-start)>=200u)break;
  __asm__ volatile("pause");
 }
 xhci_lab_error=off;xhci_lab_code=rd(off);return 0;
}
static void delay_ticks(uint32_t count){uint32_t start=clock_ticks();for(uint32_t i=0;i<200000000u;i++){if((uint32_t)(clock_ticks()-start)>=count)return;__asm__ volatile("pause");}}
/* xHCI needs a physical pointer array and aligned pages for scratchpads. */
static int scratch_setup(uint32_t count){
 if(count>MAX_SCRATCH)return 0;
 zero(scratch_ptrs,sizeof scratch_ptrs);
 for(uint32_t i=0;i<count;i++)scratch_ptrs[i]=(uintptr_t)&scratch_pages[i][0];
 dcbaa[0]=count?(uintptr_t)scratch_ptrs:0;
 return 1;
}
static int supported_controller(uint32_t id,uint32_t cls){return (cls>>8)==0x0c0330u && (id==0x22b58086u || id==0x000d1b36u);}
static void ringinit(struct ring *r,struct trb *m){zero(m,4096);r->mem=m;r->next=0;r->cycle=1;}
static uint32_t enqueue(struct ring *r,uint64_t p,uint32_t s,uint32_t c){uint32_t i=r->next++;volatile struct trb *t=&r->mem[i];t->p0=(uint32_t)p;t->p1=(uint32_t)(p>>32);t->status=s;barrier();t->control=c|r->cycle;if(r->next==N-1){t=&r->mem[N-1];t->p0=(uint32_t)(uintptr_t)r->mem;t->p1=0;t->status=0;barrier();t->control=TRB(6)|2|r->cycle;r->next=0;r->cycle^=1;}return (uint32_t)(uintptr_t)&r->mem[i];}
static int event(struct trb *e){volatile struct trb *t=&event_mem[evindex];uint32_t c=t->control;if((c&1)!=evcycle)return 0;barrier();e->p0=t->p0;e->p1=t->p1;e->status=t->status;e->control=c;if(++evindex==N){evindex=0;evcycle^=1;}wr64(rt+0x38,(uint32_t)(uintptr_t)&event_mem[evindex]|8u);return 1;}
static int waitevent(uint32_t ptr){struct trb e;uint32_t start=clock_ticks();for(uint32_t i=0;i<200000000u;i++){
 if(event(&e)){if(((e.control>>10)&63)==32 || ((e.control>>10)&63)==33){if((e.p0&~15u)==ptr){complete=e;xhci_lab_code=e.status>>24;return (e.status>>24)==1;}}}
 if((uint32_t)(clock_ticks()-start)>=200u)break;
 __asm__ volatile("pause");
 }xhci_lab_error=0xe001;return 0;}
static int command(uint64_t p,uint32_t c){uint32_t a=enqueue(&cmd,p,0,c);barrier();wr(db,0);return waitevent(a);}
static int transfer(struct device *d,uint8_t request_type,uint8_t request,uint16_t value,uint16_t index,uint16_t length){
 uint64_t setup=(uint64_t)request_type|((uint64_t)request<<8)|((uint64_t)value<<16)|((uint64_t)index<<32)|((uint64_t)length<<48);uint8_t is_in=request_type&0x80;
 enqueue(&d->ctrl,setup,8,TRB(2)|(1u<<6)|((length?(is_in?3u:2u):0u)<<16));
 if(length)enqueue(&d->ctrl,(uintptr_t)d->buffer,length,TRB(3)|(is_in?(1u<<16):0));
 uint32_t a=enqueue(&d->ctrl,0,0,TRB(4)|IOC|((!length||!is_in)?(1u<<16):0));barrier();wr(db+d->slot*4,1);return waitevent(a);
}
static uint32_t *ctx(struct device *d,uint32_t i){return (uint32_t *)(void *)(d->input+csz*i);}
static void endpoint(uint32_t *c,struct ring *r,uint32_t type,uint32_t size,uint32_t interval){c[0]=interval<<16;c[1]=(3u<<1)|(type<<3)|(size<<16);c[2]=(uint32_t)(uintptr_t)r->mem|1u;c[3]=0;c[4]=size|(type==7?(size<<16):0);}
static void queue_pipe(struct device *d,struct hid_pipe *h){h->pending=enqueue(&h->intr,(uintptr_t)h->report,h->packet,TRB(1)|IOC|(1u<<2));barrier();wr(db+d->slot*4,h->ep);}
/* Convert USB keyboard usage to the LumoOS PS/2 Set-1 parser, E0 flagged in bit 8. */
static const uint16_t usage_to_set1[128]={
 [4]=0x1e,[5]=0x30,[6]=0x2e,[7]=0x20,[8]=0x12,[9]=0x21,[10]=0x22,[11]=0x23,
 [12]=0x17,[13]=0x24,[14]=0x25,[15]=0x26,[16]=0x32,[17]=0x31,[18]=0x18,[19]=0x19,
 [20]=0x10,[21]=0x13,[22]=0x1f,[23]=0x14,[24]=0x16,[25]=0x2f,[26]=0x11,[27]=0x2d,[28]=0x15,[29]=0x2c,
 [30]=0x02,[31]=0x03,[32]=0x04,[33]=0x05,[34]=0x06,[35]=0x07,[36]=0x08,[37]=0x09,[38]=0x0a,[39]=0x0b,
 [40]=0x1c,[41]=0x01,[42]=0x0e,[43]=0x0f,[44]=0x39,[45]=0x0c,[46]=0x0d,[47]=0x1a,[48]=0x1b,
 [49]=0x2b,[51]=0x27,[52]=0x28,[53]=0x29,[54]=0x33,[55]=0x34,[56]=0x35,[57]=0x3a,
 [58]=0x3b,[59]=0x3c,[60]=0x3d,[61]=0x3e,[62]=0x3f,[63]=0x40,[64]=0x41,[65]=0x42,[66]=0x43,[67]=0x44,
 [73]=0x152,[74]=0x147,[76]=0x153,[77]=0x14f,[79]=0x14d,[80]=0x14b,[81]=0x150,[82]=0x148
};
static const uint16_t mods[8]={0x1d,0x2a,0x38,0x15b,0x11d,0x36,0x138,0x15c};
static void emit_key(uint16_t code,uint8_t release){if(!key_emit||!code)return;if(code&0x100)key_emit(0xe0);key_emit((uint8_t)code|(release?0x80:0));}
static int contains(const uint8_t *r,uint8_t key){for(int i=2;i<8;i++)if(r[i]==key)return 1;return 0;}
static void keyboard_report(struct hid_pipe *d,const uint8_t *r){
 for(int i=2;i<8;i++)if(r[i]>0&&r[i]<4)return; /* ErrorRollOver: retain previous state. */
#ifndef XHCI_LAB_HOST_TEST
 uint32_t flags;
 __asm__ volatile("pushfl; popl %0; cli" : "=r"(flags) : : "memory", "cc");
#endif
 for(int i=2;i<8;i++){uint8_t k=d->previous[i];if(k&&k<128&&!contains(r,k))emit_key(usage_to_set1[k],1);}
 for(int i=0;i<8;i++)if((d->previous[0]&(1u<<i))&&!(r[0]&(1u<<i)))emit_key(mods[i],1);
 for(int i=0;i<8;i++)if(!(d->previous[0]&(1u<<i))&&(r[0]&(1u<<i)))emit_key(mods[i],0);
 for(int i=2;i<8;i++){uint8_t k=r[i];if(k&&k<128&&!contains(d->previous,k))emit_key(usage_to_set1[k],0);}
 copy(d->previous,r,8);xhci_lab_keyboard_reports++;
#ifndef XHCI_LAB_HOST_TEST
 __asm__ volatile("pushl %0; popfl" : : "r"(flags) : "memory", "cc");
#endif
}
/* A failed interrupt endpoint is not restarted blindly.  Release any keys or
 * mouse buttons held by that endpoint so input cannot remain stuck down. */
static int retire_pipe(struct hid_pipe *h){
 h->pending=0;
 if(h->protocol==2){xhci_lab_buttons=0;xhci_lab_dx=xhci_lab_dy=0;return 1;}
 if(h->protocol==1){const uint8_t released[8]={0};keyboard_report(h,released);return 2;}
 return 0;
}
/* Select at most one boot keyboard and one boot mouse, including composite
 * USB devices. Descriptor bytes are untrusted; reject malformed boundaries. */
static int choose_hid(const uint8_t *b,uint32_t total,uint32_t speed,struct hid_choice *out){
 if(!b||!out||total<9||total>4096||b[0]<9||b[1]!=2||b[0]>total||
    ((uint32_t)b[2]|((uint32_t)b[3]<<8))!=total||!b[5])return -1;
 uint32_t count=0,proto=0,inter=0,used_proto=0,used_ep=0;int match=0;
 for(uint32_t o=0;o<total;){
  if(total-o<2)return -1;
  uint32_t len=b[o],type=b[o+1];if(len<2||len>total-o)return -1;
  if(type==4){
   if(len<9)return -1;
   proto=b[o+7];inter=b[o+2];
   match=(b[o+3]==0&&b[o+5]==3&&b[o+6]==1&&(proto==1||proto==2));
  }else if(type==5){
   if(len<7)return -1;
   if(match&&(b[o+2]&0x80)&&(b[o+3]&3)==3&&!(used_proto&(1u<<proto))){
    uint32_t num=b[o+2]&15,packet=(b[o+4]|((uint32_t)b[o+5]<<8))&0x7ff,interval=b[o+6];
    if(!num||(b[o+2]&0x70)||packet<(proto==1?8u:3u)||packet>64||!interval||(speed>=3&&interval>16))return -1;
    uint32_t ep=num*2+1;if(used_ep&(1u<<ep))return -1;
    if(count>=MAX_HID)return -1;
    out[count++]=(struct hid_choice){ep,packet,proto,inter,interval};
    used_ep|=1u<<ep;used_proto|=1u<<proto;match=0;
   }
  }
  o+=len;
 }
 return (int)count;
}
/* PORTSC is mixed RW/RW1C/RW1S. Never replay reset/disable/change
 * bits read from hardware when requesting PP. PPC describes switchability,
 * not whether software must assert PP before using a port. */
static uint32_t power_port_value(uint32_t ps){
 return (ps&~(0xfe0000u|2u|(1u<<4)|(1u<<16)|(1u<<31)))|(1u<<9);
}
static void power_root_ports(uint32_t ports){
 for(uint32_t port=1;port<=ports;port++){
  uint32_t off=op+0x400+(port-1)*16,ps=rd(off);
  if(!(ps&(1u<<9)))wr(off,power_port_value(ps));
 }
}
/* Return 1 for configured device, 0 for unsupported device, -1 for error. */
static int enumerate_device(uint32_t port,uint32_t speed,uint32_t route,uint32_t tt_slot,uint32_t tt_port,uint32_t depth);
/* Experimental boot-time USB 2 hub walk; one hub tier, no hotplug. */
static int enumerate_hub(struct device *hub,uint32_t port,uint32_t speed,uint32_t conf,uint32_t depth){
 if(depth||speed>=4||device_count>=MAX_DEV)return 0;
 if(!transfer(hub,0,9,(uint16_t)conf,0,0))return -1;
 zero(hub->buffer,4096);
 if(!transfer(hub,0xa0,6,0x2900,0,9)||hub->buffer[0]<7||hub->buffer[1]!=0x29)return -1;
 uint32_t ports=hub->buffer[2],think=(hub->buffer[3]>>5)&3,power=hub->buffer[5];
 if(!ports||ports>15)return -1;
 zero(hub->input,sizeof hub->input);ctx(hub,0)[1]=1;copy(ctx(hub,1),hub->output,csz);
 ctx(hub,1)[0]|=1u<<26;ctx(hub,1)[1]=(ctx(hub,1)[1]&0x00ffffffu)|(ports<<24);
 ctx(hub,1)[2]=(ctx(hub,1)[2]&~(3u<<16))|(think<<16);
 if(!command((uintptr_t)hub->input,TRB(12)|(hub->slot<<24)))return -1;
 device_count++;
 for(uint32_t p=1;p<=ports;p++)if(!transfer(hub,0x23,3,8,(uint16_t)p,0))return -1;
 delay_ticks(10+(power+4)/5);
 for(uint32_t p=1;p<=ports&&device_count<MAX_DEV;p++){
  zero(hub->buffer,4096);if(!transfer(hub,0xa3,0,0,(uint16_t)p,4))return -1;
  uint32_t st=hub->buffer[0]|((uint32_t)hub->buffer[1]<<8);if(!(st&1))continue;
  if(!transfer(hub,0x23,3,4,(uint16_t)p,0))return -1;
  uint32_t done=0;
  for(uint32_t tries=0;tries<25;tries++){
   delay_ticks(1);zero(hub->buffer,4096);if(!transfer(hub,0xa3,0,0,(uint16_t)p,4))return -1;
   st=hub->buffer[0]|((uint32_t)hub->buffer[1]<<8);
   uint32_t change=hub->buffer[2]|((uint32_t)hub->buffer[3]<<8);
   if(!(st&1))break;
   if(change&(1u<<4)){done=1;break;}
  }
  if(!done||!(st&2))continue;
  if(!transfer(hub,0x23,1,20,(uint16_t)p,0))return -1;
  delay_ticks(1);
  uint32_t child_speed=(st&(1u<<9))?2u:(st&(1u<<10))?3u:1u;
  uint32_t child_tt=(speed==3&&child_speed<3)?hub->slot:0;
  if(enumerate_device(port,child_speed,p,child_tt,child_tt?p:0,depth+1)<0)return -1;
 }
 return 1;
}
static int enumerate_device(uint32_t port,uint32_t speed,uint32_t route,uint32_t tt_slot,uint32_t tt_port,uint32_t depth){
 if(!command(0,TRB(9)))return -1;
 uint32_t slot=complete.control>>24;if(!slot||slot>32)return -1;
 struct device *d=&devices[device_count];zero(d,sizeof *d);d->slot=slot;ringinit(&d->ctrl,d->ctrl_mem);dcbaa[slot]=(uintptr_t)d->output;
 ctx(d,0)[1]=3;ctx(d,1)[0]=route|(speed<<20)|(1u<<27);ctx(d,1)[1]=port<<16;ctx(d,1)[2]=tt_slot|(tt_port<<8);
 uint32_t ep0size=speed>=4?512:speed==3?64:8;endpoint(ctx(d,2),&d->ctrl,4,ep0size,0);
 if(!command((uintptr_t)d->input,TRB(11)|(slot<<24)))goto fail;
 zero(d->buffer,4096);
 if(!transfer(d,0x80,6,0x100,0,8)||d->buffer[0]<18||d->buffer[1]!=1)goto fail;
 if(speed==1 && d->buffer[7]!=ep0size){uint32_t n=d->buffer[7];if(n!=8&&n!=16&&n!=32&&n!=64)goto fail;zero(d->input,sizeof d->input);ctx(d,0)[1]=2;copy(ctx(d,2),d->output+csz,csz);ctx(d,2)[1]=(ctx(d,2)[1]&0xffff)|(n<<16);if(!command((uintptr_t)d->input,TRB(13)|(slot<<24)))goto fail;}
 zero(d->buffer,4096);if(!transfer(d,0x80,6,0x100,0,18)||d->buffer[0]<18||d->buffer[1]!=1)goto fail;
 uint32_t devclass=d->buffer[4];
 zero(d->buffer,4096);if(!transfer(d,0x80,6,0x200,0,9))goto fail;
 uint32_t total=d->buffer[2]|((uint32_t)d->buffer[3]<<8);
 if(total<9||total>4096)goto fail;
 zero(d->buffer,4096);if(!transfer(d,0x80,6,0x200,0,(uint16_t)total))goto fail;
 if(d->buffer[0]<9||d->buffer[1]!=2||!d->buffer[5])goto fail;
 if(devclass==9){
  int result=enumerate_hub(d,port,speed,d->buffer[5],depth);
  if(result<0)return -1;
  if(result>0)return 1;
  if(!command(0,TRB(10)|(slot<<24)))return -1;
  dcbaa[slot]=0;return 0;
 }
 struct hid_choice choices[MAX_HID];int count=choose_hid(d->buffer,total,speed,choices);
 if(count<0)goto fail;
 if(!count){if(!command(0,TRB(10)|(slot<<24)))return -1;dcbaa[slot]=0;return 0;}
 uint32_t conf=d->buffer[5];
 if(!transfer(d,0,9,(uint16_t)conf,0,0))goto fail;
 for(int i=0;i<count;i++){
  struct hid_choice *c=&choices[i];struct hid_pipe *h=&d->hid[i];
  h->ep=c->ep;h->packet=c->packet;h->protocol=c->protocol;h->interface=c->interface;h->interval=c->interval;
  ringinit(&h->intr,h->intr_mem);
  if(!transfer(d,0x21,11,0,(uint16_t)h->interface,0))goto fail;
 }
 zero(d->input,sizeof d->input);ctx(d,0)[1]=1u;copy(ctx(d,1),d->output,csz);
 uint32_t max_ep=1;
 for(int i=0;i<count;i++){
  struct hid_pipe *h=&d->hid[i];uint32_t interval=h->interval;
  if(speed>=3)interval--;else{uint32_t ticks=interval*8,exp=0;while(ticks>1){ticks>>=1;exp++;}interval=exp;}
  ctx(d,0)[1]|=1u<<h->ep;if(h->ep>max_ep)max_ep=h->ep;
  endpoint(ctx(d,h->ep+1),&h->intr,7,h->packet,interval);
 }
 ctx(d,1)[0]=(ctx(d,1)[0]&~(31u<<27))|(max_ep<<27);
 if(!command((uintptr_t)d->input,TRB(12)|(slot<<24)))goto fail;
 d->hid_count=(uint32_t)count;
 for(int i=0;i<count;i++)caps|=d->hid[i].protocol==1?2u:1u;
 device_count++;return 1;
fail:
 /* Stop this slot before its DMA buffers can ever be reused. If disable fails,
    stop enumerating rather than reusing memory under a running controller. */
 if(command(0,TRB(10)|(slot<<24))){dcbaa[slot]=0;return 0;}
 return -1;
}
static int enumerate_root(uint32_t port){
 uint32_t po=op+0x400+(port-1)*16,ps=rd(po);if(!(ps&1))return 0;
 if(!(ps&2)){wr(po,(ps&~(0xfe0000u|2u))|(1u<<4));if(!waitreg(po,1u<<4,0)||!waitreg(po,2,2))return -1;}
 return enumerate_device(port,(rd(po)>>10)&15,0,0,0,0);
}
static void abort_controller(uint32_t pci,uint16_t original_cmd){
 uint32_t saved_error=xhci_lab_error,saved_code=xhci_lab_code;
 wr(op,rd(op)&~1u);
 (void)waitreg(op+4,1,1);
 out32(0xcf8,pci|4);out16(0xcfc,original_cmd&~4u); /* disable bus mastering */
 out32(0xcf8,pci|4);xhci_lab_pci_after_abort=in32(0xcfc)&0xffffu;
 xhci_lab_error=saved_error;xhci_lab_code=saved_code;xhci_lab_stage=0;
}
int32_t xhci_lab_init(void (*send_key)(uint8_t), uint32_t (*ticks)(void)){
 uint32_t pci=0,addr=0;if(!ticks)return -1;clock_ticks=ticks;key_emit=send_key;xhci_lab_stage=1;xhci_lab_error=xhci_lab_code=0;xhci_lab_reports=xhci_lab_keyboard_reports=0;xhci_lab_dx=xhci_lab_dy=0;device_count=caps=0;
 /* Deliberately limited to the reported NB287 controller and QEMU. */
 for(uint32_t b=0;b<256&&!pci;b++)for(uint32_t d=0;d<32&&!pci;d++)for(uint32_t f=0;f<8;f++){
  uint32_t id=pread(b,d,f,0);if(id==0xffffffffu)continue;
  if(supported_controller(id,pread(b,d,f,8))){pci=0x80000000u|(b<<16)|(d<<11)|(f<<8);addr=pread(b,d,f,0x10);break;}
 }
 if(!pci||(addr&1)||((addr&6)!=0&&(addr&6)!=4))return -1;
 if((addr&6)==4){out32(0xcf8,pci|0x14);if(in32(0xcfc))return -1;}
 mmio=(volatile uint8_t *)(uintptr_t)(addr&~15u);if(!mmio)return -2;
 out32(0xcf8,pci|4);uint16_t pcicmd=(uint16_t)in32(0xcfc);out16(0xcfc,pcicmd|2u); /* MMIO first; do not newly enable DMA yet. */
 op=rd(0)&255;uint32_t hcs=rd(4),hcc=rd(0x10),ports=hcs>>24,maxslots=hcs&255;csz=(hcc&4)?64:32;db=rd(0x14)&~3u;rt=rd(0x18)&~31u;
 if(!ports||!maxslots||op<0x20||op+0x400+ports*16>0x10000||db+1024>0x10000||rt+0x40>0x10000){out32(0xcf8,pci|4);out16(0xcfc,pcicmd);return -3;}
 uint32_t scratch=((rd(8)>>27)&31)|(((rd(8)>>21)&31)<<5);
 if(scratch>MAX_SCRATCH || !(rd(op+8)&1)){out32(0xcf8,pci|4);out16(0xcfc,pcicmd);return -9;}
 xhci_lab_stage=2;
 uint32_t ext=(hcc>>16)*4;for(uint32_t k=0;ext&&k<256;k++){if(ext>0xfff8)return -4;uint32_t cap=rd(ext);if((cap&255)==1){wr(ext,cap|(1u<<24));if(!waitreg(ext,1u<<16,0))return -5;wr(ext+4,0);}uint32_t next=((cap>>8)&255)*4;ext=next?ext+next:0;}
 wr(op,rd(op)&~1u);if(!waitreg(op+4,1,1))return -6;wr(op,2);if(!waitreg(op,2,0)||!waitreg(op+4,1u<<11,0))return -7;if(!(rd(op+8)&1))return -8;
 zero(dcbaa,sizeof dcbaa);zero(erst,sizeof erst);zero(event_mem,sizeof event_mem);zero(devices,sizeof devices);ringinit(&cmd,command_mem);evindex=0;evcycle=1;
 if(!scratch_setup(scratch))return -9;
 out32(0xcf8,pci|4);out16(0xcfc,pcicmd|6u); /* enable DMA only for configured rings */
 erst[0].address=(uintptr_t)event_mem;erst[0].size=N;wr(op+0x38,maxslots>32?32:maxslots);wr64(op+0x30,(uintptr_t)dcbaa);wr64(op+0x18,(uintptr_t)command_mem|1u);wr(rt+0x28,1);wr64(rt+0x38,(uintptr_t)event_mem);wr64(rt+0x30,(uintptr_t)erst);wr(rt+0x20,0);wr(op,1);if(!waitreg(op+4,1,0)){abort_controller(pci,pcicmd);return -10;}
 xhci_lab_stage=3;
 power_root_ports(ports); /* Required independently of HCCPARAMS1.PPC. */
 delay_ticks(30); /* 300 ms for port power and device connection debounce. */
 for(uint32_t port=1;port<=ports&&device_count<MAX_DEV;port++){int r=enumerate_root(port);if(r<0){xhci_lab_error=0xe003;if(!device_count){abort_controller(pci,pcicmd);return -11;}break;}}
 /* A running host is valid with no HID attached. Do not halt it and cut off
    port activity solely because no suitable mouse/keyboard was discovered. */
 for(uint32_t i=0;i<device_count;i++)for(uint32_t j=0;j<devices[i].hid_count;j++)queue_pipe(&devices[i],&devices[i].hid[j]);
 xhci_lab_stage=5;return (int32_t)caps;
}
int32_t xhci_lab_poll(void){
 struct trb e;if(xhci_lab_stage!=5)return -1;
 while(event(&e))for(uint32_t i=0;i<device_count;i++){
  struct device *d=&devices[i];
  if(((e.control>>10)&63)!=32 || (e.control>>24)!=d->slot)continue;
  for(uint32_t j=0;j<d->hid_count;j++){
   struct hid_pipe *h=&d->hid[j];
   if(!h->pending || ((e.control>>16)&31)!=h->ep || (e.p0&~15u)!=h->pending)continue;
   uint32_t c=e.status>>24,res=e.status&0xffffff;
   if((c!=1&&c!=13)||res>h->packet){xhci_lab_error=0xe002;xhci_lab_code=c;return retire_pipe(h);}
   uint32_t n=h->packet-res;
   if(h->protocol==2&&n>=3){xhci_lab_buttons=h->report[0]&7;xhci_lab_dx=(int8_t)h->report[1];xhci_lab_dy=(int8_t)h->report[2];xhci_lab_reports++;queue_pipe(d,h);return 1;}
   if(h->protocol==1&&n>=8){keyboard_report(h,h->report);queue_pipe(d,h);return 2;}
   queue_pipe(d,h);
  }
 }
 return 0;
}
struct lab_api {uint32_t magic;int32_t (*init)(void (*send_key)(uint8_t), uint32_t (*ticks)(void));int32_t (*poll)(void);volatile int32_t *dx,*dy;volatile uint32_t *buttons;};
__attribute__((section(".labapi"),used)) const struct lab_api xhci_lab_api={0x314c4858u,xhci_lab_init,xhci_lab_poll,&xhci_lab_dx,&xhci_lab_dy,&xhci_lab_buttons};
