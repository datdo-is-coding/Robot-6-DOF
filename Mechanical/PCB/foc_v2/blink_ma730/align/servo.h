#pragma once
#include "current_pi.h"
// Signed mechanical coordinates follow the existing ABC direction.
enum { SERVO_RPM_PER_S=25, SERVO_IQ_MAX=2500 };
enum { PIN_AXIS=1, MOVE_AXIS=2, LOAD_SPEED=3, SERVO_LOG_MS=10, SERVO_ROWS=1600, SESSION_MS=90000 };
struct bench_request { int mode,goal,seconds,iq_cap,dps; };
static inline int effective_iq_cap(struct bench_request r)
{
    return r.iq_cap>0 ? r.iq_cap : SERVO_IQ_MAX;
}
static inline int request_ok(struct bench_request r)
{
    if(r.dps<20 || r.dps>60 || r.seconds<2 || r.seconds>10)return 0;
    if(r.iq_cap!=0 && (r.iq_cap<30 || r.iq_cap>SERVO_IQ_MAX))return 0;
    return (r.mode==PIN_AXIS && r.goal==0) ||
           (r.mode==MOVE_AXIS && r.goal>=-90 && r.goal<=90) ||
           (r.mode==LOAD_SPEED && r.goal>=1 && r.goal<=300);
}
static inline unsigned approach_ms(struct bench_request r)
{
    // Approach timeout includes two seconds to settle after the trajectory.
    return r.mode==LOAD_SPEED ? clamp_i(r.goal-10,0,290)*1000/SERVO_RPM_PER_S+500 :
           (magnitude(r.goal)*1000+r.dps-1)/r.dps+2000;
}
static inline int target_counts(struct bench_request r,unsigned run)
{
    int final=r.goal*65536/360;
    // 65536/360000 = 2048/11250. Stop ramping before multiplication can overflow.
    if(run>=4500)return final;
    int span=(int)run*r.dps*2048/11250;
    return clamp_i(final,-span,span);
}
struct servo_state { int accum, speed10, stalled; unsigned settled,hold_at,off_target;
    int target,prev_target,prev_pos,origin,initial_speed,retargeted,decel,coast;
    unsigned change_ms; int history[10];
    int pos_q8,vel_cs,pll_init; };
// New commands start from the current trajectory, never from angle zero.
static inline int retarget(struct servo_state *s,struct bench_request *r,int goal,unsigned run)
{
    struct bench_request next=*r;
    next.goal=goal;
    if(r->mode==PIN_AXIS || !request_ok(next))return 0;
    int was_decel=s->decel;
    s->origin=s->target;
    s->prev_target=s->target;
    s->initial_speed=s->speed10;
    s->change_ms=run;
    s->retargeted=1;
    s->decel=(r->mode==LOAD_SPEED && (goal*10<s->speed10 || (was_decel && s->coast>s->speed10)));
    if(!was_decel || s->speed10>s->coast)s->coast=s->speed10;
    s->settled=s->hold_at=s->off_target=s->stalled=0;
    r->goal=goal;
    return 1;
}
static inline int trajectory(struct servo_state *s,struct bench_request r,unsigned run)
{
    int gap=r.goal*65536/360-s->origin;
    unsigned elapsed=run-s->change_ms;
    if(elapsed>=9000)return s->origin+gap;
    int span=(int)elapsed*r.dps*2048/11250;
    return s->origin+clamp_i(gap,-span,span);
}
// Called every 10 ms. External hand pushes during hold are resisted without
// aborting the hold; only failure to ever reach the initial settle times out.
static inline int hold_state(struct servo_state *s,struct bench_request r,
                             unsigned run,int pos,int speed10)
{
    int delta=magnitude(r.goal*65536/360-pos);
    if(!s->hold_at){
        if(trajectory(s,r,run)==r.goal*65536/360 &&
           delta<=364 && magnitude(speed10)<=20){
            if(++s->settled>=11)s->hold_at=run;
        }else s->settled=0;
        int gap=magnitude(r.goal*65536/360-s->origin);
        // Reduce 360000/65536 exactly. Maximum gap is 32768 counts.
        unsigned timeout=5000u+(unsigned)gap*5625u/(1024u*r.dps);
        if(!s->hold_at && run-s->change_ms>=timeout)return -1;
    }
    if(s->hold_at && run>=s->hold_at+1000u*r.seconds)return 1;
    return 0;
}
// 1 kHz position/angle PD+I with 200 rad/s integer PLL velocity observer.
// Unthrottled proportional stiffness (90 mA/deg up to SERVO_IQ_MAX) with
// 10 mA/RPM damping and bounded fast-unwinding integral (max 250 mA).
static inline int servo_pos_step(struct servo_state *s,struct current_pi *p,
                                 struct bench_request r,unsigned run,int pos,int speed10)
{
    int cap=effective_iq_cap(r);
    if(!s->pll_init){
        s->pos_q8=pos*256;
        s->vel_cs=0;
        s->pll_init=1;
    }else{
        s->pos_q8+=(int)(((long long)s->vel_cs*262)>>10);
        int err_q8=pos*256-s->pos_q8;
        s->pos_q8+=(int)(((long long)err_q8*102)>>8);
        s->vel_cs+=(int)(((long long)err_q8*40)>>8);
    }
    if(!run && !s->retargeted){
        s->origin=s->target=s->prev_target=pos;
        s->prev_pos=pos;
    }
    s->target=trajectory(s,r,run);
    int goal_cnt=r.goal*65536/360;
    int tvel10=s->target<goal_cnt ? r.dps*10/6 : (s->target>goal_cnt ? -r.dps*10/6 : 0);
    s->prev_target=s->target;
    int pos_est=s->pos_q8/256;
    int v10=(int)(((long long)s->vel_cs*600)>>16);
    int error=s->target-pos_est;
    if(magnitude(s->target-pos)>21845 || magnitude(pos)>38229 || magnitude(speed10)>2500)
        return 0;
    int p_term=(int)(((long long)error*32400)>>16); // 90 mA/deg
    int d_term=tvel10-v10;                          // 10 mA/RPM = 1 mA / (0.1 RPM)
    if(run%10==0){
        int i_lim=(cap<250?cap:250)*1000;
        int i_step=(int)(((long long)error*504000)>>16); // 140 mA/(deg*s) * 10ms * 1000
        if((error>0 && s->accum<0) || (error<0 && s->accum>0)){
            s->accum/=2;
        }else if(magnitude(error)<1820){
            int desire_raw=p_term+d_term+s->accum/1000;
            if((error>0 && desire_raw<cap && (!p->saturated || s->accum<0)) ||
               (error<0 && desire_raw>-cap && (!p->saturated || s->accum>0)))
                s->accum=clamp_i(s->accum+i_step,-i_lim,i_lim);
        }
    }
    p->ref_q=clamp_i(p_term+d_term+s->accum/1000,-cap,cap);
    s->speed10=tvel10;
    p->ramp10=magnitude(v10);
    return 1;
}
// 100 Hz speed PI (Mode 3) or 1 kHz position loop fallback.
static inline int servo_step(struct servo_state *s,struct current_pi *p,
                             struct bench_request r,unsigned run,int pos,int speed10)
{
    if(r.mode!=LOAD_SPEED)return servo_pos_step(s,p,r,run,pos,speed10);
    int cap=effective_iq_cap(r);
    if(!run)for(int i=0;i<10;i++)s->history[i]=pos;
    int base=s->retargeted?s->initial_speed:clamp_i(r.goal*10,10,100);
    int elapsed=(int)(run-s->change_ms)-(s->retargeted?0:500);
    int span=elapsed>0?elapsed*SERVO_RPM_PER_S/100:0;
    s->speed10=base+clamp_i(r.goal*10-base,-span,span);
    // Mode 3 uses positive torque only. Allow coast-down without regen
    // while keeping a monotonic runaway ceiling.
    int ceiling=s->speed10;
    if(s->decel){
        if(speed10<s->coast)s->coast=speed10;
        if(s->coast>ceiling)ceiling=s->coast;
        if(s->speed10<=r.goal*10 && speed10<=s->speed10+50)s->decel=0;
    }
    if(speed10 < -80 || speed10>ceiling+300)return 0;
    // Allow heavy hand-braking load tests without nuisance trips; abort only
    // on a sustained 1.5 s hard lock (<1.5 RPM) or severe >80 RPM stall.
    if(run>500 && ((s->speed10>=100 && speed10<15) || s->speed10-speed10>800)){
        if(++s->stalled>=150)return 0;
    }else s->stalled=0;

    int *past=&s->history[(run/10)%10];
    int avg=(pos-*past)*6000/65536;
    *past=pos;
    int err=s->speed10-speed10;
    // Blend 100 ms speed from 100..240 RPM (80% P, 100% I) to reject 2/rev
    // encoder ripple without slowing low-speed response.
    int blend=clamp_i(s->speed10-1000,0,1400);
    int p_err=err-(avg-speed10)*blend*4/7000;
    int i_err=err-(avg-speed10)*blend/1400;
    int kp=65-clamp_i(s->speed10-1000,0,1400)*40/1400; // 6.5 -> 2.5 mA/RPM
    int ki=3-clamp_i(s->speed10-1400,0,1000)/1000;    // 30 -> 20 mA/(RPM*s)
    int ff=(!s->decel && s->speed10<r.goal*10 && elapsed>0)?6:0;
    p->ramp10=s->speed10;
    if(p->invalid)return 1;
    int raw=ff+p_err*kp/100+p->speed_i/100;
    int target=raw>0?raw:0;
    int delta=target-p->ref_q;
    if(i_err<0 || (!p->saturated && delta<=50 && target<cap)){
        p->speed_i=clamp_i(p->speed_i+i_err*ki,0,cap*100);
    }
    p->ref_q=clamp_i(p->ref_q+clamp_i(delta,-35,50),0,cap);
    return 1;
}
