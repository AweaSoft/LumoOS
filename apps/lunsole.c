#include <stdint.h>
#include "lunsole.h"
#include "../gui/gui.h"
#include "../drivers/timer.h"
#include "../kernel/fs.h"
#include "../kernel/loader.h"
#include "../kernel/fat12.h"
#include "../drivers/floppy.h"
#include "../drivers/keyboard.h"
#include "../drivers/e1000.h"
#include "../net/net.h"

#define COLUMNS 46
#define ROWS 17
#define INPUT_MAX (COLUMNS - 2)

static char lines[ROWS][COLUMNS + 1];
static char input[INPUT_MAX + 1];
static uint32_t cursor_row;
static uint32_t cursor_column;
static uint32_t input_length;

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
    input[0] = '\0';
    print_text("> ");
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

static void print_fs_error(int32_t error)
{
    if (error == FS_NOT_FOUND) print_text("Error: file not found\n");
    else if (error == FS_EXISTS) print_text("Error: file already exists\n");
    else if (error == FS_NO_SPACE) print_text("Error: RAM disk is full\n");
    else if (error == FS_TOO_MANY_FILES) print_text("Error: file limit reached\n");
    else print_text("Error: invalid name or argument\n");
}

static void list_files(void)
{
    const Directory *directory = fs_list("/");
    if (directory == 0) {
        print_text("Error: root directory missing\n");
        return;
    }
    if (directory->file_count == 0) {
        print_text("(empty)\n");
        return;
    }
    for (uint32_t i = 0; i < directory->file_count; i++) {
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
        count = fs_read_at(name, offset, buffer, sizeof(buffer));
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

    result = fs_create(name);
    if (result == FS_OK) created = 1;
    else if (result != FS_EXISTS) {
        print_fs_error(result);
        return;
    }
    result = fs_write(name, text, (uint32_t)(end - text));
    if (result != FS_OK) {
        if (created) fs_remove(name);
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
    if (command == 0) result = fs_create(name);
    else if (command == 1) result = fs_remove(name);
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
    result = program_run_with_argument(name, parameter);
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
    print_text("> ");
    print_text(input);
    gui_invalidate_console();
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
        while (!keyboard_pop_char(&character)) __asm__ volatile ("hlt");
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
        if (status == E1000_NOT_FOUND) print_text("E1000 not found\n");
        else if (status == E1000_BAD_BAR) print_text("E1000: unsupported MMIO BAR\n");
        else if (status == E1000_BAD_IRQ) print_text("E1000: unsupported IRQ\n");
        else if (status == E1000_RESET_TIMEOUT) print_text("E1000: reset timed out\n");
        else if (status == E1000_PCI_COMMAND) print_text("E1000: PCI enable failed\n");
        else print_text("E1000: initialization failed\n");
        return;
    }
    e1000_get_mac(mac);
    print_text("E1000 MAC ");
    for (uint32_t i = 0; i < 6; i++) {
        if (i != 0) print_char(':');
        print_hex_byte(mac[i]);
    }
    print_text(" IRQ ");
    print_number(e1000_irq_line());
    new_line();
    if (!e1000_link_up()) {
        print_text("E1000: link down\n");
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
        if (status == NET_BAD_URL) print_text("HTTP: invalid URL or unsupported HTTPS\n");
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

void lunsole_init(void)
{
    reset_screen();
    print_text("Lunsole v0.1\nType help for commands\n");
    prompt();
}

static void execute(void)
{
    new_line();
    if (equal(input, "help")) {
        print_text("help clear time uptime reboot echo\nls touch cat rm run\nfloppy_ls floppy_load net_test\nhttp_get\n");
    } else if (equal(input, "clear")) {
        reset_screen();
    } else if (equal(input, "reboot")) {
        keyboard_reboot();
        print_text("Error: reboot failed\n");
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
    } else if (equal(input, "ls") || equal(input, "ls /")) {
        list_files();
    } else if (equal(input, "touch") || equal(input, "cat") || equal(input, "rm")) {
        print_text("Error: expected one file name\n");
    } else if (starts_with(input, "touch ")) {
        file_command(input + 6, 0);
    } else if (starts_with(input, "rm ")) {
        file_command(input + 3, 1);
    } else if (starts_with(input, "cat ")) {
        file_command(input + 4, 2);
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
    if (character == '\n') {
        execute();
    } else if (character == '\b') {
        if (input_length > 0) {
            input[--input_length] = '\0';
            lines[cursor_row][--cursor_column] = ' ';
        }
    } else if (character >= 32 && character <= 126 && input_length < INPUT_MAX) {
        input[input_length++] = character;
        input[input_length] = '\0';
        lines[cursor_row][cursor_column++] = character;
    }
}

void lunsole_draw(int x, int y)
{
    for (uint32_t row = 0; row < ROWS; row++) {
        gui_draw_text(x, y + (int32_t)row * 18, lines[row], 0x00FFFDF0);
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
