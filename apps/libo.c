#include <stdint.h>
#include "app_window.h"
#include "text_edit.h"
#include "imagecodec.h"
#include "../gui/font.h"
#include "libo_cyrillic.h"

#define INK 0x00132218U
#define GREEN 0x002B5735U
#define CREAM 0x00F5F5DEU
#define GOLD 0x00FFD700U
#define WHITE 0x00FFFDF0U
#define LIGHT 0x00BDD9A9U
#define PAGE_LIMIT 16384U
#define LINE_LIMIT 512U
#define LINK_LIMIT 8U
#define LINK_COLOR 0x002751B0U
#define IMAGE_LIMIT 2U
#define IMAGE_SLOT 8192U
#define IMAGE_DIMENSION 48U
#define COLUMNS 52U
#define ROWS 22U
#define ADDRESS_LIMIT 127U
#define REDIRECT_LIMIT 5U
#define LIBO_LIST_LIMIT 6U
#define LIBO_STORE_PATH "/LiboData.dat"
#define REDIRECT_INVALID (-101)
#define REDIRECT_LOOP (-102)
#define REDIRECT_DOWNGRADE (-103)
#define REDIRECT_NEEDS_KERNEL (-104)

static const struct LxeApi *api;
static struct AppWindow window;
static struct NetHttpResult response;
#if __STDC_HOSTED__
static uint8_t host_browser_workspace[65536];
static uint8_t *html = host_browser_workspace;
#else
static uint8_t *html;
#endif
static char text[PAGE_LIMIT + 1];
static uint8_t styles[PAGE_LIMIT / 2U];
static uint16_t link_start[LINK_LIMIT], link_end[LINK_LIMIT];
static char links[LINK_LIMIT][ADDRESS_LIMIT + 1];
static uint8_t link_count, current_link, current_heading, bold_depth;
struct ImageInfo {
    char src[ADDRESS_LIMIT + 1];
    uint16_t position, width, height, stride;
    uint32_t offset, length;
    uint8_t top_down, ready, decoded;
};
static struct ImageInfo images[IMAGE_LIMIT];
static uint8_t image_count;
static uint16_t line_start[LINE_LIMIT];
static uint8_t line_length[LINE_LIMIT];
static char address[ADDRESS_LIMIT + 1];
static char status[59];
static uint32_t address_length;
static uint32_t text_length;
static uint32_t line_count;
static uint32_t first_line;
static struct TextEdit address_editor;
static uint8_t clipboard_available;
static uint8_t layout_truncated;
static uint8_t location_api_available;
static uint8_t download_api_available;
static uint8_t pending_download;
static uint8_t *download_data;
static struct LiboStore {
    char magic[8];
    uint8_t histories, bookmarks;
    char history[LIBO_LIST_LIMIT][ADDRESS_LIMIT + 1];
    char bookmark[LIBO_LIST_LIMIT][ADDRESS_LIMIT + 1];
    uint8_t extra;
} store;
static char last_loaded[ADDRESS_LIMIT + 1];
static uint8_t store_writable, store_exists, store_ready, list_mode, loading;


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

static uint8_t style_at(uint32_t pos)
{
    return (uint8_t)((styles[pos / 2U] >> ((pos & 1U) * 4U)) & 15U);
}

static uint8_t link_at(uint32_t pos)
{
    for (uint32_t i = 0; i < link_count; i++) if (pos >= link_start[i] && pos < link_end[i]) return (uint8_t)(i + 1U);
    return 0;
}

static uint8_t css_character_style(uint32_t position);
static void css_append(uint32_t position);
static void append_char(char ch)
{
    if (text_length < PAGE_LIMIT) {
        uint32_t shift = (text_length & 1U) * 4U;
        uint8_t value = (uint8_t)((current_heading << 1) | css_character_style(text_length));
        styles[text_length / 2U] = (uint8_t)((styles[text_length / 2U] & ~(15U << shift)) | (value << shift));
        css_append(text_length);
        text[text_length++] = ch;
    }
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

static uint8_t map_codepoint(uint32_t code)
{
    if (code >= 0x410U && code <= 0x44fU) return (uint8_t)(128U + code - 0x410U);
    if (code == 0x401U) return 192U;
    if (code == 0x451U) return 193U;
    if (code == 0xa0U) return ' ';
    if (code == 0x2013U || code == 0x2014U) return '-';
    if (code == 0x2018U || code == 0x2019U) return 39U;
    if (code == 0x201cU || code == 0x201dU) return 34U;
    if (code >= 32U && code <= 126U) return (uint8_t)code;
    if (code == 0xfeffU) return 0;
    return '?';
}

static uint32_t utf8_codepoint(uint8_t first, uint32_t *position, uint32_t length)
{
    uint32_t code, count, minimum, start = *position;
    if (first >= 0xc2U && first <= 0xdfU) { count = 1; code = first & 31U; minimum = 0x80U; }
    else if (first >= 0xe0U && first <= 0xefU) { count = 2; code = first & 15U; minimum = 0x800U; }
    else if (first >= 0xf0U && first <= 0xf4U) { count = 3; code = first & 7U; minimum = 0x10000U; }
    else return 0xfffdU;
    if (count > length - start) return 0xfffdU;
    for (uint32_t j = 0; j < count; j++) {
        uint8_t next = html[start + j];
        if ((next & 0xc0U) != 0x80U) return 0xfffdU;
        code = (code << 6) | (next & 63U);
    }
    if (code < minimum || code > 0x10ffffU || (code >= 0xd800U && code <= 0xdfffU)) return 0xfffdU;
    *position = start + count;
    return code;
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
        *value = map_codepoint(number);
    } else return 0;
    return 1;
}

static uint8_t attribute(uint32_t start, uint32_t end, const char *wanted, char *out, uint32_t capacity)
{
    uint32_t i = start;
    if (!capacity) return 0;
    while (i < end) {
        uint32_t n, p, v, used = 0;
        uint8_t q = 0;
        while (i < end && (html[i] <= 32 || html[i] == '/')) i++;
        n = i;
        while (i < end && html[i] > 32 && html[i] != '=' && html[i] != '>' && html[i] != '/') i++;
        if (i == n) { i++; continue; }
        p = i;
        while (i < end && html[i] <= 32) i++;
        if (i >= end || html[i] != '=') continue;
        i++;
        while (i < end && html[i] <= 32) i++;
        if (i < end && (html[i] == 39 || html[i] == 34)) q = html[i++];
        v = i;
        while (i < end && (q ? html[i] != q : html[i] > 32 && html[i] != '>')) i++;
        if (name_is(n, p - n, wanted)) {
            while (v < i) {
                uint8_t c = html[v++];
                if (c == '&') {
                    uint32_t e = v; uint8_t decoded;
                    while (e < i && e - v < 12 && html[e] != ';') e++;
                    if (e < i && html[e] == ';' && entity(v, e - v, &decoded)) { c = decoded; v = e + 1; }
                }
                if (c <= 32 || c >= 127 || used + 1 >= capacity) return 0;
                out[used++] = (char)c;
            }
            out[used] = 0;
            return used != 0;
        }
        if (q && i < end) i++;
    }
    return 0;
}

#include "libo_css.h"

static uint8_t css_character_style(uint32_t position)
{
    (void)position;
    return css_current.bold ? css_current.bold == 2 : bold_depth != 0;
}
static void css_append(uint32_t position) { html[PAGE_LIMIT + position] = css_current_index; }

static void paragraph_break(void)
{
    append_break();
    if (text_length && text[text_length - 1] == '\n' && (text_length < 2 || text[text_length - 2] != '\n')) append_char('\n');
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
    css_collect(length);
    css_reset();
    text_length = 0;
    layout_truncated = 0;
    current_link = current_heading = bold_depth = link_count = image_count = 0;
    while (i < length) {
        uint8_t ch = html[i];
        if (ch == '<') {
            uint32_t name_start;
            uint32_t name_length, attr_start, attr_end;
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
            attr_start = i;
            while (i < length) {
                uint8_t current = html[i++];
                if (quote) { if (current == quote) quote = 0; }
                else if (current == '\'' || current == '"') quote = current;
                else if (current == '>') break;
            }
            attr_end = i && html[i - 1] == '>' ? i - 1 : i;
            if (!hidden && !name_is(name_start, name_length, "head") &&
                !name_is(name_start, name_length, "style") && !name_is(name_start, name_length, "script")) {
                if (closing) css_leave(name_start, name_length);
                else if (!css_void(name_start, name_length)) css_enter(name_start, name_length, attr_start, attr_end);
            }
            if (hidden) {
                if (closing && ((hidden == 1 && name_is(name_start, name_length, "script")) ||
                                (hidden == 2 && name_is(name_start, name_length, "style")) ||
                                (hidden == 3 && name_is(name_start, name_length, "head")))) hidden = 0;
            } else if (!closing && name_is(name_start, name_length, "script")) hidden = 1;
            else if (!closing && name_is(name_start, name_length, "style")) hidden = 2;
            else if (!closing && name_is(name_start, name_length, "head")) hidden = 3;
            else if (name_is(name_start, name_length, "a")) {
                if (current_link) link_end[current_link - 1U] = (uint16_t)text_length;
                current_link = 0;
                if (!closing && link_count < LINK_LIMIT && attribute(attr_start, attr_end, "href", links[link_count], sizeof(links[0]))) {
                    link_start[link_count] = (uint16_t)text_length;
                    link_end[link_count] = (uint16_t)text_length;
                    current_link = ++link_count;
                }
            } else if (name_is(name_start, name_length, "b") || name_is(name_start, name_length, "strong")) {
                if (closing) { if (bold_depth) bold_depth--; }
                else if (bold_depth < 15) bold_depth++;
            } else if (name_is(name_start, name_length, "h1") || name_is(name_start, name_length, "h2") || name_is(name_start, name_length, "h3")) {
                paragraph_break();
                current_heading = closing ? 0 : (uint8_t)(html[name_start + 1] - '0');
            } else if (!closing && name_is(name_start, name_length, "img")) {
                if (image_count < IMAGE_LIMIT && attribute(attr_start, attr_end, "src", images[image_count].src, sizeof(images[0].src))) {
                    append_break();
                    if (text_length < PAGE_LIMIT) {
                        images[image_count].position = (uint16_t)text_length;
                        images[image_count].ready = 0;
                        image_count++;
                        append_char(1);
                        append_break();
                    }
                }
            } else if (name_is(name_start, name_length, "p")) paragraph_break();
            else if (block_tag(name_start, name_length)) append_break();
            continue;
        }
        i++;
        if (hidden) continue;
        if (ch >= 128U) ch = map_codepoint(utf8_codepoint(ch, &i, length));
        else if (ch == '&') {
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
        else if (ch >= 128) append_char((char)ch);
    }
    if (current_link) link_end[current_link - 1U] = (uint16_t)text_length;
    while (text_length && (text[text_length - 1] == ' ' || text[text_length - 1] == '\n')) text_length--;
    text[text_length] = '\0';
}

static uint8_t image_at(uint32_t position)
{
    for (uint32_t i = 0; i < image_count; i++) if (images[i].position == position) return (uint8_t)(i + 1U);
    return 0;
}

static uint32_t line_height(uint32_t index)
{
    if (line_length[index] == 255U) {
        uint8_t image = image_at(line_start[index]);
        return image && images[image - 1U].ready ? (uint32_t)images[image - 1U].height * (images[image - 1U].decoded ? 1U : 2U) + 8U : 24U;
    }
    return line_length[index] && (style_at(line_start[index]) >> 1) ? 29U : 18U;
}

static void wrap_text(void)
{
    uint32_t position = 0;
    line_count = 0; first_line = 0;
    while (position < text_length) {
        uint32_t start, end, last_space = 0, columns;
        while (position < text_length && text[position] == ' ') position++;
        if (position == text_length) break;
        if (line_count >= LINE_LIMIT) { layout_truncated = 1; break; }
        if (text[position] == 1) {
            line_start[line_count] = (uint16_t)position;
            line_length[line_count++] = 255U;
            position++; continue;
        }
        if (text[position] == '\n') {
            if (position && text[position - 1] == '\n') { line_start[line_count] = (uint16_t)position; line_length[line_count++] = 0; }
            position++; continue;
        }
        start = position; end = start;
        columns = (style_at(start) >> 1) ? 34U : COLUMNS;
        while (end < text_length && text[end] != '\n' && text[end] != 1 && end - start < columns) {
            if (text[end] == ' ') last_space = end;
            end++;
        }
        if (end < text_length && text[end] != '\n' && text[end] != 1 && text[end] != ' ' && end - start == columns && last_space > start) end = last_space;
        line_start[line_count] = (uint16_t)start;
        line_length[line_count] = (uint8_t)(end - start);
        while (line_length[line_count] && text[start + line_length[line_count] - 1] == ' ') line_length[line_count]--;
        line_count++; position = end;
    }
}

static void draw_character(int32_t x, int32_t y, uint8_t c, uint32_t color, int32_t scale, uint8_t bold)
{
    for (uint32_t row = 0; row < 7; row++) {
        uint8_t bits = c >= 128U && c <= 193U ? libo_cyrillic[c - 128U][row] : font_row((char)c, row);
        for (uint32_t col = 0; col < 5; col++) {
            if (bits & (1U << (4 - col))) api->gui_rect(x + (int32_t)col * scale, y + (int32_t)row * scale, scale + (bold ? 1 : 0), scale, color);
        }
    }
}

static uint32_t visible_count(void)
{
    uint32_t height = 0, n = 0;
    while (first_line + n < line_count) {
        uint32_t next = line_height(first_line + n);
        if (height + next > 400U) break;
        height += next; n++;
    }
    return n;
}

static void draw(void)
{
    int32_t x = window.x;
    int32_t y = window.y;
    uint32_t visible = address_editor.cursor > 47 ? address_editor.cursor - 47 : 0;
    api->gui_rect(x + 5, y + 5, 760, 590, INK);
    api->gui_rect(x, y, 760, 590, GOLD);
    api->gui_rect(x + 4, y + 4, 752, 582, CREAM);
    api->gui_rect(x + 8, y + 8, 744, 38, GREEN);
    api->gui_draw_text(x + 20, y + 20, "Libo Browser", WHITE);
    api->gui_rect(x + 714, y + 13, 32, 28, GOLD);
    api->gui_draw_text(x + 724, y + 20, "X", INK);
    api->gui_rect(x + 16, y + 55, 590, 34, WHITE);
    for (uint32_t i = visible; i <= address_length && i - visible < 48; i++) {
        int32_t px = x + 22 + (int32_t)(i - visible) * 12;
        if (i < address_length && i >= edit_min(address_editor.cursor,address_editor.anchor) && i < edit_max(address_editor.cursor,address_editor.anchor)) api->gui_rect(px, y + 65, 12, 16, LIGHT);
        if (i < address_length) { char one[2] = {address[i], 0}; api->gui_draw_text(px, y + 65, one, INK); }
        if (i == address_editor.cursor) api->gui_rect(px, y + 80, 10, 2, GREEN);
    }
    api->gui_rect(x + 612, y + 55, 58, 34, GOLD);
    api->gui_draw_text(x + 624, y + 65, "Go", INK);
    api->gui_rect(x + 676, y + 55, 68, 34, LIGHT);
    api->gui_draw_text(x + 681, y + 65, "Clear", INK);
    api->gui_rect(x + 16, y + 100, 664, 410, css_page_background);
    api->gui_rect(x + 690, y + 100, 54, 34, LIGHT);
    api->gui_draw_text(x + 699, y + 110, "UP", INK);
    api->gui_rect(x + 690, y + 476, 54, 34, LIGHT);
    api->gui_draw_text(x + 693, y + 486, "DOWN", INK);
    api->gui_rect(x + 710, y + 142, 12, 326, LIGHT);
    if (line_count > visible_count()) {
        uint32_t visible = visible_count();
        uint32_t thumb_height = 326U * visible / line_count;
        uint32_t thumb_y;
        if (thumb_height < 12) thumb_height = 12;
        thumb_y = (326U - thumb_height) * first_line / (line_count - visible);
        api->gui_rect(x + 710, y + 142 + (int32_t)thumb_y, 12, (int32_t)thumb_height, GREEN);
    } else api->gui_rect(x + 710, y + 142, 12, 326, GREEN);
    {
        int32_t row_y = y + 106;
        uint32_t visible_rows = visible_count();
        for (uint32_t r = 0; r < visible_rows; r++) {
            uint32_t index = first_line + r, start = line_start[index];
            if (line_length[index] == 255U) {
                uint8_t image = image_at(start);
                if (image && images[image - 1U].ready) {
                    struct ImageInfo *info = &images[image - 1U];
                    if (info->decoded) {
                        const uint8_t *rgba = IMG_SLOT(image - 1U);
                        for (uint32_t iy=0; iy<info->height; iy++) {
                            uint32_t prev=0,run=0;
                            for(uint32_t ix=0; ix<=info->width; ix++) {
                                uint32_t rgb=0;
                                if(ix<info->width) rgb=img_blend(rgba+(iy*info->width+ix)*4U,css_page_background);
                                if(ix && (ix==info->width || rgb!=prev)) api->gui_rect(x+23+(int32_t)run,row_y+(int32_t)iy,(int32_t)(ix-run),1,prev);
                                if(!ix || rgb!=prev) {run=ix;prev=rgb;}
                            }
                        }
                    } else {
                        const uint8_t *bmp = html + (uint32_t)(image - 1U) * IMAGE_SLOT;
                        for (uint32_t iy = 0; iy < info->height; iy++) {
                            uint32_t sy = info->top_down ? iy : (uint32_t)info->height - 1U - iy;
                            for (uint32_t ix = 0; ix < info->width; ix++) {
                                uint32_t pos = info->offset + sy * info->stride + ix * 3U;
                                uint32_t rgb = ((uint32_t)bmp[pos + 2] << 16) | ((uint32_t)bmp[pos + 1] << 8) | bmp[pos];
                                api->gui_rect(x + 23 + (int32_t)ix * 2, row_y + (int32_t)iy * 2, 2, 2, rgb);
                            }
                        }
                    }
                } else api->gui_draw_text(x + 23, row_y, "[image unavailable]", INK);
                row_y += (int32_t)line_height(index);
                continue;
            }
            uint8_t heading = line_length[index] ? (style_at(start) >> 1) : 0;
            int32_t char_width = heading ? 18 : 12;
            for (uint32_t j = 0; j < line_length[index]; j++) {
                uint8_t st = style_at(start + j), link = link_at(start + j); char one[2] = {text[start + j], 0};
                struct CssValue *cs = &css_palette[html[PAGE_LIMIT + start + j]];
                uint32_t color = cs->has_fg ? cs->fg : (link ? LINK_COLOR : INK);
                int32_t px = x + 23 + (int32_t)j * char_width;
                if (cs->bg != css_page_background) api->gui_rect(px, row_y, char_width, (int32_t)line_height(index), cs->bg);
                if (heading || (uint8_t)one[0] >= 128U) draw_character(px, row_y, (uint8_t)one[0], color, heading ? 3 : 2, (uint8_t)(st & 1U));
                else {
                    api->gui_draw_text(px, row_y, one, color);
                    if (st & 1U) api->gui_draw_text(px + 1, row_y, one, color);
                }
                if (link) api->gui_rect(px, row_y + (heading ? 23 : 15), char_width - 2, 1, color);
            }
            row_y += (int32_t)line_height(index);
        }
    }
    if (list_mode) {
        uint32_t number = list_mode == 1 ? store.histories : store.bookmarks;
        api->gui_rect(x + 16, y + 100, 728, 410, WHITE);
        api->gui_draw_text(x + 28, y + 108, list_mode == 1 ? "HISTORY - SELECT A PAGE" : "BOOKMARKS - SELECT A PAGE", GREEN);
        if (!number) api->gui_draw_text(x + 28, y + 150, "EMPTY", INK);
        for (uint32_t i = 0; i < number; i++) {
            char label[53]; const char *value = list_mode == 1 ? store.history[i] : store.bookmark[i];
            copy_text(label, sizeof(label), value);
            api->gui_rect(x + 24, y + 140 + (int32_t)i * 48, 710, 37, LIGHT);
            api->gui_draw_text(x + 30, y + 151 + (int32_t)i * 48, label, INK);
        }
    }
    if (loading) {
        api->gui_rect(x + 170, y + 256, 420, 68, GREEN);
        api->gui_rect(x + 176, y + 262, 408, 56, CREAM);
        api->gui_draw_text(x + 202, y + 270, "LOADING - PLEASE WAIT", INK);
        api->gui_rect(x + 202, y + 295, 354, 8, LIGHT);
        api->gui_rect(x + 202, y + 295, 130, 8, GREEN);
    }
    api->gui_rect(x + 16, y + 522, 728, 24, LIGHT);
    api->gui_draw_text(x + 20, y + 527, status, INK);
    api->gui_rect(x + 16, y + 551, 148, 28, LIGHT);
    api->gui_draw_text(x + 22, y + 557, "HISTORY", INK);
    api->gui_rect(x + 172, y + 551, 160, 28, LIGHT);
    api->gui_draw_text(x + 178, y + 557, "BOOKMARKS", INK);
    api->gui_rect(x + 340, y + 551, 178, 28, LIGHT);
    api->gui_draw_text(x + 346, y + 557, "ADD/REMOVE", INK);
    api->gui_rect(x + 526, y + 551, 126, 28, LIGHT);
    api->gui_draw_text(x + 532, y + 557, "PAGE", INK);
    api->gui_present();
}

static const char *error_text(int32_t result)
{
    if (result == REDIRECT_INVALID) return "Invalid or missing redirect Location";
    if (result == REDIRECT_LOOP) return "Redirect loop or limit reached";
    if (result == REDIRECT_DOWNGRADE) return "Blocked HTTPS to HTTP redirect";
    if (result == REDIRECT_NEEDS_KERNEL) return "Update kernel to enable redirects";
    if (result == NET_BAD_URL) return "Invalid URL";
    if (result == NET_TLS_ERROR || result == NET_TLS_UNAVAILABLE) return "TLS verification or connection failed";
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

static uint8_t prefix_case(const char *value, const char *prefix)
{
    while (*prefix) if (lower(*value++) != *prefix++) return 0;
    return 1;
}

static uint8_t normalize_url(char url[ADDRESS_LIMIT + 1])
{
    char result[ADDRESS_LIMIT + 1];
    uint8_t starts_at[ADDRESS_LIMIT + 1], lengths[ADDRESS_LIMIT + 1];
    uint32_t scheme, origin, query, pos, count = 0, n = 0, path_end;
    if (prefix_case(url, "https://")) scheme = 8U;
    else if (prefix_case(url, "http://")) scheme = 7U;
    else return 0;
    origin = scheme;
    while (url[origin] && url[origin] != '/' && url[origin] != '?' && url[origin] != '#') origin++;
    if (origin == scheme || origin >= ADDRESS_LIMIT) return 0;
    for (uint32_t i = 0; i < origin; i++) result[n++] = i < scheme ? lower(url[i]) : url[i];
    pos = origin;
    if (url[pos] == '/') pos++;
    path_end = pos;
    while (url[path_end] && url[path_end] != '?' && url[path_end] != '#') path_end++;
    query = path_end;
    while (pos <= path_end) {
        uint32_t start = pos, length;
        while (pos < path_end && url[pos] != '/') pos++;
        length = pos - start;
        if (length == 1U && url[start] == '.') {
            if (pos == path_end) { starts_at[count] = (uint8_t)pos; lengths[count++] = 0; }
        } else if (length == 2U && url[start] == '.' && url[start + 1U] == '.') {
            if (count) count--;
            if (pos == path_end) { starts_at[count] = (uint8_t)pos; lengths[count++] = 0; }
        } else {
            starts_at[count] = (uint8_t)start; lengths[count++] = (uint8_t)length;
        }
        if (pos == path_end) break;
        pos++;
    }
    if (n >= ADDRESS_LIMIT) return 0;
    result[n++] = '/';
    for (uint32_t i = 0; i < count; i++) {
        if (i) { if (n >= ADDRESS_LIMIT) return 0; result[n++] = '/'; }
        if (n + lengths[i] > ADDRESS_LIMIT) return 0;
        for (uint32_t j = 0; j < lengths[i]; j++) result[n++] = url[starts_at[i] + j];
    }
    if (url[query] == '?') {
        while (url[query] && url[query] != '#') { if (n >= ADDRESS_LIMIT) return 0; result[n++] = url[query++]; }
    }
    result[n] = 0;
    for (uint32_t i = 0; i <= n; i++) url[i] = result[i];
    return 1;
}

static uint8_t resolve_url(const char *base, const char *ref, char out[ADDRESS_LIMIT + 1], uint8_t forbid_downgrade)
{
    char absolute[ADDRESS_LIMIT + 1];
    uint32_t b = 0, n = 0, origin, path_end, last_slash = 0, ref_length = 0;
    uint8_t secure;
    if (!base || !ref || !ref[0]) return 0;
    while (ref[ref_length]) {
        uint8_t c = (uint8_t)ref[ref_length++];
        if (c <= 32U || c >= 127U || c == 92U || ref_length > ADDRESS_LIMIT) return 0;
    }
    secure = prefix_case(base, "https://");
    if (secure || prefix_case(base, "http://")) {
        while (base[b] && b < ADDRESS_LIMIT) { absolute[b] = base[b]; b++; }
    } else {
        static const char scheme[] = "http://";
        for (uint32_t i = 0; i < 7U; i++) absolute[b++] = scheme[i];
        for (uint32_t i = 0; base[i]; i++) { if (b >= ADDRESS_LIMIT) return 0; absolute[b++] = base[i]; }
    }
    if ((secure || prefix_case(base, "http://")) && base[b]) return 0;
    absolute[b] = 0;
    if (!normalize_url(absolute)) return 0;
    if (prefix_case(ref, "https://") || prefix_case(ref, "http://")) {
        for (uint32_t i = 0; ref[i]; i++) out[n++] = ref[i];
        out[n] = 0;
    } else {
        for (uint32_t i = 0; i < ref_length && ref[i] != '/' && ref[i] != '?' && ref[i] != '#'; i++) if (ref[i] == ':') return 0;
        if (ref[0] == '/' && ref[1] == '/') {
            const char *scheme = secure ? "https:" : "http:";
            while (*scheme) out[n++] = *scheme++;
        } else {
            origin = secure ? 8U : 7U;
            while (absolute[origin] && absolute[origin] != '/' && absolute[origin] != '?' && absolute[origin] != '#') origin++;
            path_end = origin;
            while (absolute[path_end] && absolute[path_end] != '?' && absolute[path_end] != '#') {
                if (absolute[path_end] == '/') last_slash = path_end;
                path_end++;
            }
            if (ref[0] == '/') n = origin;
            else if (ref[0] == '?') n = path_end;
            else if (ref[0] == '#') { n = path_end; while (absolute[n]) n++; }
            else n = last_slash ? last_slash + 1U : origin;
            for (uint32_t i = 0; i < n; i++) out[i] = absolute[i];
        }
        if (n + ref_length > ADDRESS_LIMIT) return 0;
        for (uint32_t i = 0; i < ref_length; i++) out[n++] = ref[i];
        out[n] = 0;
    }
    if (!normalize_url(out)) return 0;
    if (forbid_downgrade && secure && prefix_case(out, "http://")) return 0;
    return 1;
}

static uint8_t clicked_link(int32_t local_x, int32_t local_y)
{
    int32_t row_y = 106;
    if (local_x < 23 || local_x >= 680 || local_y < 106 || local_y >= 506) return 0;
    for (uint32_t r = 0, rows = visible_count(); r < rows; r++) {
        uint32_t idx = first_line + r, height = line_height(idx);
        if (local_y >= row_y && local_y < row_y + (int32_t)height && line_length[idx] && line_length[idx] != 255U) {
            uint32_t start = line_start[idx], width = (style_at(start) >> 1) ? 18U : 12U;
            uint32_t col = (uint32_t)(local_x - 23) / width;
            if (col < line_length[idx]) return link_at(start + col);
            return 0;
        }
        row_y += (int32_t)height;
    }
    return 0;
}

static uint16_t bmp16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | (uint16_t)((uint16_t)p[1] << 8));
}

static uint32_t bmp32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint8_t decode_bmp(struct ImageInfo *info, const uint8_t *data, uint32_t length)
{
    uint32_t width, height, raw_height, offset, stride, dib, file_length;
    info->ready = 0;
    if (length < 54U || data[0] != 'B' || data[1] != 'M') return 0;
    file_length = bmp32(data + 2); offset = bmp32(data + 10); dib = bmp32(data + 14);
    if (file_length < 54U || file_length > length || dib < 40U || dib > file_length - 14U || offset < 14U + dib || offset > file_length) return 0;
    width = bmp32(data + 18); raw_height = bmp32(data + 22);
    if (!width || width > IMAGE_DIMENSION || !raw_height || raw_height == 0x80000000U ||
        bmp16(data + 26) != 1U || bmp16(data + 28) != 24U || bmp32(data + 30) != 0) return 0;
    height = (raw_height & 0x80000000U) ? 0U - raw_height : raw_height;
    if (!height || height > IMAGE_DIMENSION) return 0;
    stride = (width * 3U + 3U) & ~3U;
    if (stride * height > file_length - offset) return 0;
    info->width = (uint16_t)width; info->height = (uint16_t)height;
    info->stride = (uint16_t)stride; info->offset = offset; info->length = file_length;
    info->top_down = (uint8_t)((raw_height & 0x80000000U) != 0); info->ready = 1;
    return 1;
}

static uint8_t same_text(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

static uint8_t stored_url_valid(const char *url)
{
    uint32_t i = 0;
    while (i <= ADDRESS_LIMIT && url[i]) {
        if ((uint8_t)url[i] <= 32U || (uint8_t)url[i] >= 127U) return 0;
        i++;
    }
    return i != 0 && i <= ADDRESS_LIMIT;
}

static void store_init(void)
{
    static const char magic[8] = {'L','I','B','O','D','A','T','1'};
    int32_t n = api->fs_read(LIBO_STORE_PATH, &store, sizeof(store));
    store_ready = 1; store_writable = 0; store_exists = 0;
    if (n == -1) {
        for (uint32_t i = 0; i < sizeof(store); i++) ((uint8_t *)&store)[i] = 0;
        for (uint32_t i = 0; i < 8; i++) store.magic[i] = magic[i];
        store_writable = 1;
        return;
    }
    if (n != (int32_t)(sizeof(store) - 1U)) goto invalid;
    for (uint32_t i = 0; i < 8; i++) if (store.magic[i] != magic[i]) goto invalid;
    if (store.histories > LIBO_LIST_LIMIT || store.bookmarks > LIBO_LIST_LIMIT) goto invalid;
    for (uint32_t i = 0; i < store.histories; i++) if (!stored_url_valid(store.history[i])) goto invalid;
    for (uint32_t i = 0; i < store.bookmarks; i++) if (!stored_url_valid(store.bookmark[i])) goto invalid;
    store_writable = store_exists = 1;
    return;
invalid:
    for (uint32_t i = 0; i < sizeof(store); i++) ((uint8_t *)&store)[i] = 0;
}

static uint8_t store_save(void)
{
    uint8_t created = 0;
    if (!store_ready || !store_writable) return 0;
    if (!store_exists) {
        if (api->fs_create(LIBO_STORE_PATH) != 0) return 0;
        created = 1;
    }
    if (api->fs_write(LIBO_STORE_PATH, &store, sizeof(store) - 1U) != 0) {
        if (created) (void)api->fs_remove(LIBO_STORE_PATH);
        return 0;
    }
    store_exists = 1;
    return 1;
}

static void list_insert(char entries[LIBO_LIST_LIMIT][ADDRESS_LIMIT + 1], uint8_t *count, const char *url)
{
    uint32_t found = *count;
    for (uint32_t i = 0; i < *count; i++) if (same_text(entries[i], url)) { found = i; break; }
    if (found == *count && *count < LIBO_LIST_LIMIT) (*count)++;
    if (found >= LIBO_LIST_LIMIT) found = LIBO_LIST_LIMIT - 1U;
    for (uint32_t i = found; i > 0; i--) copy_text(entries[i], ADDRESS_LIMIT + 1U, entries[i - 1]);
    copy_text(entries[0], ADDRESS_LIMIT + 1U, url);
}

static void record_page(void)
{
    if (!store_ready || !stored_url_valid(address)) return;
    copy_text(last_loaded, sizeof(last_loaded), address);
    list_insert(store.history, &store.histories, address);
    if (!store_save()) copy_text(status, sizeof(status), "History not saved - check LiboData.dat / disk");
}

static void toggle_bookmark(void)
{
    uint32_t found = store.bookmarks;
    if (!last_loaded[0]) { copy_text(status, sizeof(status), "Open a page first"); return; }
    for (uint32_t i = 0; i < store.bookmarks; i++) if (same_text(store.bookmark[i], last_loaded)) { found = i; break; }
    if (found < store.bookmarks) {
        for (uint32_t i = found + 1; i < store.bookmarks; i++) copy_text(store.bookmark[i - 1], ADDRESS_LIMIT + 1U, store.bookmark[i]);
        store.bookmarks--;
        copy_text(status, sizeof(status), "Bookmark removed - use savefs");
    } else {
        list_insert(store.bookmark, &store.bookmarks, last_loaded);
        copy_text(status, sizeof(status), "Bookmarked - use savefs");
    }
    if (!store_save()) copy_text(status, sizeof(status), "Bookmarks not saved - check disk");
}

static int32_t fetch_follow(char url[ADDRESS_LIMIT + 1], struct NetHttpResult *result,
    uint8_t *body, uint32_t capacity)
{
    char visited[REDIRECT_LIMIT + 1U][ADDRESS_LIMIT + 1U];
    char location[ADDRESS_LIMIT + 1U], next[ADDRESS_LIMIT + 1U];
    uint32_t redirects = 0;
    copy_text(visited[0], sizeof(visited[0]), url);
    for (;;) {
        int32_t status;
        location[0] = 0;
        if (location_api_available) status = api->http_get_location(url, result, body, capacity, location, sizeof(location));
        else status = api->http_get(url, result, body, capacity);
        if (status != NET_OK) return status;
        if (!(result->status[9] == '3' && result->status[10] == '0' &&
              (result->status[11] == '1' || result->status[11] == '2'))) return NET_OK;
        if (!location_api_available) return REDIRECT_NEEDS_KERNEL;
        if (!location[0] || !resolve_url(url, location, next, 0)) return REDIRECT_INVALID;
        if (prefix_case(url, "https://") && prefix_case(next, "http://")) return REDIRECT_DOWNGRADE;
        if (redirects >= REDIRECT_LIMIT) return REDIRECT_LOOP;
        for (uint32_t i = 0; i <= redirects; i++) if (same_text(next, visited[i])) return REDIRECT_LOOP;
        redirects++;
        copy_text(visited[redirects], sizeof(visited[0]), next);
        copy_text(url, ADDRESS_LIMIT + 1U, next);
    }
}

static uint8_t load_images(void)
{
    uint8_t tls_failure = 0, codec = image_count && img_codec_load(api);
    for (uint32_t i = 0; i < image_count; i++) {
        char url[ADDRESS_LIMIT + 1];
        struct NetHttpResult image_response;
        uint8_t *destination = codec ? IMG_SOURCE : html + i * IMAGE_SLOT;
        uint32_t limit = codec ? 65536U : IMAGE_SLOT;
        images[i].ready = images[i].decoded = 0;
        if (!resolve_url(address, images[i].src, url, 1)) continue;
        int32_t result = fetch_follow(url, &image_response, destination, limit);
        if (result != NET_OK) {
            if (result == NET_TLS_ERROR || result == NET_TLS_UNAVAILABLE) tls_failure = 1;
            continue;
        }
        if (image_response.status[9] != '2' || image_response.truncated || image_response.body_length != image_response.body_total) continue;
        if(codec) {
            uint32_t w=0,h=0,dw,dh;
            if(img_decode(destination,image_response.body_length,IMG_RAW,IMG_RAW_CAP,&w,&h)!=0)continue;
            dw=w;dh=h;
            if(dw>640U){dh=dh*640U/dw;dw=640U;}
            if(dh>240U){dw=dw*240U/dh;dh=240U;}
            if(!dw)dw=1;
            if(!dh)dh=1;
            for(uint32_t y=0;y<dh;y++) for(uint32_t x=0;x<dw;x++) {
                const uint8_t *src=IMG_RAW+((y*h/dh)*w+x*w/dw)*4U;
                uint8_t *dst=IMG_SLOT(i)+(y*dw+x)*4U;
                for(uint32_t c=0;c<4;c++)dst[c]=src[c];
            }
            images[i].width=(uint16_t)dw;images[i].height=(uint16_t)dh;
            images[i].decoded=images[i].ready=1;
        } else (void)decode_bmp(&images[i], destination, image_response.body_length);
    }
    return tls_failure;
}

static void show_response(void)
{
    uint32_t amount = response.body_length;
    uint8_t image_tls_failure;
    if (amount > PAGE_LIMIT) amount = PAGE_LIMIT;
    if (download_data != html) for (uint32_t i = 0; i < amount; i++) html[i] = download_data[i];
    parse_html(amount);
    if (image_count) { loading = 1; copy_text(status, sizeof(status), "Loading images..."); draw(); }
    image_tls_failure = load_images();
    loading = 0;
    wrap_text();
    copy_text(status, sizeof(status), image_tls_failure ? "Image TLS verification or connection failed" : response.status);
    if (response.truncated || response.body_length > PAGE_LIMIT || layout_truncated) {
        uint32_t end = 0;
        const char *suffix = " [TRUNCATED]";
        while (status[end] && end < sizeof(status) - 1) end++;
        for (uint32_t i = 0; suffix[i] && end + 1 < sizeof(status); i++) status[end++] = suffix[i];
        status[end] = '\0';
    }
    if (line_count == 0) {
        current_heading = bold_depth = current_link = link_count = image_count = 0;
        text_length = 0;
        { const char *fallback = "No displayable text"; while (*fallback) append_char(*fallback++); }
        text[text_length] = 0;
        wrap_text();
    }
    if (response.status[9] == '2') record_page();
    draw();
}

static void download_name(char result[32])
{
    uint32_t start, end, count = 0, i = 0;
    if (prefix_case(address, "https://")) i = 8;
    else if (prefix_case(address, "http://")) i = 7;
    while (address[i] && address[i] != '/' && address[i] != '?' && address[i] != '#') i++;
    if (address[i] != '/') { copy_text(result, 32, "download.bin"); return; }
    start = ++i;
    end = i;
    for (; address[i] && address[i] != '?' && address[i] != '#'; i++) {
        if (address[i] == '/') start = i + 1;
        end = i + 1;
    }
    if (start >= end || end - start > 31U) { copy_text(result, 32, "download.bin"); return; }
    for (uint32_t i = start; i < end; i++) {
        char ch = address[i];
        if (!((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
            (ch >= '0' && ch <= '9') || ch == '.' || ch == '_' || ch == '-')) ch = '_';
        result[count++] = ch;
    }
    result[count] = 0;
    if (same_text(result, ".") || same_text(result, "..")) copy_text(result, 32, "download.bin");
}

static void save_download(void)
{
    char name[32];
    int32_t result;
    download_name(name);
    if (response.truncated || response.body_length != response.body_total) {
        copy_text(status, sizeof(status), "Download too large or incomplete");
        draw();
        return;
    }
    result = api->fs_create(name);
    if (result != 0) {
        copy_text(status, sizeof(status), result == -2 ? "File exists - not overwritten" : "Cannot create file on RAM disk");
        draw();
        return;
    }
    result = api->fs_write(name, download_data, response.body_length);
    if (result != 0) {
        (void)api->fs_remove(name);
        copy_text(status, sizeof(status), "Save failed - partial file removed");
    } else {
        uint32_t i = 0, j = 0;
        const char *prefix = "Saved: ";
        while (prefix[i]) { status[i] = prefix[i]; i++; }
        while (name[j] && i + 1U < sizeof(status)) status[i++] = name[j++];
        status[i] = 0;
    }
    draw();
}

static uint8_t looks_html(const uint8_t *data, uint32_t size)
{
    uint32_t i = 0;
    if (size >= 3 && data[0] == 0xef && data[1] == 0xbb && data[2] == 0xbf) i = 3;
    while (i < size && (data[i] == ' ' || data[i] == '\n' || data[i] == '\r' || data[i] == '\t')) i++;
    if (i >= size || data[i++] != '<') return 0;
    if (i < size && data[i] == '!') return 1;
    if (i + 3 < size && lower((char)data[i]) == 'h' && lower((char)data[i+1]) == 't' &&
        lower((char)data[i+2]) == 'm' && lower((char)data[i+3]) == 'l') return 1;
    return 0;
}

static uint8_t lxe_magic(const uint8_t *data, uint32_t size)
{
    return size >= 4 && data[0] == 'L' && data[1] == 'X' && data[2] == 'E' && data[3] == 0;
}

static uint8_t looks_binary(const uint8_t *data, uint32_t size)
{
    if (size > 1024U) size = 1024U;
    for (uint32_t i = 0; i < size; i++)
        if (data[i] < 32U && data[i] != '\n' && data[i] != '\r' && data[i] != '\t') return 1;
    return 0;
}

static void load_page(void)
{
    int32_t result;
    uint32_t kind = NET_CONTENT_UNKNOWN;
    pending_download = 0;
    download_data = download_api_available ? api->http_scratch(0) : html;
    if (!download_data) { copy_text(status, sizeof(status), "Download buffer unavailable"); draw(); return; }
    list_mode = 0;
    loading = 1;
    copy_text(status, sizeof(status), "Loading...");
    draw();
    result = fetch_follow(address, &response, download_data, download_api_available ? 65536U : PAGE_LIMIT);
    loading = 0;
    address_length = 0; while (address[address_length]) address_length++;
    address_editor.cursor = address_editor.anchor = address_length;
    first_line = 0;
    line_count = 0;
    text_length = 0;
    if (result != NET_OK) {
        copy_text(status, sizeof(status), error_text(result));
        draw();
        return;
    }
    if (download_api_available) (void)api->http_scratch(&kind);
    if (response.status[9] == '2' && download_api_available) {
        if (lxe_magic(download_data, response.body_length) || kind == NET_CONTENT_BINARY) { save_download(); return; }
        if ((kind == NET_CONTENT_HTML && looks_binary(download_data, response.body_length)) ||
            (kind != NET_CONTENT_HTML && !looks_html(download_data, response.body_length))) {
            pending_download = 1;
            copy_text(status, sizeof(status), "D: DOWNLOAD  O: OPEN  ESC: CANCEL");
            draw();
            return;
        }
    }
    show_response();
}

void app_main(const struct LxeApi *functions, const char *argument)
{
    int32_t x;
    int32_t y;
    uint32_t buttons;
    (void)argument;
    api = functions;
#if !__STDC_HOSTED__ || defined(LIBO_TEST_REQUIRE_WORKSPACE)
    if (!api->http_get || api->http_get(0, 0, 0, 0) != NET_LOCATION_API ||
        api->http_get_location(0, 0, 0, 0, 0, 6) != NET_BROWSER_WORKSPACE_API ||
        !(html = api->browser_workspace())) {
        api->write("Libo CSS requires the matching LumoOS kernel.\n");
        return;
    }
#endif
    location_api_available = api->http_get(0, 0, 0, 0) == NET_LOCATION_API;
    download_api_available = location_api_available && api->http_get_location(0, 0, 0, 0, 0, 0) == NET_DOWNLOAD_API;
    clipboard_available = location_api_available && api->http_get_location(0, 0, 0, 0, 0, 1) == NET_EDIT_API;
    pending_download = 0; loading = 0; list_mode = 0; last_loaded[0] = 0;
    store_init();
    window = (struct AppWindow){ 130, 70, 760, 590, 714, 13, 32, 28, 0, 0, api->gui_get_mouse_buttons(), 0 };
    copy_text(address, sizeof(address), "example.com");
    address_length = 11;
    address_editor = (struct TextEdit){address, &address_length, ADDRESS_LIMIT, address_length, 0};
    text_length = 0;
    line_count = 0;
    first_line = 0;
    copy_text(status, sizeof(status), "Loading...");
    load_page();
    address_editor.anchor = 0;
    draw();
    for (;;) {
        int32_t key = api->gui_get_key();
        if (pending_download) {
            if (key == 'd' || key == 'D') { pending_download = 0; save_download(); }
            else if (key == 'o' || key == 'O') { pending_download = 0; show_response(); }
            else if (key == 27) { pending_download = 0; copy_text(status, sizeof(status), "Cancelled"); draw(); }
            while (api->gui_get_mouse_event(&x, &y, &buttons)) window.previous_buttons = buttons;
            api->gui_idle();
            continue;
        }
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
            if (local_y >= 551 && local_y < 579) {
                if (local_x >= 16 && local_x < 164) list_mode = 1;
                else if (local_x >= 172 && local_x < 332) list_mode = 2;
                else if (local_x >= 340 && local_x < 518) toggle_bookmark();
                else if (local_x >= 526 && local_x < 652) list_mode = 0;
                draw();
            } else if (list_mode && local_x >= 24 && local_x < 734 && local_y >= 140 && local_y < 140 + (int32_t)LIBO_LIST_LIMIT * 48) {
                uint32_t row = (uint32_t)(local_y - 140) / 48U;
                uint32_t amount = list_mode == 1 ? store.histories : store.bookmarks;
                if (row < amount) {
                    char target[ADDRESS_LIMIT + 1];
                    copy_text(target, sizeof(target), list_mode == 1 ? store.history[row] : store.bookmark[row]);
                    copy_text(address, sizeof(address), target);
                    load_page();
                }
            } else if (list_mode && local_y >= 100 && local_y < 510) {
                continue;
            } else if (local_y >= 55 && local_y < 89 && local_x >= 16 && local_x < 606) {
                address_editor.anchor = 0; address_editor.cursor = address_length; draw();
            } else if (local_y >= 55 && local_y < 89 && local_x >= 612 && local_x < 670) {
                address_editor.anchor = address_editor.cursor = address_length;
                load_page();
            } else if (local_y >= 55 && local_y < 89 && local_x >= 676 && local_x < 744) {
                address[0] = '\0';
                address_length = 0;
                address_editor.anchor = address_editor.cursor = 0;
                draw();
            } else if (local_x >= 23 && local_x < 680 && local_y >= 106 && local_y < 506) {
                uint8_t link = clicked_link(local_x, local_y);
                char target[ADDRESS_LIMIT + 1];
                if (link && resolve_url(address, links[link - 1U], target, 0)) {
                    copy_text(address, sizeof(address), target);
                    address_length = 0; while (address[address_length]) address_length++;
                    address_editor.anchor = address_editor.cursor = address_length; load_page();
                }
            } else if (local_x >= 690 && local_x < 744 && local_y >= 100 && local_y < 134) {
                if (first_line) first_line--;
                draw();
            } else if (local_x >= 690 && local_x < 744 && local_y >= 476 && local_y < 510) {
                if (first_line + visible_count() < line_count) first_line++;
                draw();
            }
        }
        if (key == 10) {
            address_editor.anchor = address_editor.cursor = address_length;
            load_page();
        } else if (key) {
            uint8_t allowed = 1;
            if (key == KEY_CTRL_V && clipboard_available) {
                uint32_t n = 0;
                const char *clip = api->clipboard_get(&n);
                for (uint32_t i = 0; i < n; i++) if ((uint8_t)clip[i] < 33U || (uint8_t)clip[i] > 126U) allowed = 0;
            }
            if (key == ' ') allowed = 0;
            if (allowed && text_edit_key(&address_editor, key, ADDRESS_LIMIT + 1U,
                clipboard_available ? api->clipboard_set : 0,
                clipboard_available ? api->clipboard_get : 0)) draw();
        }
        api->gui_idle();
    }
}
