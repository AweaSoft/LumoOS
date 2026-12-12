#include <stdint.h>
#include "app_window.h"

#define INK 0x00132218U
#define GREEN 0x002B5735U
#define DARK 0x0011261CU
#define CREAM 0x00F5F5DEU
#define GOLD 0x00FFD700U
#define WHITE 0x00FFFDF0U
#define GREY 0x00889186U
#define LIGHT_GREY 0x00C6CEC2U
#define RED 0x00D54C3EU
#define GRID_SIZE 8
#define CELL_SIZE 48
#define CELL_COUNT 64
#define MINE_COUNT 10
#define GRID_X 43
#define GRID_Y 128
#define PLAYING 0
#define LOST 1
#define WON 2

struct Cell {
    uint8_t mine;
    uint8_t count;
    uint8_t open;
    uint8_t flagged;
};

static const struct LxeApi *api;
static struct AppWindow window;
static struct Cell board[CELL_COUNT];
static uint32_t random_state;
static uint32_t round_number;
static uint32_t flags;
static uint32_t opened;
static uint8_t game_state;

static const uint32_t number_colors[9] = {
    INK, 0x002C55BBU, 0x002B833BU, 0x00C4322AU, 0x00612F91U,
    0x009A4927U, 0x000D7C7CU, 0x00132218U, 0x00646B64U
};

static uint32_t random_next(void)
{
    uint32_t value = random_state;
    value ^= value << 13;
    value ^= value >> 17;
    value ^= value << 5;
    random_state = value;
    return value;
}

static void new_game(uint32_t ticks)
{
    uint8_t positions[CELL_COUNT];
    round_number++;
    random_state ^= ticks + round_number * 0x9E3779B9U;
    if (random_state == 0) random_state = 0x6D2B79F5U;
    flags = 0;
    opened = 0;
    game_state = PLAYING;
    for (uint32_t i = 0; i < CELL_COUNT; i++) {
        board[i] = (struct Cell){0, 0, 0, 0};
        positions[i] = (uint8_t)i;
    }
    for (uint32_t i = 0; i < MINE_COUNT; i++) {
        uint32_t j = i + random_next() % (CELL_COUNT - i);
        uint8_t temp = positions[i];
        positions[i] = positions[j];
        positions[j] = temp;
        board[positions[i]].mine = 1;
    }
    for (int32_t y = 0; y < GRID_SIZE; y++) {
        for (int32_t x = 0; x < GRID_SIZE; x++) {
            uint8_t count = 0;
            for (int32_t dy = -1; dy <= 1; dy++) {
                for (int32_t dx = -1; dx <= 1; dx++) {
                    int32_t nx = x + dx;
                    int32_t ny = y + dy;
                    if ((dx || dy) && nx >= 0 && nx < GRID_SIZE && ny >= 0 && ny < GRID_SIZE)
                        count += board[ny * GRID_SIZE + nx].mine;
                }
            }
            board[y * GRID_SIZE + x].count = count;
        }
    }
}

static void open_cell(uint32_t index)
{
    uint8_t queue[CELL_COUNT];
    uint32_t head = 0;
    uint32_t tail = 0;
    if (game_state != PLAYING || index >= CELL_COUNT || board[index].open || board[index].flagged) return;
    if (board[index].mine) {
        board[index].open = 1;
        game_state = LOST;
        return;
    }
    board[index].open = 1;
    opened++;
    queue[tail++] = (uint8_t)index;
    while (head < tail) {
        uint32_t current = queue[head++];
        int32_t x = (int32_t)(current % GRID_SIZE);
        int32_t y = (int32_t)(current / GRID_SIZE);
        if (board[current].count != 0) continue;
        for (int32_t dy = -1; dy <= 1; dy++) {
            for (int32_t dx = -1; dx <= 1; dx++) {
                int32_t nx = x + dx;
                int32_t ny = y + dy;
                uint32_t next;
                if ((!dx && !dy) || nx < 0 || nx >= GRID_SIZE || ny < 0 || ny >= GRID_SIZE) continue;
                next = (uint32_t)(ny * GRID_SIZE + nx);
                if (board[next].open || board[next].flagged || board[next].mine) continue;
                board[next].open = 1;
                opened++;
                queue[tail++] = (uint8_t)next;
            }
        }
    }
    if (opened == CELL_COUNT - MINE_COUNT) game_state = WON;
}

static void toggle_flag(uint32_t index)
{
    if (game_state != PLAYING || index >= CELL_COUNT || board[index].open) return;
    if (board[index].flagged) {
        board[index].flagged = 0;
        flags--;
    } else if (flags < MINE_COUNT) {
        board[index].flagged = 1;
        flags++;
    }
}

static void draw_mine(int32_t x, int32_t y)
{
    api->gui_rect(x + 15, y + 12, 18, 24, INK);
    api->gui_rect(x + 12, y + 15, 24, 18, INK);
    api->gui_rect(x + 19, y + 9, 10, 30, INK);
    api->gui_rect(x + 9, y + 19, 30, 10, INK);
    api->gui_rect(x + 17, y + 16, 5, 5, WHITE);
}

static void draw_cell(uint32_t index)
{
    int32_t x = window.x + GRID_X + (int32_t)(index % GRID_SIZE) * CELL_SIZE;
    int32_t y = window.y + GRID_Y + (int32_t)(index / GRID_SIZE) * CELL_SIZE;
    struct Cell *cell = &board[index];
    api->gui_rect(x, y, CELL_SIZE, CELL_SIZE, INK);
    if (cell->open || (game_state == LOST && cell->mine)) {
        api->gui_rect(x + 2, y + 2, CELL_SIZE - 4, CELL_SIZE - 4, cell->mine && cell->open ? RED : WHITE);
        if (cell->mine) draw_mine(x, y);
        else if (cell->count) {
            char number[2] = {(char)('0' + cell->count), 0};
            api->gui_draw_text(x + 19, y + 17, number, number_colors[cell->count]);
        }
    } else {
        api->gui_rect(x + 2, y + 2, CELL_SIZE - 4, CELL_SIZE - 4, GREY);
        api->gui_rect(x + 3, y + 3, CELL_SIZE - 6, 4, LIGHT_GREY);
        api->gui_rect(x + 3, y + 3, 4, CELL_SIZE - 6, LIGHT_GREY);
        if (cell->flagged) api->gui_draw_text(x + 19, y + 17, "F", RED);
    }
}

static void draw(void)
{
    int32_t x = window.x;
    int32_t y = window.y;
    uint32_t remaining = MINE_COUNT - flags;
    char number[3] = {(char)('0' + remaining / 10), (char)('0' + remaining % 10), 0};
    api->gui_rect(x + 5, y + 5, 470, 590, INK);
    api->gui_rect(x, y, 470, 590, GOLD);
    api->gui_rect(x + 4, y + 4, 462, 582, CREAM);
    api->gui_rect(x + 8, y + 8, 454, 38, GREEN);
    api->gui_draw_text(x + 20, y + 20, "MINESWEEPER", WHITE);
    api->gui_rect(x + 424, y + 13, 32, 28, GOLD);
    api->gui_draw_text(x + 434, y + 20, "X", INK);
    api->gui_rect(x + 24, y + 58, 310, 48, DARK);
    api->gui_draw_text(x + 37, y + 75, "MINES LEFT:", WHITE);
    api->gui_draw_text(x + 187, y + 75, number, GOLD);
    api->gui_rect(x + 346, y + 58, 100, 48, GREEN);
    api->gui_draw_text(x + 354, y + 75, "RESTART", WHITE);
    for (uint32_t i = 0; i < CELL_COUNT; i++) draw_cell(i);
    api->gui_draw_text(x + 25, y + 529,
                       game_state == LOST ? "GAME OVER" : (game_state == WON ? "YOU WIN!" : "FIND THE MINES"),
                       game_state == LOST ? RED : GREEN);
    api->gui_draw_text(x + 25, y + 556, "LEFT: OPEN  RIGHT: FLAG  ESC: CLOSE", DARK);
    api->gui_present();
}

void app_main(const struct LxeApi *functions, const char *argument)
{
    int32_t x;
    int32_t y;
    uint32_t buttons;
    (void)argument;
    api = functions;
    window = (struct AppWindow){277, 70, 470, 590, 424, 13, 32, 28, 0, 0, api->gui_get_mouse_buttons(), 0};
    new_game(api->get_ticks());
    draw();
    for (;;) {
        int32_t key = api->gui_get_key();
        if (key == 27) break;
        while (api->gui_get_mouse_event(&x, &y, &buttons)) {
            uint32_t previous = window.previous_buttons;
            uint8_t left_press = (buttons & 1U) && !(previous & 1U);
            uint8_t right_press = (buttons & 2U) && !(previous & 2U);
            int32_t local_x;
            int32_t local_y;
            if (window_mouse(&window, api, x, y, buttons)) draw();
            if (left_press && window_close_hit(&window, x, y)) return;
            local_x = x - window.x;
            local_y = y - window.y;
            if (left_press && window_inside(local_x, local_y, 346, 58, 100, 48)) {
                new_game(api->get_ticks());
                draw();
            } else if ((left_press || right_press) && window_inside(local_x, local_y, GRID_X, GRID_Y,
                                                                    GRID_SIZE * CELL_SIZE, GRID_SIZE * CELL_SIZE)) {
                uint32_t column = (uint32_t)(local_x - GRID_X) / CELL_SIZE;
                uint32_t row = (uint32_t)(local_y - GRID_Y) / CELL_SIZE;
                uint32_t index = row * GRID_SIZE + column;
                if (left_press) open_cell(index);
                else toggle_flag(index);
                draw();
            }
        }
        api->gui_idle();
    }
}
