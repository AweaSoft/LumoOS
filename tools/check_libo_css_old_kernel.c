#include <assert.h>
#include <stdio.h>
#include <string.h>
#define LIBO_TEST_REQUIRE_WORKSPACE 1
#include "../apps/libo.c"
static char message[256];
static void write_message(const char *s){strncpy(message,s,sizeof(message)-1);}
static int32_t old_get(const char *u,struct NetHttpResult *r,uint8_t *b,uint32_t c){(void)u;(void)r;(void)b;(void)c;return NET_LOCATION_API;}
static int32_t old_location(const char *u,struct NetHttpResult *r,uint8_t *b,uint32_t c,char *loc,uint32_t cap){(void)u;(void)r;(void)b;(void)c;(void)loc;(void)cap;return NET_INVALID;}
int main(void){struct LxeApi f={0};f.write=write_message;f.http_get=old_get;f.http_get_location=old_location;app_main(&f,0);assert(strstr(message,"matching LumoOS kernel"));puts("PASS new Libo safely reports unsupported old kernel without accessing new API");}
