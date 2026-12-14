#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include "net/x509_verify.h"
static unsigned rng=0x8bd314ac;
static unsigned next_random(void) {rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;return rng;}
int main(void) {
 struct X509Certificate chain[4];
 struct RtcUtc now={2026,12,12,12,0,0};
 struct X509PublicKey key;int32_t detail;uint8_t *original[4];
 for(int i=0;i<4;i++){char path[128];snprintf(path,sizeof path,"tools/fixtures/x509/isrg-chain-%d.der",i);FILE*f=fopen(path,"rb");if(!f)return 2;fseek(f,0,SEEK_END);int n=ftell(f);rewind(f);uint8_t*b=malloc(n);original[i]=malloc(n);if(!b||!original[i]||fread(b,1,n,f)!=(size_t)n)return 3;memcpy(original[i],b,n);fclose(f);chain[i].der=b;chain[i].length=n;}
 if(x509_verify_server("letsencrypt.org",chain,4,&now,1,&key,&detail))return 4;
 for(int j=0;j<800;j++){int i=next_random()%4;uint8_t*p=(uint8_t*)chain[i].der;unsigned at=next_random()%chain[i].length;p[at]^=(uint8_t)(1u<<(next_random()%8));x509_verify_server("letsencrypt.org",chain,4,&now,1,&key,&detail);p[at]=original[i][at];}
 for(int i=0;i<4;i++){free((void*)chain[i].der);free(original[i]);}puts("PASS ASan/UBSan: 800 deterministic single-byte chain mutations");return 0;
}
