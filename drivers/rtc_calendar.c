#include "rtc.h"

static int32_t decode_field(uint8_t value, uint8_t binary, uint32_t *out)
{
    if (binary) {
        *out = value;
        return 0;
    }
    if ((value & 15U) > 9U || (value >> 4) > 9U) return -1;
    *out = (uint32_t)(value >> 4) * 10U + (value & 15U);
    return 0;
}

static uint32_t leap(uint32_t year)
{
    return (year % 4U == 0U && (year % 100U != 0U || year % 400U == 0U));
}

static uint32_t month_length(uint32_t year, uint32_t month)
{
    static const uint8_t lengths[12] = {31,28,31,30,31,30,31,31,30,31,30,31};
    if (month < 1 || month > 12) return 0;
    return lengths[month - 1] + (month == 2 ? leap(year) : 0);
}

int32_t rtc_decode_snapshot(const struct RtcSnapshot *snapshot, struct RtcUtc *out)
{
    uint32_t year, month, day, hour, minute, second;
    uint8_t binary, pm, hour_raw;
    if (!snapshot || !out || !(snapshot->status_d & 0x80U) || (snapshot->status_b & 0x80U)) return -1;
    binary = (uint8_t)(snapshot->status_b & 0x04U);
    pm = (uint8_t)(snapshot->hour & 0x80U);
    hour_raw = (uint8_t)(snapshot->hour & 0x7FU);
    if (decode_field(snapshot->year, binary, &year) ||
        decode_field(snapshot->month, binary, &month) ||
        decode_field(snapshot->day, binary, &day) ||
        decode_field(hour_raw, binary, &hour) ||
        decode_field(snapshot->minute, binary, &minute) ||
        decode_field(snapshot->second, binary, &second)) return -1;
    if (year > 99U) return -1;
    year += 2000U;
    if (!(snapshot->status_b & 0x02U)) {
        if (hour < 1U || hour > 12U) return -1;
        hour %= 12U;
        if (pm) hour += 12U;
    } else if (pm) return -1;
    if (hour > 23U || minute > 59U || second > 59U ||
        day < 1U || day > month_length(year, month)) return -1;
    out->year = (uint16_t)year;
    out->month = (uint8_t)month;
    out->day = (uint8_t)day;
    out->hour = (uint8_t)hour;
    out->minute = (uint8_t)minute;
    out->second = (uint8_t)second;
    return 0;
}

int32_t rtc_to_calendar(const struct RtcUtc *utc, uint32_t *days, uint32_t *seconds)
{
    uint32_t result, year;
    if (!utc || !days || !seconds) return -1;
    year = utc->year;
    if (year < 2000U || year > 2099U || utc->month < 1U || utc->month > 12U ||
        utc->day < 1U || utc->day > month_length(year, utc->month) ||
        utc->hour > 23U || utc->minute > 59U || utc->second > 59U) return -1;
    result = year * 365U + (year + 3U) / 4U - (year + 99U) / 100U + (year + 399U) / 400U;
    for (uint32_t m = 1; m < utc->month; m++) result += month_length(year, m);
    *days = result + utc->day - 1U;
    *seconds = (uint32_t)utc->hour * 3600U + (uint32_t)utc->minute * 60U + utc->second;
    return 0;
}
