#include "alarms.h"
int32_t alarms_set_alarm(struct AlarmState *s, uint32_t target, uint32_t now_local, uint32_t ticks)
{
    uint32_t delta;
    if (!s || now_local >= 86400U) return -1;
    if (target == CLOCK_ALARM_CANCEL) { s->flags &= ~(CLOCK_ALARM_ARMED | CLOCK_ALARM_RING); return 0; }
    if (target >= 86400U) return -1;
    delta = (target + 86400U - now_local) % 86400U;
    if (!delta) delta = 86400U;
    s->alarm_target = target;
    s->alarm_deadline = ticks + delta * 100U;
    s->flags = (s->flags & ~CLOCK_ALARM_RING) | CLOCK_ALARM_ARMED;
    return 0;
}
int32_t alarms_set_timer(struct AlarmState *s, uint32_t seconds, uint32_t ticks)
{
    if (!s || seconds > 86400U) return -1;
    s->flags &= ~(CLOCK_TIMER_ARMED | CLOCK_TIMER_RING);
    if (seconds) { s->timer_deadline = ticks + seconds * 100U; s->flags |= CLOCK_TIMER_ARMED; }
    return 0;
}
uint32_t alarms_update(struct AlarmState *s, uint32_t ticks)
{
    if ((s->flags & CLOCK_ALARM_ARMED) && (int32_t)(ticks - s->alarm_deadline) >= 0) {
        s->flags = (s->flags & ~CLOCK_ALARM_ARMED) | CLOCK_ALARM_RING;
    }
    if ((s->flags & CLOCK_TIMER_ARMED) && (int32_t)(ticks - s->timer_deadline) >= 0) {
        s->flags = (s->flags & ~CLOCK_TIMER_ARMED) | CLOCK_TIMER_RING;
    }
    return s->flags;
}
void alarms_status(struct AlarmState *s, uint32_t ticks, uint32_t local, struct ClockStatus *out)
{
    uint32_t flags = alarms_update(s, ticks);
    out->local_seconds = local;out->alarm_target = s->alarm_target;out->flags = flags;
    out->timer_remaining = (flags & CLOCK_TIMER_ARMED) ? (s->timer_deadline - ticks + 99U) / 100U : 0;
}
void alarms_ack(struct AlarmState *s, uint32_t flags)
{
    s->flags &= ~(flags & (CLOCK_ALARM_RING | CLOCK_TIMER_RING));
}
