#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../net/net.c"
static void check(const char *headers,const char *expected,uint8_t seen,uint8_t invalid)
{
    memset(&http,0,sizeof(http));http.header_length=(uint32_t)strlen(headers);memcpy(http.header,headers,http.header_length);http.strict=1;
    assert(strict_header_syntax());parse_headers();
    assert(http.location_seen==seen && http.location_invalid==invalid && !http.invalid);
    if(expected)assert(!strcmp(http.location,expected));
}
int main(void)
{
    check("HTTP/1.1 301 Moved\r\nLocation:  /target?a=1 \t\r\nContent-Length: 0\r\n\r\n","/target?a=1",1,0);
    check("HTTP/1.1 302 Found\r\nlOcAtIoN: https://example.org/a\r\n\r\n","https://example.org/a",1,0);
    check("HTTP/1.1 302 Found\r\nLocation: /a\r\nLOCATION: /a\r\n\r\n",0,1,1);
    check("HTTP/1.1 302 Found\r\nLocation:   \r\n\r\n",0,1,1);
    check("HTTP/1.1 302 Found\r\nLocation: /has space\r\n\r\n",0,1,1);
    check("HTTP/1.1 302 Found\r\nLocation: /foo\\bar\r\n\r\n",0,1,1);
    check("HTTP/1.1 200 OK\r\nContent-Length: 0\r\n\r\n",0,0,0);
    {char msg[250];strcpy(msg,"HTTP/1.1 302 Found\r\nLocation: /");memset(msg+strlen(msg),'a',140);strcpy(msg+strlen("HTTP/1.1 302 Found\r\nLocation: /")+140,"\r\n\r\n");check(msg,0,1,1);}
    puts("PASS Location extraction: case, whitespace, duplicates, invalid and overlong values");
    return 0;
}
