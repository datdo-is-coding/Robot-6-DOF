#pragma once
#include "rotor.h"
// Experimental cascade. Inputs: speed error (0.1 RPM), measured Id/Iq (mA).
// Outputs: signed d and q line-voltage amplitudes in timer ticks.
// Enabled only after alignment and current checks on the dedicated RAM target.
struct current_pi {
    int speed_i, ref_q, d_i, q_i;
    int vd, vq;
#ifdef SERVO24
    int signed_q;
#endif
#ifdef SWEEP_500
    int ramp10;
#endif
    unsigned invalid, intervals, saturated;
};
// 100 Hz, positive torque only. Do not integrate speed error while clipped.
static inline void velocity_step(struct current_pi *p,int err10,int integral_error)
{
#ifdef SWEEP_500
    // Reduce torque modulation from the 2/rev component at high speed.
    int kp=50-clamp_i(p->ramp10-1500,0,1000)*25/1000;
    int raw=err10*kp/100+p->speed_i/100;
#else
    int raw=err10/2+p->speed_i/100;
#endif
#ifdef SHUNT_R015
    // No fixed Iq ceiling. Freeze positive integration while slew limited
    // or out of voltage headroom, and allow unwinding on overspeed.
    if(p->invalid)return;
    int target=raw>0?raw:0;
    int delta=target-p->ref_q;
    if(integral_error<0 || (!p->saturated && delta<=5)){
        // At most 9950 updates per run with |err10| <= 10000.
        p->speed_i+=integral_error;
        if(p->speed_i<0)p->speed_i=0;
    }
    p->ref_q+=clamp_i(delta,-10,5);
#else
    if((err10<0 || (raw<100 && !p->invalid && !p->saturated)) && (err10>0 || raw>0))
        p->speed_i=clamp_i(p->speed_i+integral_error,0,10000);
    p->ref_q+=clamp_i(clamp_i(raw,0,100)-p->ref_q,-10,5);
#endif
}
static inline void speed_to_current(struct current_pi *p,int err10)
{
    velocity_step(p,err10,err10);
}
// Largest integer q for vd^2 + vq^2 <= limit^2. The PWM cap is
// additionally checked on all three phases after inverse Park.
static inline int q_room(int limit,int vd)
{
    unsigned left=(unsigned)(limit*limit-vd*vd), q=0;
    for(unsigned bit=1u<<(31-__builtin_clz((unsigned)RAMP_CAP));bit;bit>>=1){
        unsigned trial=q|bit;
        if(trial*trial<=left)q=trial;
    }
    return (int)q;
}
// Keep capture unchanged. After capture the wide build only reserves ADC time.
// This is a voltage limit only. PI still selects the applied voltage.
static inline int ab_limit(unsigned run_ms)
{
    if(run_ms>=RUN_MS)return 0;
    if(run_ms<=500)return (int)ramp_ccr(run_ms*20);
#if defined(PI_ADC_WINDOW) || defined(PI_CENTER)
    return RAMP_CAP;
#else
    unsigned rise=(run_ms-500)*ACCEL_RPM_S;
    if(rise>=20000)return RAMP_CAP;
    return MAX_CCR+rise*(RAMP_CAP-MAX_CCR)/20000;
#endif
}
#if defined(PI_CENTER) && !defined(SENSE_ONLY)
// Sample encoder near 35 us, current mean near 500 us. Preloaded PWM
// takes effect at 100 us and is held to 1100 us (midpoint 600 us).
enum { PARK_US=465, DRIVE_US=565, KP_D=150, KI_D=22, KP_Q=125, KI_Q=12 };
static inline unsigned predict_angle(unsigned theta,int rpm10,int delay_us)
{
    // Constant delays allow the compiler to fold the Q16 gain.
    int gain=(int)((65536LL*65536*POLE_PAIRS*delay_us+300000000)/600000000);
    int shift=rpm10*gain;
    return (theta+(shift+(shift<0?-32768:32768))/65536)&65535u;
}
#else
enum { KP_D=100, KI_D=4, KP_Q=100, KI_Q=4 };
#endif
#ifdef SWEEP_500
// Increase rejection of twice-per-turn ripple. Schedule on the ramp so
// encoder ripple cannot modulate Ki. Store integrals in output units.
static inline int scheduled_ki(int rpm10,int low,int high)
{
    return low+(high-low)*clamp_i(rpm10-1000,0,800)/800;
}
#endif
// 1 kHz PI. Gains are in hundredths of a timer tick per mA per update.
static inline int current_step(struct current_pi *p,int id,int iq,int sum_ma,int limit)
{
    p->intervals++;
#ifdef SERVO24
    if (p->invalid || magnitude(sum_ma)>250 || limit<0 || limit>(int)RAMP_CAP) {
#else
    if (p->invalid || magnitude(sum_ma)>40 || magnitude(id)>=350 ||
        magnitude(iq)>=350 || limit<0 || limit>(int)RAMP_CAP) {
#endif
        p->invalid=1;
        p->vd=p->vq=0;
        return 0;
    }
    int ed=-id, eq=p->ref_q-iq;
#ifdef SWEEP_500
    // Give d priority inside the shared voltage circle. q gets the remainder.
    int dlimit=limit;
    int ki_d=scheduled_ki(p->ramp10,KI_D,55);
#ifdef SERVO24
    int ki_q=scheduled_ki(p->ramp10,30,45);
#else
    int ki_q=scheduled_ki(p->ramp10,KI_Q,25);
#endif
#else
    int dlimit=limit/4;
    int ki_d=KI_D,ki_q=KI_Q;
#endif
    int d=ed*KP_D/100+p->d_i/100;
    p->vd=clamp_i(d,-dlimit,dlimit);
    if((ed<0 || d<dlimit) && (ed>0 || d>-dlimit))
        p->d_i=clamp_i(p->d_i+ed*ki_d,-100*dlimit,100*dlimit);
    int room=q_room(limit,p->vd);
    int q=eq*KP_Q/100+p->q_i/100;
#ifdef SERVO24
    if(p->signed_q){
        // Deadtime feedforward (+/-120 ticks over +/-20 mA) + conservative
        // resistive feedforward (1.8 ticks/mA < measured 3.18 ticks/mA) and
        // faster Ki_q eliminate reversal deadzone stall and current tracking lag.
        int ff=clamp_i(p->ref_q*6,-120,120)+p->ref_q*180/100;
        int qs=ff+q;
        p->vq=clamp_i(qs,-room,room);
        p->saturated=magnitude(qs)>=room;
        if((eq<0 || qs<room) && (eq>0 || qs>-room))
            p->q_i=clamp_i(p->q_i+eq*45,-100*limit,100*limit);
        return 1;
    }
    int ff=p->ref_q*180/100;
    int qs=ff+q;
    p->vq=clamp_i(qs,0,room);
    p->saturated=qs>=room;
    if((eq<0 || qs<room) && (eq>0 || qs>0))
        p->q_i=clamp_i(p->q_i+eq*ki_q,0,100*limit);
    return 1;
#endif
    p->vq=clamp_i(q,0,room);
    p->saturated=q>=room;
    if((eq<0 || q<room) && (eq>0 || q>0))
        p->q_i=clamp_i(p->q_i+eq*ki_q,0,100*limit);
    return 1;
}
