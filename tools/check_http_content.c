#include <assert.h>
#include <string.h>
#include <stdio.h>
#include "../net/net.c"
static void check(const char *headers, uint32_t kind)
{
    memset(&http, 0, sizeof(http));
    http.header_length = (uint32_t)strlen(headers);
    memcpy(http.header, headers, http.header_length);
    assert(net_http_content_kind() == kind);
}
int main(void)
{
    check("HTTP/1.0 200 OK\r\nContent-Type: text/html; charset=UTF-8\r\n\r\n", NET_CONTENT_HTML);
    check("HTTP/1.0 200 OK\r\nContent-Type: APPLICATION/XHTML+XML\r\n\r\n", NET_CONTENT_HTML);
    check("HTTP/1.0 200 OK\r\nContent-Type: text/plain\r\n\r\n", NET_CONTENT_AMBIGUOUS);
    check("HTTP/1.0 200 OK\r\nContent-Type: application/octet-stream\r\n\r\n", NET_CONTENT_BINARY);
    check("HTTP/1.0 200 OK\r\nContent-Type: text/html\r\nContent-Disposition: attachment; filename=one\r\n\r\n", NET_CONTENT_BINARY);
    check("HTTP/1.0 200 OK\r\nContent-Type: text/html\r\nContent-Type: application/octet-stream\r\n\r\n", NET_CONTENT_AMBIGUOUS);
    check("HTTP/1.0 200 OK\r\nContent-Disposition: attachmentx\r\n\r\n", NET_CONTENT_UNKNOWN);
    check("HTTP/1.0 200 OK\r\n\r\n", NET_CONTENT_UNKNOWN);
    puts("PASS MIME classification, attachment, duplicate and missing headers");
}
