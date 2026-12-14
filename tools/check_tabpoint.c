#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "../apps/tabpoint.c"
static uint32_t draws;
static void rect(int32_t x,int32_t y,int32_t w,int32_t h,uint32_t c){(void)x;(void)y;(void)c;assert(w>0&&h>0);draws++;}
static void text(int32_t x,int32_t y,const char *s,uint32_t c){(void)x;(void)y;(void)c;assert(s);assert(strlen(s)<200);draws++;}
static void present(void){}
static uint32_t buttons(void){return 0;}
static int32_t mouse(int32_t *x,int32_t *y,uint32_t *b){(void)x;(void)y;(void)b;return 0;}
static void clear(int32_t x,int32_t y,int32_t w,int32_t h){(void)x;(void)y;(void)w;(void)h;}
static void idle(void){}
static int32_t key(void){static int i;static int seq[]={'H','i',10,'B','o','d','y',19,27};return i<9?seq[i++]:27;}
int main(void){
 struct LxeApi a={0};a.fs_create=fs_create;a.fs_read=fs_read;a.fs_write=fs_write;a.fs_remove=fs_remove;a.gui_rect=rect;a.gui_draw_text=text;a.gui_present=present;a.gui_get_mouse_buttons=buttons;a.gui_get_mouse_event=mouse;a.gui_clear=clear;a.gui_idle=idle;a.gui_get_key=key;api=&a;fs_init();
 count=1;current=0;clear_slide(&deck[0]);copy_name(filename,"t.tpt");associated[0]=0;focus=TITLE;dirty=0;pending=0;
 for(const char *p="My first slide";*p;p++)edit_key(*p);edit_key(10);for(const char *p="Hello world";*p;p++)edit_key(*p);
 assert(!strcmp(deck[0].title,"My first slide")&&!strcmp(deck[0].body,"Hello world"));
 new_slide();assert(count==2&&current==1);deck[1].theme=3;strcpy(deck[1].title,"Second");strcpy(deck[1].body,"Line one\nLine two");
 save_deck();assert(!dirty&&fs_read("t.tpt",serialized,sizeof(serialized))>0);
 strcpy(deck[0].title,"Changed");dirty=1;open_deck();assert(pending==PENDING_OPEN&&!strcmp(deck[0].title,"Changed"));open_deck();assert(count==2&&!strcmp(deck[0].title,"My first slide")&&!strcmp(deck[1].body,"Line one\nLine two")&&deck[1].theme==3);
 current=0;delete_slide();assert(pending==PENDING_DELETE&&count==2);delete_slide();assert(count==1&&!strcmp(deck[0].title,"Second"));
 for(unsigned i=1;i<MAX_SLIDES;i++)new_slide();assert(count==MAX_SLIDES);new_slide();assert(count==MAX_SLIDES);
 count=1;current=0;clear_slide(&deck[0]);focus=BODY;for(unsigned i=0;i<LINE_COLS*BODY_LINES+20;i++)edit_key('x');assert(slen(deck[0].body)==LINE_COLS*BODY_LINES&&body_lines(deck[0].body)==BODY_LINES);
 count=1;current=0;clear_slide(&deck[0]);strcpy(deck[0].title,"unchanged");uint32_t n=encode();serialized[0]='x';assert(!decode(n)&&!strcmp(deck[0].title,"unchanged"));
 srand(1234);for(int t=0;t<50000;t++){size_t n=(unsigned)rand()%sizeof(serialized);for(size_t i=0;i<n;i++)serialized[i]=(uint8_t)rand();(void)decode((uint32_t)n);}
 fs_init();app_main(&a,0);assert(fs_read("slides.tpt",serialized,sizeof(serialized))>0&&draws>0);
 puts("PASS edit/add/delete, save/open, confirm, bounds, malformed deck, 50000 fuzz cases, app loop");return 0;
}
