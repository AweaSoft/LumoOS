#include <stdint.h>
#include "app_window.h"

#define INK 0x00132218U
#define GREEN 0x002B5735U
#define CREAM 0x00F5F5DEU
#define GOLD 0x00FFD700U
#define WHITE 0x00FFFDF0U
#define LIGHT 0x00BDD9A9U
#define PAGE_LIMIT 16384U
#define LINE_LIMIT 2048U
#define COLUMNS 52U
#define ROWS 22U
#define ADDRESS_LIMIT 127U

static const struct LxeApi *api;
static struct AppWindow window;
static struct NetHttpResult response;
static uint8_t html[PAGE_LIMIT];
static char text[PAGE_LIMIT + 1];
static uint16_t line_start[LINE_LIMIT];
static uint8_t line_length[LINE_LIMIT];
static char address[ADDRESS_LIMIT + 1];
static char status[59];
static uint32_t address_length;
static uint32_t text_length;
static uint32_t line_count;
static uint32_t first_line;
static uint8_t select_address;
static uint8_t layout_truncated;

static void copy_text(char *destination, uint32_t capacity, const char *source)
{
    uint32_t i = 0;
    if (capacity == 0) return;
    while (i + 1 < capacity && source[i]) {
        destination[i] = source[i];
        i++;
    }
    destination[i] = '\0';
}

static char lower(char ch)
{
    if (ch >= 'A' && ch <= 'Z') return (char)(ch - 'A' + 'a');
    return ch;
}

static int name_is(uint32_t start, uint32_t length, const char *name)
{
    uint32_t i = 0;
    while (i < length && name[i] && lower((char)html[start + i]) == name[i]) i++;
    return i == length && name[i] == '\0';
}

static void append_char(char ch)
{
    if (text_length < PAGE_LIMIT) text[text_length++] = ch;
    else layout_truncated = 1;
}

static void append_space(void)
{
    if (text_length && text[text_length - 1] != ' ' && text[text_length - 1] != '\n') append_char(' ');
}

static void append_break(void)
{
    while (text_length && text[text_length - 1] == ' ') text_length--;
    if (text_length && text[text_length - 1] != '\n') append_char('\n');
}

static int entity(uint32_t start, uint32_t length, uint8_t *value)
{
    uint32_t number = 0;
    uint32_t i;
    uint32_t base = 10;
    if (length == 3 && html[start] == 'a' && html[start + 1] == 'm' && html[start + 2] == 'p') *value = '&';
    else if (length == 2 && html[start] == 'l' && html[start + 1] == 't') *value = '<';
    else if (length == 2 && html[start] == 'g' && html[start + 1] == 't') *value = '>';
    else if (length == 4 && html[start] == 'q' && html[start + 1] == 'u' && html[start + 2] == 'o' && html[start + 3] == 't') *value = '"';
    else if (length == 4 && html[start] == 'a' && html[start + 1] == 'p' && html[start + 2] == 'o' && html[start + 3] == 's') *value = '\'';
    else if (length == 4 && html[start] == 'n' && html[start + 1] == 'b' && html[start + 2] == 's' && html[start + 3] == 'p') *value = ' ';
    else if (length > 1 && html[start] == '#') {
        i = 1;
        if (i < length && (html[start + i] == 'x' || html[start + i] == 'X')) { base = 16; i++; }
        if (i == length) return 0;
        for (; i < length; i++) {
            uint8_t ch = html[start + i];
            uint32_t digit;
            if (ch >= '0' && ch <= '9') digit = ch - '0';
            else if (base == 16 && ch >= 'a' && ch <= 'f') digit = ch - 'a' + 10U;
            else if (base == 16 && ch >= 'A' && ch <= 'F') digit = ch - 'A' + 10U;
            else return 0;
            if (digit >= base || number > (0x10FFFFU - digit) / base) return 0;
            number = number * base + digit;
        }
        *value = number == 160 ? ' ' : (number >= 32 && number <= 126 ? (uint8_t)number : '?');
    } else return 0;
    return 1;
}

static int block_tag(uint32_t start, uint32_t length)
{
    return name_is(start, length, "p") || name_is(start, length, "br") ||
           name_is(start, length, "div") || name_is(start, length, "li") ||
           name_is(start, length, "ul") || name_is(start, length, "ol") ||
           name_is(start, length, "h1") || name_is(start, length, "h2") ||
           name_is(start, length, "h3") || name_is(start, length, "h4") ||
           name_is(start, length, "h5") || name_is(start, length, "h6") ||
           name_is(start, length, "tr") || name_is(start, length, "section") ||
           name_is(start, length, "article") || name_is(start, length, "pre") ||
           name_is(start, length, "hr");
}

static void parse_html(uint32_t length)
{
    uint32_t i = 0;
    uint8_t hidden = 0;
    text_length = 0;
    layout_truncated = 0;
    while (i < length) {
        uint8_t ch = html[i];
        if (ch == '<') {
            uint32_t name_start;
            uint32_t name_length;
            uint8_t closing = 0;
            uint8_t quote = 0;
            if (hidden && (i + 1 >= length || html[i + 1] != '/')) { i++; continue; }
            if (i + 3 < length && html[i + 1] == '!' && html[i + 2] == '-' && html[i + 3] == '-') {
                i += 4;
                while (i + 2 < length && !(html[i] == '-' && html[i + 1] == '-' && html[i + 2] == '>')) i++;
                if (i + 2 < length) i += 3;
                else i = length;
                continue;
            }
            i++;
            if (i < length && html[i] == '/') { closing = 1; i++; }
            while (i < length && (html[i] == ' ' || html[i] == '\t' || html[i] == '\n' || html[i] == '\r')) i++;
            name_start = i;
            while (i < length && ((html[i] >= 'a' && html[i] <= 'z') ||
                   (html[i] >= 'A' && html[i] <= 'Z') || (html[i] >= '0' && html[i] <= '9'))) i++;
            name_length = i - name_start;
            while (i < length) {
                uint8_t current = html[i++];
                if (quote) { if (current == quote) quote = 0; }
                else if (current == '\'' || current == '"') quote = current;
                else if (current == '>') break;
            }
            if (hidden) {
                if (closing && ((hidden == 1 && name_is(name_start, name_length, "script")) ||
                                (hidden == 2 && name_is(name_start, name_length, "style")) ||
                                (hidden == 3 && name_is(name_start, name_length, "head")))) hidden = 0;
            } else if (!closing && name_is(name_start, name_length, "script")) hidden = 1;
            else if (!closing && name_is(name_start, name_length, "style")) hidden = 2;
            else if (!closing && name_is(name_start, name_length, "head")) hidden = 3;
            else if (block_tag(name_start, name_length)) append_break();
            continue;
        }
        i++;
        if (hidden) continue;
        if (ch == '&') {
            uint32_t end = i;
            uint8_t decoded;
            while (end < length && end - i < 12 && html[end] != ';' && html[end] != '&' && html[end] != '<' && html[end] > 32) end++;
            if (end < length && html[end] == ';' && entity(i, end - i, &decoded)) {
                ch = decoded;
                i = end + 1;
            }
        }
        if (ch == ' ' || ch == '\n' || ch == '\r' || ch == '\t' || ch == '\f') append_space();
        else if (ch >= 32 && ch <= 126) append_char((char)ch);
        else if (ch >= 128) append_char('?');
    }
    while (text_length && (text[text_length - 1] == ' ' || text[text_length - 1] == '\n')) text_length--;
    text[text_length] = '\0';
}

static void wrap_text(void)
{
    uint32_t position = 0;
    line_count = 0;
    first_line = 0;
    while (position < text_length) {
        uint32_t start;
        uint32_t end;
        uint32_t last_space = 0;
        while (position < text_length && (text[position] == ' ' || text[position] == '\n')) position++;
        if (position == text_length) break;
        if (line_count >= LINE_LIMIT) { layout_truncated = 1; break; }
        start = position;
        end = start;
        while (end < text_length && text[end] != '\n' && end - start < COLUMNS) {
            if (text[end] == ' ') last_space = end;
            end++;
        }
        if (end < text_length && text[end] != '\n' && text[end] != ' ' && end - start == COLUMNS && last_space > start) end = last_space;
        line_start[line_count] = (uint16_t)start;
        line_length[line_count] = (uint8_t)(end - start);
        while (line_length[line_count] && text[start + line_length[line_count] - 1] == ' ') line_length[line_count]--;
        line_count++;
        position = end;
    }
}

static void draw(void)
{
    int32_t x = window.x;
    int32_t y = window.y;
    char line[COLUMNS + 1];
    uint32_t visible = address_length > 48 ? address_length - 48 : 0;
    api->gui_rect(x + 5, y + 5, 760, 590, INK);
    api->gui_rect(x, y, 760, 590, GOLD);
    api->gui_rect(x + 4, y + 4, 752, 582, CREAM);
    api->gui_rect(x + 8, y + 8, 744, 38, GREEN);
    api->gui_draw_text(x + 20, y + 20, "Libo Browser", WHITE);
    api->gui_rect(x + 714, y + 13, 32, 28, GOLD);
    api->gui_draw_text(x + 724, y + 20, "X", INK);
    api->gui_rect(x + 16, y + 55, 590, 34, WHITE);
    api->gui_draw_text(x + 22, y + 65, address + visible, INK);
    api->gui_rect(x + 612, y + 55, 58, 34, GOLD);
    api->gui_draw_text(x + 624, y + 65, "Go", INK);
    api->gui_rect(x + 676, y + 55, 68, 34, LIGHT);
    api->gui_draw_text(x + 681, y + 65, "Clear", INK);
    api->gui_rect(x + 16, y + 100, 664, 410, WHITE);
    api->gui_rect(x + 690, y + 100, 54, 34, LIGHT);
    api->gui_draw_text(x + 699, y + 110, "UP", INK);
    api->gui_rect(x + 690, y + 476, 54, 34, LIGHT);
    api->gui_draw_text(x + 693, y + 486, "DOWN", INK);
    api->gui_rect(x + 710, y + 142, 12, 326, LIGHT);
    if (line_count > ROWS) {
        uint32_t thumb_height = 326U * ROWS / line_count;
        uint32_t thumb_y;
        if (thumb_height < 12) thumb_height = 12;
        thumb_y = (326U - thumb_height) * first_line / (line_count - ROWS);
        api->gui_rect(x + 710, y + 142 + (int32_t)thumb_y, 12, (int32_t)thumb_height, GREEN);
    } else api->gui_rect(x + 710, y + 142, 12, 326, GREEN);
    for (uint32_t r = 0; r < ROWS && first_line + r < line_count; r++) {
        uint32_t index = first_line + r;
        uint32_t n = line_length[index];
        for (uint32_t i = 0; i < n; i++) line[i] = text[line_start[index] + i];
        line[n] = '\0';
        api->gui_draw_text(x + 23, y + 106 + (int32_t)r * 18, line, INK);
    }
    api->gui_rect(x + 16, y + 522, 728, 24, LIGHT);
    api->gui_draw_text(x + 20, y + 527, status, INK);
    api->gui_draw_text(x + 18, y + 558, "ENTER OR GO  |  UP/DOWN: SCROLL  |  ESC: CLOSE", GREEN);
    api->gui_present();
}

static const char *error_text(int32_t result)
{
    if (result == NET_BAD_URL) return "Invalid URL or HTTPS not supported";
    if (result == NET_NO_DEVICE) return "E1000 unavailable";
    if (result == NET_LINK_DOWN) return "Network link down";
    if (result == NET_ARP_TIMEOUT) return "ARP timeout";
    if (result == NET_DNS_TIMEOUT) return "DNS timeout";
    if (result == NET_DNS_ERROR) return "DNS lookup failed";
    if (result == NET_TCP_TIMEOUT) return "TCP timeout";
    if (result == NET_TCP_RESET) return "Connection refused or reset";
    if (result == NET_HTTP_ERROR) return "Invalid or incomplete HTTP response";
    return "Network I/O error";
}

static void load_page(void)
{
    int32_t result;
    copy_text(status, sizeof(status), "Loading...");
    draw();
    result = api->http_get(address, &response, html, sizeof(html));
    first_line = 0;
    line_count = 0;
    text_length = 0;
    if (result != NET_OK) {
        copy_text(status, sizeof(status), error_text(result));
        draw();
        return;
    }
    parse_html(response.body_length);
    wrap_text();
    copy_text(status, sizeof(status), response.status);
    if (response.truncated || layout_truncated) {
        uint32_t end = 0;
        const char *suffix = " [TRUNCATED]";
        while (status[end] && end < sizeof(status) - 1) end++;
        for (uint32_t i = 0; suffix[i] && end + 1 < sizeof(status); i++) status[end++] = suffix[i];
        status[end] = '\0';
    }
    if (line_count == 0) {
        copy_text(text, sizeof(text), "No displayable text");
        text_length = 19;
        wrap_text();
    }
    draw();
}

void app_main(const struct LxeApi *functions, const char *argument)
{
    int32_t x;
    int32_t y;
    uint32_t buttons;
    (void)argument;
    api = functions;
    window = (struct AppWindow){ 130, 70, 760, 590, 714, 13, 32, 28, 0, 0, api->gui_get_mouse_buttons(), 0 };
    copy_text(address, sizeof(address), "example.com");
    address_length = 11;
    select_address = 1;
    text_length = 0;
    line_count = 0;
    first_line = 0;
    copy_text(status, sizeof(status), "Loading...");
    load_page();
    for (;;) {
        int32_t key = api->gui_get_key();
        if (key == 27) break;
        while (api->gui_get_mouse_event(&x, &y, &buttons)) {
            int press = (buttons & 1U) && !(window.previous_buttons & 1U);
            int32_t local_x;
            int32_t local_y;
            if (window_mouse(&window, api, x, y, buttons)) draw();
            if (!press) continue;
            if (window_close_hit(&window, x, y)) return;
            local_x = x - window.x;
            local_y = y - window.y;
            if (local_y >= 55 && local_y < 89 && local_x >= 16 && local_x < 606) {
                select_address = 1;
            } else if (local_y >= 55 && local_y < 89 && local_x >= 612 && local_x < 670) {
                select_address = 0;
                load_page();
            } else if (local_y >= 55 && local_y < 89 && local_x >= 676 && local_x < 744) {
                address[0] = '\0';
                address_length = 0;
                select_address = 0;
                draw();
            } else if (local_x >= 690 && local_x < 744 && local_y >= 100 && local_y < 134) {
                if (first_line) first_line--;
                draw();
            } else if (local_x >= 690 && local_x < 744 && local_y >= 476 && local_y < 510) {
                if (first_line + ROWS < line_count) first_line++;
                draw();
            }
        }
        if (key == 10) {
            select_address = 0;
            load_page();
        } else if (key == 8) {
            if (select_address) { address_length = 0; select_address = 0; }
            else if (address_length) address_length--;
            address[address_length] = '\0';
            draw();
        } else if (key >= 33 && key <= 126) {
            if (select_address) { address_length = 0; select_address = 0; }
            if (address_length < ADDRESS_LIMIT) {
                address[address_length++] = (char)key;
                address[address_length] = '\0';
            }
            draw();
        }
        api->gui_idle();
    }
}
