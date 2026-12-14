#include "clock_display.h"

uint32_t display_clock_seconds(uint32_t utc_seconds, uint32_t offset_seconds)
{
    return ((utc_seconds % 86400U) + (offset_seconds % 86400U)) % 86400U;
}

uint32_t display_clock_adjust(uint32_t offset_seconds, int32_t minutes)
{
    int32_t result;
    if (minutes < -1440 || minutes > 1440) return offset_seconds % 86400U;
    result = (int32_t)(offset_seconds % 86400U) + minutes * 60;
    if (result < 0) result += 86400;
    if (result >= 86400) result -= 86400;
    return (uint32_t)result;
}

void display_clock_format(uint32_t seconds, char text[6])
{
    uint32_t hours = (seconds / 3600U) % 24U;
    uint32_t minutes = (seconds / 60U) % 60U;
    text[0] = (char)('0' + hours / 10U);
    text[1] = (char)('0' + hours % 10U);
    text[2] = ':';
    text[3] = (char)('0' + minutes / 10U);
    text[4] = (char)('0' + minutes % 10U);
    text[5] = 0;
}
