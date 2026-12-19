#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#define LUMO_POWER_HOST_TEST
#include "../drivers/power.c"
int main(void){
 uint8_t a,b;
 uint8_t good[]={8,'_','S','5','_',0x12,6,2,0x0a,5,0x0a,5};
 assert(parse_s5(good,sizeof(good),&a,&b)&&a==5&&b==5);
 for(size_t n=0;n<sizeof(good);n++)assert(!parse_s5(good,n,&a,&b));
 uint8_t bad[sizeof(good)];for(size_t i=0;i<sizeof(good);i++)bad[i]=good[i];bad[9]=9;assert(!parse_s5(bad,sizeof(bad),&a,&b));
 uint8_t duplicate[sizeof(good)*2];for(size_t i=0;i<sizeof(duplicate);i++)duplicate[i]=good[i%sizeof(good)];assert(!parse_s5(duplicate,sizeof(duplicate),&a,&b));
 uint8_t fuzz[128];unsigned x=1;
 for(int j=0;j<200000;j++){for(unsigned i=0;i<sizeof(fuzz);i++){x=x*1664525u+1013904223u;fuzz[i]=x>>24;}parse_s5(fuzz,x%129,&a,&b);}
 puts("PASS AML _S5_ bounded parser, malformed inputs and fuzz");return 0;
}
