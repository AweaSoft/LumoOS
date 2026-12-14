#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../apps/libo.c"

static unsigned calls;
static int32_t mock_get(const char *url, struct NetHttpResult *result, uint8_t *body, uint32_t capacity, char *location, uint32_t location_capacity)
{
    (void)body; (void)capacity; calls++;
    copy_text(result->status, sizeof(result->status), "HTTP/1.1 200 OK");
    if (same_text(url, "http://host/start")) { copy_text(result->status,sizeof(result->status),"HTTP/1.1 301 Moved"); copy_text(location,location_capacity,"/dir/first"); }
    else if (same_text(url, "http://host/dir/first")) { copy_text(result->status,sizeof(result->status),"HTTP/1.1 302 Found"); copy_text(location,location_capacity,"../final?q=1#ignored"); }
    else if (same_text(url, "http://host/loop")) { copy_text(result->status,sizeof(result->status),"HTTP/1.1 301 Moved"); copy_text(location,location_capacity,"/loop"); }
    else if (same_text(url, "https://host/start")) { copy_text(result->status,sizeof(result->status),"HTTP/1.1 302 Found"); copy_text(location,location_capacity,"http://host/insecure"); }
    else if (same_text(url, "http://host/missing")) { copy_text(result->status,sizeof(result->status),"HTTP/1.1 302 Found"); }
    else if (same_text(url, "http://host/bad")) { copy_text(result->status,sizeof(result->status),"HTTP/1.1 302 Found"); copy_text(location,location_capacity,"javascript:alert(1)"); }
    return NET_OK;
}
static int32_t mock_old(const char *url, struct NetHttpResult *result, uint8_t *body, uint32_t capacity)
{
    char location[128];return mock_get(url,result,body,capacity,location,sizeof(location));
}
static void resolves(const char *base,const char *ref,const char *expected)
{
    char out[128];assert(resolve_url(base,ref,out,0));
    if(strcmp(out,expected)){fprintf(stderr,"%s + %s = %s, expected %s\n",base,ref,out,expected);abort();}
}
int main(void)
{
    struct LxeApi mock={0};struct NetHttpResult result;uint8_t body[32];char url[128],out[128];
    mock.http_get_location=mock_get;mock.http_get=mock_old;api=&mock;location_api_available=1;
    resolves("https://example.org/a/b?old=1","../c?ok=1#frag","https://example.org/c?ok=1");
    resolves("https://example.org/a/b","./x","https://example.org/a/x");
    resolves("https://example.org/a/b","/x/../y/","https://example.org/y/");
    resolves("https://example.org/a/b","?q=1","https://example.org/a/b?q=1");
    resolves("https://example.org/a/b?q=1","#top","https://example.org/a/b?q=1");
    resolves("http://example.org/dir/page","//site.test/a","http://site.test/a");
    resolves("http://example.org/dir/page","HTTPS://site.test","https://site.test/");
    resolves("example.org","?q=1","http://example.org/?q=1");
    resolves("https://example.org/a/b","../../../x","https://example.org/x");
    resolves("http://example.org/a//b","/x//y","http://example.org/x//y");
    assert(!resolve_url("https://example.org/a","http://site.test/x",out,1));
    assert(!resolve_url("https://example.org/a","javascript:alert(1)",out,0));
    assert(!resolve_url("https://example.org/a","/has space",out,0));
    assert(!resolve_url("https://example.org/a","/has\\backslash",out,0));
    strcpy(url,"http://host/start");calls=0;assert(fetch_follow(url,&result,body,sizeof(body))==NET_OK && calls==3 && !strcmp(url,"http://host/final?q=1"));
    strcpy(url,"http://host/loop");calls=0;assert(fetch_follow(url,&result,body,sizeof(body))==REDIRECT_LOOP && calls==1);
    strcpy(url,"https://host/start");calls=0;assert(fetch_follow(url,&result,body,sizeof(body))==REDIRECT_DOWNGRADE && calls==1);
    strcpy(url,"http://host/missing");assert(fetch_follow(url,&result,body,sizeof(body))==REDIRECT_INVALID);
    strcpy(url,"http://host/bad");assert(fetch_follow(url,&result,body,sizeof(body))==REDIRECT_INVALID);
    location_api_available=0;strcpy(url,"http://host/start");calls=0;assert(fetch_follow(url,&result,body,sizeof(body))==REDIRECT_NEEDS_KERNEL && calls==1);
    srand(42);
    for(unsigned t=0;t<30000;t++) {
        char a[128],b[128];unsigned n=(unsigned)rand()%128U,m=(unsigned)rand()%128U;
        for(unsigned i=0;i<n;i++)a[i]=(char)(1+(unsigned)rand()%127U);a[n]=0;
        for(unsigned i=0;i<m;i++)b[i]=(char)(1+(unsigned)rand()%127U);b[m]=0;
        if(resolve_url(a,b,out,0))assert(strlen(out)<=ADDRESS_LIMIT);
    }
    puts("PASS redirect URL resolution, 301/302, loop, downgrade, invalid Location, old-kernel fallback and 30000 fuzz cases");
    return 0;
}
