#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../net/tls_frame.h"

static uint8_t buffer[TLS_FRAME_HANDSHAKE_MAX];
static uint8_t input[TLS_FRAME_HANDSHAKE_MAX];

int main(void)
{
    struct Tls12Frame f;
    uint32_t used, total;
    uint8_t messages[] = {2,0,0,3,10,11,12,14,0,0,0};
    uint8_t records[] = {22,3,3,0,2,0xaa,0xbb,20,3,3,0,1,1};
    assert(tls12_frame_init(&f,TLS_FRAME_HANDSHAKE,buffer,sizeof(buffer))==0);
    total=0;
    while(total<7) {
        int32_t result=tls12_frame_feed(&f,messages+total,1,&used);
        assert(used==1);total+=used;
        assert(result==(total==7?TLS_FRAME_COMPLETE:TLS_FRAME_MORE));
    }
    assert(f.have==7 && !memcmp(buffer,messages,7));
    assert(tls12_frame_release(&f)==0);
    assert(tls12_frame_feed(&f,messages+7,4,&used)==TLS_FRAME_COMPLETE && used==4);
    assert(f.have==4 && !memcmp(buffer,messages+7,4));
    assert(tls12_frame_release(&f)==0);
    assert(tls12_frame_feed(&f,messages,sizeof(messages),&used)==TLS_FRAME_COMPLETE && used==7);
    assert(tls12_frame_release(&f)==0);
    assert(tls12_frame_feed(&f,messages+used,sizeof(messages)-used,&total)==TLS_FRAME_COMPLETE && total==4);
    assert(tls12_frame_release(&f)==0);
    puts("PASS handshake fragmentation, empty body, multiple coalesced messages");
    assert(tls12_frame_init(&f,TLS_FRAME_RECORD,buffer,sizeof(buffer))==0);
    assert(tls12_frame_feed(&f,records,sizeof(records),&used)==TLS_FRAME_COMPLETE && used==7);
    assert(!memcmp(buffer,records,7));assert(tls12_frame_release(&f)==0);
    assert(tls12_frame_feed(&f,records+used,sizeof(records)-used,&total)==TLS_FRAME_COMPLETE && total==6);
    assert(!memcmp(buffer,records+7,6));assert(tls12_frame_release(&f)==0);
    puts("PASS coalesced record boundaries and consumed byte count");
    memcpy(input,records,7); input[0]=23;
    assert(tls12_frame_feed(&f,input,2,&used)==TLS_FRAME_MORE && used==2);
    assert(tls12_frame_feed(&f,input+2,5,&used)==TLS_FRAME_COMPLETE && used==5);
    assert(f.have==7 && !memcmp(buffer,input,7));
    assert(tls12_frame_release(&f)==0);
    puts("PASS fragmented application record framing");
    assert(tls12_frame_init(&f,TLS_FRAME_RECORD,buffer,sizeof(buffer))==0);
    memcpy(input,records,7);input[1]=4;
    assert(tls12_frame_feed(&f,input,7,&used)==TLS_FRAME_INVALID && f.state==255 && used==0);
    assert(tls12_frame_feed(&f,records,7,&used)==TLS_FRAME_STATE);
    assert(tls12_frame_init(&f,TLS_FRAME_RECORD,buffer,sizeof(buffer))==0);
    memcpy(input,records,7);input[0]=24;
    assert(tls12_frame_feed(&f,input,7,&used)==TLS_FRAME_INVALID);
    assert(tls12_frame_init(&f,TLS_FRAME_RECORD,buffer,sizeof(buffer))==0);
    memcpy(input,records,7);input[3]=0xff;input[4]=0xff;
    assert(tls12_frame_feed(&f,input,7,&used)==TLS_FRAME_TOO_LARGE);
    assert(tls12_frame_init(&f,TLS_FRAME_HANDSHAKE,buffer,sizeof(buffer))==0);
    input[0]=11;input[1]=1;input[2]=0xff;input[3]=0xff;
    assert(tls12_frame_feed(&f,input,4,&used)==TLS_FRAME_TOO_LARGE);
    assert(tls12_frame_init(&f,TLS_FRAME_HANDSHAKE,buffer,7)==0);
    input[0]=11;input[1]=0;input[2]=0;input[3]=4;
    assert(tls12_frame_feed(&f,input,4,&used)==TLS_FRAME_TOO_LARGE);
    assert(tls12_frame_init(&f,TLS_FRAME_HANDSHAKE,buffer,7)==0);
    assert(tls12_frame_feed(&f,0,1,&used)==TLS_FRAME_INVALID);
    assert(tls12_frame_init(&f,TLS_FRAME_HANDSHAKE,buffer,7)==0);
    assert(tls12_frame_release(&f)==TLS_FRAME_STATE);
    puts("PASS malformed version/type/length, capacity, misuse and terminal failure");
    assert(tls12_frame_init(&f,TLS_FRAME_HANDSHAKE,buffer,sizeof(buffer))==0);
    input[0]=11;input[1]=1;input[2]=0;input[3]=27;
    total=4+65563;
    memset(input+4,0x4b,total-4);
    assert(tls12_frame_feed(&f,input,total,&used)==TLS_FRAME_COMPLETE && used==total);
    assert(f.have==TLS_FRAME_HANDSHAKE_MAX);
    assert(tls12_frame_release(&f)==0);
    for(uint32_t i=0;i<total;i++)assert(buffer[i]==0);
    tls12_frame_clear(&f);
    puts("PASS maximum handshake length and release wipes buffered bytes");
    return 0;
}
