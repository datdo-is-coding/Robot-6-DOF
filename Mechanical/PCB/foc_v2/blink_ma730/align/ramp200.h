#pragma once
#include "vector.h"
// 20 kHz timer. One electrical sector per 1/84 mechanical revolution.
#ifdef SLOW_RPM
#ifdef HOLD_RPM
_Static_assert(HOLD_RPM>=15 && HOLD_RPM<=26,"bounded plateau");
enum { CAPTURE=10000, ACCEL=(HOLD_RPM-10)*4000, HOLD=60000, END_RAMP=CAPTURE+ACCEL+HOLD,
       PHASE_UNIT=1200000000u, LOG_STRIDE=200 };
#else
// 5 RPM/s. Decimate telemetry only, preserving 1 kHz encoder checks.
enum { CAPTURE=10000, ACCEL=760000, HOLD=20000, END_RAMP=CAPTURE+ACCEL+HOLD,
       PHASE_UNIT=1200000000u, LOG_STRIDE=200 };
_Static_assert(MAX_CCR==378 && END_RAMP==790000,"slow 24 V ramp bounds");
#endif
#else
enum { LOG_STRIDE=40 };
enum { CAPTURE=10000, ACCEL=200000, HOLD=20000, END_RAMP=CAPTURE+ACCEL+HOLD,
       PHASE_UNIT=1200000000u };
_Static_assert(MAX_CCR==378 && END_RAMP==230000,"24 V ramp bounds");
#endif
static inline unsigned speed_mrpm(unsigned k)
{
    if(k<CAPTURE) return 10000;
#ifdef HOLD_RPM
    if(k>=CAPTURE+ACCEL) return HOLD_RPM*1000;
#else
    if(k>=CAPTURE+ACCEL) return 200000;
#endif
#ifdef SLOW_RPM
    return 10000+(k-CAPTURE)/4;
#else
    return 10000+(k-CAPTURE)*19/20;
#endif
}
// MAX_CCR is the original 4.5% capture duty. Raise it only after capture.
#ifdef PI_CENTER
enum { KNEE_CCR=462, RAMP_CAP=PI_MAX_CCR };
#elif defined(PI_ADC_WINDOW)
#if !defined(PI_SLOW) || !defined(SHUNT_R015)
#error R015 PI ramp only
#endif
enum { KNEE_CCR=462, RAMP_CAP=PI_MAX_CCR };
#elif defined(OPEN_CAP20)
#if !defined(SLOW_RPM) || defined(HOLD_RPM) || defined(CURRENT_DQ)
#error Dedicated slow open-loop ramp only
#endif
enum { RAMP_CAP=1680 };
_Static_assert(RAMP_CAP*100==20*8400 && END_RAMP%LOG_STRIDE==0,"20 percent limit");
#else
enum { KNEE_CCR=462, RAMP_CAP=504 };
_Static_assert(RAMP_CAP*100==6*8400 && END_RAMP%LOG_STRIDE==0,"duty and log bounds");
#endif
static inline unsigned ramp_ccr(unsigned k)
{
    if(k>=END_RAMP)return 0;
    if(k<80)return k*MAX_CCR/80;
    unsigned speed=speed_mrpm(k);
#ifdef OPEN_CAP20
    // Keep the verified 10-25 RPM ramp. Then add 16 ticks per RPM.
    if(speed<=25000)return MAX_CCR+(speed-10000)*126/15000;
    unsigned requested=504+(speed-25000)*16/1000;
    return requested>RAMP_CAP?RAMP_CAP:requested;
#elif defined(SLOW_RPM)
#if defined(HOLD_RPM) && HOLD_RPM<25
    if(speed>=HOLD_RPM*1000)return RAMP_CAP;
    return MAX_CCR+(speed-10000)*(RAMP_CAP-MAX_CCR)/((HOLD_RPM-10)*1000);
#else
    if(speed>=25000)return RAMP_CAP;
    return MAX_CCR+(speed-10000)*(RAMP_CAP-MAX_CCR)/15000;
#endif
#else
    if(speed<=30000)
        return MAX_CCR+(speed-10000)*(KNEE_CCR-MAX_CCR)/20000;
    return KNEE_CCR+(speed-30000)*(RAMP_CAP-KNEE_CCR)/170000;
#endif
}
struct schedule {unsigned phase, steps;};
static inline void advance_step(struct schedule *s,unsigned k)
{
    s->phase+=84u*speed_mrpm(k);
    if(s->phase>=PHASE_UNIT){s->phase-=PHASE_UNIT; s->steps++;}
}
static inline int angle_delta(unsigned old,unsigned now)
{
    return (int)((old-now+32768u)&65535u)-32768;
}
// Track unwrapped travel relative to the first completed electrical cycle.
// Do not resync on a missed step. Reject over 10 mechanical degrees of slip.
static inline int tracking_ok(int travel,int anchor,unsigned steps)
{
    int expected=(int)((steps-6)*65536u/84u);
    return magnitude(travel-anchor-expected)<=1820;
}
