#include <stdint.h>
#include "lunsole.h"
#include "text_edit.h"
#include "../kernel/clipboard.h"
#include "../gui/gui.h"
#include "../drivers/timer.h"
#include "../kernel/fs.h"
#include "../kernel/bios_memory.h"
#include "../kernel/interrupts.h"
#include "../kernel/snapshot.h"
#include "../kernel/loader.h"
#include "../kernel/fat12.h"
#include "../drivers/floppy.h"
#include "../drivers/keyboard.h"
#include "../drivers/power.h"
#include "../drivers/e1000.h"
#include "../drivers/netrtl.h"
#include "../drivers/pci.h"
#include "../net/net.h"

#define COLUMNS 46
#define ROWS 17
#define INPUT_MAX 255

static char lines[ROWS][COLUMNS + 1];
static char input[INPUT_MAX + 1];
static uint32_t cursor_row;
static uint32_t cursor_column;
static uint32_t input_length;
static uint32_t input_excess;
static struct TextEdit input_editor;
static uint32_t input_origin_row, input_origin_column;
static uint32_t input_end_row, input_end_column;

static void clear_line(uint32_t row)
{
    for (uint32_t col = 0; col < COLUMNS; col++) lines[row][col] = ' ';
    lines[row][COLUMNS] = '\0';
}

static void reset_screen(void)
{
    for (uint32_t row = 0; row < ROWS; row++) clear_line(row);
    cursor_row = 0;
    cursor_column = 0;
}

static void new_line(void)
{
    cursor_column = 0;
    if (cursor_row + 1 < ROWS) {
        cursor_row++;
        return;
    }
    for (uint32_t row = 1; row < ROWS; row++) {
        for (uint32_t col = 0; col < COLUMNS; col++) {
            lines[row - 1][col] = lines[row][col];
        }
    }
    clear_line(ROWS - 1);
}

static void print_char(char character)
{
    if (character == '\n') {
        new_line();
    } else {
        if (cursor_column == COLUMNS) new_line();
        lines[cursor_row][cursor_column++] = character;
    }
}

static void print_text(const char *text)
{
    while (*text != '\0') print_char(*text++);
}

static uint8_t equal(const char *left, const char *right)
{
    while (*left && *left == *right) {
        left++;
        right++;
    }
    return *left == *right;
}

static uint8_t starts_with(const char *text, const char *prefix)
{
    while (*prefix != '\0') {
        if (*text++ != *prefix++) return 0;
    }
    return 1;
}

static void print_number(uint32_t value)
{
    char buffer[11];
    uint32_t pos = 10;
    buffer[pos] = '\0';
    do {
        buffer[--pos] = (char)('0' + value % 10);
        value /= 10;
    } while (value);
    print_text(&buffer[pos]);
}

static void prompt(void)
{
    input_length = 0;
    input_excess = 0;
    input[0] = '\0';
    print_text("PC-USER > ");
    input_origin_row = cursor_row;
    input_origin_column = cursor_column;
    input_end_row = cursor_row;
    input_end_column = cursor_column;
    input_editor = (struct TextEdit){input, &input_length, INPUT_MAX, 0, 0};
}

static void redraw_input(void)
{
    uint32_t position;
    for (uint32_t row = input_origin_row; row < ROWS; row++) {
        uint32_t begin = row == input_origin_row ? input_origin_column : 0;
        for (uint32_t col = begin; col < COLUMNS; col++) lines[row][col] = ' ';
    }
    cursor_row = input_origin_row;
    cursor_column = input_origin_column;
    for (uint32_t i = 0; i < input_length; i++) {
        if (cursor_column == COLUMNS && cursor_row == ROWS - 1 && input_origin_row) input_origin_row--;
        print_char(input[i]);
    }
    input_end_row = cursor_row;
    input_end_column = cursor_column;
    position = input_origin_column + input_editor.cursor;
    cursor_row = input_origin_row + position / COLUMNS;
    cursor_column = position % COLUMNS;
    if (cursor_column == 0 && input_editor.cursor == input_length && input_editor.cursor != 0) {
        cursor_row--; cursor_column = COLUMNS;
    }
}

static char *single_argument(char *text)
{
    char *start;
    char *end;

    while (*text == ' ') text++;
    if (*text == '\0') return 0;
    start = text;
    while (*text != '\0' && *text != ' ') text++;
    end = text;
    while (*text == ' ') text++;
    if (*text != '\0') return 0;
    *end = '\0';
    return start;
}

/* Console-local current directory; kernel/apps continue using absolute paths. */
static char shell_cwd[FS_PATH_MAX + 1] = "/";
static int shell_path(const char *in,char out[FS_PATH_MAX+1])
{
    uint32_t n=1,i=0;out[0]='/';out[1]=0;
    if(!in||!*in)return 0;
    if(in[0]!='/') { while(shell_cwd[n]) {out[n]=shell_cwd[n];n++;} out[n]=0; }
    while(in[i]) {
        while(in[i]=='/')i++;
        if(!in[i])break;
        uint32_t begin=i;while(in[i]&&in[i]!='/')i++;
        uint32_t len=i-begin;
        if(len==1&&in[begin]=='.')continue;
        if(len==2&&in[begin]=='.'&&in[begin+1]=='.'){
            while(n>1&&out[n-1]!='/')n--;
            if(n>1)n--;
            out[n]=0;continue;
        }
        if(len>FS_NAME_MAX || n+(n>1?1:0)+len>FS_PATH_MAX)return 0;
        if(n>1)out[n++]='/';
        for(uint32_t j=0;j<len;j++)out[n++]=in[begin+j];
        out[n]=0;
    }
    return 1;
}
static int cwd_or_ancestor(const char *p){
    uint32_t i=0;while(p[i]&&p[i]==shell_cwd[i])i++;
    return !p[i] && (i==1||!shell_cwd[i]||shell_cwd[i]=='/');
}
static int32_t shell_fs_create(const char *p){char b[256];return shell_path(p,b)?fs_create(b):FS_INVALID;}
static int32_t shell_fs_mkdir(const char *p){char b[256];return shell_path(p,b)?fs_mkdir(b):FS_INVALID;}
static int32_t shell_fs_write(const char *p,const void *d,uint32_t n){char b[256];return shell_path(p,b)?fs_write(b,d,n):FS_INVALID;}
static int32_t shell_fs_read(const char *p,void *d,uint32_t n){char b[256];return shell_path(p,b)?fs_read(b,d,n):FS_INVALID;}
static int32_t shell_fs_read_at(const char *p,uint32_t o,void *d,uint32_t n){char b[256];return shell_path(p,b)?fs_read_at(b,o,d,n):FS_INVALID;}
static int32_t shell_fs_remove(const char *p){char b[256];return shell_path(p,b)?fs_remove(b):FS_INVALID;}
static int32_t shell_fs_rmdir(const char *p){char b[256];if(!shell_path(p,b))return FS_INVALID;if(cwd_or_ancestor(b))return FS_BAD_MOVE;return fs_rmdir(b);}
static int32_t shell_fs_move(const char *p,const char *q){char a[256],b[256];if(!shell_path(p,a)||!shell_path(q,b))return FS_INVALID;if(cwd_or_ancestor(a))return FS_BAD_MOVE;return fs_move(a,b);}
static int32_t shell_fs_copy(const char *p,const char *q){char a[256],b[256];return shell_path(p,a)&&shell_path(q,b)?fs_copy(a,b):FS_INVALID;}
static const Directory *shell_fs_list(const char *p){char b[256];return shell_path(p,b)?fs_list(b):0;}
static void cd_command(char *argument)
{
    char path[256];const char *in=argument&&*argument?argument:"/";
    if(!shell_path(in,path)||!fs_list(path)){print_text("Error: directory not found\n");return;}
    for(uint32_t i=0;i<=FS_PATH_MAX;i++){shell_cwd[i]=path[i];if(!path[i])break;}
}

static void print_fs_error(int32_t error)
{
    if (error == FS_NOT_FOUND) print_text("Error: file not found\n");
    else if (error == FS_EXISTS) print_text("Error: file already exists\n");
    else if (error == FS_NO_SPACE) print_text("Error: RAM disk is full\n");
    else if (error == FS_TOO_MANY_FILES) print_text("Error: file limit reached\n");
    else if (error == FS_NOT_EMPTY) print_text("Error: directory is not empty\n");
    else if (error == FS_IS_DIR) print_text("Error: path is a directory\n");
    else if (error == FS_NOT_DIR) print_text("Error: not a directory\n");
    else if (error == FS_BAD_MOVE) print_text("Error: invalid move\n");
    else print_text("Error: invalid name or argument\n");
}

static void list_files(const char *path)
{
    const Directory *directory = shell_fs_list(path);
    if (directory == 0) {
        print_text("Error: directory not found\n");
        return;
    }
    if (directory->file_count == 0) {
        print_text("(empty)\n");
        return;
    }
    for (uint32_t i = 0; i < directory->file_count; i++) {
        if (directory->files[i].is_directory) print_text("[DIR] ");
        print_text(directory->files[i].name);
        new_line();
    }
}

static void show_file(const char *name)
{
    char buffer[64];
    uint32_t offset = 0;
    char last = '\0';
    int32_t count;

    do {
        count = shell_fs_read_at(name, offset, buffer, sizeof(buffer));
        if (count < 0) {
            print_fs_error(count);
            return;
        }
        for (int32_t i = 0; i < count; i++) {
            char character = buffer[i];
            last = character;
            if (character == '\n' || (character >= 32 && character <= 126)) print_char(character);
            else print_char('?');
        }
        offset += (uint32_t)count;
    } while (count != 0);
    if (last != '\n') new_line();
}

static void echo_command(char *text)
{
    char *separator = text;
    char *end;
    char *name;
    int32_t result;
    uint8_t created = 0;

    while (*separator != '\0' && *separator != '>') separator++;
    if (*separator == '\0') {
        print_text(text);
        new_line();
        return;
    }

    name = single_argument(separator + 1);
    if (name == 0) {
        print_text("Usage: echo text > name\n");
        return;
    }
    end = separator;
    while (end > text && end[-1] == ' ') end--;
    *end = '\0';

    result = shell_fs_create(name);
    if (result == FS_OK) created = 1;
    else if (result != FS_EXISTS) {
        print_fs_error(result);
        return;
    }
    result = shell_fs_write(name, text, (uint32_t)(end - text));
    if (result != FS_OK) {
        if (created) shell_fs_remove(name);
        print_fs_error(result);
    }
}

static void file_command(char *argument, uint8_t command)
{
    char *name = single_argument(argument);
    int32_t result;

    if (name == 0) {
        print_text("Error: expected one file name\n");
        return;
    }
    if (command == 0) result = shell_fs_create(name);
    else if (command == 1) result = shell_fs_remove(name);
    else {
        show_file(name);
        return;
    }
    if (result != FS_OK) print_fs_error(result);
}

static void program_command(char *argument)
{
    char *name = argument;
    char *parameter = 0;
    int32_t result;

    while (*name == ' ') name++;
    if (*name == '\0') {
        print_text("Usage: run name.lxe [file]\n");
        return;
    }
    argument = name;
    while (*argument != '\0' && *argument != ' ') argument++;
    if (*argument != '\0') {
        *argument++ = '\0';
        parameter = single_argument(argument);
        if (parameter == 0) {
            print_text("Usage: run name.lxe [file]\n");
            return;
        }
    }
    char full_name[FS_PATH_MAX+1];
    if(!shell_path(name,full_name)) { print_text("Error: invalid path\n"); return; }
    char full_parameter[FS_PATH_MAX+1];
    if (parameter && !shell_path(parameter,full_parameter)) { print_text("Error: invalid argument path\n"); return; }
    result = program_run_with_argument(full_name, parameter ? full_parameter : 0);
    if (result == LXE_NOT_FOUND) print_text("Error: program not found\n");
    else if (result == LXE_BAD_FORMAT) print_text("Error: invalid LXE format\n");
    else if (result == LXE_BAD_ADDRESS) print_text("Error: invalid LXE load address\n");
    else if (result != LXE_OK) print_text("Error: could not read LXE\n");
    else new_line();
}

static void floppy_command(char *argument)
{
    char *name = single_argument(argument);
    int32_t result;

    if (name == 0) {
        print_text("Usage: floppy_load NAME.EXT\n");
        return;
    }
    result = fat12_import(name);
    if (result == FLOPPY_OK) {
        print_text("Loaded: ");
        print_text(name);
        new_line();
    } else if (result == FLOPPY_TIMEOUT) print_text("Error: floppy timeout or no disk\n");
    else if (result == FLOPPY_IO_ERROR) print_text("Error: floppy read failed\n");
    else if (result == FLOPPY_BAD_FORMAT) print_text("Error: invalid FAT12 disk\n");
    else if (result == FLOPPY_NOT_FOUND) print_text("Error: file not on floppy\n");
    else if (result == FLOPPY_BAD_NAME) print_text("Error: use a FAT 8.3 file name\n");
    else if (result == FLOPPY_TOO_LARGE) print_text("Error: floppy file exceeds 1 MiB\n");
    else print_fs_error(result);
}

void lunsole_program_write(const char *text)
{
    if (text != 0) {
        print_text(text);
        gui_invalidate_console();
    }
}

void lunsole_notify(const char *text)
{
    if (text == 0) return;
    new_line();
    print_text(text);
    new_line();
    print_text("PC-USER > ");
    input_origin_row = cursor_row;
    input_origin_column = cursor_column;
    redraw_input();
    gui_invalidate_console();
}

void lunsole_keyboard_debug_service(void)
{
    static const char digits[] = "0123456789ABCDEF";
    uint8_t status, code;
    for (uint32_t i = 0; i < 16 && keyboard_debug_take(&status, &code); i++) {
        char text[] = "KBD S=00 SC=00";
        text[6] = digits[status >> 4]; text[7] = digits[status & 15];
        text[12] = digits[code >> 4]; text[13] = digits[code & 15];
        lunsole_notify(text);
    }
}

static uint32_t floppy_page_lines;
static uint8_t floppy_cancelled;

static int32_t floppy_list_item(const char *name)
{
    if (floppy_page_lines == 13) {
        char character;
        floppy_stop();
        print_text("-- More: key / Esc --");
        gui_invalidate_console();
        gui_update(timer_get_ticks(), timer_get_seconds());
        while (!keyboard_pop_char(&character)) { lunsole_keyboard_debug_service(); __asm__ volatile ("hlt"); }
        lunsole_keyboard_debug_service();
        new_line();
        floppy_page_lines = 0;
        if (character == '\x1b') {
            floppy_cancelled = 1;
            return 0;
        }
    }
    print_text(name);
    new_line();
    floppy_page_lines++;
    return 1;
}

static void list_floppy(void)
{
    int32_t result;
    floppy_page_lines = 0;
    floppy_cancelled = 0;
    result = fat12_list(floppy_list_item);
    if (result == 0 && !floppy_cancelled) print_text("(empty)\n");
    else if (result == FLOPPY_TIMEOUT) print_text("Error: floppy timeout or no disk\n");
    else if (result == FLOPPY_IO_ERROR) print_text("Error: floppy read failed\n");
    else if (result < 0) print_text("Error: invalid FAT12 disk\n");
}

static uint8_t net_packet[2048];

static void print_hex_byte(uint8_t value)
{
    static const char digits[] = "0123456789ABCDEF";
    print_char(digits[value >> 4]);
    print_char(digits[value & 15]);
}

/* Read-only PCI inventory: helps identify the real USB controller without
   resetting it or interrupting BIOS mouse/keyboard emulation. */
static void usb_pci_command(void)
{
    struct PciDevice d;
    uint32_t found = 0;
    print_text("USB PCI controllers (vendor:device IF):\n");
    for (uint32_t bus = 0; bus < 256; bus++) {
        d.bus = (uint8_t)bus;
        for (uint32_t slot = 0; slot < 32; slot++) {
            d.slot = (uint8_t)slot; d.function = 0;
            uint32_t first = pci_read32(&d, 0);
            if ((first & 0xffffU) == 0xffffU) continue;
            uint32_t funcs = (pci_read32(&d, 0x0c) & 0x00800000U) ? 8 : 1;
            for (uint32_t fn = 0; fn < funcs; fn++) {
                d.function = (uint8_t)fn;
                uint32_t id = fn ? pci_read32(&d, 0) : first;
                if ((id & 0xffffU) == 0xffffU) continue;
                uint32_t cls = pci_read32(&d, 8);
                if ((cls >> 16) != 0x0c03U) continue;
                print_hex_byte((uint8_t)(id >> 8)); print_hex_byte((uint8_t)id);
                print_char(':'); print_hex_byte((uint8_t)(id >> 24)); print_hex_byte((uint8_t)(id >> 16));
                print_char(' '); print_hex_byte((uint8_t)(cls >> 8)); print_char('\n');
                if (++found == 8) { print_text("(first 8)\n"); return; }
            }
        }
    }
    if (!found) print_text("None found\n");
}

static uint8_t is_gateway_reply(const uint8_t *packet, int32_t length, const uint8_t *mac)
{
    static const uint8_t gateway[4] = { 10, 0, 2, 2 };
    static const uint8_t local[4] = { 10, 0, 2, 15 };
    if (length < 42 || packet[12] != 0x08 || packet[13] != 0x06 ||
        packet[14] != 0 || packet[15] != 1 || packet[16] != 0x08 || packet[17] != 0 ||
        packet[18] != 6 || packet[19] != 4 || packet[20] != 0 || packet[21] != 2) return 0;
    for (uint32_t i = 0; i < 4; i++) {
        if (packet[28 + i] != gateway[i] || packet[38 + i] != local[i]) return 0;
    }
    for (uint32_t i = 0; i < 6; i++) {
        if (packet[32 + i] != mac[i]) return 0;
    }
    return 1;
}

static void net_test(void)
{
    uint8_t mac[6];
    uint8_t request[60];
    int32_t status = e1000_status();
    uint32_t before_irq;
    uint32_t start;
    uint8_t reply = 0;

    if (status != E1000_OK) {
        if (status == E1000_NOT_FOUND) print_text("Network card not found\n");
        else if (status == E1000_BAD_BAR) print_text("E1000: unsupported MMIO BAR\n");
        else if (status == E1000_BAD_IRQ) print_text("E1000: unsupported IRQ\n");
        else if (status == E1000_RESET_TIMEOUT) print_text("E1000: reset timed out\n");
        else if (status == E1000_PCI_COMMAND) print_text("E1000: PCI enable failed\n");
        else print_text("E1000: initialization failed\n");
        return;
    }
    e1000_get_mac(mac);
    print_text(netrtl ? "RTL8139 MAC " : "E1000 MAC ");
    for (uint32_t i = 0; i < 6; i++) {
        if (i != 0) print_char(':');
        print_hex_byte(mac[i]);
    }
    if (netrtl) print_text(" POLLING");
    else { print_text(" IRQ "); print_number(e1000_irq_line()); }
    new_line();
    if (!e1000_link_up()) {
        print_text("Network: link down\n");
        return;
    }
    while (e1000_receive_packet(net_packet, sizeof(net_packet)) > 0) {}
    before_irq = e1000_irq_count();
    for (uint32_t i = 0; i < sizeof(request); i++) request[i] = 0;
    for (uint32_t i = 0; i < 6; i++) {
        request[i] = 0xFF;
        request[6 + i] = mac[i];
        request[22 + i] = mac[i];
    }
    request[12] = 0x08;
    request[13] = 0x06;
    request[15] = 1;
    request[16] = 0x08;
    request[18] = 6;
    request[19] = 4;
    request[21] = 1;
    request[28] = 10;
    request[30] = 2;
    request[31] = 15;
    request[38] = 10;
    request[40] = 2;
    request[41] = 2;
    status = e1000_send_packet(request, sizeof(request));
    if (status != E1000_OK) {
        print_text(status == E1000_TX_BUSY ? "E1000: TX ring busy\n" : "E1000: TX failed\n");
        return;
    }
    print_text("ARP request queued: 10.0.2.2\n");
    start = timer_get_ticks();
    while ((uint32_t)(timer_get_ticks() - start) < 200) {
        int32_t length;
        while ((length = e1000_receive_packet(net_packet, sizeof(net_packet))) > 0) {
            if (is_gateway_reply(net_packet, length, mac)) reply = 1;
        }
        if (reply && e1000_tx_complete()) break;
        __asm__ volatile ("hlt");
    }
    print_text(e1000_tx_complete() ? "TX descriptor complete\n" : "TX completion timeout\n");
    print_text(reply ? "RX: gateway ARP reply\n" : "RX: no ARP reply in 2s\n");
    print_text("RX total ");
    print_number(e1000_rx_count());
    print_text(" dropped ");
    print_number(e1000_rx_dropped());
    print_text(" IRQ delta ");
    print_number(e1000_irq_count() - before_irq);
    new_line();
}

static void http_command(char *argument)
{
    char *url = single_argument(argument);
    struct NetHttpResult result;
    int32_t status;
    if (url == 0) {
        print_text("Usage: http_get host[:port][/path]\n");
        return;
    }
    print_text("HTTP: connecting...\n");
    gui_invalidate_console();
    gui_update(timer_get_ticks(), timer_get_seconds());
    status = net_http_get(url, &result);
    if (status != NET_OK) {
        if (status == NET_TLS_ERROR) print_text("HTTPS: TLS connection or verification failed\n");
        else if (status == NET_BAD_URL) print_text("HTTP: invalid URL\n");
        else if (status == NET_NO_DEVICE) print_text("HTTP: E1000 unavailable\n");
        else if (status == NET_LINK_DOWN) print_text("HTTP: link down\n");
        else if (status == NET_ARP_TIMEOUT) print_text("HTTP: ARP timeout\n");
        else if (status == NET_DNS_TIMEOUT) print_text("HTTP: DNS timeout\n");
        else if (status == NET_DNS_ERROR) print_text("HTTP: DNS lookup failed\n");
        else if (status == NET_TCP_TIMEOUT) print_text("HTTP: TCP timeout\n");
        else if (status == NET_TCP_RESET) print_text("HTTP: connection reset\n");
        else if (status == NET_HTTP_ERROR) print_text("HTTP: invalid or incomplete response\n");
        else print_text("HTTP: network error\n");
        return;
    }
    for (uint32_t i = 0; result.status[i] != '\0'; i++) {
        char ch = result.status[i];
        print_char(ch >= 32 && ch <= 126 ? ch : '?');
    }
    new_line();
    for (uint32_t i = 0; i < result.body_length; i++) {
        uint8_t ch = result.body[i];
        if (ch == '\n') print_char('\n');
        else if (ch == '\r') continue;
        else if (ch == '\t') print_char(' ');
        else print_char(ch >= 32 && ch <= 126 ? (char)ch : '?');
    }
    if (result.body_length != 0 && result.body[result.body_length - 1] != '\n') new_line();
    print_text("Body bytes: ");
    print_number(result.body_total);
    if (result.truncated) print_text(" (preview/limit)");
    new_line();
}

#define HISTORY_SIZE 10
#define DOWNLOAD_LIMIT 65536U

static char history_entries[HISTORY_SIZE][INPUT_MAX + 1];
static uint32_t history_count;
static uint8_t view_data[FS_POOL_SIZE];
static uint32_t page_lines;
static uint8_t page_cancelled;

static void history_add(const char *text)
{
    if (!text[0]) return;
    if (history_count == HISTORY_SIZE) {
        for (uint32_t i = 1; i < HISTORY_SIZE; i++)
            for (uint32_t j = 0; j <= INPUT_MAX; j++) history_entries[i - 1][j] = history_entries[i][j];
        history_count--;
    }
    for (uint32_t i = 0; i <= INPUT_MAX; i++) {
        history_entries[history_count][i] = text[i];
        if (!text[i]) break;
    }
    history_count++;
}

static void show_history(void)
{
    for (uint32_t i = 0; i < history_count; i++) {
        print_number(i + 1);
        print_text("  ");
        print_text(history_entries[i]);
        new_line();
    }
}

static int two_arguments(char *text, char **first, char **second)
{
    while (*text == ' ') text++;
    if (!*text) return 0;
    *first = text;
    while (*text && *text != ' ') text++;
    if (!*text) return 0;
    *text++ = 0;
    *second = single_argument(text);
    return *second != 0;
}

static void page_begin(void)
{
    page_lines = 0;
    page_cancelled = 0;
}

static void page_char(char ch)
{
    if (page_cancelled) return;
    if (page_lines >= 12) {
        char key;
        print_text("-- More: key / Esc --");
        gui_invalidate_console();
        gui_update(timer_get_ticks(), timer_get_seconds());
        while (!keyboard_pop_char(&key)) { lunsole_keyboard_debug_service(); __asm__ volatile ("hlt"); }
        lunsole_keyboard_debug_service();
        new_line();
        page_lines = 0;
        if (key == 27) { page_cancelled = 1; return; }
    }
    if (ch == '\n' || cursor_column == COLUMNS) page_lines++;
    print_char(ch);
}

static void page_text(const char *text)
{
    while (*text && !page_cancelled) page_char(*text++);
}

static void tree_command(const char *source)
{
    char path[FS_PATH_MAX + 1];
    uint32_t indexes[FS_MAX_FILES + 1] = {0};
    uint32_t lengths[FS_MAX_FILES + 1];
    uint32_t depth = 0, length = 0;
    const Directory *dir;
    if (!shell_path(source,path)) { print_text("Error: invalid path\n"); return; }
    while (path[length]) length++;
    if (!length || !fs_list(path)) { print_text("Error: directory not found\n"); return; }
    lengths[0] = length;
    page_begin();
    page_text(path);
    page_char('\n');
    while (!page_cancelled) {
        const File *entry;
        uint32_t i;
        dir = shell_fs_list(path);
        if (!dir) { print_text("Error: directory changed\n"); return; }
        if (indexes[depth] >= dir->file_count) {
            if (!depth) break;
            depth--;
            path[lengths[depth]] = 0;
            continue;
        }
        entry = &dir->files[indexes[depth]++];
        for (i = 0; i <= depth; i++) page_text("  ");
        page_text(entry->name);
        if (entry->is_directory) page_char('/');
        page_char('\n');
        if (!entry->is_directory || page_cancelled) continue;
        length = lengths[depth];
        if (length > 1 && path[length - 1] != '/') {
            if (length >= FS_PATH_MAX) { print_text("Error: tree limit\n"); return; }
            path[length++] = '/';
        }
        for (i = 0; entry->name[i] && length < FS_PATH_MAX; i++) path[length++] = entry->name[i];
        if (entry->name[i] || depth == FS_MAX_FILES) { print_text("Error: tree limit\n"); return; }
        path[length] = 0;
        depth++;
        lengths[depth] = length;
        indexes[depth] = 0;
    }
}

static void page_range(uint32_t start, uint32_t end)
{
    for (uint32_t i = start; i < end && !page_cancelled; i++) {
        uint8_t ch = view_data[i];
        if (ch == '\r') continue;
        page_char(ch == '\n' || (ch >= 32 && ch <= 126) ? (char)ch : '?');
    }
    if (end > start && view_data[end - 1] != '\n') page_char('\n');
}

static void text_view(const char *name, uint8_t mode, const char *needle)
{
    int32_t result = shell_fs_read(name, view_data, sizeof(view_data));
    uint32_t size, start = 0, lines_seen = 0;
    if (result < 0) { print_fs_error(result); return; }
    size = (uint32_t)result;
    page_begin();
    if (mode == 0) {
        uint32_t end = 0;
        while (end < size && lines_seen < 10) if (view_data[end++] == '\n') lines_seen++;
        page_range(0, end);
    } else if (mode == 1) {
        uint32_t end = size;
        if (end && view_data[end - 1] == '\n') end--;
        while (end && lines_seen < 10) {
            end--;
            if (view_data[end] == '\n' && ++lines_seen == 10) start = end + 1;
        }
        page_range(start, size);
    } else {
        uint32_t n = 0;
        while (needle[n]) n++;
        while (start < size && !page_cancelled) {
            uint32_t end = start;
            uint8_t found = 0;
            while (end < size && view_data[end] != '\n') end++;
            for (uint32_t i = start; i + n <= end && !found; i++) {
                uint32_t j = 0;
                while (j < n && view_data[i + j] == (uint8_t)needle[j]) j++;
                if (j == n) found = 1;
            }
            if (found) page_range(start, end < size ? end + 1 : end);
            start = end < size ? end + 1 : end;
        }
    }
}

static void hexdump_command(const char *name)
{
    static const char digits[] = "0123456789ABCDEF";
    int32_t result = shell_fs_read(name, view_data, sizeof(view_data));
    if (result < 0) { print_fs_error(result); return; }
    page_begin();
    for (uint32_t i = 0; i < (uint32_t)result && !page_cancelled; i += 8) {
        for (int32_t shift = 28; shift >= 0; shift -= 4) page_char(digits[(i >> shift) & 15]);
        page_text(": ");
        for (uint32_t j = 0; j < 8 && i + j < (uint32_t)result; j++) {
            uint8_t b = view_data[i + j];
            page_char(digits[b >> 4]);
            page_char(digits[b & 15]);
            page_char(' ');
        }
        page_char('\n');
    }
}

static void wget_command(char *argument)
{
    struct NetHttpResult result;
    char *url = argument, *target = 0, *p;
    int32_t status;
    while (*url == ' ') url++;
    if (!*url) { print_text("Usage: wget URL [file]\n"); return; }
    p = url;
    while (*p && *p != ' ') p++;
    if (*p) {
        *p++ = 0;
        target = single_argument(p);
        if (!target) { print_text("Usage: wget URL [file]\n"); return; }
    } else {
        char *start = url;
        if (starts_with(start, "https://")) start += 8;
        else if (starts_with(start, "http://")) start += 7;
        while (*start && *start != '/') start++;
        if (!*start || !start[1]) target = "index.html";
        else {
            target = start + 1;
            for (p = target; *p && *p != '?' && *p != '#'; p++) if (*p == '/') target = p + 1;
            if (*p || !*target) { print_text("Use wget URL file for this URL\n"); return; }
        }
    }
    status = shell_fs_read(target, 0, 0);
    if (status >= 0 || status == FS_IS_DIR) { print_text("Error: destination exists\n"); return; }
    if (status != FS_NOT_FOUND) { print_fs_error(status); return; }
    print_text("HTTP: downloading...\n");
    gui_invalidate_console();
    gui_update(timer_get_ticks(), timer_get_seconds());
    status = net_http_get_into(url, &result, view_data, DOWNLOAD_LIMIT);
    if (status != NET_OK) { print_text("Error: download failed, code "); print_number((uint32_t)(-status)); new_line(); return; }
    if (result.status[9] != '2') { print_text("Error: HTTP status not 2xx\n"); return; }
    if (result.truncated || result.body_length != result.body_total) { print_text("Error: download exceeds HTTP limit\n"); return; }
    status = shell_fs_create(target);
    if (status != FS_OK) { print_fs_error(status); return; }
    status = shell_fs_write(target, view_data, result.body_length);
    if (status != FS_OK) { shell_fs_remove(target); print_fs_error(status); return; }
    print_text("Saved "); print_number(result.body_length); print_text(" bytes to "); print_text(target); new_line();
}

void lunsole_init(void)
{
    history_count = 0;
    shell_cwd[0]='/';shell_cwd[1]=0;
    reset_screen();
    print_text("Lunsole v0.1\nType help for commands\n");
    prompt();
}

static void execute(void);

int32_t lunsole_run_script(const char *path)
{
    static char script[4097];
    char saved[INPUT_MAX + 1];
    uint32_t saved_length = input_length, saved_excess = input_excess;
    struct TextEdit saved_editor = input_editor;
    static uint8_t running;
    int32_t count;
    uint32_t pos = 0, lines_count = 0;
    if (running || !path) return -1;
    count = shell_fs_read(path, script, 4096);
    if (count < 0 || shell_fs_read_at(path, 4096, script + 4096, 1) != 0) return -1;
    script[count] = 0;
    while (pos < (uint32_t)count) {
        uint32_t start = pos, length;
        while (pos < (uint32_t)count && script[pos] != '\n') {
            if ((script[pos] < 32 || script[pos] > 126) && script[pos] != '\r') return -1;
            pos++;
        }
        length = pos - start;
        if (length && script[start + length - 1] == '\r') length--;
        if (length > INPUT_MAX || ++lines_count > 64) return -1;
        for (uint32_t j = 0; j < length; j++) if (script[start + j] == '\r') return -1;
        if (pos < (uint32_t)count) pos++;
    }
    for (uint32_t i = 0; i <= INPUT_MAX; i++) saved[i] = input[i];
    running = 1;
    pos = 0;
    while (pos < (uint32_t)count) {
        uint32_t start = pos, length;
        while (pos < (uint32_t)count && script[pos] != '\n') pos++;
        length = pos - start;
        if (length && script[start + length - 1] == '\r') length--;
        if (pos < (uint32_t)count) pos++;
        while (length && script[start] == ' ') { start++; length--; }
        while (length && script[start + length - 1] == ' ') length--;
        for (uint32_t i = 0; i < length; i++) input[i] = script[start + i];
        input[length] = 0;
        if (!length) continue;
        if (!(equal(input, "echo") || starts_with(input, "echo ") || equal(input, "ls") ||
              starts_with(input, "ls ") || starts_with(input, "cat ") || starts_with(input, "touch ") ||
              starts_with(input, "rm ") || starts_with(input, "mkdir ") || equal(input, "time") ||
              equal(input, "uptime") || equal(input, "version") || equal(input, "df") ||
              equal(input, "mem") || equal(input, "hostname") || starts_with(input, "cp ") ||
              starts_with(input, "mv ") || starts_with(input, "rmdir "))) {
            print_text("Script: command not allowed\n");
            running = 0;
            for (uint32_t i = 0; i <= INPUT_MAX; i++) input[i] = saved[i];
            input_length = saved_length;
            input_excess = saved_excess;
            input_editor = saved_editor;
            redraw_input();
            gui_invalidate_console();
            return -1;
        }
        print_text(input);
        execute();
    }
    running = 0;
    for (uint32_t i = 0; i <= INPUT_MAX; i++) input[i] = saved[i];
    input_length = saved_length;
    input_excess = saved_excess;
    input_editor = saved_editor;
    redraw_input();
    gui_invalidate_console();
    return 0;
}

static void execute(void)
{
    new_line();
    if (equal(input, "help")) {
        print_text("help clear cd pwd time reboot shutdown\nfiles: ls cat mkdir touch rm cp mv\nrmdir tree version df mem history\nusb_pci run fileman savefs net_test\nhttp_get wget ping\n");
    } else if (equal(input, "cd")) {
        cd_command(0);
    } else if (starts_with(input, "cd ")) {
        char *p=single_argument(input+3);
        if(!p)print_text("Usage: cd path\n");else cd_command(p);
    } else if (equal(input, "pwd")) {
        print_text(shell_cwd);new_line();
    } else if (equal(input, "usb_pci")) {
        usb_pci_command();
    } else if (equal(input, "kbd_debug on")) {
        keyboard_debug_set(1);
        print_text("Keyboard debug ON (scancodes)\n");
    } else if (equal(input, "kbd_debug off")) {
        keyboard_debug_set(0);
        print_text("Keyboard debug OFF\n");
    } else if (equal(input, "kbd_status")) {
        print_text("KBD init stage: "); print_number(keyboard_init_stage());
        print_text("  IRQ1 masked: "); print_number(interrupts_keyboard_masked());
        print_text("\nIRQs: "); print_number(keyboard_irq_count());
        print_text("  dropped: "); print_number(keyboard_drop_count());
        print_text("\nDebug: "); print_text(keyboard_debug_enabled() ? "ON" : "OFF");
        print_text("  log dropped: "); print_number(keyboard_debug_drop_count()); new_line();
    } else if (equal(input, "version")) {
        print_text("Lumo OS v1.0\nLumo kernel v1.0\n");
    } else if (equal(input, "hostname")) {
        print_text("lumo-pc\n");
    } else if (equal(input, "mem")) {
        uint32_t mib;
        if (bios_memory_mib(&mib)) { print_text("BIOS usable RAM: "); print_number(mib); print_text(" MiB\n"); }
        else print_text("BIOS memory map unavailable\n");
    } else if (equal(input, "df")) {
        uint32_t used = fs_used_bytes();
        print_text("RAM disk used: "); print_number(used);
        print_text(" B\nRAM disk free: "); print_number(FS_POOL_SIZE - used);
        print_text(" B\n");
    } else if (equal(input, "history")) {
        show_history();
    } else if (equal(input, "cp") || equal(input, "mv")) {
        print_text("Usage: cp|mv source destination\n");
    } else if (starts_with(input, "cp ") || starts_with(input, "mv ")) {
        char *source, *target;
        uint8_t copy = input[0] == 'c';
        if (!two_arguments(input + 3, &source, &target)) print_text("Usage: cp|mv source destination\n");
        else {
            int32_t result = copy ? shell_fs_copy(source, target) : shell_fs_move(source, target);
            if (result != FS_OK) print_fs_error(result);
        }
    } else if (equal(input, "rmdir")) {
        print_text("Usage: rmdir path\n");
    } else if (starts_with(input, "rmdir ")) {
        char *path = single_argument(input + 6);
        int32_t result = path ? shell_fs_rmdir(path) : FS_INVALID;
        if (result != FS_OK) print_fs_error(result);
    } else if (equal(input, "tree")) {
        tree_command(shell_cwd);
    } else if (starts_with(input, "tree ")) {
        char *path = single_argument(input + 5);
        if (path) tree_command(path);
        else print_text("Usage: tree [path]\n");
    } else if (starts_with(input, "head ") || starts_with(input, "tail ")) {
        uint8_t mode = input[0] == 't';
        char *path = single_argument(input + 5);
        if (path) text_view(path, mode, 0);
        else print_text("Usage: head|tail file\n");
    } else if (starts_with(input, "grep ")) {
        char *needle, *path;
        if (two_arguments(input + 5, &needle, &path)) text_view(path, 2, needle);
        else print_text("Usage: grep text file\n");
    } else if (starts_with(input, "hexdump ")) {
        char *path = single_argument(input + 8);
        if (path) hexdump_command(path);
        else print_text("Usage: hexdump file\n");
    } else if (equal(input, "head") || equal(input, "tail") || equal(input, "grep") || equal(input, "hexdump")) {
        print_text("Error: missing argument\n");
    } else if (equal(input, "wget")) {
        print_text("Usage: wget URL [file]\n");
    } else if (starts_with(input, "wget ")) {
        wget_command(input + 5);
    } else if (equal(input, "ping") || starts_with(input, "ping ")) {
        print_text("Not implemented\n");
    } else if (equal(input, "clear")) {
        reset_screen();
    } else if (equal(input, "reboot")) {
        power_reboot();
        print_text("Error: reboot failed\n");
    } else if (equal(input, "shutdown")) {
        if (power_shutdown() != 0) print_text("Error: shutdown unsupported or failed\n");
    } else if (equal(input, "fileman")) {
        if (program_run_builtin_fileman() != LXE_OK) print_text("Error: cannot start FileMan\n");
    } else if (equal(input, "savefs")) {
        print_text("Saving RAM disk...\n");
        gui_invalidate_console();
        gui_update(timer_get_ticks(), timer_get_seconds());
        if (snapshot_save() == 0) print_text("Saved to data image\n");
        else print_text("Error: data image not saved\n");
    } else if (equal(input, "floppy_ls")) {
        list_floppy();
    } else if (equal(input, "net_test")) {
        net_test();
    } else if (equal(input, "http_get")) {
        print_text("Usage: http_get host[:port][/path]\n");
    } else if (starts_with(input, "http_get ")) {
        http_command(input + 9);
    } else if (equal(input, "uptime")) {
        print_text("Uptime: ");
        print_number(timer_get_ticks() / 100);
        print_text(" seconds\n");
    } else if (equal(input, "time")) {
        uint32_t seconds = timer_get_seconds();
        uint32_t hours = (seconds / 3600) % 24;
        uint32_t minutes = (seconds / 60) % 60;
        char text[6];
        text[0] = (char)('0' + hours / 10);
        text[1] = (char)('0' + hours % 10);
        text[2] = ':';
        text[3] = (char)('0' + minutes / 10);
        text[4] = (char)('0' + minutes % 10);
        text[5] = '\0';
        print_text(text);
        new_line();
    } else if (equal(input, "ls")) {
        list_files(shell_cwd);
    } else if (equal(input, "ls /")) {
        list_files("/");
    } else if (starts_with(input, "ls ")) {
        char *path = single_argument(input + 3);
        if (path) list_files(path);
        else print_text("Usage: ls /path\n");
    } else if (starts_with(input, "mkdir ")) {
        char *path = single_argument(input + 6);
        int32_t result = path ? shell_fs_mkdir(path) : FS_INVALID;
        if (result != FS_OK) print_fs_error(result);
    } else if (equal(input, "touch") || equal(input, "cat") || equal(input, "rm")) {
        print_text("Error: expected one file name\n");
    } else if (starts_with(input, "touch ")) {
        file_command(input + 6, 0);
    } else if (starts_with(input, "rm ")) {
        file_command(input + 3, 1);
    } else if (starts_with(input, "cat ")) {
        file_command(input + 4, 2);
    } else if (equal(input, "run_script")) {
        print_text("Usage: run_script /path.SH\n");
    } else if (starts_with(input, "run_script ")) {
        char *path = single_argument(input + 11);
        if (!path || lunsole_run_script(path) != 0) print_text("Error: script failed or refused\n");
    } else if (equal(input, "run")) {
        print_text("Usage: run name.lxe\n");
    } else if (starts_with(input, "run ")) {
        program_command(input + 4);
    } else if (equal(input, "floppy_load")) {
        print_text("Usage: floppy_load NAME.EXT\n");
    } else if (starts_with(input, "floppy_load ")) {
        floppy_command(input + 12);
    } else if (equal(input, "echo")) {
        new_line();
    } else if (starts_with(input, "echo ")) {
        echo_command(input + 5);
    } else if (input[0] != '\0') {
        print_text("Unknown command. Type help.\n");
    }
    prompt();
}

void lunsole_input(char character)
{
    int32_t key = (uint8_t)character;
    if (key == 10) {
        cursor_row = input_end_row; cursor_column = input_end_column;
        if (input_excess) { new_line(); print_text("Error: command too long\n"); prompt(); return; }
        if (equal(input, "!!")) {
            if (!history_count) {
                new_line();
                print_text("History is empty\n");
                prompt();
                return;
            }
            for (uint32_t i = 0; i <= INPUT_MAX; i++) {
                input[i] = history_entries[history_count - 1][i];
                if (!input[i]) break;
            }
            new_line();
            print_text("Repeat: ");
            print_text(input);
        }
        history_add(input);
        execute();
    } else {
        if (key == 8 && input_excess) { input_excess--; return; }
        if (key >= 32 && key <= 126 && input_length == INPUT_MAX && input_editor.cursor == input_editor.anchor) {
            if (input_excess != 0xffffffffU) input_excess++;
            return;
        }
        if (key == KEY_CTRL_V) {
            uint32_t size = 0;
            const char *clip = clipboard_get(&size);
            for (uint32_t i = 0; i < size; i++) if (clip[i] == '\n') return;
        }
        if (text_edit_key(&input_editor, key, COLUMNS, clipboard_set, clipboard_get)) redraw_input();
    }
}

void lunsole_draw(int x, int y)
{
    for (uint32_t row = 0; row < ROWS; row++) {
        gui_draw_text(x, y + (int32_t)row * 18, lines[row], 0x00FFFDF0);
    }
    {
        uint32_t begin = edit_min(input_editor.cursor, input_editor.anchor), end = edit_max(input_editor.cursor, input_editor.anchor);
        for (uint32_t i = begin; i < end; i++) {
            uint32_t position = input_origin_column + i;
            uint32_t row = input_origin_row + position / COLUMNS, col = position % COLUMNS;
            if (row < ROWS) {
                char one[2] = {input[i], 0};
                gui_rect(x + (int32_t)col * 12, y + (int32_t)row * 18, 12, 16, 0x00BDD9A9);
                gui_draw_text(x + (int32_t)col * 12, y + (int32_t)row * 18, one, 0x00132218);
            }
        }
    }
    if (cursor_column < COLUMNS) {
        gui_rect(x + (int32_t)cursor_column * 12, y + (int32_t)cursor_row * 18 + 15, 10, 2, 0x00FFD700);
    }
}

uint32_t lunsole_cursor_row(void)
{
    return cursor_row;
}

uint32_t lunsole_cursor_column(void)
{
    return cursor_column;
}
