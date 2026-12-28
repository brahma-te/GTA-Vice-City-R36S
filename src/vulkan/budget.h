#pragma once
/* Keep the stock heat controller and its emergency response. In the
 * narrow transition band, ramp up slightly earlier instead of imposing
 * the entire 29.2 ms period on a one millidegree crossing. Keep the
 * original amount of *idle* time requested during a rapid rise, including
 * time the game thread has already spent blocked on queued work. */
#include "thermal.h"
static inline long bridge_period(int avg){
    if(avg<77200)return 0;
    if(avg<77700)return 16680L+(avg-77200)*17L;
    if(avg<78200)return 25180L+(avg-77700)*902L/50L;
    long base=29200L+(avg-77700)*10L;
    return base>46500?46500:base;
}
static inline int frame_idle(const Thermal *t,int request,long elapsed,long busy,int raw){
    int old=service_idle(t,request,elapsed,busy);
    if(raw<=0||raw>=78750||t->average<=0||t->average>=78200||
       t->transient_us>10500||elapsed<=0||elapsed>=60000||busy<0||busy>elapsed)return old;
    long step=bridge_period(t->average);
    long blocked=elapsed-busy-500;
    if(blocked<0)blocked=0;
    if(blocked>3000)blocked=3000;
    long extra=elapsed-(busy<10500?busy:10500)-500;
    if(extra<0)extra=0;
    if(extra>14000)extra=14000;
    long idle=request-extra;
    if(idle<t->transient_us-blocked)idle=t->transient_us-blocked;
    if(idle<step-elapsed)idle=step-elapsed;
    if(idle<old-4050)idle=old-4050;
    if(idle<=0)return 0;
    return (int)(idle<34000?idle:34000);
}
/* Stop spending power on off-screen results earlier on warm hardware.
 * The display queue still requests a new visible image at every refresh. */
static inline int reserve_heat(unsigned prior,int avg,int raw){
    if(raw<=0||avg<=0||avg>=70800||raw>=72900)return 1;
    if(avg<=69200&&raw<71100)return 0;
    return !!prior;
}
static inline int spare_heat(unsigned prior,int avg,int raw){
    if(raw<=0||avg<=0||avg>=74100||raw>=75700)return 1;
    if(avg<=72800&&raw<73700)return 0;
    return !!prior;
}
