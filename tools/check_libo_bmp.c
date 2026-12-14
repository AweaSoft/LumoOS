#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../apps/libo.c"

static void set32(uint8_t *p,uint32_t n){p[0]=(uint8_t)n;p[1]=(uint8_t)(n>>8);p[2]=(uint8_t)(n>>16);p[3]=(uint8_t)(n>>24);}
static void fixture(uint8_t *p)
{
    memset(p,0,78);p[0]='B';p[1]='M';set32(p+2,78);set32(p+10,54);set32(p+14,40);
    set32(p+18,3);set32(p+22,2);p[26]=1;p[28]=24;
    p[54]=1;p[55]=2;p[56]=3;
}
static int32_t reject_tls(const char *url, struct NetHttpResult *result, uint8_t *body, uint32_t capacity)
{
    (void)url; (void)result; (void)body; (void)capacity;
    return NET_TLS_ERROR;
}
int main(void)
{
    uint8_t b[IMAGE_SLOT];struct ImageInfo info;unsigned i;
    fixture(b);assert(decode_bmp(&info,b,78)&&info.width==3&&info.height==2&&info.stride==12&&!info.top_down);
    set32(b+22,(uint32_t)-2);assert(decode_bmp(&info,b,78)&&info.top_down);
    fixture(b);assert(!decode_bmp(&info,b,77)&&!info.ready);
    fixture(b);set32(b+10,0xfffffff0U);assert(!decode_bmp(&info,b,78));
    fixture(b);set32(b+18,0xffffffffU);assert(!decode_bmp(&info,b,78));
    fixture(b);set32(b+22,0x80000000U);assert(!decode_bmp(&info,b,78));
    fixture(b);b[28]=32;assert(!decode_bmp(&info,b,78));
    fixture(b);b[30]=1;assert(!decode_bmp(&info,b,78));
    fixture(b);set32(b+14,0xffffffffU);assert(!decode_bmp(&info,b,78));
    fixture(b);set32(b+10,40);assert(!decode_bmp(&info,b,78));
    srand(1);
    for(i=0;i<20000;i++){
        fixture(b);
        for(uint32_t j=0;j<5;j++)b[(uint32_t)rand()%78U]^=(uint8_t)(1U<<((uint32_t)rand()%8U));
        (void)decode_bmp(&info,b,78);
    }
    for(i=0;i<20000;i++){
        uint32_t n=(uint32_t)rand()%512U;
        for(uint32_t j=0;j<n;j++)b[j]=(uint8_t)rand();
        (void)decode_bmp(&info,b,n);
    }
    strcpy((char *)html,"<p>one</p><img src='/a.bmp'><img src=\"/b.bmp\"><img src='/c.bmp'><p>two</p>");
    parse_html((uint32_t)strlen((const char *)html));
    assert(image_count==2&&!strcmp(images[0].src,"/a.bmp")&&!strcmp(images[1].src,"/b.bmp"));
    wrap_text();
    { struct LxeApi fake = {0}; fake.http_get=reject_tls; api=&fake;
      strcpy(address,"https://example.org/"); assert(load_images()==1 && !images[0].ready && !images[1].ready);
      assert(strstr(error_text(NET_TLS_UNAVAILABLE),"TLS")!=0); }
    {unsigned found=0;for(i=0;i<line_count;i++)if(line_length[i]==255U)found++;assert(found==2);}
    puts("PASS BMP bottom-up/top-down, bounds, malformed and 40000 fuzz/mutation cases; two image markers");
    return 0;
}
