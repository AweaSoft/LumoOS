#include <assert.h>
#include <stdio.h>
#include "../apps/app_window.h"
static uint32_t w=1280,h=720;static int cap=1;
static int32_t probe(const char *a,struct NetHttpResult *b,uint8_t *c,uint32_t d){(void)a;(void)b;(void)c;(void)d;return NET_LOCATION_API;}
static int32_t location(const char *a,struct NetHttpResult *b,uint8_t *c,uint32_t d,char *e,uint32_t f){(void)a;(void)b;(void)c;(void)d;(void)e;return f==5&&cap?NET_SCREEN_SIZE_API:NET_INVALID;}
static int32_t size(uint32_t *a,uint32_t *b){*a=w;*b=h;return 0;}
static void clear(int32_t a,int32_t b,int32_t c,int32_t d){(void)a;(void)b;(void)c;(void)d;}
int main(void){
 struct LxeApi api={0};api.http_get=probe;api.http_get_location=location;api.gui_screen_size=size;api.gui_clear=clear;
 struct AppWindow win={0};win.width=500;win.height=440;win.is_dragging=1;win.previous_buttons=1;
 assert(window_mouse(&win,&api,1500,900,1));assert(win.x==775&&win.y==225);
 w=1024;h=768;win.x=0;win.y=40;assert(window_mouse(&win,&api,1500,900,1));assert(win.x==519&&win.y==273);
 cap=0;w=1280;h=720;win.x=0;win.y=40;assert(window_mouse(&win,&api,1500,900,1));assert(win.x==519&&win.y==273);
 puts("PASS application drag bounds in wide, standard and old-kernel fallback modes");
}
