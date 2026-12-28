#ifndef GTA_THERMAL_H
#define GTA_THERMAL_H
/* The system retains control of clocks, trips and emergency shutdown.
 * Sample every 100 ms. A short boost of idle time catches abrupt temperature
 * changes without leaving the slower controller at its maximum after a spike. */
typedef struct { int average, sustained_us, transient_us; } Thermal;
static inline int thermal_step(Thermal *t,int milli_c) {
    if(milli_c<=0 || milli_c>=130000) {
        *t=(Thermal){0};
        return 0;
    }
    int previous=t->average ? t->average : milli_c;
    int avg=(4*previous+milli_c)/5;
    t->average=avg;
    if(avg>=79000)t->sustained_us+=1000;
    else if(avg>=78200)t->sustained_us+=520;
    else if(avg>=77500)t->sustained_us+=200;
    else if(avg<76600)t->sustained_us-=500;
    if(t->sustained_us>25000)t->sustained_us=25000;
    if(t->sustained_us<0)t->sustained_us=0;
    int floor=0;
    if(milli_c>=81500)floor=25000;
    else if(milli_c>=80000)floor=17000;
    else if(milli_c>=78750)floor=10500;
    else if(milli_c>=77500 && milli_c-previous>1200)floor=7000;
    else if(milli_c>=76500 && milli_c-previous>1800)floor=3500;
    t->transient_us-=1400;
    if(t->transient_us<floor)t->transient_us=floor;
    return t->sustained_us>t->transient_us ? t->sustained_us:t->transient_us;
}
/* When a second CPU thread is submitting GL commands, a sleep on the
 * application thread alone can be hidden entirely by the driver's work.
 * Allow for time already spent waiting for outstanding frames. */
static inline int queue_pause(const Thermal *t, int requested, long elapsed_us) {
    if(elapsed_us<0 || elapsed_us>60000)return requested;
    int period=0;
    if(t->average>=77700) {
        period=29200+(t->average-77700)*10;
        if(period>46500)period=46500;
    }
    if(t->transient_us>=17000 && period<39500)period=39500;
    if(t->transient_us>=24000)period=50000;
    if(period-elapsed_us>requested)requested=(int)(period-elapsed_us);
    return requested>34000?34000:requested;
}
/* Waiting on already submitted work is also idle time for the application.
 * Give back at most 8 ms. Preserve all spike protection and the existing
 * minimum frame period, and disable the credit while hot. */
static inline int queued_idle(const Thermal *t,int requested,long elapsed,long busy) {
    long block=elapsed-busy-500;
    if(elapsed>0 && elapsed<60000 && busy>=0 && block>0 && t->average<79000) {
        long cap=(79000-t->average)*6L;
        if(cap>8000)cap=8000;
        int reduced=requested-(int)(block<cap?block:cap);
        requested=reduced>t->transient_us?reduced:t->transient_us;
    }
    return queue_pause(t,requested,elapsed);
}
/* Late frames have already occupied part of the pacing interval. During
 * moderate load account for work past the first 11 ms. At 79 C or a
 * rapid spike use the full existing thermal response. */
static inline int service_idle(const Thermal *t,int requested,long elapsed,long busy) {
    if(t->average>=79000 || t->transient_us>=17000 || busy<0 || elapsed>=60000)
        return queue_pause(t,requested,elapsed);
    long spent=elapsed-(busy<10500?busy:10500)-500;
    if(spent>0) {
        long cap=(79000-t->average)*10L;
        if(cap>14000)cap=14000;
        int reduced=requested-(int)(spent<cap?spent:cap);
        requested=reduced>t->transient_us?reduced:t->transient_us;
    }
    return queue_pause(t,requested,elapsed);
}
#endif
