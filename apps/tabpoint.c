#include <stdint.h>
#include "app_window.h"
#include "text_edit.h"
#include "../kernel/fs.h"

#define MAX_SLIDES 16U
#define TITLE_MAX 41U
#define BODY_MAX 480U
#define LINE_COLS 42U
#define BODY_LINES 11U
#define DECK_MAX (6U + MAX_SLIDES * (4U + TITLE_MAX + BODY_MAX) + 1U)
#define NAME_MAX 31U
#define BG 0x00F3F5F7U
#define PANEL 0x00FFFFFFU
#define INK 0x00202937U
#define MUTED 0x006B7280U
#define BORDER 0x00D9DFE6U
#define NAVY 0x001C2D3EU
#define ACCENT 0x00D86036U
#define LIGHT 0x00FCEDE7U
#define GREEN 0x00387F74U
#define FILENAME 0U
#define TITLE 1U
#define BODY 2U
#define PENDING_NONE 0U
#define PENDING_SAVE 1U
#define PENDING_OPEN 2U
#define PENDING_DELETE 3U
#define PENDING_EXIT 4U

struct Slide { char title[TITLE_MAX+1]; char body[BODY_MAX+1]; uint8_t theme; };
static struct Slide deck[MAX_SLIDES], loaded[MAX_SLIDES];
static uint8_t serialized[DECK_MAX];
static char filename[NAME_MAX+1], associated[NAME_MAX+1];
static uint8_t count, current, focus, select_name, dirty, pending, showing;
static const char *message;
static const struct LxeApi *api;
static struct AppWindow window;
static struct TextEdit editor;
static uint32_t edit_length;
static uint8_t clipboard_available;
static const uint32_t theme_color[] = { 0x00D86036U, 0x00387F74U, 0x005C6BC0U, 0x00A66E98U, 0x00C59943U };

static uint32_t slen(const char *p) { uint32_t n=0; while(p[n])n++; return n; }
static uint8_t same(const char *a,const char *b) { while(*a && *a==*b){a++;b++;} return *a==*b; }
static void copy_name(char *d,const char *s) { uint32_t i=0; while(s[i] && i<NAME_MAX){d[i]=s[i];i++;}d[i]=0; }
static uint8_t valid_name(int32_t k) { return (k>='a'&&k<='z') || (k>='A'&&k<='Z') || (k>='0'&&k<='9') || k=='.' || k=='_' || k=='-'; }
static void clear_slide(struct Slide *s) { s->title[0]=0;s->body[0]=0;s->theme=0; }
static void number(char *buf, uint32_t v) { if(v>=10){buf[0]=(char)('0'+v/10);buf[1]=(char)('0'+v%10);buf[2]=0;}else{buf[0]=(char)('0'+v);buf[1]=0;} }
static void text_limited(int32_t x,int32_t y,const char *s,uint32_t max,uint32_t color)
{ char buf[64];uint32_t i=0;if(max>63)max=63;while(i<max && s[i] && s[i]!='\n'){buf[i]=s[i];i++;}buf[i]=0;api->gui_draw_text(x,y,buf,color); }
static void button(int32_t x,int32_t y,int32_t w,const char *label,uint8_t filled)
{ api->gui_rect(x,y,w,32,filled?ACCENT:PANEL);api->gui_draw_text(x+10,y+8,label,filled?PANEL:INK); }
static void draw_body(int32_t x,int32_t y,const char *s,uint32_t cols,uint32_t rows,uint32_t color)
{
    char line[64];uint32_t pos=0,row=0;
    while(row<rows && s[pos]) {
        uint32_t n=0;
        while(s[pos] && s[pos]!='\n' && n<cols)line[n++]=s[pos++];
        line[n]=0;api->gui_draw_text(x,y+(int32_t)row*20,line,color);row++;
        if(s[pos]=='\n')pos++;
    }
}
static void bind_editor(uint8_t reset)
{
    char *target = focus == FILENAME ? filename : (focus == TITLE ? deck[current].title : deck[current].body);
    uint32_t limit = focus == FILENAME ? NAME_MAX : (focus == TITLE ? TITLE_MAX : BODY_MAX);
    uint32_t length = slen(target);
    if (reset || editor.text != target || editor.cursor > length || editor.anchor > length) {
        edit_length = length;
        editor = (struct TextEdit){target, &edit_length, limit, length, length};
    } else edit_length = length;
}
static void draw_edit_field(int32_t x, int32_t y, uint32_t columns, uint32_t rows, uint32_t color)
{
    uint32_t row = 0, col = 0, first = 0;
    uint32_t begin = edit_min(editor.cursor, editor.anchor), end = edit_max(editor.cursor, editor.anchor);
    if (rows == 1 && editor.cursor >= columns) first = editor.cursor - columns + 1;
    for (uint32_t i = 0; i <= edit_length; i++) {
        if (rows == 1) { row = 0; col = i >= first ? i - first : columns; }
        if (row < rows && col < columns) {
            int32_t px = x + (int32_t)col * 12, py = y + (int32_t)row * 20;
            if (i < edit_length && i >= begin && i < end) api->gui_rect(px, py, 12, 16, 0x00BDD9A9U);
            if (i < edit_length && editor.text[i] != '\n') { char one[2] = {editor.text[i], 0}; api->gui_draw_text(px, py, one, color); }
            if (i == editor.cursor) api->gui_rect(px, py + 15, 10, 2, ACCENT);
        }
        if (i == edit_length) break;
        if (rows != 1) {
            if (editor.text[i] == '\n') { row++; col = 0; }
            else if (++col == columns) { row++; col = 0; }
        }
    }
}
static uint32_t body_lines(const char *s)
{
    uint32_t lines=1,col=0;
    while(*s){if(*s=='\n'){lines++;col=0;}else{if(col==LINE_COLS){lines++;col=0;}col++;}s++;}
    return lines;
}
static void draw_editor(void)
{
    int32_t x=window.x,y=window.y;char n[4],total[4];
    bind_editor(0);
    api->gui_rect(x+5,y+5,780,600,0x00455060U);api->gui_rect(x,y,780,600,BG);
    api->gui_rect(x,y,780,50,NAVY);api->gui_rect(x+15,y+13,24,24,ACCENT);
    api->gui_draw_text(x+21,y+17,"T",PANEL);api->gui_draw_text(x+51,y+17,"TabPoint",PANEL);
    api->gui_draw_text(x+191,y+17,"SLIDE EDITOR",0x00A7B6C2U);
    api->gui_draw_text(x+742,y+17,"X",PANEL);
    button(x+14,y+61,68,"NEW",0);button(x+88,y+61,68,"DEL",0);
    button(x+162,y+61,76,"THEME",0);button(x+244,y+61,68,"OPEN",0);
    button(x+318,y+61,68,"SAVE",0);button(x+674,y+61,92,"SHOW",1);
    api->gui_rect(x+396,y+61,268,32,focus==FILENAME?ACCENT:BORDER);
    api->gui_rect(x+398,y+63,264,28,PANEL);
    if(focus==FILENAME)draw_edit_field(x+405,y+69,20,1,INK);else text_limited(x+405,y+69,filename,20,INK);
    api->gui_rect(x+14,y+105,180,411,PANEL);api->gui_draw_text(x+26,y+118,"SLIDES",MUTED);
    for(uint32_t i=0;i<6 && i<count;i++) {
        uint32_t first=(current/6U)*6U,idx=first+i;int32_t sy=y+146+(int32_t)i*56;
        if(idx>=count)break;
        api->gui_rect(x+22,sy,164,50,idx==current?LIGHT:BG);
        api->gui_rect(x+22,sy,4,50,theme_color[deck[idx].theme]);number(n,idx+1);
        api->gui_draw_text(x+34,sy+7,n,idx==current?ACCENT:MUTED);
        text_limited(x+62,sy+7,deck[idx].title[0]?deck[idx].title:"UNTITLED",9,INK);
        api->gui_draw_text(x+62,sy+27,"SLIDE",MUTED);
    }
    button(x+20,y+477,76,"PREV",0);button(x+103,y+477,76,"NEXT",0);
    api->gui_rect(x+208,y+105,558,411,BORDER);api->gui_rect(x+211,y+108,552,405,PANEL);
    api->gui_rect(x+211,y+108,552,8,theme_color[deck[current].theme]);
    api->gui_rect(x+229,y+130,516,48,focus==TITLE?LIGHT:BG);
    if(focus==TITLE)draw_edit_field(x+239,y+146,41,1,INK);
    else text_limited(x+239,y+146,deck[current].title[0]?deck[current].title:"CLICK TO ADD TITLE",41,deck[current].title[0]?INK:MUTED);
    api->gui_rect(x+229,y+190,516,260,focus==BODY?LIGHT:BG);
    if(focus==BODY)draw_edit_field(x+239,y+204,LINE_COLS,BODY_LINES,INK);
    else if(deck[current].body[0])draw_body(x+239,y+204,deck[current].body,LINE_COLS,BODY_LINES,INK);
    else api->gui_draw_text(x+239,y+204,"CLICK HERE TO TYPE SLIDE TEXT",MUTED);
    number(n,current+1);number(total,count);
    api->gui_draw_text(x+229,y+474,"SLIDE",MUTED);api->gui_draw_text(x+301,y+474,n,INK);
    api->gui_draw_text(x+325,y+474,"/",MUTED);api->gui_draw_text(x+341,y+474,total,INK);
    if(dirty)api->gui_draw_text(x+620,y+474,"UNSAVED",ACCENT);
    api->gui_rect(x+14,y+530,752,30,PANEL);text_limited(x+22,y+537,message,60,INK);
    api->gui_draw_text(x+16,y+573,"CTRL+S SAVE  |  CLICK TITLE OR TEXT  |  ESC CLOSE",MUTED);
    api->gui_present();
}
static void draw_show(void)
{
    char n[4],total[4];uint32_t color=theme_color[deck[current].theme],width,height;
    window_screen_size(api,&width,&height);
    api->gui_rect(0,0,(int32_t)width,(int32_t)height,NAVY);api->gui_rect(60,72,(int32_t)width-120,570,PANEL);api->gui_rect(60,72,(int32_t)width-120,12,color);
    text_limited(100,125,deck[current].title[0]?deck[current].title:"UNTITLED",48,INK);
    api->gui_rect(100,163,85,5,color);draw_body(100,200,deck[current].body,60,18,INK);
    number(n,current+1);number(total,count);api->gui_draw_text(100,590,"SLIDE",MUTED);
    api->gui_draw_text(170,590,n,INK);api->gui_draw_text(192,590,"/",MUTED);api->gui_draw_text(210,590,total,INK);
    api->gui_draw_text(100,(int32_t)height-70,"SPACE NEXT  |  BACKSPACE PREVIOUS  |  ESC EXIT SHOW",PANEL);api->gui_present();
}
static void new_slide(void)
{
    if(count==MAX_SLIDES){message="SLIDE LIMIT REACHED";pending=0;return;}
    for(uint32_t i=count;i>(uint32_t)current+1U;i--)deck[i]=deck[i-1];
    current++;clear_slide(&deck[current]);count++;focus=TITLE;dirty=1;pending=0;message="NEW SLIDE - CLICK TITLE OR TEXT";
}
static void delete_slide(void)
{
    if(pending!=PENDING_DELETE){pending=PENDING_DELETE;message="DELETE SLIDE? CLICK DEL AGAIN TO CONFIRM";return;}
    if(count==1)clear_slide(&deck[0]);
    else {for(uint32_t i=current;i+1<count;i++)deck[i]=deck[i+1];count--;if(current>=count)current=(uint8_t)(count-1);}
    editor.text=0;dirty=1;pending=0;message="SLIDE DELETED";
}
static uint32_t encode(void)
{
    uint32_t pos=0;serialized[pos++]='T';serialized[pos++]='P';serialized[pos++]='T';serialized[pos++]='1';serialized[pos++]=count;serialized[pos++]=0;
    for(uint32_t i=0;i<count;i++){
        uint32_t a=slen(deck[i].title),b=slen(deck[i].body);
        serialized[pos++]=deck[i].theme;serialized[pos++]=(uint8_t)a;serialized[pos++]=(uint8_t)b;serialized[pos++]=(uint8_t)(b>>8);
        for(uint32_t j=0;j<a;j++)serialized[pos++]=(uint8_t)deck[i].title[j];
        for(uint32_t j=0;j<b;j++)serialized[pos++]=(uint8_t)deck[i].body[j];
    }return pos;
}
static uint8_t decode(uint32_t len)
{
    uint32_t pos=6,n;
    if(len<6||serialized[0]!='T'||serialized[1]!='P'||serialized[2]!='T'||serialized[3]!='1'||serialized[5]!=0)return 0;
    n=serialized[4];if(!n||n>MAX_SLIDES)return 0;
    for(uint32_t i=0;i<n;i++){
        uint32_t a,b;
        if(len-pos<4)return 0;
        loaded[i].theme=serialized[pos++];a=serialized[pos++];b=serialized[pos++];b|=(uint32_t)serialized[pos++]<<8;
        if(loaded[i].theme>=5||a>TITLE_MAX||b>BODY_MAX||a+b>len-pos)return 0;
        for(uint32_t j=0;j<a;j++){uint8_t c=serialized[pos++];if(c<32||c>126)return 0;loaded[i].title[j]=(char)c;}loaded[i].title[a]=0;
        for(uint32_t j=0;j<b;j++){uint8_t c=serialized[pos++];if(c!=10&&(c<32||c>126))return 0;loaded[i].body[j]=(char)c;}loaded[i].body[b]=0;
        if(body_lines(loaded[i].body)>BODY_LINES)return 0;
    }
    if(pos!=len)return 0;
    for(uint32_t i=0;i<n;i++) deck[i]=loaded[i];
    count=(uint8_t)n; current=0; return 1;
}
static void save_deck(void)
{
    int32_t r;uint8_t created=0;
    if(!filename[0]){pending=0;message="ENTER A FILE NAME";return;}
    r=api->fs_read(filename,serialized,0);
    if(r>=0&&!same(filename,associated)&&pending!=PENDING_SAVE){pending=PENDING_SAVE;message="FILE EXISTS - CLICK SAVE AGAIN TO OVERWRITE";return;}
    pending=0;
    if(r==FS_NOT_FOUND){r=api->fs_create(filename);if(r!=FS_OK){message="CREATE FAILED - CHECK NAME OR SPACE";return;}created=1;}
    else if(r<0){message="INVALID FILE NAME";return;}
    r=api->fs_write(filename,serialized,encode());
    if(r!=FS_OK){if(created)(void)api->fs_remove(filename);message="SAVE FAILED - ORIGINAL PRESERVED";return;}
    copy_name(associated,filename);dirty=0;message="SAVED IN RAM - USE SAVEFS TO KEEP";
}
static void open_deck(void)
{
    int32_t n;
    if(dirty&&pending!=PENDING_OPEN){pending=PENDING_OPEN;message="UNSAVED CHANGES - CLICK OPEN AGAIN";return;}
    pending=0;if(!filename[0]){message="ENTER A FILE NAME";return;}
    n=api->fs_read(filename,serialized,sizeof(serialized));
    if(n<0||(uint32_t)n>=sizeof(serialized)||!decode((uint32_t)n)){message="OPEN FAILED - CURRENT DECK KEPT";return;}
    copy_name(associated,filename);dirty=0;focus=TITLE;editor.text=0;message="PRESENTATION OPENED";
}
static uint8_t close_requested(void)
{
    if(dirty&&pending!=PENDING_EXIT){pending=PENDING_EXIT;message="UNSAVED CHANGES - CLOSE AGAIN TO DISCARD";return 0;}
    return 1;
}
static void edit_key(int32_t key)
{
    char old[BODY_MAX + 1U];
    struct TextEdit previous;
    uint32_t n;
    int32_t changed;
    pending = 0;
    bind_editor(0);
    if (focus == FILENAME && key == 10) { focus = TITLE; select_name = 0; bind_editor(1); message = "TITLE FOCUS"; return; }
    if (focus == TITLE && key == 10) { focus = BODY; bind_editor(1); return; }
    if (focus == FILENAME && key >= 32 && key <= 126 && !valid_name(key)) return;
    if (key == KEY_CTRL_V && clipboard_available && focus != BODY) {
        uint32_t size = 0;
        const char *clip = api->clipboard_get(&size);
        for (uint32_t i = 0; i < size; i++)
            if (clip[i] == '\n' || (focus == FILENAME && !valid_name((uint8_t)clip[i]))) { message = "INVALID PASTE"; return; }
    }
    previous = editor;
    n = edit_length;
    for (uint32_t i = 0; i <= n; i++) old[i] = editor.text[i];
    changed = text_edit_key(&editor, key, focus == BODY ? LINE_COLS : (focus == TITLE ? TITLE_MAX + 1U : NAME_MAX + 1U),
        clipboard_available ? api->clipboard_set : 0, clipboard_available ? api->clipboard_get : 0);
    if (changed == 2 && focus == BODY && body_lines(editor.text) > BODY_LINES) {
        for (uint32_t i = 0; i <= n; i++) editor.text[i] = old[i];
        edit_length = n; editor = previous; message = "SLIDE FULL"; return;
    }
    if (changed == 2 && focus != FILENAME) { dirty = 1; message = "EDITING - CTRL+S TO SAVE"; }
}

void app_main(const struct LxeApi *functions,const char *argument)
{
    int32_t mx,my;uint32_t buttons;(void)argument;api=functions;
    window=(struct AppWindow){120,55,780,600,735,10,34,32,0,0,api->gui_get_mouse_buttons(),0};
    for(uint32_t i=0;i<MAX_SLIDES;i++)clear_slide(&deck[i]);
    copy_name(filename,"slides.tpt");associated[0]=0;count=1;current=0;focus=TITLE;select_name=dirty=pending=showing=0;
    editor.text=0;bind_editor(1);
    clipboard_available=api->http_get && api->http_get(0,0,0,0)==NET_LOCATION_API &&
        api->http_get_location(0,0,0,0,0,1)==NET_EDIT_API;
    message="CLICK TITLE OR TEXT TO EDIT";draw_editor();
    for(;;){
        int32_t key=api->gui_get_key();
        if(key){
            if(showing){if(key==27){showing=0;{uint32_t width,height;window_screen_size(api,&width,&height);api->gui_clear(0,0,(int32_t)width,(int32_t)height);}draw_editor();}else if(key==8){if(current)current--;draw_show();}else if(key==32||key==10){if(current+1<count)current++;draw_show();}}
            else if(key==27){if(close_requested())break;draw_editor();}
            else if(key==19){save_deck();draw_editor();}
            else {edit_key(key);draw_editor();}
        }
        while(api->gui_get_mouse_event(&mx,&my,&buttons)){
            uint8_t press=(buttons&1U)&&!(window.previous_buttons&1U);
            if(showing){window.previous_buttons=buttons;continue;}
            if(window_mouse(&window,api,mx,my,buttons))draw_editor();
            if(!press)continue;
            if(window_close_hit(&window,mx,my)){if(close_requested())return;draw_editor();continue;}
            int32_t x=mx-window.x,y=my-window.y;
            if(window_inside(x,y,14,61,68,32))new_slide();
            else if(window_inside(x,y,88,61,68,32))delete_slide();
            else if(window_inside(x,y,162,61,76,32)){deck[current].theme=(uint8_t)((deck[current].theme+1U)%5U);dirty=1;pending=0;message="SLIDE COLOR CHANGED";}
            else if(window_inside(x,y,244,61,68,32))open_deck();
            else if(window_inside(x,y,318,61,68,32))save_deck();
            else if(window_inside(x,y,396,61,268,32)){focus=FILENAME;select_name=1;bind_editor(1);editor.anchor=0;pending=0;message="TYPE TO REPLACE FILE NAME";}
            else if(window_inside(x,y,674,61,92,32)){showing=1;pending=0;draw_show();continue;}
            else if(window_inside(x,y,20,477,76,32)){if(current)current--;pending=0;}
            else if(window_inside(x,y,103,477,76,32)){if(current+1<count)current++;pending=0;}
            else if(window_inside(x,y,229,130,516,48)){focus=TITLE;bind_editor(1);pending=0;message="TITLE FOCUS";}
            else if(window_inside(x,y,229,190,516,260)){focus=BODY;bind_editor(1);pending=0;message="TEXT FOCUS";}
            else if(window_inside(x,y,22,146,164,336)){uint32_t idx=(current/6U)*6U+(uint32_t)(y-146)/56U;if(idx<count)current=(uint8_t)idx;pending=0;}
            draw_editor();
        }
        api->gui_idle();
    }
}
