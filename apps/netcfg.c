#include <stdint.h>
#include "app_window.h"
#define INK 0x00132218U
#define GREEN 0x002B5735U
#define CREAM 0x00F5F5DEU
#define GOLD 0x00FFD700U
#define WHITE 0x00FFFDF0U
#define LIGHT 0x00BDD9A9U
#define CONFIG_PATH "/System/network.cfg"

static const struct LxeApi *api;
static struct AppWindow window;
static char fields[4][16];
static uint8_t lengths[4], focus, available;
static const char *notice;

static void format_ip(uint32_t ip, char text[16])
{
    uint32_t at=0;
    for(uint32_t i=0;i<4;i++){
        uint32_t v=(ip>>(24U-i*8U))&255U;
        if(v>=100U)text[at++]=(char)('0'+v/100U);
        if(v>=10U)text[at++]=(char)('0'+(v/10U)%10U);
        text[at++]=(char)('0'+v%10U);
        if(i<3)text[at++]='.';
    }
    text[at]=0;
}
static uint8_t parse_ip(const char *text,uint32_t *out)
{
    uint32_t value=0,index=0;
    for(uint32_t part=0;part<4;part++){
        uint32_t v=0,digits=0;
        while(text[index]>='0'&&text[index]<='9'){
            v=v*10U+(uint32_t)(text[index++]-'0');digits++;
            if(digits>3||v>255U)return 0;
        }
        if(!digits)return 0;
        value=(value<<8)|v;
        if(part<3){if(text[index++]!='.')return 0;}else if(text[index])return 0;
    }
    *out=value;return 1;
}
static void fill(const struct NetConfig *cfg)
{
    uint32_t values[4]={cfg->ip,cfg->mask,cfg->gateway,cfg->dns};
    for(uint32_t i=0;i<4;i++){format_ip(values[i],fields[i]);lengths[i]=0;while(fields[i][lengths[i]])lengths[i]++;}
}
static uint8_t persist(const struct NetConfig *cfg)
{
    struct {char magic[4];struct NetConfig config;uint8_t extra;} file;
    int32_t n=api->fs_read(CONFIG_PATH,&file,sizeof(file));uint8_t created=0;
    if(n==-1){if(api->fs_create(CONFIG_PATH)!=0)return 0;created=1;}
    else if(n!=20||file.magic[0]!='L'||file.magic[1]!='N'||file.magic[2]!='0'||file.magic[3]!='1'||api->net_config_validate(&file.config)!=NET_OK)return 0;
    file.magic[0]='L';file.magic[1]='N';file.magic[2]='0';file.magic[3]='1';file.config=*cfg;
    if(api->fs_write(CONFIG_PATH,&file,20)!=0){if(created)(void)api->fs_remove(CONFIG_PATH);return 0;}
    return 1;
}
static void apply(void)
{
    struct NetConfig cfg;int32_t result;
    if(!available){notice="UPDATE KERNEL FIRST";return;}
    if(!parse_ip(fields[0],&cfg.ip)||!parse_ip(fields[1],&cfg.mask)||!parse_ip(fields[2],&cfg.gateway)||!parse_ip(fields[3],&cfg.dns)){notice="INVALID IPV4 - USE FOUR OCTETS";return;}
    result=api->net_config_set(&cfg);
    if(result==NET_BUSY){notice="NETWORK BUSY - TRY AGAIN";return;}
    if(result!=NET_OK){notice="INVALID IP, MASK, GATEWAY OR DNS";return;}
    notice=persist(&cfg)?"APPLIED - USE SAVEFS TO KEEP":"APPLIED FOR SESSION ONLY - FILE BLOCKED/FULL";
}
static void draw(void)
{
    static const char *const labels[4]={"IP ADDRESS","NETMASK","GATEWAY","DNS"};int32_t x=window.x,y=window.y;
    api->gui_rect(x+5,y+5,660,480,INK);api->gui_rect(x,y,660,480,GOLD);api->gui_rect(x+4,y+4,652,472,CREAM);
    api->gui_rect(x+8,y+8,644,38,GREEN);api->gui_draw_text(x+20,y+20,"Wired network",WHITE);
    api->gui_rect(x+614,y+13,32,28,GOLD);api->gui_draw_text(x+624,y+20,"X",INK);
    for(uint32_t i=0;i<4;i++){
        int32_t yy=y+72+(int32_t)i*60;
        api->gui_draw_text(x+24,yy+9,labels[i],GREEN);api->gui_rect(x+250,yy,300,38,focus==i?GOLD:WHITE);
        api->gui_draw_text(x+260,yy+11,fields[i],INK);
    }
    api->gui_rect(x+24,y+326,160,36,LIGHT);api->gui_draw_text(x+32,y+336,"QEMU",INK);
    api->gui_rect(x+196,y+326,160,36,LIGHT);api->gui_draw_text(x+204,y+336,"APPLY",INK);
    api->gui_draw_text(x+24,y+389,notice,GREEN);
    api->gui_draw_text(x+24,y+419,"CLICK FIELD, TYPE ADDRESS - TAB NEXT",GREEN);
    api->gui_draw_text(x+24,y+444,"MANUAL IPV4 ONLY - NO DHCP",GREEN);api->gui_present();
}
static void edit_key(int32_t key)
{
    if(key==9){focus=(uint8_t)((focus+1U)%4U);return;}
    if(key==8){if(lengths[focus])fields[focus][--lengths[focus]]=0;return;}
    if(((key>='0'&&key<='9')||key=='.')&&lengths[focus]<15){fields[focus][lengths[focus]++]=(char)key;fields[focus][lengths[focus]]=0;}
}
void app_main(const struct LxeApi *functions,const char *argument)
{
    int32_t x,y;uint32_t buttons;struct NetConfig cfg;(void)argument;api=functions;
    available=api->http_get(0,0,0,0)==NET_LOCATION_API&&api->http_get_location(0,0,0,0,0,4)==NET_CONFIG_API;
    cfg=(struct NetConfig){0x0a00020fU,0xffffff00U,0x0a000202U,0x0a000203U};
    if(available)api->net_config_get(&cfg);
    fill(&cfg);focus=0;
    notice=available?"MANUAL WIRED NETWORK SETTINGS":"UPDATE KERNEL FIRST";
    window=(struct AppWindow){180,105,660,480,614,13,32,28,0,0,api->gui_get_mouse_buttons(),0};draw();
    for(;;){
        int32_t key=api->gui_get_key();if(key==27)break;if(key){edit_key(key);draw();}
        while(api->gui_get_mouse_event(&x,&y,&buttons)){
            int press=(buttons&1U)&&!(window.previous_buttons&1U);
            if(window_mouse(&window,api,x,y,buttons))draw();
            if(!press)continue;
            if(window_close_hit(&window,x,y))return;
            x-=window.x;y-=window.y;
            if(x>=250&&x<550&&y>=72&&y<290){uint32_t row=(uint32_t)(y-72)/60U;if(row<4&&(y-72)%60<38){focus=(uint8_t)row;lengths[row]=0;fields[row][0]=0;}}
            else if(y>=326&&y<362&&x>=24&&x<184){cfg=(struct NetConfig){0x0a00020fU,0xffffff00U,0x0a000202U,0x0a000203U};fill(&cfg);notice="QEMU PROFILE - CLICK APPLY";}
            else if(y>=326&&y<362&&x>=196&&x<356)apply();
            draw();
        }
        api->gui_idle();
    }
}
