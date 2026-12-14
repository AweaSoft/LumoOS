#include <stddef.h>
#include <stdint.h>
#include "shim/stdlib.h"
#include "shim/string.h"
#define IMAGE_MAX_DIM 1024U
#define IMAGE_HEAP_SIZE (10U*1024U*1024U)
#ifdef IMAGE_CODEC_HOST
static uint8_t host_heap[IMAGE_HEAP_SIZE];
#define IMAGE_HEAP (host_heap)
#else
#define IMAGE_HEAP ((uint8_t *)0x03600000U)
#endif
static size_t heap_position;
static void *img_memcpy(void *d,const void *s,size_t n){uint8_t *a=d;const uint8_t *b=s;while(n--)*a++=*b++;return d;}
static void *img_memmove(void *d,const void *s,size_t n){uint8_t *a=d;const uint8_t *b=s;if(a<b)while(n--)*a++=*b++;else while(n){n--;a[n]=b[n];}return d;}
static void *img_memset(void *d,int c,size_t n){uint8_t *a=d;while(n--)*a++=(uint8_t)c;return d;}
static int img_memcmp(const void *a,const void *b,size_t n){const uint8_t *x=a,*y=b;while(n--){if(*x!=*y)return *x-*y;x++;y++;}return 0;}
static size_t img_strlen(const char *s){size_t n=0;while(s[n])n++;return n;}
static int img_abs(int x){return x<0?-x:x;}
static void *img_malloc(size_t n){size_t a;if(n>IMAGE_HEAP_SIZE-16)return 0;a=(n+15)&~(size_t)15;if(heap_position>IMAGE_HEAP_SIZE-a-16)return 0;size_t *p=(size_t *)(IMAGE_HEAP+heap_position);*p=n;heap_position+=a+16;return (uint8_t *)p+16;}
static void img_free(void *p){(void)p;}
static void *img_realloc(void *p,size_t n){void *q;if(!p)return img_malloc(n);if(!n)return 0;q=img_malloc(n);if(q){size_t old=*(size_t *)((uint8_t *)p-16);img_memcpy(q,p,old<n?old:n);}return q;}
static void *img_calloc(size_t n,size_t size){void *p;if(size && n>IMAGE_HEAP_SIZE/size)return 0;n*=size;p=img_malloc(n);if(p)img_memset(p,0,n);return p;}
#define malloc img_malloc
#define free img_free
#define realloc img_realloc
#define calloc img_calloc
#define memcpy img_memcpy
#define memmove img_memmove
#define memset img_memset
#define memcmp img_memcmp
#define strlen img_strlen
#define abs img_abs
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_NO_SIMD
#define STBI_NO_THREAD_LOCALS
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_ONLY_BMP
#define STBI_MAX_DIMENSIONS 1024
#define STBI_FAILURE_USERMSG
#define STB_IMAGE_IMPLEMENTATION
#include "../third_party/stb/stb_image.h"
#define SIMPLEWEBP_DISABLE_STDIO
#define SIMPLEWEBP_IMPLEMENTATION
#include "../third_party/simplewebp/simplewebp.h"
#ifndef IMAGE_CODEC_HOST
__attribute__((section(".magic"),used))
static const uint8_t codec_magic[16]={'L','U','M','O','I','M','G','1',0,0,0,0,0,0,0,0};
#endif
/* Writes tightly packed RGBA. Return 0 on success, negative on failure. */
__attribute__((section(".entry")))
int image_decode(const uint8_t *input,uint32_t length,uint8_t *output,uint32_t capacity,uint32_t *width,uint32_t *height)
{
    int w=0,h=0,comp;uint8_t *decoded;
    if(!input||!output||!width||!height||length<4||length>1048576U)return -1;
    *width=*height=0;heap_position=0;
    if(length>=12 && !memcmp(input,"RIFF",4) && !memcmp(input+8,"WEBP",4)) {
        simplewebp *im=0;size_t ww=0,hh=0;simplewebp_error err;
        err=simplewebp_load_from_memory((void *)input,length,0,&im);if(err!=SIMPLEWEBP_NO_ERROR||!im)return -2;
        simplewebp_get_dimensions(im,&ww,&hh);
        if(!ww||!hh||ww>IMAGE_MAX_DIM||hh>IMAGE_MAX_DIM||ww*hh*4U>capacity){simplewebp_unload(im);return -3;}
        err=simplewebp_decode(im,output,0);simplewebp_unload(im);if(err!=SIMPLEWEBP_NO_ERROR)return -2;
        *width=(uint32_t)ww;*height=(uint32_t)hh;return 0;
    }
    if(!stbi_info_from_memory(input,(int)length,&w,&h,&comp)||w<=0||h<=0||w>IMAGE_MAX_DIM||h>IMAGE_MAX_DIM||(uint32_t)w*(uint32_t)h*4U>capacity)return -3;
    decoded=stbi_load_from_memory(input,(int)length,&w,&h,&comp,4);if(!decoded)return -2;
    memcpy(output,decoded,(size_t)w*(size_t)h*4U);*width=(uint32_t)w;*height=(uint32_t)h;return 0;
}
