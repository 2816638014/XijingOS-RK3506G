/* RK3506G2, offline M0 wake decision logic only. Do not boot this .o.
 * Called at 25 ms with *exclusive* ADC2 and a fresh battery sample every
 * 100 ms. No bus, PMU or clock accesses. The A7 guard owns shutdown. */
enum wake { WAIT, KEY, BATTERY, SENSOR, TIMEOUT, ALARM };
struct watcher { unsigned released, down, age, stale, fault, reason, alarm_tick; };

/* Retained SRAM, no libc or DDR. The A7 divides sums after ownership
 * returns; 50 readings at 10 Hz fit the existing 5 s CSV cadence. */
struct bucket { int mv, ma, pos_uw, neg_uw; unsigned count; };
struct logbook { struct bucket points[12]; unsigned full; };
int battery_sample(struct logbook *log, int mv, int ma)
{
    if(log->full>=12 || mv<1800 || mv>5500 || ma<=-5000 || ma>=5000) return -1;
    struct bucket *b=&log->points[log->full];
    b->mv+=mv;
    b->ma+=ma;
    if(ma>=0)b->pos_uw+=mv*ma;else b->neg_uw-=mv*ma;
    if(++b->count==50)++log->full;
    return 0;
}

enum wake poll_wake(struct watcher *w, int adc, int fresh, int mv)
{
    if (w->reason) return w->reason;
    if (++w->age >= 40u * 60u) return w->reason = TIMEOUT;
    if (w->alarm_tick && w->age >= w->alarm_tick) return w->reason = ALARM;
    if (fresh) {
        if (mv < 1800 || mv > 5500) return w->reason = SENSOR;
        if (mv <= 3550) return w->reason = BATTERY;
        w->stale = 0;
    } else if (++w->stale >= 16) return w->reason = SENSOR;
    /* Measured 103..104 pressed / 1023 released. Ignore the key that
     * requested sleep until two released samples have been observed. */
    if (adc < 0 || adc > 1023) {
        w->down = 0;
        if (w->released < 2) w->released = 0;
        if (++w->fault >= 4) return w->reason = SENSOR;
        return WAIT;
    }
    w->fault = 0;
    if (w->released < 2) w->released = adc >= 800 ? w->released + 1 : 0;
    else if (adc <= 240) {
        if (++w->down >= 2) return w->reason = KEY;
    } else w->down = 0;
    return WAIT;
}

#ifdef HOST_TEST
#include <assert.h>
#include <stdio.h>
int main(void)
{
    struct watcher a = {0};
    for (int i=0; i<12; ++i) assert(poll_wake(&a,104,1,4000)==WAIT);
    const int samples[]={1023,1023,104,1020,103};
    for (int i=0; i<5; ++i) assert(poll_wake(&a,samples[i],1,4000)==WAIT);
    assert(poll_wake(&a,104,1,4000)==KEY);
    assert(poll_wake(&a,1023,1,4000)==KEY);
    a=(struct watcher){0};
    assert(poll_wake(&a,1023,1,3550)==BATTERY);
    a=(struct watcher){0};
    for(int i=0;i<16;i++)assert(poll_wake(&a,1023,0,0)==(i==15?SENSOR:WAIT));
    a=(struct watcher){0};
    for(int i=0;i<4;i++)assert(poll_wake(&a,-1,1,4000)==(i==3?SENSOR:WAIT));
    a=(struct watcher){0};
    for(int i=0;i<2400;i++)assert(poll_wake(&a,1023,i%4==0,4000)==(i==2399?TIMEOUT:WAIT));
    puts("PASS wake: held, release, bounce, press, latch, low, stale, ADC error, timeout");
    a=(struct watcher){.alarm_tick=2};
    assert(poll_wake(&a,1023,1,4000)==WAIT);
    assert(poll_wake(&a,1023,1,4000)==ALARM);
    struct logbook log={0};
    assert(battery_sample(&log,4000,-5000)==-1);
    for(int i=0;i<600;i++)assert(!battery_sample(&log,4000,i%2?100:-200));
    assert(log.full==12 && battery_sample(&log,4000,0)==-1);
    for(int i=0;i<12;i++){
        struct bucket b=log.points[i];
        assert(b.count==50&&b.ma==-2500&&b.mv==200000);
        assert(b.pos_uw==10000000&&b.neg_uw==20000000);
    }
    printf("PASS alarm and 600 samples, %zu bytes SRAM state\n",sizeof a+sizeof log);
}
#endif
