#ifndef LUMO_ALARMS_H
#define LUMO_ALARMS_H
#include <stdint.h>
#define CLOCK_ALARM_ARMED 1U
#define CLOCK_TIMER_ARMED 2U
#define CLOCK_ALARM_RING 4U
#define CLOCK_TIMER_RING 8U
#define CLOCK_ALARM_CANCEL 0xFFFFFFFFU
struct ClockStatus {
    uint32_t local_seconds;
    uint32_t alarm_target;
    uint32_t timer_remaining;
    uint32_t flags;
};
struct AlarmState {
    uint32_t alarm_deadline;
    uint32_t timer_deadline;
    uint32_t alarm_target;
    uint32_t flags;
};
int32_t alarms_set_alarm(struct AlarmState *s, uint32_t target, uint32_t now_local, uint32_t ticks);
int32_t alarms_set_timer(struct AlarmState *s, uint32_t seconds, uint32_t ticks);
uint32_t alarms_update(struct AlarmState *s, uint32_t ticks);
void alarms_status(struct AlarmState *s, uint32_t ticks, uint32_t local, struct ClockStatus *out);
void alarms_ack(struct AlarmState *s, uint32_t flags);
#endif
