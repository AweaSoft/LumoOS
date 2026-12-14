#ifndef LUMO_RTC_H
#define LUMO_RTC_H
#include <stdint.h>

struct RtcSnapshot {
    uint8_t second;
    uint8_t minute;
    uint8_t hour;
    uint8_t day;
    uint8_t month;
    uint8_t year;
    uint8_t status_b;
    uint8_t status_d;
};

struct RtcUtc {
    uint16_t year;
    uint8_t month;
    uint8_t day;
    uint8_t hour;
    uint8_t minute;
    uint8_t second;
};

int32_t rtc_decode_snapshot(const struct RtcSnapshot *snapshot, struct RtcUtc *out);
int32_t rtc_to_calendar(const struct RtcUtc *utc, uint32_t *days, uint32_t *seconds);
int32_t rtc_read_utc(struct RtcUtc *out);

#endif
