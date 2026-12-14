#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../apps/fileman.c"
#include "../kernel/fs.h"
#include "../kernel/clipboard.h"
static void rect(int32_t a,int32_t b,int32_t c,int32_t d,uint32_t e){(void)a;(void)b;(void)c;(void)d;(void)e;}
static void textdraw(int32_t a,int32_t b,const char *c,uint32_t d){(void)a;(void)b;(void)c;(void)d;}
static void present(void){}
static int32_t list(const char *path,uint32_t i,char *name,uint32_t cap,uint32_t *kind){(void)path;(void)i;(void)name;(void)cap;(void)kind;return -1;}
int main(void)
{
 struct LxeApi mock={0};mock.gui_rect=rect;mock.gui_draw_text=textdraw;mock.gui_present=present;
 mock.fs_list_entry=list;mock.fs_create=fs_create;mock.fs_mkdir=fs_mkdir;mock.fs_move=fs_move;
 mock.clipboard_set=clipboard_set;mock.clipboard_get=clipboard_get;api=&mock;text_clipboard_available=1;
 fs_init();path[0]='/';path[1]=0;input_length=0;input[0]=0;input_mode=2;
 input_editor=(struct TextEdit){input,&input_length,NAME_MAX,0,0};
 const char *word="test.tx";while(*word)input_key(*word++);
 input_key(KEY_LEFT);input_key('t');assert(!strcmp(input,"test.ttx"));
 input_key(KEY_CTRL_A);input_key(KEY_CTRL_C);input_key('a');assert(!strcmp(input,"a"));
 input_key(KEY_CTRL_V);assert(!strcmp(input,"atest.ttx"));input_key(10);
 assert(fs_read("atest.ttx",0,0)==0);
 puts("PASS FileMan filename cursor, selection, copy/paste and create");
}
