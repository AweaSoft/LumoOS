#include <stdint.h>
#include "app_window.h"
#include "imagecodec.h"
#define INK 0x00132218U
#define GREEN 0x002B5735U
#define CREAM 0x00F5F5DEU
#define GOLD 0x00FFD700U
#define WHITE 0x00FFFDF0U
static const struct LxeApi *api;
static struct AppWindow window;
static uint32_t width,height,display_width,display_height;
static const char *message;
static void draw(void)
{
    int32_t x=window.x,y=window.y;
    api->gui_rect(x+5,y+5,690,500,INK);api->gui_rect(x,y,690,500,GOLD);
    api->gui_rect(x+4,y+4,682,492,CREAM);api->gui_rect(x+8,y+8,674,36,GREEN);
    api->gui_draw_text(x+18,y+19,"Lumo Image Viewer",WHITE);
    api->gui_rect(x+644,y+12,32,28,GOLD);api->gui_draw_text(x+654,y+19,"X",INK);
    api->gui_rect(x+16,y+54,658,398,WHITE);
    if(width && height) {
        int32_t left=x+16+(int32_t)(658U-display_width)/2,top=y+54+(int32_t)(398U-display_height)/2;
        for(uint32_t py=0;py<display_height;py++) {
            uint32_t sy=(uint32_t)(py*height/display_height);uint32_t prev=0,start=0;
            for(uint32_t px=0;px<=display_width;px++) {
                uint32_t color=0;
                if(px<display_width){uint32_t sx=(uint32_t)(px*width/display_width);color=img_blend(IMG_RAW+(sy*width+sx)*4U,WHITE);}
                if(px && (px==display_width || color!=prev)) api->gui_rect(left+(int32_t)start,top+(int32_t)py,(int32_t)(px-start),1,prev);
                if(px==0 || color!=prev){start=px;prev=color;}
            }
        }
    }
    api->gui_draw_text(x+20,y+468,message,INK);api->gui_present();
}
void app_main(const struct LxeApi *functions,const char *argument)
{
    int32_t n;uint32_t buttons;int32_t mx,my;api=functions;width=height=display_width=display_height=0;
    window=(struct AppWindow){150,80,690,500,644,12,32,28,0,0,api->gui_get_mouse_buttons(),0};
    if(!argument || !*argument) message="Open an image from FileMan or run viewer.lxe FILE";
    else if(!img_codec_load(api)) message="Image codec missing: import imgdec.mod from floppy";
    else {
        uint32_t size=0,kind=0;
        if(api->fs_stat(argument,&size,&kind)!=0 || kind)message="File not found";
        else if(!size || size>IMG_SOURCE_CAP)message="File too large (maximum 1 MiB)";
        else if((n=api->fs_read(argument,IMG_SOURCE,size))<0 || (uint32_t)n!=size)message="Cannot read image";
        else if(img_decode(IMG_SOURCE,size,IMG_RAW,IMG_RAW_CAP,&width,&height)!=0){width=height=0;message="Unsupported or damaged image (max 1024 x 1024)";}
        else {
            display_width=width;display_height=height;
            if(display_width>658U){display_height=(uint32_t)(display_height*658U/display_width);display_width=658U;}
            if(display_height>398U){display_width=(uint32_t)(display_width*398U/display_height);display_height=398U;}
            if(!display_width)display_width=1;
            if(!display_height)display_height=1;
            message="JPEG / PNG / WebP / BMP    ESC: CLOSE";
        }
    }
    draw();
    for(;;){int32_t key=api->gui_get_key();if(key==27)break;
        while(api->gui_get_mouse_event(&mx,&my,&buttons)){
            int press=(buttons&1U)&&!(window.previous_buttons&1U);
            if(window_mouse(&window,api,mx,my,buttons))draw();
            if(press && window_close_hit(&window,mx,my))return;
        }
        api->gui_idle();
    }
}
