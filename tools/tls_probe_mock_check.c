#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../net/tls_probe.h"
#include "../net/tls_handshake.h"
#include "../net/tls_record.h"
#include "../net/tcp_stream.h"
#include "../drivers/timer.h"

static uint8_t queue[256];
static uint32_t qlen, qpos, writes, aborts, mode, ticks;
static uint8_t opened;

static void append(const uint8_t *p, uint32_t n) { assert(qlen+n<=sizeof(queue));memcpy(queue+qlen,p,n);qlen+=n; }
static void rec(uint8_t type, const uint8_t *p, uint8_t n) { uint8_t h[5]={type,3,3,0,n};append(h,5);append(p,n); }
uint32_t timer_get_ticks(void) { return ticks++; }

int32_t net_stream_open_ipv4(uint32_t address, uint16_t port)
{
    static const uint8_t first[]={2,0,0,0,11,0,0,0,12,0,0,0,14,0,0,0};
    static const uint8_t extra[]={2,0,0,0,11,0,0,0,12,0,0,0,14,0,0,0,0};
    static const uint8_t alert[]={2,40};
    static const uint8_t ccs[]={1};
    if (!address || !port || opened) return NET_INVALID;
    qlen=qpos=writes=0;opened=1;
    if(mode==1)rec(21,alert,sizeof(alert));
    else if(mode==2)rec(20,ccs,sizeof(ccs));
    else if(mode==3)rec(22,extra,sizeof(extra));
    else if(mode==8)rec(24,first,sizeof(first));
    else if(mode==11)rec(23,first,sizeof(first));
    else if(mode==5)append((const uint8_t *)"\x16\x03\x03\x00",4);
    else rec(22,first,sizeof(first));
    return 0;
}

int32_t net_stream_open_ipv4_owned(uint32_t address, uint16_t port) { return net_stream_open_ipv4(address, port); }

int32_t net_stream_write(const uint8_t *p, uint32_t n)
{
    static const uint8_t goodccs[]={1},badccs[]={0};
    static const uint8_t server_finished[]={20,0,0,12,0,0,0,0,0,0,0,0,0,0,0,0};
    static const uint8_t server_extra[]={20,0,0,12,0,0,0,0,0,0,0,0,0,0,0,0,99};
    if(!opened||!p||!n)return NET_INVALID;
    writes++;
    if(writes==4) {
        rec(20,mode==9?badccs:goodccs,1);
        rec(mode==7?21:(mode==12?23:22),mode==6?server_extra:server_finished,mode==6?sizeof(server_extra):sizeof(server_finished));
    }
    if (writes==5 && mode>=13) {
        static const uint8_t app[]={ 'h','e','l','l','o' }, close[]={1,0}, fatal[]={2,40};
        assert(p[0]==23);
        if(mode==15) rec(22,app,sizeof(app));
        else if(mode==16) rec(21,fatal,sizeof(fatal));
        else {
            rec(23,app,sizeof(app));
            if(mode!=14) rec(21,close,sizeof(close));
            if(mode==17) rec(23,app,sizeof(app));
        }
    }
    return 0;
}

int32_t net_stream_read(uint8_t *out, uint32_t cap, uint32_t timeout)
{
    uint32_t n;
    if(!opened||!out||!cap||!timeout)return NET_INVALID;
    if(qpos==qlen)return NET_TCP_CLOSED;
    n=mode>=13?cap:1U+(qpos%7U);if(n>cap)n=cap;if(n>qlen-qpos)n=qlen-qpos;
    memcpy(out,queue+qpos,n);qpos+=n;return (int32_t)n;
}

void net_stream_abort(void) { if(opened){opened=0;aborts++;} }
void tls12_handshake_clear(struct Tls12Handshake *ctx) { if(ctx)crypto_wipe(ctx,sizeof(*ctx)); }
int32_t tls12_handshake_start(struct Tls12Handshake *ctx,const char *host,uint8_t *out,uint32_t cap,uint32_t *length)
{
    if(!ctx||!host||!out||cap<4||!length)return -1;
    tls12_handshake_clear(ctx);ctx->state=1;out[0]=1;out[1]=out[2]=out[3]=0;*length=4;return 0;
}
int32_t tls12_handshake_server_message(struct Tls12Handshake *ctx,const uint8_t *p,uint32_t n,int32_t *detail)
{
    if(detail)*detail=0;
    if(!ctx||!p||n<4)return -1;
    if(ctx->state==1&&p[0]==2)ctx->state=2;
    else if(ctx->state==2&&p[0]==11){if(mode==10){if(detail)*detail=56;return -3;}ctx->state=3;}
    else if(ctx->state==3&&p[0]==12)ctx->state=4;
    else if(ctx->state==4&&p[0]==14)ctx->state=TLS_HS_STATE_CLIENT_FLIGHT;
    else if(ctx->state==8&&p[0]==20)ctx->state=TLS_HS_STATE_READY;
    else return -6;
    return 0;
}
int32_t tls12_handshake_client_flight(struct Tls12Handshake *ctx,uint8_t cke[37],uint8_t finished[16])
{
    if(ctx->state!=TLS_HS_STATE_CLIENT_FLIGHT)return -6;
    memset(cke,1,37);memset(finished,2,16);ctx->state=TLS_HS_STATE_WAIT_CCS;return 0;
}
int32_t tls12_handshake_server_ccs(struct Tls12Handshake *ctx,const uint8_t *data,uint32_t n)
{
    if(ctx->state!=TLS_HS_STATE_WAIT_CCS||n!=1||data[0]!=1)return -6;
    ctx->state=8;return 0;
}
void tls12_record_clear(struct Tls12Record *ctx) { if(ctx)crypto_wipe(ctx,sizeof(*ctx)); }
int32_t tls12_record_init(struct Tls12Record *ctx,struct Tls12Handshake *hs)
{
    if(hs->state!=TLS_HS_STATE_WAIT_CCS)return -2;
    tls12_record_clear(ctx);ctx->state=1;return 0;
}
int32_t tls12_record_seal(struct Tls12Record *ctx,uint8_t type,const uint8_t *in,uint32_t n,uint8_t *out,uint32_t cap,uint32_t *length)
{
    if(ctx->state!=1||cap<n+5)return -1;
    out[0]=type;out[1]=3;out[2]=3;out[3]=0;out[4]=(uint8_t)n;memcpy(out+5,in,n);*length=n+5;return 0;
}
int32_t tls12_record_open(struct Tls12Record *ctx,const uint8_t *wire,uint32_t n,uint8_t *type,uint8_t *out,uint32_t cap,uint32_t *length)
{
    if(mode==4 || (mode==19 && wire[0]==23))return -4;
    if(ctx->state!=1||n<5||n-5>cap)return -1;
    *type=wire[0];*length=n-5;memcpy(out,wire+5,n-5);return 0;
}

static uint8_t collected[32];
static uint32_t collected_length;
static int32_t sink(const uint8_t *data, uint32_t length, void *context)
{
    assert(context == collected);
    if(mode==18)return -1;
    assert(collected_length + length <= sizeof(collected));
    memcpy(collected + collected_length, data, length); collected_length += length;
    return 0;
}

int main(void)
{
    static const int32_t expected[]={0,-24,-26,-26,-23,-20,-26,-24,-21,-22,-22,-26,-26};
    static const int32_t details[]={0,0,-5,-3,-4,-13,-4,0,-1,-6,56,-5,-8};
    for(mode=0;mode<=12;mode++) {
        int32_t detail=999,result;uint32_t before=aborts;ticks=0;
        result=tls12_probe_ipv4(0x0a000202,443,"test.invalid",&detail);
        assert(result==expected[mode] && detail==details[mode]);
        assert(!opened && aborts==before+1);
    }
    puts("PASS mock coordinator: fragmented/coalesced messages and 12 fail-closed cases, including early application data");
    static const int32_t result2[]={0,-20,-26,-24,-26,-26,-23};
    static const int32_t detail2[]={0,-13,-11,40,-13,-12,-4};
    for(mode=13;mode<=19;mode++) {
        int32_t detail=999,result;uint32_t before=aborts;ticks=0;collected_length=0;
        result=tls12_exchange_ipv4_owned(0x0a000202,443,"test.invalid",
            (const uint8_t *)"GET",3,sink,collected,&detail);
        assert(result==result2[mode-13] && detail==detail2[mode-13]);
        assert(!opened && aborts==before+1);
        if(mode==13) assert(collected_length==5 && !memcmp(collected,"hello",5) && writes==6);
    }
    puts("PASS exchange lifecycle, mandatory close, fatal alert, bad tag, sink failure, trailing records");
    return 0;
}
