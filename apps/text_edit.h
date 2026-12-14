#ifndef LUMO_TEXT_EDIT_H
#define LUMO_TEXT_EDIT_H
#include <stdint.h>
#include "../drivers/keyboard.h"
struct TextEdit {
    char *text;
    uint32_t *length;
    uint32_t capacity;
    uint32_t cursor;
    uint32_t anchor;
};
static uint32_t edit_min(uint32_t a, uint32_t b) { return a < b ? a : b; }
static uint32_t edit_max(uint32_t a, uint32_t b) { return a > b ? a : b; }
static void edit_position(const struct TextEdit *e, uint32_t target, uint32_t columns, uint32_t *row, uint32_t *column)
{
    uint32_t r = 0, c = 0;
    for (uint32_t i = 0; i < target && i < *e->length; i++) {
        if (e->text[i] == '\n') { r++; c = 0; }
        else { c++; if (c == columns) { r++; c = 0; } }
    }
    *row = r; *column = c;
}
static uint32_t edit_target(const struct TextEdit *e, uint32_t row, uint32_t column, uint32_t columns)
{
    uint32_t r = 0, c = 0, best = 0;
    for (uint32_t i = 0; i <= *e->length; i++) {
        if (r == row) {
            best = i;
            if (c >= column || i == *e->length || e->text[i] == '\n') return i;
            if (column >= columns && c + 1U == columns) return i + 1U;
        }
        if (i == *e->length || r > row) break;
        if (e->text[i] == '\n') { r++; c = 0; }
        else { c++; if (c == columns) { r++; c = 0; } }
    }
    return r < row ? *e->length : best;
}
static void edit_remove_selection(struct TextEdit *e)
{
    uint32_t begin = edit_min(e->cursor, e->anchor), end = edit_max(e->cursor, e->anchor);
    if (begin == end) return;
    for (uint32_t i = end; i < *e->length; i++) e->text[begin + i - end] = e->text[i];
    *e->length -= end - begin;
    e->cursor = e->anchor = begin;
    e->text[*e->length] = 0;
}
static int32_t text_edit_key(struct TextEdit *e, int32_t key, uint32_t columns,
    int32_t (*set)(const char *, uint32_t), const char *(*get)(uint32_t *))
{
    uint32_t length = *e->length, begin = edit_min(e->cursor,e->anchor), end = edit_max(e->cursor,e->anchor);
    uint32_t next = e->cursor, row, col;
    uint8_t shift = 0;
    if (key == KEY_CTRL_A) { e->anchor = 0; e->cursor = length; return 1; }
    if (key == KEY_CTRL_C) { if (set && begin != end) (void)set(e->text + begin, end - begin); return 1; }
    if (key == KEY_CTRL_V) {
        uint32_t n = 0;
        const char *clip = get ? get(&n) : 0;
        if (!clip || !n || n > e->capacity - (length - (end - begin))) return 1;
        edit_remove_selection(e);
        for (uint32_t i = *e->length; i > e->cursor; i--) e->text[i + n - 1] = e->text[i - 1];
        for (uint32_t i = 0; i < n; i++) e->text[e->cursor + i] = clip[i];
        *e->length += n; e->cursor += n; e->anchor = e->cursor; e->text[*e->length] = 0;
        return 2;
    }
    if (key >= KEY_SHIFT_LEFT && key <= KEY_SHIFT_END) { shift = 1; key -= 8; }
    if (key == KEY_LEFT || key == KEY_RIGHT || key == KEY_UP || key == KEY_DOWN || key == KEY_HOME || key == KEY_END) {
        if (!shift && begin != end && (key == KEY_LEFT || key == KEY_RIGHT)) next = key == KEY_LEFT ? begin : end;
        else if (key == KEY_LEFT && next) next--;
        else if (key == KEY_RIGHT && next < length) next++;
        else if (key == KEY_UP || key == KEY_DOWN || key == KEY_HOME || key == KEY_END) {
            edit_position(e, next, columns, &row, &col);
            if (key == KEY_UP && row) next = edit_target(e,row-1,col,columns);
            else if (key == KEY_DOWN) {
                uint32_t last_row, last_col;
                edit_position(e, length, columns, &last_row, &last_col);
                if (row < last_row) next = edit_target(e,row+1,col,columns);
            }
            else if (key == KEY_HOME) next = edit_target(e,row,0,columns);
            else if (key == KEY_END) next = edit_target(e,row,columns,columns);
        }
        e->cursor = next; if (!shift) e->anchor = next; return 1;
    }
    if (key == 8 || key == KEY_DELETE) {
        if (begin == end) {
            if (key == 8 && begin) e->anchor = begin-1;
            else if (key == KEY_DELETE && end < length) e->anchor = end+1;
            else return 1;
        }
        edit_remove_selection(e); return 2;
    }
    if (key == 10 || (key >= 32 && key <= 126)) {
        if (length - (end - begin) >= e->capacity) return 1;
        edit_remove_selection(e);
        for (uint32_t i = *e->length; i > e->cursor; i--) e->text[i] = e->text[i-1];
        e->text[e->cursor++] = (char)key; e->anchor = e->cursor; (*e->length)++; e->text[*e->length] = 0;
        return 2;
    }
    return 0;
}
#endif
