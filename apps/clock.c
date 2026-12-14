#include <stdint.h>
#include "app_window.h"
#define INK 0x00132218U
#define GREEN 0x002B5735U
#define CREAM 0x00F5F5DEU
#define GOLD 0x00FFD700U
#define WHITE 0x00FFFDF0U
#define LIGHT 0x00BDD9A9U

static const struct LxeApi *api;
static struct AppWindow window;
static struct ClockStatus state;
static char fields[2][5];
static uint8_t lengths[2], focus, available;
static const char *notice;

static void format_time(uint32_t seconds, char text[9])
{
    uint32_t h=(seconds/3600U)%24U,m=(seconds/60U)%60U,s=seconds%60U;
    text[0]=(char)('0'+h/10U);text[1]=(char)('0'+h%10U);text[2]=':';
    text[3]=(char)('0'+m/10U);text[4]=(char)('0'+m%10U);text[5]=':';
    text[6]=(char)('0'+s/10U);text[7]=(char)('0'+s%10U);text[8]=0;
}
static int32_t field_seconds(uint32_t index, uint32_t *seconds)
{
    uint32_t a,b;
    if (index>1 || lengths[index]!=4) return -1;
    for(uint32_t i=0;i<4;i++) if(fields[index][i]<'0'||fields[index][i]>'9')return -1;
    a=(uint32_t)(fields[index][0]-'0')*10U+(uint32_t)(fields[index][1]-'0');
    b=(uint32_t)(fields[index][2]-'0')*10U+(uint32_t)(fields[index][3]-'0');
    if(b>=60 || (index==0 && a>=24)) return -1;
    *seconds=index==0?a*3600U+b*60U:a*60U+b;
    return index==1 && !*seconds ? -1 : 0;
}
static void do_action(uint32_t which)
{
    uint32_t value;
    if(!available){notice="UPDATE THE KERNEL FIRST";return;}
    if(which==0){if(field_seconds(0,&value))notice="ALARM REQUIRES HHMM";else if(api->clock_alarm(value))notice="ALARM FAILED";else notice="ALARM SET FOR NEXT OCCURRENCE";}
    else if(which==1){api->clock_alarm(CLOCK_ALARM_CANCEL);notice="ALARM CANCELLED";}
    else if(which==2){if(field_seconds(1,&value))notice="TIMER REQUIRES MMSS ABOVE ZERO";else if(api->clock_timer(value))notice="TIMER FAILED";else notice="TIMER STARTED";}
    else if(which==3){api->clock_timer(0);notice="TIMER CANCELLED";}
    else {api->clock_ack(CLOCK_ALARM_RING|CLOCK_TIMER_RING);notice="ALERT STOPPED";}
}
static void draw(void)
{
    int32_t x=window.x,y=window.y;char now[9],target[9],remaining[9];
    if(available)api->clock_status(&state);
    format_time(state.local_seconds,now);format_time(state.alarm_target,target);format_time(state.timer_remaining,remaining);
    api->gui_rect(x+5,y+5,660,480,INK);api->gui_rect(x,y,660,480,GOLD);api->gui_rect(x+4,y+4,652,472,CREAM);
    api->gui_rect(x+8,y+8,644,38,GREEN);api->gui_draw_text(x+20,y+20,"Clock",WHITE);
    api->gui_rect(x+614,y+13,32,28,GOLD);api->gui_draw_text(x+624,y+20,"X",INK);
    api->gui_draw_text(x+24,y+65,"CURRENT TIME",GREEN);api->gui_draw_text(x+240,y+65,available?now:"UNAVAILABLE",INK);
    api->gui_draw_text(x+24,y+108,"ALARM HHMM",GREEN);api->gui_rect(x+240,y+100,130,34,focus==0?GOLD:WHITE);
    api->gui_draw_text(x+250,y+110,fields[0],INK);
    api->gui_rect(x+24,y+150,175,36,LIGHT);api->gui_draw_text(x+32,y+160,"SET ALARM",INK);
    api->gui_rect(x+210,y+150,220,36,LIGHT);api->gui_draw_text(x+218,y+160,"CANCEL ALARM",INK);
    api->gui_draw_text(x+24,y+204,(state.flags&CLOCK_ALARM_ARMED)?"ALARM ARMED":"ALARM OFF",GREEN);
    if(state.flags&CLOCK_ALARM_ARMED)api->gui_draw_text(x+240,y+204,target,INK);
    api->gui_draw_text(x+24,y+252,"TIMER MMSS",GREEN);api->gui_rect(x+240,y+244,130,34,focus==1?GOLD:WHITE);
    api->gui_draw_text(x+250,y+254,fields[1],INK);
    api->gui_rect(x+24,y+294,175,36,LIGHT);api->gui_draw_text(x+32,y+304,"START",INK);
    api->gui_rect(x+210,y+294,220,36,LIGHT);api->gui_draw_text(x+218,y+304,"CANCEL TIMER",INK);
    api->gui_draw_text(x+24,y+349,(state.flags&CLOCK_TIMER_ARMED)?"TIME LEFT":"TIMER OFF",GREEN);
    if(state.flags&CLOCK_TIMER_ARMED)api->gui_draw_text(x+240,y+349,remaining,INK);
    api->gui_rect(x+442,y+294,190,36,GOLD);api->gui_draw_text(x+450,y+304,"STOP SOUND",INK);
    if(state.flags&(CLOCK_ALARM_RING|CLOCK_TIMER_RING))api->gui_draw_text(x+24,y+380,"ALERT! CLICK STOP SOUND",INK);
    api->gui_draw_text(x+24,y+410,notice,GREEN);api->gui_draw_text(x+24,y+444,"SELECT FIELD, TYPE DIGITS, ESC CLOSE",GREEN);
    api->gui_present();
}
static void edit_key(int32_t key)
{
    if(key==9){focus^=1U;return;}
    if(key==8){if(lengths[focus])fields[focus][--lengths[focus]]=0;return;}
    if(key>='0'&&key<='9'&&lengths[focus]<4){fields[focus][lengths[focus]++]=(char)key;fields[focus][lengths[focus]]=0;}
}
void app_main(const struct LxeApi *functions,const char *argument)
{
    int32_t x,y;uint32_t buttons,shown=0;(void)argument;api=functions;
    available=api->http_get(0,0,0,0)==NET_LOCATION_API&&api->http_get_location(0,0,0,0,0,3)==NET_CLOCK_API;
    window=(struct AppWindow){180,105,660,480,614,13,32,28,0,0,api->gui_get_mouse_buttons(),0};
    fields[0][0]=fields[1][0]=0;lengths[0]=lengths[1]=0;focus=0;
    notice=available?"ALARM AND TIMER WORK WHILE OS IS ON":"UPDATE KERNEL TO USE CLOCK";draw();
    for(;;){
        int32_t key=api->gui_get_key();if(key==27)break;if(key){edit_key(key);draw();}
        while(api->gui_get_mouse_event(&x,&y,&buttons)){
            int press=(buttons&1U)&&!(window.previous_buttons&1U);
            if(window_mouse(&window,api,x,y,buttons))draw();
            if(!press)continue;
            if(window_close_hit(&window,x,y))return;
            x-=window.x;y-=window.y;
            if(x>=240&&x<370&&y>=100&&y<134){focus=0;lengths[0]=0;fields[0][0]=0;}
            else if(x>=240&&x<370&&y>=244&&y<278){focus=1;lengths[1]=0;fields[1][0]=0;}
            else if(y>=150&&y<186&&x>=24&&x<199)do_action(0);
            else if(y>=150&&y<186&&x>=210&&x<430)do_action(1);
            else if(y>=294&&y<330&&x>=24&&x<199)do_action(2);
            else if(y>=294&&y<330&&x>=210&&x<430)do_action(3);
            else if(y>=294&&y<330&&x>=442&&x<632)do_action(4);
            draw();
        }
        if((uint32_t)(api->get_ticks()-shown)>=100U){shown=api->get_ticks();draw();}
        api->gui_idle();
    }
}
