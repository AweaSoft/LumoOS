#include <assert.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../gui/window_manager.h"

static uint32_t random_state = 42;

static uint32_t random_value(void)
{
    random_state ^= random_state << 13;
    random_state ^= random_state >> 17;
    random_state ^= random_state << 5;
    return random_state;
}

static void invariant(const struct WindowManager *wm)
{
    uint32_t live = 0;
    WmHandle expected = WM_NONE;
    assert(wm->count <= WM_LIMIT);
    for (uint32_t i = 0; i < WM_LIMIT; i++) if (wm->windows[i].handle) live++;
    assert(live == wm->count);
    for (uint32_t i = 0; i < wm->count; i++) {
        const struct WmWindow *window = wm_at_z(wm, i);
        assert(window && window->handle && wm_get(wm, window->handle) == window);
        for (uint32_t j = 0; j < i; j++) assert(wm_at_z(wm, j)->handle != window->handle);
        if (!window->minimized) expected = window->handle;
    }
    assert(wm_at_z(wm, wm->count) == 0);
    assert(expected == wm->focused);
}

int main(void)
{
    struct WindowManager wm;
    WmHandle a, b, c;
    wm_init(&wm);
    assert(!wm_open(&wm, 0, 0, 0, 10, "bad"));
    assert(!wm_open(&wm, 0, 0, 10, 10, 0));
    a = wm_open(&wm, 10, 10, 100, 100, "A");
    b = wm_open(&wm, 30, 30, 100, 100, "B");
    c = wm_open(&wm, 50, 50, 100, 100, "C");
    assert(a && b && c && wm.focused == c);
    assert(wm_hit_test(&wm, 50, 50) == c);
    assert(wm_hit_test(&wm, 150, 150) == WM_NONE);
    assert(wm_click(&wm, 15, 15) == a && wm.focused == a);
    assert(wm_hit_test(&wm, 60, 60) == a);
    assert(wm_minimize(&wm, a) && wm.focused == c);
    assert(wm_hit_test(&wm, 60, 60) == c);
    assert(!wm_focus(&wm, a));
    assert(wm_restore(&wm, a) && wm.focused == a);
    assert(wm_move(&wm, a, INT_MAX - 10, INT_MIN));
    assert(wm_hit_test(&wm, INT_MAX, INT_MIN) == a);
    assert(wm_close(&wm, a) && !wm_get(&wm, a) && wm.focused == c);
    assert(wm_close(&wm, b) && wm_close(&wm, c) && wm.focused == WM_NONE);
    assert(!wm_close(&wm, a));
    wm.next_handle = UINT32_MAX;
    a = wm_open(&wm, 0, 0, 1, 1, "12345678901234567890123456789012345");
    b = wm_open(&wm, 0, 0, 1, 1, "B");
    assert(a == UINT32_MAX && b == 1 && strlen(wm_get(&wm, a)->title) == WM_TITLE_MAX);
    assert(wm_open(&wm, 0, 0, 1, 1, "C"));
    assert(wm_open(&wm, 0, 0, 1, 1, "D"));
    assert(wm_open(&wm, 0, 0, 1, 1, "E"));
    assert(!wm_open(&wm, 0, 0, 1, 1, "F"));
    invariant(&wm);
    for (uint32_t i = 0; i < 200000; i++) {
        uint32_t z = random_value() % (WM_LIMIT + 1);
        const struct WmWindow *window = wm_at_z(&wm, z);
        WmHandle handle = window ? window->handle : WM_NONE;
        switch (random_value() % 7) {
            case 0: wm_open(&wm, (int32_t)(random_value() % 100), (int32_t)(random_value() % 100), 30, 40, "test"); break;
            case 1: wm_close(&wm, handle); break;
            case 2: wm_focus(&wm, handle); break;
            case 3: wm_minimize(&wm, handle); break;
            case 4: wm_restore(&wm, handle); break;
            case 5: wm_move(&wm, handle, (int32_t)(random_value() % 100), (int32_t)(random_value() % 100)); break;
            default: wm_click(&wm, (int32_t)(random_value() % 130), (int32_t)(random_value() % 130)); break;
        }
        invariant(&wm);
    }
    puts("PASS window limit, z-order, focus, hit testing, minimize, restore, move, close, 200000 randomized operations");
    return 0;
}
