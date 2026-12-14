#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../apps/libo.c"
#include "../kernel/fs.h"

static uint8_t scratch[65536];
static uint32_t mock_kind, mock_size;
static int mock_truncated, mock_error, mock_status;
static uint8_t *buffer(uint32_t *kind) { if (kind) *kind = mock_kind; return scratch; }
static void rect(int32_t a,int32_t b,int32_t c,int32_t d,uint32_t e) { (void)a;(void)b;(void)c;(void)d;(void)e; }
static void drawtext(int32_t a,int32_t b,const char *c,uint32_t d) { (void)a;(void)b;(void)c;(void)d; }
static void present(void) {}
static int32_t get(const char *url,struct NetHttpResult *r,uint8_t *body,uint32_t cap,char *location,uint32_t n)
{
    (void)url; (void)location; (void)n;
    assert(body == scratch && cap == sizeof(scratch));
    if (mock_error) return NET_HTTP_ERROR;
    memset(r,0,sizeof(*r));
    copy_text(r->status,sizeof(r->status),mock_status ? "HTTP/1.0 404 Not Found" : "HTTP/1.0 200 OK");
    r->body_length=mock_size; r->body_total=mock_size+(mock_truncated?1U:0U); r->truncated=mock_truncated;
    return NET_OK;
}
int main(void)
{
    struct LxeApi functions={0};
    static uint8_t verify[65536];
    functions.http_get_location=get; functions.http_scratch=buffer;
    functions.fs_create=fs_create;functions.fs_read=fs_read;functions.fs_write=fs_write;functions.fs_remove=fs_remove;
    functions.gui_rect=rect;functions.gui_draw_text=drawtext;functions.gui_present=present;
    api=&functions; location_api_available=1; download_api_available=1;
    fs_init();
    for (uint32_t i=0;i<62081;i++) scratch[i]=(uint8_t)(i*37U);
    memcpy(scratch,"LXE\0",4);mock_size=62081;mock_kind=NET_CONTENT_BINARY;
    copy_text(address,sizeof(address),"http://example.test/programs/libo.lxe?download=1");
    load_page();assert(!pending_download && strstr(status,"Saved: libo.lxe"));
    assert(fs_read("libo.lxe",verify,sizeof(verify))==62081 && !memcmp(verify,scratch,62081));
    memset(scratch,'x',mock_size);load_page();assert(strstr(status,"not overwritten"));
    assert(fs_read("libo.lxe",verify,sizeof(verify))==62081 && !memcmp(verify,"LXE\0",4));
    memcpy(scratch,"plain text",10);mock_size=10;mock_kind=NET_CONTENT_AMBIGUOUS;
    copy_text(address,sizeof(address),"http://example.test/note.txt");load_page();
    assert(pending_download && fs_read("note.txt",0,0)==FS_NOT_FOUND);
    pending_download=0;save_download();assert(fs_read("note.txt",verify,sizeof(verify))==10 && !memcmp(verify,"plain text",10));
    memcpy(scratch,"<html><p>Hello</p></html>",25);mock_size=25;mock_kind=NET_CONTENT_UNKNOWN;
    copy_text(address,sizeof(address),"http://example.test/index.html");load_page();
    assert(!pending_download && strstr(text,"Hello"));
    scratch[0]=0;scratch[1]='x';mock_size=2;mock_kind=NET_CONTENT_HTML;
    copy_text(address,sizeof(address),"http://example.test/mislabel.zip");load_page();
    assert(pending_download && fs_read("mislabel.zip",0,0)==FS_NOT_FOUND);
    pending_download=0;
    memcpy(scratch,"abc",3);mock_size=3;mock_kind=NET_CONTENT_BINARY;mock_truncated=1;
    copy_text(address,sizeof(address),"http://example.test/bad.bin");load_page();
    assert(fs_read("bad.bin",0,0)==FS_NOT_FOUND && strstr(status,"incomplete"));
    mock_truncated=0;mock_error=1;load_page();assert(fs_read("bad.bin",0,0)==FS_NOT_FOUND);
    mock_error=0;mock_status=1;load_page();assert(fs_read("bad.bin",0,0)==FS_NOT_FOUND);
    mock_status=0;copy_text(address,sizeof(address),"http://example.test/a%20b.bin");load_page();
    assert(fs_read("a_20b.bin",verify,sizeof(verify))==3 && !memcmp(verify,"abc",3));
    copy_text(address,sizeof(address),"http://example.test/abcdefghijklmnopqrstuvwxyz01234567890.zip");load_page();
    assert(fs_read("download.bin",verify,sizeof(verify))==3);
    { char fallback[32]; copy_text(address,sizeof(address),"http://example.test?x=1"); download_name(fallback); assert(!strcmp(fallback,"download.bin")); }
    { char fallback[32]; copy_text(address,sizeof(address),"https://example.test/"); download_name(fallback); assert(!strcmp(fallback,"download.bin")); }
    puts("PASS Libo: binary 62081 bytes, collision safety, ambiguous choice, HTML, incomplete/error, filename sanitization");
}
