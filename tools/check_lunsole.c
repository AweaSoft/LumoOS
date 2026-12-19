#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../apps/lunsole.c"

int bios_memory_mib(uint32_t *mib) { *mib=123; return 1; }
const struct RtlApi *netrtl;
static int mock_http;
static int mock_calls;
void gui_invalidate_console(void) {}
void gui_update(uint32_t a, uint32_t b) { (void)a; (void)b; }
void gui_draw_text(int32_t a, int32_t b, const char *c, uint32_t d) { (void)a; (void)b; (void)c; (void)d; }
void gui_rect(int32_t a, int32_t b, int32_t c, int32_t d, uint32_t e) { (void)a; (void)b; (void)c; (void)d; (void)e; }
uint32_t timer_get_ticks(void) { return 0; }
uint32_t timer_get_seconds(void) { return 0; }
uint8_t keyboard_pop_char(char *c) { *c = ' '; return 1; }
int32_t keyboard_reboot(void) { return -1; }
int32_t power_shutdown(void) { return -1; }
int32_t power_reboot(void) { return -1; }
void keyboard_debug_set(uint8_t enabled) { (void)enabled; }
uint8_t keyboard_debug_take(uint8_t *s, uint8_t *c) { (void)s; (void)c; return 0; }
uint8_t keyboard_debug_enabled(void) { return 0; }
uint8_t keyboard_init_stage(void) { return 0; }
uint32_t keyboard_irq_count(void) { return 0; }
uint32_t keyboard_drop_count(void) { return 0; }
uint32_t keyboard_debug_drop_count(void) { return 0; }
uint8_t interrupts_keyboard_masked(void) { return 0; }
int32_t snapshot_save(void) { return 0; }
int32_t program_run_with_argument(const char *a, const char *b) { (void)a; (void)b; return 0; }
int32_t program_run_builtin_fileman(void) { return 0; }
int32_t fat12_import(const char *s) { (void)s; return -1; }
int32_t fat12_list(int32_t (*f)(const char *)) { (void)f; return 0; }
void floppy_stop(void) {}
int32_t e1000_status(void) { return E1000_NOT_FOUND; }
void e1000_get_mac(uint8_t *p) { memset(p, 0, 6); }
uint8_t e1000_irq_line(void) { return 0; }
uint8_t e1000_link_up(void) { return 0; }
int32_t e1000_receive_packet(uint8_t *p, uint16_t n) { (void)p; (void)n; return 0; }
int32_t e1000_send_packet(uint8_t *p, uint16_t n) { (void)p; (void)n; return 0; }
int32_t e1000_tx_complete(void) { return 1; }
uint32_t e1000_irq_count(void) { return 0; }
uint32_t e1000_rx_count(void) { return 0; }
uint32_t e1000_rx_dropped(void) { return 0; }
int32_t net_http_get_into(const char *url, struct NetHttpResult *r, uint8_t *out, uint32_t cap)
{
    static const uint8_t data[] = {0, 1, 255, 10};
    (void)url;
    mock_calls++;
    memset(r, 0, sizeof(*r));
    if (mock_http == 3) return NET_TCP_TIMEOUT;
    strcpy(r->status, mock_http == 1 ? "HTTP/1.0 404 Not Found" : "HTTP/1.0 200 OK");
    r->truncated = mock_http == 2;
    r->body_length = r->body_total = sizeof(data);
    assert(cap >= sizeof(data));
    memcpy(out, data, sizeof(data));
    return NET_OK;
}
int32_t net_http_get(const char *url, struct NetHttpResult *r) { return net_http_get_into(url, r, r->body, sizeof(r->body)); }

static void type_command(const char *command)
{
    while (*command) lunsole_input(*command++);
    lunsole_input('\n');
}
static int screen_has(const char *text)
{
    for (uint32_t i = 0; i < ROWS; i++) if (strstr(lines[i], text)) return 1;
    return 0;
}
static void file(const char *path, const char *data)
{
    assert(fs_create(path) == FS_OK);
    assert(fs_write(path, data, (uint32_t)strlen(data)) == FS_OK);
}
int main(void)
{
    char buf[32];
    static const char text[] = "one\ntwo\nthree\nfour\nfive\nsix\nseven\neight\nnine\nten\neleven\ntwelve\n";
    static const uint8_t expected[] = {0, 1, 255, 10};
    fs_init(); lunsole_init(); assert(screen_has("PC-USER > "));
    for (const char *p="hello world"; *p; p++) lunsole_input(*p);
    for (int i=0;i<5;i++) lunsole_input((char)KEY_SHIFT_LEFT);
    lunsole_input(KEY_CTRL_C);lunsole_input((char)KEY_END);lunsole_input('!');lunsole_input(KEY_CTRL_V);
    assert(!strcmp(input,"hello world!world"));
    lunsole_input(KEY_CTRL_A);lunsole_input('x');assert(!strcmp(input,"x"));
    reset_screen();prompt();
    type_command("!!"); assert(screen_has("History is empty"));
    type_command("echo replay"); type_command("!!");
    assert(history_count == 2 && !strcmp(history_entries[1], "echo replay"));
    for (int i = 0; i < 11; i++) type_command("hostname");
    assert(history_count == 10 && !strcmp(history_entries[0], "hostname"));
    type_command("history"); assert(history_count == 10 && !strcmp(history_entries[9], "history"));
    assert(fs_mkdir("/d") == 0); assert(fs_mkdir("/d/sub") == 0);
    file("/d/a", text); file("/d/sub/b", "inside");
    type_command("cp /d/a /d/c"); assert(fs_read("/d/c", buf, 3) == 3 && !memcmp(buf, "one", 3));
    type_command("mv /d/c /d/z"); assert(fs_read("/d/c", 0, 0) == FS_NOT_FOUND && fs_read("/d/z", 0, 0) == 0);
    reset_screen(); type_command("rmdir /d/sub"); assert(screen_has("not empty"));
    reset_screen(); type_command("tree /d"); assert(screen_has("sub/") && screen_has("b") && screen_has("z"));
    reset_screen(); type_command("head /d/a"); assert(screen_has("one") && screen_has("ten") && !screen_has("eleven"));
    reset_screen(); type_command("tail /d/a"); assert(screen_has("three") && screen_has("twelve") && !screen_has("one"));
    reset_screen(); type_command("grep even /d/a"); assert(screen_has("seven") && screen_has("eleven") && !screen_has("twelve"));
    reset_screen(); type_command("hexdump /d/sub/b"); assert(screen_has("69 6E 73 69 64 65"));
    reset_screen(); type_command("df"); assert(screen_has("RAM disk used:"));
    type_command("cd /d"); assert(!strcmp(shell_cwd,"/d"));
    type_command("mkdir new"); type_command("echo test > new/a");
    assert(fs_read("/d/new/a",buf,sizeof(buf))==4 && !memcmp(buf,"test",4));
    type_command("cp a new/copy"); assert(fs_read("/d/new/copy",buf,3)==3&&!memcmp(buf,"one",3));
    type_command("mv new/copy new/moved"); assert(fs_read("/d/new/moved",buf,3)==3);
    reset_screen(); type_command("tree new"); assert(screen_has("/d/new") && screen_has("moved"));
    file("/d/test.SH","echo done > sub/out\n");
    assert(lunsole_run_script("test.SH")==0 && fs_read("/d/sub/out",buf,4)==4 && !memcmp(buf,"done",4));
    type_command("cd new/../sub"); assert(!strcmp(shell_cwd,"/d/sub"));
    type_command("cd .."); assert(!strcmp(shell_cwd,"/d"));
    type_command("cd /nonexistent"); assert(!strcmp(shell_cwd,"/d"));
    type_command("rmdir ."); assert(fs_list("/d")!=0);
    type_command("cd /"); assert(!strcmp(shell_cwd,"/"));
    reset_screen(); type_command("mem"); assert(screen_has("BIOS usable RAM: 123 MiB"));
    reset_screen(); type_command("ping 1.2.3.4"); assert(screen_has("Not implemented"));
    file("/s.SH", "echo SCRIPT\r\ncp /d/a /d/c\r\n  \r\nhostname\r\n");
    assert(lunsole_run_script("/s.SH") == 0 && fs_read("/d/c", 0, 0) == 0);
    file("/bad.SH", "echo ok\nrun_script /bad.SH\n");
    assert(lunsole_run_script("/bad.SH") == -1);
    reset_screen(); mock_http = 0; type_command("wget http://test/binary");
    assert(fs_read("binary", buf, sizeof(buf)) == 4 && !memcmp(buf, expected, 4));
    int calls = mock_calls;
    type_command("wget http://test/binary"); assert(mock_calls == calls);
    mock_http = 1; type_command("wget http://test/nope"); assert(fs_read("nope", 0, 0) == FS_NOT_FOUND);
    mock_http = 2; type_command("wget http://test/large"); assert(fs_read("large", 0, 0) == FS_NOT_FOUND);
    mock_http = 3; type_command("wget http://test/fail"); assert(fs_read("fail", 0, 0) == FS_NOT_FOUND);
    reset_screen(); prompt();
    for (int i=0;i<90;i++) lunsole_input('a');
    assert(input_length==90 && cursor_row==2 && cursor_column==8);
    for (int i=0;i<50;i++) lunsole_input('\b');
    assert(input_length==40 && cursor_row==1 && cursor_column==4);
    for (int i=0;i<300;i++) lunsole_input('z');
    assert(input_length==INPUT_MAX && input[INPUT_MAX]=='\0');
    for (int i=0;i<400;i++) lunsole_input('\b');
    assert(input_length==0 && cursor_column==10 && input_excess==0);
    for (int i=0;i<300;i++) lunsole_input('a');
    lunsole_input('\n');
    assert(screen_has("command too long") && input_length==0 && input_excess==0);
    reset_screen(); prompt(); mock_http=0;
    type_command("wget https://this-hostname-is-long.example/this-path-is-longer-than-the-console-width endfile");
    assert(fs_read("endfile",buf,sizeof(buf))==4 && !memcmp(buf,expected,4));
    puts("Lunsole tests passed");
    return 0;
}
