#include <stdint.h>
#include "../drivers/netrtl.h"
#define RING 8192U
#define RX_BYTES (RING+16U+2048U)
#define TX_BYTES 1536U
#define IO_STATUS 0x37U
#define IO_RCR 0x44U
#define IO_RX 0x30U
#define IO_CAPR 0x38U
#define IO_IMR 0x3cU
#define IO_ISR 0x3eU
static volatile uint8_t rx[RX_BYTES] __attribute__((aligned(256)));
static uint8_t tx[4][TX_BYTES] __attribute__((aligned(16)));
static uint16_t io,rxpos; static uint8_t macaddr[6],ready,tx_active,tx_next,tx_last,tx_used[4];
static uint32_t received,dropped;
static uint8_t in8(uint16_t p){uint8_t v;__asm__ volatile("inb %1,%0":"=a"(v):"Nd"(p));return v;}
static uint16_t in16(uint16_t p){uint16_t v;__asm__ volatile("inw %1,%0":"=a"(v):"Nd"(p));return v;}
static uint32_t in32(uint16_t p){uint32_t v;__asm__ volatile("inl %1,%0":"=a"(v):"Nd"(p));return v;}
static void out8(uint16_t p,uint8_t v){__asm__ volatile("outb %0,%1"::"a"(v),"Nd"(p));}
static void out16(uint16_t p,uint16_t v){__asm__ volatile("outw %0,%1"::"a"(v),"Nd"(p));}
static void out32(uint16_t p,uint32_t v){__asm__ volatile("outl %0,%1"::"a"(v),"Nd"(p));}
static uint32_t cfg(uint32_t addr){out32(0xcf8,addr);return in32(0xcfc);}
static int32_t init(void)
{
    uint32_t addr=0,bar=0,command=0;uint8_t found=0,any=0,all=255;
    ready=0;tx_active=0;tx_next=tx_last=0;rxpos=0;received=dropped=0; for(uint32_t i=0;i<4;i++)tx_used[i]=0;
    for(uint32_t bus=0;bus<256 && !found;bus++) for(uint32_t slot=0;slot<32 && !found;slot++) {
        uint32_t base=0x80000000U|(bus<<16)|(slot<<11),id=cfg(base);
        if((id&65535U)==65535U)continue;
        uint32_t funcs=(cfg(base|12U)&0x00800000U)?8U:1U;
        for(uint32_t fn=0;fn<funcs;fn++) {
            uint32_t x=base|(fn<<8);id=cfg(x);
            if(id==0x813910ecU){addr=x;found=1;break;}
        }
    }
    if(!found)return -1;
    bar=cfg(addr|0x10U);
    if(!(bar&1U)||(bar&0xffff0000U)||(bar&0xfffcU)<0x100U||(bar&0xfffcU)>0xff80U)return -1;
    io=(uint16_t)(bar&0xfffcU);
    command=cfg(addr|4U)&0xffffU;
    out32(0xcf8,addr|4U);out16(0xcfc,(uint16_t)((command|5U)|0x400U));
    if((cfg(addr|4U)&5U)!=5U)return -1;
    out8(io+0x52U,0);out8(io+IO_STATUS,0x10);
    for(uint32_t n=0;n<1000000U;n++){if(!(in8(io+IO_STATUS)&0x10))break;if(n==999999U)return -1;}
    for(uint32_t i=0;i<6;i++){macaddr[i]=in8(io+i);any|=macaddr[i];all&=macaddr[i];}
    if(!any||all==255||(macaddr[0]&1U))return -1;
    for(uint32_t i=0;i<RX_BYTES;i++)rx[i]=0;
    out16(io+IO_IMR,0);out16(io+IO_ISR,0xffffU);
    out32(io+IO_RX,(uint32_t)(uintptr_t)rx);
    out8(io+IO_STATUS,0x0c);  /* Receiver and transmitter enabled. */
    out32(io+IO_RCR,0x0000008aU); /* APM + broadcast, 8 KiB wrap. */
    out32(io+0x40U,0x03000700U); /* interframe gap + DMA burst */
    ready=1;return 0;
}
static void mac(uint8_t *d){for(uint32_t i=0;i<6;i++)d[i]=macaddr[i];}
static int32_t complete(void){return ready && tx_active && (in32(io+0x10U+tx_last*4U)&(1U<<13))!=0;}
static int32_t send(uint8_t *data,uint16_t n)
{
    if(!ready)return -6;
    if(!data||n<14||n>1514)return -7;
    uint8_t slot=tx_next;
    if(tx_used[slot] && !(in32(io+0x10U+slot*4U)&(1U<<13)))return -8;
    for(uint32_t i=0;i<n;i++)tx[slot][i]=data[i];
    __asm__ volatile("":::"memory");out32(io+0x20U+slot*4U,(uint32_t)(uintptr_t)tx[slot]);out32(io+0x10U+slot*4U,n);
    tx_used[slot]=1;tx_last=slot;tx_next=(slot+1U)%4U;tx_active=1;return 0;
}
static int32_t receive(uint8_t *data,uint16_t capacity)
{
    uint16_t st,n;uint32_t frame;
    if(!ready)return -6;
    if(!data)return -7;
    if(in8(io+IO_STATUS)&1U)return 0;
    __asm__ volatile("":::"memory");
    st=(uint16_t)rx[rxpos]|((uint16_t)rx[(rxpos+1U)%RING]<<8);
    n=(uint16_t)rx[(rxpos+2U)%RING]|((uint16_t)rx[(rxpos+3U)%RING]<<8);
    if(!(st&1U)||n<18U||n>1522U){dropped++;out8(io+IO_STATUS,0x04);rxpos=0;out32(io+IO_RX,(uint32_t)(uintptr_t)rx);out8(io+IO_STATUS,0x0c);return 0;}
    frame=n-4U;if(frame>capacity)return -9;
    for(uint32_t i=0;i<frame;i++)data[i]=rx[(rxpos+4U+i)%RING];
    rxpos=(uint16_t)((rxpos+4U+n+3U)&~3U);rxpos%=RING;
    out16(io+IO_CAPR,(uint16_t)(rxpos-16U));out16(io+IO_ISR,0xffffU);received++;
    return (int32_t)frame;
}
static uint8_t link(void){return ready && !(in8(io+0x6cU)&4U);}
static uint32_t count(void){return received;}
static uint32_t drops(void){return dropped;}
static const struct RtlApi api={init,mac,send,complete,receive,link,count,drops};
__attribute__((section(".magic"),used)) static const uint8_t magic[16]={'L','U','M','O','R','T','L','1',0,0,0,0,0,0,0,0};
__attribute__((section(".entry"))) const struct RtlApi *netrtl_entry(void){return &api;}
