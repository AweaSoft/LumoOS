#include <stdint.h>
#include "app_window.h"

#define INK 0x00132218U
#define GREEN 0x002B5735U
#define CREAM 0x00F5F5DEU
#define GOLD 0x00FFD700U
#define WHITE 0x00FFFDF0U
#define LIGHT 0x00BDD9A9U
#define SCALE 1000U

static const struct LxeApi *api;
static struct AppWindow window;
static char entry[20];
static uint8_t entry_length, entering, failed;
static int32_t accumulator;
static char pending;
static const char *notice;

static uint32_t magnitude(int32_t n)
{
    return n < 0 ? (uint32_t)(-(n + 1)) + 1U : (uint32_t)n;
}

static uint8_t signed_value(uint64_t n, uint8_t negative, int32_t *out)
{
    if (n > (negative ? 2147483648ULL : 2147483647ULL)) return 0;
    if (negative) *out = n == 2147483648ULL ? (-2147483647 - 1) : -(int32_t)n;
    else *out = (int32_t)n;
    return 1;
}

static uint64_t divide_u64(uint64_t value, uint32_t divisor)
{
    uint64_t quotient = 0, remainder = 0;
    for (int i = 63; i >= 0; i--) {
        remainder = (remainder << 1) | ((value >> i) & 1U);
        if (remainder >= divisor) { remainder -= divisor; quotient |= (uint64_t)1U << i; }
    }
    return quotient;
}

static uint8_t calculate(int32_t left, int32_t right, char op, int32_t *out)
{
    int64_t sum;
    uint64_t n;
    uint8_t negative = (left < 0) != (right < 0);
    if (op == '+' || op == '-') {
        sum = op == '+' ? (int64_t)left + right : (int64_t)left - right;
        if (sum > 2147483647LL || sum < -2147483648LL) return 0;
        *out = (int32_t)sum;
        return 1;
    }
    if (op == '*') n = divide_u64((uint64_t)magnitude(left) * magnitude(right), SCALE);
    else if (op == '/') {
        if (!right) return 0;
        n = divide_u64((uint64_t)magnitude(left) * SCALE, magnitude(right));
    } else return 0;
    return signed_value(n, negative, out);
}

static uint8_t parse_entry(int32_t *out)
{
    uint64_t whole = 0, fraction = 0;
    uint8_t decimal = 0, places = 0, negative = 0, digits = 0;
    for (uint32_t i = 0; i < entry_length; i++) {
        char c = entry[i];
        if (c == '-' && i == 0) { negative = 1; continue; }
        if (c == '.' && !decimal) { decimal = 1; continue; }
        if (c < '0' || c > '9') return 0;
        digits = 1;
        if (decimal) { if (places == 3) return 0; fraction = fraction * 10U + (uint32_t)(c - '0'); places++; }
        else { whole = whole * 10U + (uint32_t)(c - '0'); if (whole > 2147484U) return 0; }
    }
    if (!digits) return 0;
    while (places++ < 3) fraction *= 10U;
    return signed_value(whole * SCALE + fraction, negative, out);
}

static void format_value(int32_t value, char out[20])
{
    char rev[12]; uint32_t n = magnitude(value), whole = n / SCALE, frac = n % SCALE, count = 0, at = 0;
    if (value < 0) out[at++] = '-';
    do { rev[count++] = (char)('0' + whole % 10U); whole /= 10U; } while (whole);
    while (count) out[at++] = rev[--count];
    if (frac) {
        out[at++] = '.';out[at++] = (char)('0' + frac / 100U);out[at++] = (char)('0' + (frac / 10U) % 10U);out[at++] = (char)('0' + frac % 10U);
        while (out[at - 1] == '0') at--;
    }
    out[at] = 0;
}

static void reset(void)
{
    entry_length = entering = failed = 0; entry[0] = 0; accumulator = 0; pending = 0; notice = "READY";
}

static void keypress(char key)
{
    int32_t value;
    if (key == 'c' || key == 'C') { reset(); return; }
    if (failed) return;
    if ((key >= '0' && key <= '9') || key == '.') {
        uint32_t fractional = 0; uint8_t decimal = 0;
        if (!entering) { entry_length = 0; entry[0] = 0; entering = 1; }
        for (uint32_t i = 0; i < entry_length; i++) { if (entry[i] == '.') decimal = 1; else if (decimal) fractional++; }
        if ((key == '.' && decimal) || (key != '.' && decimal && fractional >= 3) || entry_length >= sizeof(entry) - 1) return;
        entry[entry_length++] = key; entry[entry_length] = 0; notice = "READY"; return;
    }
    if (key == 8) {
        if (entering && entry_length) entry[--entry_length] = 0;
        return;
    }
    if (key == '~') {
        if (!entering) {
            if (accumulator == (-2147483647 - 1)) { failed = 1; notice = "OVERFLOW - PRESS C"; }
            else accumulator = -accumulator;
        } else if (entry_length && entry[0] == '-') {
            for (uint32_t i = 0; i < entry_length; i++) entry[i] = entry[i + 1];
            entry_length--;
        } else if (entry_length + 1U < sizeof(entry)) {
            for (uint32_t i = entry_length + 1U; i > 0; i--) entry[i] = entry[i - 1];
            entry[0] = '-'; entry_length++;
        }
        return;
    }
    if (key == '\n') key = '=';
    if (key != '+' && key != '-' && key != '*' && key != '/' && key != '=') return;
    if (entering) {
        if (!parse_entry(&value)) { failed = 1; notice = "INVALID OR TOO LARGE - PRESS C"; return; }
        if (pending && !calculate(accumulator, value, pending, &accumulator)) { failed = 1; notice = pending == '/' && !value ? "DIVIDE BY ZERO - PRESS C" : "OVERFLOW - PRESS C"; return; }
        if (!pending) accumulator = value;
        entering = 0; entry_length = 0; entry[0] = 0;
    }
    pending = key == '=' ? 0 : key;
}

static void draw(void)
{
    static const char *const labels[20] = {"7","8","9","/","C","4","5","6","*","<-","1","2","3","-","+/-","0",".","=","+","ESC"};
    char value[20]; int32_t x = window.x, y = window.y;
    if (entering) { for (uint32_t i = 0; i <= entry_length; i++) value[i] = entry[i]; } else format_value(accumulator,value);
    api->gui_rect(x+5,y+5,500,440,INK);api->gui_rect(x,y,500,440,GOLD);api->gui_rect(x+4,y+4,492,432,CREAM);
    api->gui_rect(x+8,y+8,484,38,GREEN);api->gui_draw_text(x+20,y+20,"Calculator",WHITE);
    api->gui_rect(x+452,y+13,34,28,GOLD);api->gui_draw_text(x+462,y+20,"X",INK);
    api->gui_rect(x+20,y+60,460,56,WHITE);api->gui_draw_text(x+30,y+80,value,INK);
    for (uint32_t i=0;i<20;i++) {
        int32_t bx=x+20+(int32_t)(i%5)*94, by=y+130+(int32_t)(i/5)*62;
        api->gui_rect(bx,by,84,50,LIGHT);api->gui_draw_text(bx+12,by+18,labels[i],INK);
    }
    api->gui_draw_text(x+20,y+390,notice,GREEN);
    api->gui_draw_text(x+20,y+412,"3 DECIMALS - RESULTS TRUNCATED",GREEN);
    api->gui_present();
}

void app_main(const struct LxeApi *functions, const char *argument)
{
    static const char keys[20]={'7','8','9','/','c','4','5','6','*',8,'1','2','3','-','~','0','.','=','+',27};
    int32_t x,y;uint32_t buttons;(void)argument;api=functions;reset();
    window=(struct AppWindow){260,120,500,440,452,13,34,28,0,0,api->gui_get_mouse_buttons(),0};draw();
    for (;;) {
        int32_t key=api->gui_get_key();if (key==27) break;if (key) { keypress((char)key);draw(); }
        while (api->gui_get_mouse_event(&x,&y,&buttons)) {
            int press=(buttons&1U)&&!(window.previous_buttons&1U);
            if(window_mouse(&window,api,x,y,buttons)) draw();
            if(!press)continue;
            if(window_close_hit(&window,x,y))return;
            x-=window.x;y-=window.y;
            if(x>=20 && x<490 && y>=130 && y<378) {
                uint32_t col=(uint32_t)(x-20)/94U,row=(uint32_t)(y-130)/62U;
                if ((x-20)%94<84 && (y-130)%62<50 && col<5 && row<4) {char k=keys[row*5+col];if(k==27)return;keypress(k);draw();}
            }
        }
        api->gui_idle();
    }
}
