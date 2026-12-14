#ifndef LUMO_IMAGECODEC_H
#define LUMO_IMAGECODEC_H
#include <stdint.h>
#include "../kernel/loader.h"
#define IMG_CODE ((uint8_t *)0x03000000U)
#define IMG_RAW ((uint8_t *)0x03100000U)
#define IMG_SLOT(n) ((uint8_t *)(uintptr_t)(0x03500000U + (uint32_t)(n)*0x100000U))
#define IMG_SOURCE ((uint8_t *)0x01F00000U)
#define IMG_SOURCE_CAP 1048576U
#define IMG_RAW_CAP (1024U*1024U*4U)
typedef int (*ImageDecode)(const uint8_t *,uint32_t,uint8_t *,uint32_t,uint32_t *,uint32_t *);
static int img_codec_load(const struct LxeApi *api)
{
    static const uint8_t magic[8]={'L','U','M','O','I','M','G','1'};
    const char *name="/Programs/imgdec.mod";uint32_t size=0,kind=0;int32_t n;
    if(!api->http_get || api->http_get(0,0,0,0)!=NET_LOCATION_API ||
       api->http_get_location(0,0,0,0,0,7)!=NET_IMAGE_CODEC_API) return 0;
    if(api->fs_stat(name,&size,&kind)!=0){name="/imgdec.mod";if(api->fs_stat(name,&size,&kind)!=0)return 0;}
    if(kind || size<16 || size>1048576U)return 0;
    n=api->fs_read(name,IMG_CODE,size);if(n<0 || (uint32_t)n!=size)return 0;
    for(uint32_t i=0;i<8;i++) if(IMG_CODE[i]!=magic[i])return 0;
    return 1;
}
static int img_decode(const uint8_t *source,uint32_t length,uint8_t *dest,uint32_t cap,uint32_t *w,uint32_t *h)
{
    return ((ImageDecode)(uintptr_t)0x03000010U)(source,length,dest,cap,w,h);
}
static uint32_t img_blend(const uint8_t *p,uint32_t bg)
{
    uint32_t a=p[3],inv=255U-a;
    uint32_t r=(p[0]*a+((bg>>16)&255U)*inv+127U)/255U;
    uint32_t g=(p[1]*a+((bg>>8)&255U)*inv+127U)/255U;
    uint32_t b=(p[2]*a+(bg&255U)*inv+127U)/255U;
    return (r<<16)|(g<<8)|b;
}
#endif
