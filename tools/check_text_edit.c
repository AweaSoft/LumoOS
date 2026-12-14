#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../apps/text_edit.h"
#include "../kernel/clipboard.h"
int main(void)
{
    char data[8193] = "hello world";
    uint32_t n = 11, clip_n;
    struct TextEdit e = { data, &n, 8192, 11, 11 };
    e.cursor=e.anchor=3;text_edit_key(&e,KEY_DOWN,49,clipboard_set,clipboard_get);assert(e.cursor==3);
    e.cursor=e.anchor=11;
    for (int i=0;i<5;i++) text_edit_key(&e, KEY_SHIFT_LEFT, 49, clipboard_set, clipboard_get);
    assert(e.cursor==6 && e.anchor==11);
    text_edit_key(&e, KEY_CTRL_C,49,clipboard_set,clipboard_get);
    const char *clip=clipboard_get(&clip_n);assert(clip_n==5 && !memcmp(clip,"world",5));
    text_edit_key(&e, KEY_END,49,clipboard_set,clipboard_get);
    text_edit_key(&e, '!',49,clipboard_set,clipboard_get);
    text_edit_key(&e, KEY_CTRL_V,49,clipboard_set,clipboard_get);
    assert(n==17 && !strcmp(data,"hello world!world"));
    text_edit_key(&e, KEY_CTRL_A,49,clipboard_set,clipboard_get);
    text_edit_key(&e,'x',49,clipboard_set,clipboard_get);assert(n==1 && !strcmp(data,"x"));
    text_edit_key(&e,KEY_HOME,49,clipboard_set,clipboard_get);
    text_edit_key(&e,KEY_DELETE,49,clipboard_set,clipboard_get);assert(!n && !*data);
    assert(clipboard_set("bad\1",4)<0 && clipboard_get(&clip_n) && clip_n==5);
    for (unsigned i=0;i<64;i++)data[i]='a';n=64;data[n]=0;e.cursor=e.anchor=0;
    text_edit_key(&e,KEY_END,49,clipboard_set,clipboard_get);assert(e.cursor==49);
    text_edit_key(&e,KEY_UP,49,clipboard_set,clipboard_get);assert(e.cursor==0);
    text_edit_key(&e,KEY_DOWN,49,clipboard_set,clipboard_get);assert(e.cursor==49);
    srand(28);
    for (uint32_t i=0;i<100000;i++) {
        static const int keys[]={KEY_LEFT,KEY_RIGHT,KEY_UP,KEY_DOWN,KEY_HOME,KEY_END,KEY_SHIFT_LEFT,KEY_SHIFT_RIGHT,KEY_SHIFT_UP,KEY_SHIFT_DOWN,KEY_CTRL_A,KEY_CTRL_C,KEY_CTRL_V,KEY_DELETE,8,10,'a','z',' '};
        text_edit_key(&e,keys[rand()%(sizeof(keys)/sizeof(keys[0]))],49,clipboard_set,clipboard_get);
        assert(n<=8192 && e.cursor<=n && e.anchor<=n && data[n]==0);
    }
    puts("PASS text edit selection, copy/paste, navigation, line wrapping and 100000 fuzz cases");
}
