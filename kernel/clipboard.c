#include "clipboard.h"
static char data[CLIPBOARD_LIMIT];
static uint32_t size;
int32_t clipboard_set(const char *text, uint32_t length)
{
    if ((!text && length) || length > CLIPBOARD_LIMIT) return -1;
    for (uint32_t i = 0; i < length; i++) {
        uint8_t ch = (uint8_t)text[i];
        if (ch != '\n' && (ch < 32U || ch > 126U)) return -1;
    }
    for (uint32_t i = 0; i < length; i++) data[i] = text[i];
    size = length;
    return 0;
}
const char *clipboard_get(uint32_t *length)
{
    if (length) *length = size;
    return data;
}
