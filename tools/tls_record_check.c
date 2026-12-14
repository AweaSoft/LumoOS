#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../net/tls_record.h"

static uint8_t plain[TLS_RECORD_PLAINTEXT_MAX];
static uint8_t recovered[TLS_RECORD_PLAINTEXT_MAX];
static uint8_t wire[TLS_RECORD_WIRE_MAX];
static uint8_t first[TLS_RECORD_WIRE_MAX];

void tls12_handshake_clear(struct Tls12Handshake *ctx)
{
    if (ctx) crypto_wipe(ctx, sizeof(*ctx));
}

static void setup(struct Tls12Record *a, struct Tls12Record *b, struct Tls12Handshake *ha, struct Tls12Handshake *hb)
{
    memset(ha, 0, sizeof(*ha)); memset(hb, 0, sizeof(*hb));
    ha->state = hb->state = TLS_HS_STATE_WAIT_CCS;
    for (uint32_t i = 0; i < 16; i++) {
        ha->client_key[i] = hb->server_key[i] = (uint8_t)i;
        ha->server_key[i] = hb->client_key[i] = (uint8_t)(i + 16);
    }
    for (uint32_t i = 0; i < 4; i++) {
        ha->client_iv[i] = hb->server_iv[i] = (uint8_t)(i + 32);
        ha->server_iv[i] = hb->client_iv[i] = (uint8_t)(i + 48);
    }
    assert(tls12_record_init(a, ha) == 0);
    assert(tls12_record_init(b, hb) == 0);
    for (uint32_t i = 0; i < 16; i++) assert(!ha->client_key[i] && !ha->server_key[i]);
    assert(ha->records_started == 1 && hb->records_started == 1);
}

static void valid_open(struct Tls12Record *receiver, const uint8_t *input, uint32_t input_len, uint32_t expected_len, uint8_t expected_type)
{
    uint8_t type = 0;
    uint32_t length = 999;
    memset(recovered, 0xa5, sizeof(recovered));
    assert(tls12_record_open(receiver, input, input_len, &type, recovered, sizeof(recovered), &length) == 0);
    assert(type == expected_type && length == expected_len && !memcmp(recovered, plain, length));
}

int main(void)
{
    struct Tls12Handshake ha, hb;
    struct Tls12Record a, b;
    uint32_t n, len;
    uint8_t type;
    static const uint32_t sizes[] = {0,1,15,16,17,255,1024,16384};
    for (uint32_t i = 0; i < sizeof(plain); i++) plain[i] = (uint8_t)(i * 17U);
    setup(&a,&b,&ha,&hb);
    for (uint32_t i = 0; i < sizeof(sizes)/sizeof(sizes[0]); i++) {
        len=sizes[i];n=0;
        assert(tls12_record_seal(&a, 22, plain, len, wire, sizeof(wire), &n) == 0);
        assert(n == len + 29 && wire[0] == 22 && wire[1] == 3 && wire[2] == 3);
        assert(wire[5] == 0 && wire[6] == 0 && wire[7] == 0 && wire[8] == 0 && wire[9] == 0 && wire[10] == 0 && wire[11] == 0 && wire[12] == i);
        valid_open(&b, wire, n, len, 22);
    }
    assert(a.write_sequence == 8 && b.read_sequence == 8);
    assert(tls12_record_seal(&b,21,plain,2,wire,sizeof(wire),&n)==0);
    valid_open(&a,wire,n,2,21);
    puts("PASS bidirectional records, 8 independent sequence numbers, sizes 0..16384");
    setup(&a,&b,&ha,&hb);
    for (uint32_t i=0;i<sizeof(sizes)/sizeof(sizes[0]);i++) {
        len=sizes[i];
        assert(tls12_record_seal(&a,23,plain,len,wire,sizeof(wire),&n)==0);
        assert(wire[0]==23 && n==len+29);
        valid_open(&b,wire,n,len,23);
    }
    assert(a.write_sequence==8 && b.read_sequence==8);
    setup(&a,&b,&ha,&hb);
    assert(tls12_record_seal(&a,23,plain,31,wire,sizeof(wire),&n)==0);
    wire[n-1]^=1; len=999; type=99;
    memset(recovered,0xa5,sizeof(recovered));
    assert(tls12_record_open(&b,wire,n,&type,recovered,sizeof(recovered),&len)==TLS_RECORD_AUTH);
    assert(!len && !type && b.state==255);
    for(uint32_t i=0;i<sizeof(recovered);i++) assert(!recovered[i]);
    setup(&a,&b,&ha,&hb);
    assert(tls12_record_seal(&a,23,plain,31,wire,sizeof(wire),&n)==0);
    wire[0]=22; len=999; type=99;
    assert(tls12_record_open(&b,wire,n,&type,recovered,sizeof(recovered),&len)==TLS_RECORD_AUTH);
    assert(!len && !type && b.state==255);
    puts("PASS application records 0..16384, tampered tag and authenticated content type");
    setup(&a,&b,&ha,&hb);
    assert(tls12_record_seal(&a,22,plain,31,wire,sizeof(wire),&n)==0);
    memcpy(first,wire,n);valid_open(&b,wire,n,31,22);
    memset(recovered,0xa5,sizeof(recovered));len=999;type=99;
    assert(tls12_record_open(&b,first,n,&type,recovered,sizeof(recovered),&len)==TLS_RECORD_AUTH);
    assert(len==0 && type==0 && b.state==255);
    for(uint32_t i=0;i<sizeof(recovered);i++) assert(recovered[i]==0);
    assert(tls12_record_open(&b,first,n,&type,recovered,sizeof(recovered),&len)==TLS_RECORD_STATE);
    puts("PASS replay rejected, failure terminal, output wiped");
    for (uint32_t test=0; test<5; test++) {
        setup(&a,&b,&ha,&hb);
        assert(tls12_record_seal(&a,22,plain,31,wire,sizeof(wire),&n)==0);
        if(test==0)wire[n-1]^=1;
        if(test==1)wire[13]^=1;
        if(test==2)wire[5]^=1;
        if(test==3)wire[0]=21;
        if(test==4)wire[3]^=1;
        memset(recovered,0xa5,sizeof(recovered));len=999;type=99;
        int32_t result=tls12_record_open(&b,wire,n,&type,recovered,sizeof(recovered),&len);
        assert(result==(test==4 ? TLS_RECORD_INVALID : TLS_RECORD_AUTH));
        assert(!len && !type && b.state==255);
        for(uint32_t i=0;i<sizeof(recovered);i++) assert(!recovered[i]);
    }
    puts("PASS tampering: tag, ciphertext, nonce, record type, length");
    setup(&a,&b,&ha,&hb);
    assert(tls12_record_seal(&a,24,plain,5,wire,sizeof(wire),&n)==TLS_RECORD_INVALID && a.state==255);
    setup(&a,&b,&ha,&hb);
    assert(tls12_record_seal(&a,22,plain,16385,wire,sizeof(wire),&n)==TLS_RECORD_INVALID && a.state==255);
    setup(&a,&b,&ha,&hb);
    assert(tls12_record_init(&a,&ha)==TLS_RECORD_STATE && a.state==255 && ha.state==255);
    puts("PASS unsupported record type, length limits, key reinitialization");
    setup(&a,&b,&ha,&hb);
    a.write_sequence=TLS_RECORD_MAX_RECORDS-1; b.read_sequence=TLS_RECORD_MAX_RECORDS-1;
    assert(tls12_record_seal(&a,22,plain,3,wire,sizeof(wire),&n)==0);
    valid_open(&b,wire,n,3,22);
    assert(tls12_record_seal(&a,22,plain,3,wire,sizeof(wire),&n)==TLS_RECORD_LIMIT && a.state==255);
    len=999;type=99;
    assert(tls12_record_open(&b,wire,32,&type,recovered,sizeof(recovered),&len)==TLS_RECORD_LIMIT && b.state==255);
    puts("PASS per-direction record count limit before sequence reuse");
    tls12_record_clear(&a);tls12_record_clear(&b);tls12_handshake_clear(&ha);tls12_handshake_clear(&hb);
    return 0;
}
