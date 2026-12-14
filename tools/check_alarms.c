#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include "../gui/alarms.h"
int main(void)
{
    struct AlarmState s={0};struct ClockStatus status;
    assert(alarms_set_alarm(&s,0,86398,0xfffffff0U)==0);
    assert(s.alarm_deadline==0xfffffff0U+200U && (s.flags&CLOCK_ALARM_ARMED));
    assert(!(alarms_update(&s,0xfffffff0U+199U)&CLOCK_ALARM_RING));
    assert(alarms_update(&s,0xfffffff0U+200U)&CLOCK_ALARM_RING);
    alarms_ack(&s,CLOCK_ALARM_RING);assert(!(s.flags&CLOCK_ALARM_RING));
    assert(alarms_set_timer(&s,2,0xfffffff0U)==0);
    alarms_status(&s,0xfffffff0U+101U,123,&status);assert(status.timer_remaining==1);
    assert(!(alarms_update(&s,0xfffffff0U+199U)&CLOCK_TIMER_RING));
    assert(alarms_update(&s,0xfffffff0U+200U)&CLOCK_TIMER_RING);
    assert(alarms_set_timer(&s,86401,0)==-1 && (s.flags&CLOCK_TIMER_RING));
    assert(alarms_set_timer(&s,0,0)==0 && !(s.flags&CLOCK_TIMER_RING));
    assert(alarms_set_alarm(&s,86400,10,0)==-1);
    assert(alarms_set_alarm(&s,100,100,0)==0 && s.alarm_deadline==86400U*100U);
    assert(alarms_set_alarm(&s,CLOCK_ALARM_CANCEL,100,0)==0 && !s.flags);
    puts("PASS alarms: midnight rollover, tick wrap, timer, cancel and next-day scheduling");
}
