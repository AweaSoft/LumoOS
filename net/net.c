#include <stdint.h>
#include "net.h"
#include "tls.h"
#include "tls_probe.h"
#include "tcp_stream.h"
#include "crypto.h"
#include "../drivers/e1000.h"
#include "../drivers/timer.h"
#include "../kernel/fs.h"

#define LOCAL_IP 0x0A00020FU
#define GATEWAY_IP 0x0A000202U
#define DNS_IP 0x0A000203U
#define NETMASK 0xFFFFFF00U
#define FRAME_MAX 1514U
#define RESPONSE_LIMIT 65536U
#define HEADER_LIMIT 2048U
#define STREAM_RX_CAPACITY 8192U
#define STREAM_TX_SEGMENT 1000U

struct Url {
    char host[64];
    char authority[72];
    char path[160];
    uint16_t port;
    uint32_t numeric_ip;
    uint8_t numeric;
    uint8_t secure;
};

struct TcpConnection {
    uint32_t remote_ip;
    uint32_t iss;
    uint32_t snd_una;
    uint32_t snd_nxt;
    uint32_t rcv_nxt;
    uint32_t last_progress;
    uint16_t remote_port;
    uint16_t local_port;
    uint8_t state;
    uint8_t reset;
    uint8_t peer_fin;
    uint8_t stream_mode;
    uint16_t peer_window;
};

struct HttpState {
    struct NetHttpResult *result;
    uint8_t *body;
    uint32_t body_capacity;
    char header[HEADER_LIMIT + 1];
    uint32_t header_length;
    uint32_t content_length;
    uint8_t content_length_known;
    uint8_t header_complete;
    uint8_t invalid;
    uint8_t limit_reached;
    uint8_t chunked;
    uint8_t chunk_phase;
    uint8_t chunk_digits;
    uint8_t chunk_done;
    uint8_t strict;
    uint32_t chunk_value;
    uint32_t chunk_remaining;
    uint32_t trailer_length;
    char location[128];
    uint8_t location_seen;
    uint8_t location_invalid;
};

static struct NetConfig net_config = {LOCAL_IP, NETMASK, GATEWAY_IP, DNS_IP};
static uint8_t local_mac[6];
static uint8_t transmit[FRAME_MAX];
static uint8_t receive[2048];
static uint8_t payload[1200];
static uint8_t request[512];
static uint8_t dns_question[272];
static uint8_t arp_mac[6];
static uint32_t arp_ip;
static uint32_t arp_wait_ip;
static uint32_t dns_answer;
static uint32_t dns_question_length;
static uint16_t dns_id;
static uint16_t dns_port;
static uint16_t ip_id;
static uint16_t next_port = 49152;
static uint8_t arp_valid;
static uint8_t dns_waiting;
static uint8_t dns_done;
static uint8_t dns_failed;
static struct TcpConnection tcp;
static struct HttpState http;
static volatile uint32_t net_owner;
static uint8_t stream_owned;
static uint8_t stream_releases_owner;
static uint8_t stream_buffer[STREAM_RX_CAPACITY];
static uint32_t stream_head;
static uint32_t stream_count;

static uint8_t net_unicast(uint32_t ip)
{
    uint32_t first = ip >> 24;
    return first != 0 && first != 127 && first < 224;
}
int32_t net_config_validate(const struct NetConfig *config)
{
    uint32_t host;
    if (!config || !config->mask) return NET_INVALID;
    host = ~config->mask;
    if (host < 3U || (host & (host + 1U)) != 0) return NET_INVALID;
    if (!net_unicast(config->ip) || !net_unicast(config->gateway) || !net_unicast(config->dns)) return NET_INVALID;
    if ((config->ip & config->mask) != (config->gateway & config->mask) || config->ip == config->gateway) return NET_INVALID;
    if (!(config->ip & host) || (config->ip & host) == host || !(config->gateway & host) || (config->gateway & host) == host) return NET_INVALID;
    if ((config->dns & config->mask) == (config->ip & config->mask) && (!(config->dns & host) || (config->dns & host) == host)) return NET_INVALID;
    return NET_OK;
}
int32_t net_config_get(struct NetConfig *config)
{
    if (!config) return NET_INVALID;
    *config = net_config;
    return NET_OK;
}
int32_t net_config_set(const struct NetConfig *config)
{
    if (net_config_validate(config) != NET_OK) return NET_INVALID;
    if (__sync_lock_test_and_set(&net_owner, 1U)) return NET_BUSY;
    net_config = *config;
    arp_valid = 0; arp_ip = 0; arp_wait_ip = 0; dns_waiting = 0; dns_done = 0; dns_failed = 0;
    __sync_lock_release(&net_owner);
    return NET_OK;
}
void net_config_load(void)
{
    struct { char magic[4]; struct NetConfig config; uint8_t extra; } file;
    int32_t n = fs_read("/System/network.cfg", &file, sizeof(file));
    if (n != 20 || file.magic[0] != 'L' || file.magic[1] != 'N' || file.magic[2] != '0' || file.magic[3] != '1') return;
    (void)net_config_set(&file.config);
}

static uint16_t read16(const uint8_t *p)
{
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}

static uint32_t read32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

static void put16(uint8_t *p, uint16_t value)
{
    p[0] = (uint8_t)(value >> 8);
    p[1] = (uint8_t)value;
}

static void put32(uint8_t *p, uint32_t value)
{
    p[0] = (uint8_t)(value >> 24);
    p[1] = (uint8_t)(value >> 16);
    p[2] = (uint8_t)(value >> 8);
    p[3] = (uint8_t)value;
}

static uint32_t sum_bytes(const uint8_t *data, uint32_t length, uint32_t sum)
{
    while (length >= 2) {
        sum += ((uint32_t)data[0] << 8) | data[1];
        data += 2;
        length -= 2;
    }
    if (length) sum += (uint32_t)data[0] << 8;
    return sum;
}

static uint16_t finish_sum(uint32_t sum)
{
    while (sum >> 16) sum = (sum & 0xFFFFU) + (sum >> 16);
    return (uint16_t)~sum;
}

static uint16_t ip_checksum(const uint8_t *data, uint32_t length)
{
    return finish_sum(sum_bytes(data, length, 0));
}

static uint16_t transport_checksum(uint32_t source, uint32_t destination, uint8_t protocol,
                                   const uint8_t *data, uint16_t length)
{
    uint32_t sum = (source >> 16) + (source & 0xFFFFU) + (destination >> 16) +
                   (destination & 0xFFFFU) + protocol + length;
    return finish_sum(sum_bytes(data, length, sum));
}

static uint8_t same_mac(const uint8_t *left, const uint8_t *right)
{
    for (uint32_t i = 0; i < 6; i++) if (left[i] != right[i]) return 0;
    return 1;
}

static int32_t send_frame(uint16_t length)
{
    uint32_t start = timer_get_ticks();
    int32_t result;
    while ((result = e1000_send_packet(transmit, length)) == E1000_TX_BUSY) {
        if ((uint32_t)(timer_get_ticks() - start) >= 100) return NET_IO_ERROR;
        __asm__ volatile ("hlt");
    }
    return result == E1000_OK ? NET_OK : NET_IO_ERROR;
}

static void ethernet_header(const uint8_t *destination, uint16_t type)
{
    for (uint32_t i = 0; i < 6; i++) {
        transmit[i] = destination[i];
        transmit[6 + i] = local_mac[i];
    }
    put16(transmit + 12, type);
}

static int32_t arp_send(uint16_t operation, const uint8_t *destination_mac, uint32_t destination_ip)
{
    uint8_t *arp = transmit + 14;
    ethernet_header(destination_mac, 0x0806);
    for (uint32_t i = 14; i < 60; i++) transmit[i] = 0;
    put16(arp, 1);
    put16(arp + 2, 0x0800);
    arp[4] = 6;
    arp[5] = 4;
    put16(arp + 6, operation);
    for (uint32_t i = 0; i < 6; i++) {
        arp[8 + i] = local_mac[i];
        if (operation == 2) arp[18 + i] = destination_mac[i];
    }
    put32(arp + 14, net_config.ip);
    put32(arp + 24, destination_ip);
    return send_frame(60);
}

static void handle_arp(const uint8_t *frame, uint32_t length)
{
    const uint8_t *arp = frame + 14;
    uint16_t operation;
    uint32_t source;
    uint32_t target;
    if (length < 42 || read16(arp) != 1 || read16(arp + 2) != 0x0800 || arp[4] != 6 || arp[5] != 4) return;
    operation = read16(arp + 6);
    source = read32(arp + 14);
    target = read32(arp + 24);
    if (!same_mac(frame + 6, arp + 8) || (arp[8] & 1U)) return;
    if (operation == 2 && source == arp_wait_ip && target == net_config.ip && same_mac(arp + 18, local_mac)) {
        for (uint32_t i = 0; i < 6; i++) arp_mac[i] = arp[8 + i];
        arp_ip = source;
        arp_valid = 1;
    } else if (operation == 1 && target == net_config.ip && source != 0) {
        (void)arp_send(2, arp + 8, source);
    }
}

static int32_t send_ip(uint32_t destination, uint8_t protocol, const uint8_t *data, uint16_t length)
{
    uint8_t *ip = transmit + 14;
    uint16_t frame_length;
    if (!arp_valid || length > 1480) return NET_IO_ERROR;
    ethernet_header(arp_mac, 0x0800);
    for (uint32_t i = 0; i < 20; i++) ip[i] = 0;
    ip[0] = 0x45;
    put16(ip + 2, (uint16_t)(20 + length));
    put16(ip + 4, ip_id++);
    put16(ip + 6, 0x4000);
    ip[8] = 64;
    ip[9] = protocol;
    put32(ip + 12, net_config.ip);
    put32(ip + 16, destination);
    put16(ip + 10, ip_checksum(ip, 20));
    for (uint32_t i = 0; i < length; i++) ip[20 + i] = data[i];
    frame_length = (uint16_t)(14 + 20 + length);
    while (frame_length < 60) transmit[frame_length++] = 0;
    return send_frame(frame_length);
}

static int32_t dns_skip_name(const uint8_t *data, uint32_t length, uint32_t *offset)
{
    uint32_t position = *offset;
    for (uint32_t labels = 0; labels < 128; labels++) {
        uint8_t size;
        if (position >= length) return -1;
        size = data[position++];
        if (size == 0) {
            *offset = position;
            return 0;
        }
        if ((size & 0xC0U) == 0xC0U) {
            uint32_t pointer;
            if (position >= length) return -1;
            pointer = ((uint32_t)(size & 0x3FU) << 8) | data[position++];
            if (pointer >= length) return -1;
            *offset = position;
            return 0;
        }
        if ((size & 0xC0U) || size > 63 || position + size > length) return -1;
        position += size;
    }
    return -1;
}

static uint8_t lower_byte(uint8_t value)
{
    if (value >= 'A' && value <= 'Z') return (uint8_t)(value - 'A' + 'a');
    return value;
}

static void handle_dns(const uint8_t *udp, uint16_t length, uint32_t source)
{
    const uint8_t *message;
    uint32_t message_length;
    uint32_t position;
    uint16_t answers;
    if (!dns_waiting || source != net_config.dns || length < 20 || read16(udp) != 53 || read16(udp + 2) != dns_port) return;
    message = udp + 8;
    message_length = length - 8;
    if (message_length < 12 || read16(message) != dns_id || (message[2] & 0x80U) == 0 ||
        (message[2] & 0x78U) != 0 || read16(message + 4) != 1) return;
    if (message_length < 12 + dns_question_length) return;
    for (uint32_t i = 0; i < dns_question_length; i++) {
        if (lower_byte(message[12 + i]) != lower_byte(dns_question[i])) return;
    }
    if ((message[2] & 0x02U) || (message[3] & 0x0FU)) {
        dns_failed = 1;
        dns_done = 1;
        return;
    }
    position = 12 + dns_question_length;
    answers = read16(message + 6);
    for (uint32_t i = 0; i < answers; i++) {
        uint16_t type;
        uint16_t class_value;
        uint16_t data_length;
        if (dns_skip_name(message, message_length, &position) != 0 || position + 10 > message_length) return;
        type = read16(message + position);
        class_value = read16(message + position + 2);
        data_length = read16(message + position + 8);
        position += 10;
        if (position + data_length > message_length) return;
        if (type == 1 && class_value == 1 && data_length == 4) {
            dns_answer = read32(message + position);
            dns_done = 1;
            return;
        }
        position += data_length;
    }
    dns_failed = 1;
    dns_done = 1;
}

static uint8_t header_matches(uint32_t line, uint32_t end, const char *name)
{
    uint32_t i = 0;
    while (name[i] != '\0') {
        if (line + i >= end || lower_byte((uint8_t)http.header[line + i]) != (uint8_t)name[i]) return 0;
        i++;
    }
    return 1;
}

uint32_t net_http_content_kind(void)
{
    uint32_t line = 0, kind = NET_CONTENT_UNKNOWN;
    uint8_t type_seen = 0, attachment = 0;
    while (line < http.header_length) {
        uint32_t end = line, start, finish;
        while (end < http.header_length && http.header[end] != '\n') end++;
        if (header_matches(line, end, "content-disposition:")) {
            static const char name[] = "attachment";
            uint32_t j = 0;
            start = line + 20U;
            while (start < end && (http.header[start] == ' ' || http.header[start] == '\t')) start++;
            while (j < sizeof(name) - 1U && start + j < end && lower_byte((uint8_t)http.header[start + j]) == (uint8_t)name[j]) j++;
            if (j == sizeof(name) - 1U && (start + j == end || http.header[start + j] == ';' || http.header[start + j] == '\r' || http.header[start + j] == ' ' || http.header[start + j] == '\t')) attachment = 1;
        } else if (header_matches(line, end, "content-type:")) {
            uint32_t v;
            start = line + 13U;
            while (start < end && (http.header[start] == ' ' || http.header[start] == '\t')) start++;
            finish = start;
            while (finish < end && http.header[finish] != ';' && http.header[finish] != '\r' && http.header[finish] != ' ' && http.header[finish] != '\t') finish++;
            if (finish == start) v = NET_CONTENT_UNKNOWN;
            else if (finish - start == 9U && header_matches(start, finish, "text/html")) v = NET_CONTENT_HTML;
            else if (finish - start == 21U && header_matches(start, finish, "application/xhtml+xml")) v = NET_CONTENT_HTML;
            else if (finish - start == 10U && header_matches(start, finish, "text/plain")) v = NET_CONTENT_AMBIGUOUS;
            else v = NET_CONTENT_BINARY;
            if (type_seen && kind != v) kind = NET_CONTENT_AMBIGUOUS;
            else if (!type_seen) kind = v;
            type_seen = 1;
        }
        line = end + 1U;
    }
    return attachment ? NET_CONTENT_BINARY : kind;
}

static uint8_t http_token(uint8_t c)
{
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) return 1;
    return c == '!' || c == '#' || c == '$' || c == '%' || c == '&' || c == 39 || c == '*' ||
           c == '+' || c == '-' || c == '.' || c == '^' || c == '_' || c == '`' || c == '|' || c == '~';
}

static uint8_t strict_header_syntax(void)
{
    uint32_t i = 0, line = 0;
    while (i + 1 < http.header_length && http.header[i] != '\r' && http.header[i] != '\n') {
        uint8_t c = (uint8_t)http.header[i++];
        if (c < 32 || c == 127) return 0;
    }
    if (i < 12 || i + 1 >= http.header_length || http.header[i] != '\r' || http.header[i+1] != '\n' ||
        (i > 12 && http.header[12] != ' ')) return 0;
    if (http.header[9] < '2' || http.header[9] > '5') return 0;
    i += 2;
    while (i + 1 < http.header_length) {
        uint8_t colon = 0;
        line = i;
        if (http.header[i] == '\r' && http.header[i+1] == '\n') return i + 2 == http.header_length;
        while (i + 1 < http.header_length && http.header[i] != '\r' && http.header[i] != '\n') {
            uint8_t c = (uint8_t)http.header[i++];
            if (!colon) {
                if (c == ':') { if (i - line == 1) return 0; colon = 1; }
                else if (!http_token(c)) return 0;
            } else if ((c < 32 && c != '\t') || c == 127) return 0;
        }
        if (!colon || i + 1 >= http.header_length || http.header[i] != '\r' || http.header[i+1] != '\n') return 0;
        i += 2;
    }
    return 0;
}

static void parse_headers(void)
{
    uint32_t line = 0;
    uint8_t has_transfer_encoding = 0;
    while (line < http.header_length) {
        uint32_t end = line;
        while (end < http.header_length && http.header[end] != '\n') end++;
        if (header_matches(line, end, "content-length:")) {
            uint32_t value = 0;
            uint8_t digit = 0;
            uint32_t j = line + 15;
            while (j < end && (http.header[j] == ' ' || http.header[j] == '\t')) j++;
            while (j < end && http.header[j] >= '0' && http.header[j] <= '9') {
                uint32_t next = (uint32_t)(http.header[j++] - '0');
                if (value > (0xFFFFFFFFU - next) / 10U) { http.invalid = 1; return; }
                value = value * 10U + next;
                digit = 1;
            }
            while (j < end && (http.header[j] == ' ' || http.header[j] == '\t' || http.header[j] == '\r')) j++;
            if (!digit || j != end || (http.content_length_known && http.content_length != value)) {
                http.invalid = 1;
                return;
            }
            http.content_length = value;
            http.content_length_known = 1;
        } else if (header_matches(line, end, "location:")) {
            uint32_t start = line + 9U, finish = end, length;
            if (http.location_seen) http.location_invalid = 1;
            http.location_seen = 1;
            while (start < finish && (http.header[start] == ' ' || http.header[start] == '\t')) start++;
            while (finish > start && (http.header[finish - 1U] == ' ' || http.header[finish - 1U] == '\t' || http.header[finish - 1U] == '\r')) finish--;
            length = finish - start;
            if (!length || length >= sizeof(http.location)) http.location_invalid = 1;
            if (!http.location_invalid) {
                for (uint32_t i = 0; i < length; i++) {
                    uint8_t c = (uint8_t)http.header[start + i];
                    if (c <= 32U || c >= 127U || c == 92U) { http.location_invalid = 1; break; }
                    http.location[i] = (char)c;
                }
                http.location[length] = 0;
            }
        } else if (header_matches(line, end, "transfer-encoding:")) {
            uint32_t j = line + 18;
            static const char chunked[] = "chunked";
            if (has_transfer_encoding) { http.invalid = 1; return; }
            has_transfer_encoding = 1;
            while (j < end && (http.header[j] == ' ' || http.header[j] == '\t')) j++;
            for (uint32_t i = 0; i < sizeof(chunked) - 1; i++) {
                if (j >= end || lower_byte((uint8_t)http.header[j++]) != (uint8_t)chunked[i]) { http.invalid = 1; return; }
            }
            while (j < end && (http.header[j] == ' ' || http.header[j] == '\t' || http.header[j] == '\r')) j++;
            if (j != end) { http.invalid = 1; return; }
            http.chunked = 1;
        }
        line = end + 1;
    }
    if (http.strict && http.chunked && http.content_length_known) { http.invalid = 1; return; }
    if (http.chunked) http.content_length_known = 0;
}

static void http_body_byte(uint8_t ch)
{
    struct NetHttpResult *result = http.result;
    if (result->body_length < http.body_capacity) http.body[result->body_length++] = ch;
    else result->truncated = 1;
    result->body_total++;
}

static void http_chunk_byte(uint8_t ch)
{
    uint32_t digit;
    if (http.chunk_done) return;
    if (http.chunk_phase == 0) {
        if (ch >= '0' && ch <= '9') digit = ch - '0';
        else if (ch >= 'a' && ch <= 'f') digit = ch - 'a' + 10U;
        else if (ch >= 'A' && ch <= 'F') digit = ch - 'A' + 10U;
        else if (ch == ';' && http.chunk_digits) { http.chunk_phase = 1; return; }
        else if (ch == '\r' && http.chunk_digits) { http.chunk_phase = 2; return; }
        else { http.invalid = 1; return; }
        if (http.chunk_value > (0xFFFFFFFFU - digit) / 16U) { http.invalid = 1; return; }
        http.chunk_value = http.chunk_value * 16U + digit;
        http.chunk_digits = 1;
    } else if (http.chunk_phase == 1) {
        if (ch == '\r') http.chunk_phase = 2;
        else if (ch == '\n') http.invalid = 1;
    } else if (http.chunk_phase == 2) {
        if (ch != '\n') { http.invalid = 1; return; }
        http.chunk_remaining = http.chunk_value;
        http.chunk_value = 0;
        http.chunk_digits = 0;
        http.chunk_phase = http.chunk_remaining ? 3 : 6;
        http.trailer_length = 0;
    } else if (http.chunk_phase == 3) {
        http_body_byte(ch);
        http.chunk_remaining--;
        if (http.chunk_remaining == 0) http.chunk_phase = 4;
    } else if (http.chunk_phase == 4) {
        if (ch != '\r') http.invalid = 1;
        else http.chunk_phase = 5;
    } else if (http.chunk_phase == 5) {
        if (ch != '\n') http.invalid = 1;
        else http.chunk_phase = 0;
    } else if (http.chunk_phase == 6) {
        if (ch == '\r') http.chunk_phase = 7;
        else if (ch == '\n' || ++http.trailer_length > HEADER_LIMIT) http.invalid = 1;
    } else {
        if (ch != '\n') http.invalid = 1;
        else if (http.trailer_length == 0) http.chunk_done = 1;
        else { http.trailer_length = 0; http.chunk_phase = 6; }
    }
}

static void http_bytes(const uint8_t *data, uint32_t length)
{
    struct NetHttpResult *result = http.result;
    for (uint32_t i = 0; i < length; i++) {
        uint8_t ch = data[i];
        if (result->response_bytes >= RESPONSE_LIMIT) {
            result->truncated = 1;
            http.limit_reached = 1;
            return;
        }
        if (http.strict && http.header_complete &&
            ((http.chunked && http.chunk_done) ||
             (http.content_length_known && result->body_total >= http.content_length))) {
            http.invalid = 1; return;
        }
        result->response_bytes++;
        if (!http.header_complete) {
            if (http.header_length >= HEADER_LIMIT) {
                http.invalid = 1;
                return;
            }
            http.header[http.header_length++] = (char)ch;
            if (http.header_length >= 4 &&
                http.header[http.header_length - 4] == '\r' && http.header[http.header_length - 3] == '\n' &&
                http.header[http.header_length - 2] == '\r' && http.header[http.header_length - 1] == '\n') {
                uint32_t j = 0;
                http.header[http.header_length] = '\0';
                if (http.header_length < 12 || http.header[0] != 'H' || http.header[1] != 'T' ||
                    http.header[2] != 'T' || http.header[3] != 'P' || http.header[4] != '/' ||
                    http.header[5] != '1' || http.header[6] != '.' ||
                    (http.header[7] != '0' && http.header[7] != '1') || http.header[8] != ' ' ||
                    http.header[9] < '0' || http.header[9] > '9' || http.header[10] < '0' ||
                    http.header[10] > '9' || http.header[11] < '0' || http.header[11] > '9') {
                    http.invalid = 1;
                    return;
                }
                while (j < sizeof(result->status) - 1 && j < http.header_length &&
                       http.header[j] != '\r' && http.header[j] != '\n') {
                    result->status[j] = http.header[j];
                    j++;
                }
                result->status[j] = '\0';
                http.header_complete = 1;
                if (http.strict && !strict_header_syntax()) { http.invalid = 1; return; }
                parse_headers();
                if (http.strict && ((http.header[9] == '2' && http.header[10] == '0' && http.header[11] == '4') ||
                    (http.header[9] == '3' && http.header[10] == '0' && http.header[11] == '4'))) {
                    if (http.chunked || (http.content_length_known && http.content_length != 0)) { http.invalid = 1; return; }
                    http.content_length_known = 1; http.content_length = 0;
                }
            }
        } else if (http.chunked) {
            http_chunk_byte(ch);
        } else {
            http_body_byte(ch);
        }
        if (http.invalid) return;
    }
}

static int32_t tcp_send(uint32_t sequence, uint8_t flags, const uint8_t *data, uint16_t length)
{
    uint16_t header_length = (flags & 0x02U) ? 24 : 20;
    uint16_t total = (uint16_t)(header_length + length);
    if (total > sizeof(payload)) return NET_IO_ERROR;
    for (uint32_t i = 0; i < total; i++) payload[i] = 0;
    put16(payload, tcp.local_port);
    put16(payload + 2, tcp.remote_port);
    put32(payload + 4, sequence);
    put32(payload + 8, tcp.rcv_nxt);
    payload[12] = (uint8_t)((header_length / 4) << 4);
    payload[13] = flags;
    put16(payload + 14, tcp.stream_mode ? (uint16_t)(STREAM_RX_CAPACITY - stream_count) : 4096);
    if (header_length == 24) {
        payload[20] = 2;
        payload[21] = 4;
        put16(payload + 22, 1460);
    }
    for (uint32_t i = 0; i < length; i++) payload[header_length + i] = data[i];
    put16(payload + 16, transport_checksum(net_config.ip, tcp.remote_ip, 6, payload, total));
    return send_ip(tcp.remote_ip, 6, payload, total);
}

static void handle_tcp(const uint8_t *segment, uint16_t length, uint32_t source)
{
    uint16_t header_length;
    uint16_t data_length;
    uint16_t original_data_length;
    uint32_t sequence;
    uint32_t acknowledgment;
    uint8_t flags;
    if (!tcp.state || source != tcp.remote_ip || length < 20 ||
        read16(segment) != tcp.remote_port || read16(segment + 2) != tcp.local_port ||
        transport_checksum(source, net_config.ip, 6, segment, length) != 0) return;
    header_length = (uint16_t)((segment[12] >> 4) * 4U);
    if (header_length < 20 || header_length > length) return;
    sequence = read32(segment + 4);
    acknowledgment = read32(segment + 8);
    flags = segment[13];
    if (flags & 0x04U) {
        if (!tcp.stream_mode || (tcp.state == 1 && (flags & 0x10U) && acknowledgment == tcp.snd_nxt) ||
            (tcp.state == 2 && sequence == tcp.rcv_nxt)) tcp.reset = 1;
        return;
    }
    if (tcp.state == 1) {
        if ((flags & 0x12U) != 0x12U || acknowledgment != tcp.snd_nxt) return;
        tcp.rcv_nxt = sequence + 1U;
        tcp.peer_window = read16(segment + 14);
        tcp.snd_una = acknowledgment;
        tcp.state = 2;
        tcp.last_progress = timer_get_ticks();
        (void)tcp_send(tcp.snd_nxt, 0x10, 0, 0);
        return;
    }
    if ((flags & 0x10U) == 0 || (int32_t)(acknowledgment - tcp.snd_una) < 0 ||
        (int32_t)(acknowledgment - tcp.snd_nxt) > 0) return;
    if (tcp.stream_mode) tcp.peer_window = read16(segment + 14);
    if (acknowledgment != tcp.snd_una) {
        tcp.snd_una = acknowledgment;
        tcp.last_progress = timer_get_ticks();
    }
    data_length = (uint16_t)(length - header_length);
    original_data_length = data_length;
    if (tcp.stream_mode && tcp.peer_fin && data_length) {
        (void)tcp_send(tcp.snd_nxt, 0x10, 0, 0);
        return;
    }
    if ((int32_t)(sequence - tcp.rcv_nxt) > 0) {
        (void)tcp_send(tcp.snd_nxt, 0x10, 0, 0);
        return;
    }
    if ((int32_t)(sequence - tcp.rcv_nxt) < 0) {
        uint32_t overlap = tcp.rcv_nxt - sequence;
        if (overlap > data_length) {
            (void)tcp_send(tcp.snd_nxt, 0x10, 0, 0);
            return;
        }
        sequence += overlap;
        header_length = (uint16_t)(header_length + overlap);
        data_length = (uint16_t)(data_length - overlap);
    }
    {
        uint16_t offered = data_length;
        if (tcp.stream_mode) {
            uint32_t available = STREAM_RX_CAPACITY - stream_count;
            if (data_length > available) data_length = (uint16_t)available;
            for (uint32_t i = 0; i < data_length; i++) {
                uint32_t at = (stream_head + stream_count) % STREAM_RX_CAPACITY;
                stream_buffer[at] = segment[header_length + i];
                stream_count++;
            }
        } else if (data_length) http_bytes(segment + header_length, data_length);
        if (data_length) {
            tcp.rcv_nxt += data_length;
            tcp.last_progress = timer_get_ticks();
        }
        if (data_length != offered) flags &= (uint8_t)~0x01U;
    }
    if ((flags & 0x01U) && sequence + data_length == tcp.rcv_nxt && !tcp.peer_fin) {
        tcp.rcv_nxt++;
        tcp.peer_fin = 1;
        tcp.last_progress = timer_get_ticks();
    }
    if (original_data_length || (flags & 0x01U)) (void)tcp_send(tcp.snd_nxt, 0x10, 0, 0);
}

static void handle_ip(const uint8_t *frame, uint32_t frame_length)
{
    const uint8_t *ip = frame + 14;
    const uint8_t *transport;
    uint32_t source;
    uint16_t header_length;
    uint16_t total;
    uint16_t transport_length;
    if (frame_length < 34 || (ip[0] >> 4) != 4) return;
    header_length = (uint16_t)((ip[0] & 15U) * 4U);
    total = read16(ip + 2);
    if (header_length < 20 || header_length > total || 14U + total > frame_length ||
        (read16(ip + 6) & 0x3FFFU) != 0 || read32(ip + 16) != net_config.ip || ip_checksum(ip, header_length) != 0) return;
    source = read32(ip + 12);
    transport = ip + header_length;
    transport_length = (uint16_t)(total - header_length);
    if (ip[9] == 17 && transport_length >= 8) {
        uint16_t udp_length = read16(transport + 4);
        if (udp_length < 8 || udp_length > transport_length) return;
        if (read16(transport + 6) && transport_checksum(source, net_config.ip, 17, transport, udp_length) != 0) return;
        handle_dns(transport, udp_length, source);
    } else if (ip[9] == 6) {
        handle_tcp(transport, transport_length, source);
    }
}

static void poll_network(void)
{
    int32_t length;
    while ((length = e1000_receive_packet(receive, sizeof(receive))) > 0) {
        uint16_t type = read16(receive + 12);
        if (type == 0x0806) handle_arp(receive, (uint32_t)length);
        else if (type == 0x0800) handle_ip(receive, (uint32_t)length);
    }
}

static int32_t resolve_arp(uint32_t target)
{
    static const uint8_t broadcast[6] = { 255, 255, 255, 255, 255, 255 };
    if (arp_valid && arp_ip == target) return NET_OK;
    arp_valid = 0;
    arp_wait_ip = target;
    for (uint32_t attempt = 0; attempt < 3; attempt++) {
        uint32_t start;
        if (arp_send(1, broadcast, target) != NET_OK) return NET_IO_ERROR;
        start = timer_get_ticks();
        while ((uint32_t)(timer_get_ticks() - start) < 100) {
            poll_network();
            if (arp_valid && arp_ip == target) return NET_OK;
            __asm__ volatile ("hlt");
        }
    }
    return NET_ARP_TIMEOUT;
}

static int32_t parse_url(const char *input, struct Url *url)
{
    uint32_t h = 0;
    uint32_t authority = 0;
    uint32_t path = 0;
    uint32_t octets = 0;
    uint32_t number = 0;
    uint32_t dots = 0;
    uint8_t digits_only = 1;
    uint8_t digit = 0;
    if (input == 0 || *input == '\0') return NET_BAD_URL;
    url->secure = 0;
    if (input[0] == 'h' && input[1] == 't' && input[2] == 't' && input[3] == 'p' &&
        input[4] == 's' && input[5] == ':' && input[6] == '/' && input[7] == '/') { url->secure = 1; input += 8; }
    else if (input[0] == 'h' && input[1] == 't' && input[2] == 't' && input[3] == 'p' && input[4] == ':' && input[5] == '/' && input[6] == '/') input += 7;
    while (*input && *input != '/' && *input != ':') {
        char ch = *input++;
        if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
              (ch >= '0' && ch <= '9') || ch == '-' || ch == '.')) return NET_BAD_URL;
        if (h + 1 >= sizeof(url->host) || authority + 1 >= sizeof(url->authority)) return NET_BAD_URL;
        url->host[h++] = ch;
        url->authority[authority++] = ch;
    }
    if (h == 0 || url->host[0] == '.' || url->host[h - 1] == '.') return NET_BAD_URL;
    url->host[h] = '\0';
    url->port = url->secure ? 443 : 80;
    if (*input == ':') {
        uint32_t port = 0;
        uint8_t any = 0;
        url->authority[authority++] = *input++;
        while (*input >= '0' && *input <= '9') {
            if (authority + 1 >= sizeof(url->authority)) return NET_BAD_URL;
            port = port * 10U + (uint32_t)(*input - '0');
            if (port > 65535U) return NET_BAD_URL;
            url->authority[authority++] = *input++;
            any = 1;
        }
        if (!any || port == 0) return NET_BAD_URL;
        url->port = (uint16_t)port;
    }
    url->authority[authority] = '\0';
    if (*input == '\0') url->path[path++] = '/';
    else {
        if (*input != '/') return NET_BAD_URL;
        while (*input) {
            if ((uint8_t)*input < 33 || (uint8_t)*input > 126 || path + 1 >= sizeof(url->path)) return NET_BAD_URL;
            url->path[path++] = *input++;
        }
    }
    url->path[path] = '\0';
    for (uint32_t i = 0; i < h; i++) {
        char ch = url->host[i];
        if (ch >= '0' && ch <= '9') {
            digit = 1;
            number = number * 10U + (uint32_t)(ch - '0');
            if (number > 255U) digits_only = 0;
        } else if (ch == '.') {
            if (!digit || dots >= 3) digits_only = 0;
            octets = (octets << 8) | number;
            number = 0;
            digit = 0;
            dots++;
        } else digits_only = 0;
    }
    if (digits_only && dots == 3 && digit && number <= 255U) {
        url->numeric_ip = (octets << 8) | number;
        url->numeric = 1;
    } else url->numeric = 0;
    /* Only DNS names are verified; do not mistake DNS SANs for IP SANs. */
    if (url->secure && url->numeric) return NET_BAD_URL;
    return NET_OK;
}

static int32_t dns_resolve(const char *host, uint32_t *result)
{
    uint32_t pos = 12;
    uint32_t start = 0;
    uint32_t host_length = 0;
    uint16_t udp_length;
    while (host[host_length]) host_length++;
    for (uint32_t i = 0; i <= host_length; i++) {
        if (host[i] == '.' || host[i] == '\0') {
            uint32_t label = i - start;
            if (label == 0 || label > 63 || pos + label + 1 >= sizeof(payload) - 16) return NET_BAD_URL;
            payload[8 + pos++] = (uint8_t)label;
            for (uint32_t j = start; j < i; j++) payload[8 + pos++] = (uint8_t)host[j];
            start = i + 1;
        }
    }
    payload[8 + pos++] = 0;
    put16(payload + 8 + pos, 1);
    pos += 2;
    put16(payload + 8 + pos, 1);
    pos += 2;
    dns_question_length = pos - 12;
    for (uint32_t i = 0; i < dns_question_length; i++) dns_question[i] = payload[8 + 12 + i];
    dns_id = (uint16_t)(timer_get_ticks() ^ next_port ^ 0xA53CU);
    dns_port = next_port++;
    if (next_port < 49152) next_port = 49152;
    for (uint32_t i = 0; i < 12; i++) payload[8 + i] = 0;
    put16(payload + 8, dns_id);
    put16(payload + 10, 0x0100);
    put16(payload + 12, 1);
    udp_length = (uint16_t)(8 + pos);
    put16(payload, dns_port);
    put16(payload + 2, 53);
    put16(payload + 4, udp_length);
    put16(payload + 6, 0);
    dns_waiting = 1;
    dns_done = 0;
    dns_failed = 0;
    for (uint32_t attempt = 0; attempt < 2; attempt++) {
        uint32_t started;
        if (send_ip(net_config.dns, 17, payload, udp_length) != NET_OK) {
            dns_waiting = 0;
            return NET_IO_ERROR;
        }
        started = timer_get_ticks();
        while ((uint32_t)(timer_get_ticks() - started) < 200) {
            poll_network();
            if (dns_done) {
                dns_waiting = 0;
                if (dns_failed) return NET_DNS_ERROR;
                *result = dns_answer;
                return NET_OK;
            }
            __asm__ volatile ("hlt");
        }
    }
    dns_waiting = 0;
    return NET_DNS_TIMEOUT;
}

static uint32_t append_text(uint8_t *out, uint32_t offset, uint32_t capacity, const char *text)
{
    while (*text) {
        if (offset >= capacity) return capacity + 1;
        out[offset++] = (uint8_t)*text++;
    }
    return offset;
}

static int32_t https_sink(const uint8_t *data, uint32_t length, void *context)
{
    (void)context;
    http_bytes(data, length);
    return http.invalid || http.limit_reached || http.result->truncated ? -1 : 0;
}

static int32_t https_get_owned(const struct Url *url, uint32_t remote, struct NetHttpResult *result,
    uint8_t *body, uint32_t capacity, uint32_t request_length)
{
    int32_t detail = 0, status;
    crypto_wipe(&http, sizeof(http));
    http.result = result; http.body = body; http.body_capacity = capacity; http.strict = 1;
    status = tls12_exchange_ipv4_owned(remote, url->port, url->host, request, request_length, https_sink, 0, &detail);
    if (status || http.invalid || http.limit_reached || result->truncated || !http.header_complete ||
        (http.content_length_known && result->body_total != http.content_length) ||
        (http.chunked && !http.chunk_done)) {
        if (body && result->body_length) crypto_wipe(body, result->body_length);
        result->status[0] = 0; result->body_length = result->body_total = result->response_bytes = 0; result->truncated = 0;
        return status && !(status == TLS_PROBE_PROTOCOL && detail == -12) && !http.invalid && !http.limit_reached ? NET_TLS_ERROR : NET_HTTP_ERROR;
    }
    return NET_OK;
}

static int32_t net_http_get_into_inner(const char *url_text, struct NetHttpResult *result, uint8_t *body, uint32_t capacity)
{
    struct Url url;
    uint32_t remote;
    uint32_t next_hop;
    uint32_t start;
    uint32_t request_length = 0;
    uint32_t request_sequence;
    uint32_t last_send;
    uint32_t retries;
    int32_t status;
    if (result == 0 || (body == 0 && capacity != 0)) return NET_BAD_URL;
    result->status[0] = '\0';
    result->body_length = 0;
    result->body_total = 0;
    result->response_bytes = 0;
    result->truncated = 0;
    status = parse_url(url_text, &url);
    if (status != NET_OK) return status;
    if (e1000_status() != E1000_OK) return NET_NO_DEVICE;
    if (!e1000_link_up()) return NET_LINK_DOWN;
    e1000_get_mac(local_mac);
    while (e1000_receive_packet(receive, sizeof(receive)) > 0) {}
    arp_valid = 0;
    dns_waiting = 0;
    tcp.state = 0;
    if (url.numeric) remote = url.numeric_ip;
    else {
        status = resolve_arp(net_config.dns);
        if (status != NET_OK) return status;
        status = dns_resolve(url.host, &remote);
        if (status != NET_OK) return status;
    }
    next_hop = (remote & net_config.mask) == (net_config.ip & net_config.mask) ? remote : net_config.gateway;
    status = resolve_arp(next_hop);
    if (status != NET_OK) return status;
    request_length = append_text(request, request_length, sizeof(request), "GET ");
    request_length = append_text(request, request_length, sizeof(request), url.path);
    request_length = append_text(request, request_length, sizeof(request), " HTTP/1.0\r\nHost: ");
    request_length = append_text(request, request_length, sizeof(request), url.authority);
    request_length = append_text(request, request_length, sizeof(request), "\r\nUser-Agent: LumoOS/0.2\r\nConnection: close\r\n\r\n");
    if (request_length > sizeof(request)) return NET_BAD_URL;
    if (url.secure) return https_get_owned(&url, remote, result, body, capacity, request_length);
    tcp.stream_mode = 0;
    tcp.remote_ip = remote;
    tcp.remote_port = url.port;
    tcp.local_port = next_port++;
    if (next_port < 49152) next_port = 49152;
    tcp.iss = 0x57A00000U ^ (timer_get_ticks() * 1021U) ^ ((uint32_t)tcp.local_port << 8);
    tcp.snd_una = tcp.iss;
    tcp.snd_nxt = tcp.iss + 1U;
    tcp.rcv_nxt = 0;
    tcp.peer_fin = 0;
    tcp.reset = 0;
    tcp.state = 1;
    http.result = result;
    http.body = body;
    http.body_capacity = capacity;
    http.header_length = 0;
    http.content_length = 0;
    http.content_length_known = 0;
    http.header_complete = 0;
    http.invalid = 0;
    http.limit_reached = 0;
    http.chunked = 0;
    http.chunk_phase = 0;
    http.chunk_digits = 0;
    http.chunk_done = 0;
    http.strict = 0;
    http.chunk_value = 0;
    http.chunk_remaining = 0;
    http.trailer_length = 0;
    http.location[0] = 0;
    http.location_seen = http.location_invalid = 0;
    for (uint32_t attempt = 0; attempt < 3 && tcp.state == 1; attempt++) {
        if (tcp_send(tcp.iss, 0x02, 0, 0) != NET_OK) { tcp.state = 0; return NET_IO_ERROR; }
        start = timer_get_ticks();
        while (tcp.state == 1 && !tcp.reset && (uint32_t)(timer_get_ticks() - start) < 100) {
            poll_network();
            if (tcp.state == 1 && !tcp.reset) __asm__ volatile ("hlt");
        }
        if (tcp.reset) { tcp.state = 0; return NET_TCP_RESET; }
    }
    if (tcp.state != 2) { tcp.state = 0; return NET_TCP_TIMEOUT; }
    request_sequence = tcp.snd_nxt;
    tcp.snd_nxt += request_length;
    tcp.last_progress = timer_get_ticks();
    if (tcp_send(request_sequence, 0x18, request, (uint16_t)request_length) != NET_OK) { tcp.state = 0; return NET_IO_ERROR; }
    last_send = timer_get_ticks();
    retries = 0;
    while (!tcp.peer_fin && !http.invalid && !http.limit_reached &&
           !(http.header_complete && ((http.content_length_known && result->body_total >= http.content_length) ||
                                       (http.chunked && http.chunk_done)))) {
        poll_network();
        if (tcp.reset) { tcp.state = 0; return NET_TCP_RESET; }
        if ((int32_t)(tcp.snd_nxt - tcp.snd_una) > 0 && (uint32_t)(timer_get_ticks() - last_send) >= 100) {
            uint32_t acknowledged = tcp.snd_una - request_sequence;
            if (acknowledged > request_length || retries++ >= 3 ||
                tcp_send(tcp.snd_una, 0x18, request + acknowledged, (uint16_t)(request_length - acknowledged)) != NET_OK) {
                tcp.state = 0;
                return NET_TCP_TIMEOUT;
            }
            last_send = timer_get_ticks();
        }
        if ((uint32_t)(timer_get_ticks() - tcp.last_progress) >= 500) { tcp.state = 0; return NET_TCP_TIMEOUT; }
        if (!tcp.peer_fin && !http.invalid && !http.limit_reached &&
            !(http.header_complete && ((http.content_length_known && result->body_total >= http.content_length) ||
                                       (http.chunked && http.chunk_done)))) __asm__ volatile ("hlt");
    }
    if (http.invalid || !http.header_complete) {
        (void)tcp_send(tcp.snd_nxt, 0x14, 0, 0);
        tcp.state = 0;
        return NET_HTTP_ERROR;
    }
    if (http.limit_reached) {
        (void)tcp_send(tcp.snd_nxt, 0x14, 0, 0);
        tcp.state = 0;
        return NET_OK;
    }
    if (tcp.peer_fin && ((http.content_length_known && result->body_total < http.content_length) ||
                         (http.chunked && !http.chunk_done))) {
        (void)tcp_send(tcp.snd_nxt, 0x14, 0, 0);
        tcp.state = 0;
        return NET_HTTP_ERROR;
    }
    request_sequence = tcp.snd_nxt++;
    if (tcp_send(request_sequence, 0x11, 0, 0) != NET_OK) { tcp.state = 0; return NET_IO_ERROR; }
    start = timer_get_ticks();
    last_send = start;
    while ((uint32_t)(timer_get_ticks() - start) < 200 && (!tcp.peer_fin || tcp.snd_una != tcp.snd_nxt)) {
        poll_network();
        if (tcp.reset) break;
        if (tcp.snd_una != tcp.snd_nxt && (uint32_t)(timer_get_ticks() - last_send) >= 100) {
            (void)tcp_send(request_sequence, 0x11, 0, 0);
            last_send = timer_get_ticks();
        }
        __asm__ volatile ("hlt");
    }
    tcp.state = 0;
    return NET_OK;
}

int32_t net_http_get_into(const char *url_text, struct NetHttpResult *result, uint8_t *body, uint32_t capacity)
{
    int32_t status;
    if (!url_text && !result && !body && !capacity) return NET_LOCATION_API;
    if (__sync_lock_test_and_set(&net_owner, 1U)) return NET_BUSY;
    status = net_http_get_into_inner(url_text, result, body, capacity);
    __sync_lock_release(&net_owner);
    return status;
}

int32_t net_http_get_location(const char *url_text, struct NetHttpResult *result, uint8_t *body,
    uint32_t capacity, char *location, uint32_t location_capacity)
{
    int32_t status;
    uint32_t length = 0;
    if (!url_text && !result && !body && !capacity && !location && location_capacity == 7U) return NET_IMAGE_CODEC_API;
    if (!url_text && !result && !body && !capacity && !location && location_capacity == 6U) return NET_BROWSER_WORKSPACE_API;
    if (!url_text && !result && !body && !capacity && !location && location_capacity == 5U) return NET_SCREEN_SIZE_API;
    if (!url_text && !result && !body && !capacity && !location && location_capacity == 4U) return NET_CONFIG_API;
    if (!url_text && !result && !body && !capacity && !location && location_capacity == 3U) return NET_CLOCK_API;
    if (!url_text && !result && !body && !capacity && !location && location_capacity == 2U) return NET_FS_STAT_API;
    if (!url_text && !result && !body && !capacity && !location && location_capacity == 1U) return NET_EDIT_API;
    if (!url_text && !result && !body && !capacity && !location && !location_capacity) return NET_DOWNLOAD_API;
    if (!location || !location_capacity) return NET_INVALID;
    location[0] = 0;
    if (__sync_lock_test_and_set(&net_owner, 1U)) return NET_BUSY;
    status = net_http_get_into_inner(url_text, result, body, capacity);
    if (status == NET_OK && !http.invalid && !http.limit_reached && !result->truncated && http.location_seen && !http.location_invalid) {
        while (length < sizeof(http.location) && http.location[length]) length++;
        if (length < location_capacity && length < sizeof(http.location)) {
            for (uint32_t i = 0; i <= length; i++) location[i] = http.location[i];
        }
    }
    __sync_lock_release(&net_owner);
    return status;
}

void net_stream_abort(void)
{
    if (!stream_owned) return;
    if (tcp.state == 2 && !tcp.reset) (void)tcp_send(tcp.snd_nxt, 0x14, 0, 0);
    tcp.state = 0; tcp.stream_mode = 0;
    crypto_wipe(stream_buffer, sizeof(stream_buffer));
    stream_head = 0; stream_count = 0; stream_owned = 0;
    if (stream_releases_owner) { stream_releases_owner = 0; __sync_lock_release(&net_owner); }
}

static int32_t net_stream_open_inner(uint32_t address, uint16_t port, uint8_t already_owned)
{
    uint8_t random[6];
    uint32_t next_hop, started;
    int32_t status;
    if (!address || !port || address == 0xffffffffU) return NET_INVALID;
    if (!already_owned && __sync_lock_test_and_set(&net_owner, 1U)) return NET_BUSY;
    stream_releases_owner = !already_owned;
    stream_owned = 1;
    tcp.state = 0; tcp.stream_mode = 0;
    stream_head = 0; stream_count = 0;
    if (crypto_random(random, sizeof(random))) { status = NET_RANDOM_UNAVAILABLE; goto fail; }
    if (e1000_status() != E1000_OK) { status = NET_NO_DEVICE; goto fail; }
    if (!e1000_link_up()) { status = NET_LINK_DOWN; goto fail; }
    e1000_get_mac(local_mac);
    while (e1000_receive_packet(receive, sizeof(receive)) > 0) {}
    arp_valid = 0; dns_waiting = 0;
    next_hop = (address & net_config.mask) == (net_config.ip & net_config.mask) ? address : net_config.gateway;
    status = resolve_arp(next_hop);
    if (status != NET_OK) goto fail;
    tcp.stream_mode = 1; tcp.remote_ip = address; tcp.remote_port = port;
    tcp.local_port = (uint16_t)(49152U + ((((uint32_t)random[4] << 8) | random[5]) & 16383U));
    tcp.iss = ((uint32_t)random[0] << 24) | ((uint32_t)random[1] << 16) | ((uint32_t)random[2] << 8) | random[3];
    crypto_wipe(random, sizeof(random));
    tcp.snd_una = tcp.iss; tcp.snd_nxt = tcp.iss + 1U; tcp.rcv_nxt = 0;
    tcp.peer_fin = 0; tcp.reset = 0; tcp.peer_window = 0; tcp.state = 1;
    for (uint32_t attempt = 0; attempt < 3U && tcp.state == 1; attempt++) {
        if (tcp_send(tcp.iss, 0x02, 0, 0) != NET_OK) { status = NET_IO_ERROR; goto fail; }
        started = timer_get_ticks();
        while (tcp.state == 1 && !tcp.reset && (uint32_t)(timer_get_ticks() - started) < 100U) {
            poll_network();
            if (tcp.state == 1 && !tcp.reset) __asm__ volatile ("hlt");
        }
        if (tcp.reset) { status = NET_TCP_RESET; goto fail; }
    }
    if (tcp.state != 2) { status = NET_TCP_TIMEOUT; goto fail; }
    return NET_OK;
fail:
    crypto_wipe(random, sizeof(random));
    net_stream_abort();
    return status;
}

int32_t net_stream_open_ipv4(uint32_t address, uint16_t port)
{
    return net_stream_open_inner(address, port, 0);
}

int32_t net_stream_open_ipv4_owned(uint32_t address, uint16_t port)
{
    return net_stream_open_inner(address, port, 1);
}

int32_t net_stream_write(const uint8_t *data, uint32_t length)
{
    uint32_t offset = 0, started, last_send, retries, sequence, chunk;
    if (!stream_owned || tcp.state != 2) return NET_INVALID;
    if ((length && !data) || length > 65536U) return NET_INVALID;
    started = timer_get_ticks();
    while (offset < length) {
        if (tcp.reset) return NET_TCP_RESET;
        if (tcp.peer_fin) return NET_TCP_CLOSED;
        if ((uint32_t)(timer_get_ticks() - started) >= 1000U) return NET_TCP_TIMEOUT;
        if (!tcp.peer_window) {
            poll_network();
            if (!tcp.peer_window && !tcp.reset && !tcp.peer_fin) __asm__ volatile ("hlt");
            continue;
        }
        chunk = length - offset;
        if (chunk > STREAM_TX_SEGMENT) chunk = STREAM_TX_SEGMENT;
        if (chunk > tcp.peer_window) chunk = tcp.peer_window;
        sequence = tcp.snd_nxt; tcp.snd_nxt += chunk;
        if (tcp_send(sequence, 0x18, data + offset, (uint16_t)chunk) != NET_OK) return NET_IO_ERROR;
        last_send = timer_get_ticks(); retries = 0;
        while ((int32_t)(tcp.snd_nxt - tcp.snd_una) > 0) {
            uint32_t acknowledged;
            poll_network();
            if (tcp.reset) return NET_TCP_RESET;
            if (tcp.peer_fin) return NET_TCP_CLOSED;
            if ((uint32_t)(timer_get_ticks() - started) >= 1000U) return NET_TCP_TIMEOUT;
            if ((uint32_t)(timer_get_ticks() - last_send) >= 100U) {
                acknowledged = tcp.snd_una - sequence;
                if (acknowledged > chunk || retries++ >= 3U ||
                    tcp_send(tcp.snd_una, 0x18, data + offset + acknowledged, (uint16_t)(chunk - acknowledged)) != NET_OK) return NET_TCP_TIMEOUT;
                last_send = timer_get_ticks();
            }
            if ((int32_t)(tcp.snd_nxt - tcp.snd_una) > 0) __asm__ volatile ("hlt");
        }
        offset += chunk;
    }
    return NET_OK;
}

int32_t net_stream_read(uint8_t *data, uint32_t capacity, uint32_t timeout_ticks)
{
    uint32_t started, n;
    if (!stream_owned || tcp.state != 2 || !data || !capacity || !timeout_ticks || timeout_ticks > 1000U) return NET_INVALID;
    started = timer_get_ticks();
    while (!stream_count) {
        poll_network();
        if (tcp.reset) return NET_TCP_RESET;
        if (stream_count) break;
        if (tcp.peer_fin) return NET_TCP_CLOSED;
        if ((uint32_t)(timer_get_ticks() - started) >= timeout_ticks) return NET_TCP_TIMEOUT;
        __asm__ volatile ("hlt");
    }
    n = capacity < stream_count ? capacity : stream_count;
    for (uint32_t i = 0; i < n; i++) {
        data[i] = stream_buffer[stream_head]; stream_buffer[stream_head] = 0;
        stream_head = (stream_head + 1U) % STREAM_RX_CAPACITY; stream_count--;
    }
    if (tcp_send(tcp.snd_nxt, 0x10, 0, 0) != NET_OK) return NET_IO_ERROR;
    return (int32_t)n;
}

int32_t net_http_get(const char *url, struct NetHttpResult *result)
{
    if (result == 0) return NET_BAD_URL;
    return net_http_get_into(url, result, result->body, sizeof(result->body));
}
