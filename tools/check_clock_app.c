#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../apps/clock.c"
int main(void)
{
 uint32_t n;char t[9];
 memcpy(fields[0],"2359",5);lengths[0]=4;assert(field_seconds(0,&n)==0 && n==86340);
 memcpy(fields[0],"2460",5);assert(field_seconds(0,&n)<0);
 memcpy(fields[1],"0159",5);lengths[1]=4;assert(field_seconds(1,&n)==0 && n==119);
 memcpy(fields[1],"0000",5);assert(field_seconds(1,&n)<0);
 memcpy(fields[1],"0060",5);assert(field_seconds(1,&n)<0);
 format_time(86399,t);assert(!strcmp(t,"23:59:59"));
 focus=0;lengths[0]=0;fields[0][0]=0;edit_key('1');edit_key('2');edit_key(8);assert(!strcmp(fields[0],"1"));
 puts("PASS clock input validation and formatting");
}
