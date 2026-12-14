#include "../drivers/rtc.h"

struct RtcUtc test_rtc_value = {2026, 12, 12, 12, 0, 0};
int32_t test_rtc_status;
uint32_t test_rtc_calls;

int32_t rtc_read_utc(struct RtcUtc *out)
{
    test_rtc_calls++;
    if (test_rtc_status) return test_rtc_status;
    *out = test_rtc_value;
    return 0;
}
