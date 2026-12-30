#pragma once
#include "ramp200.h"
// Electrical turns in unsigned 16-bit units. Encoder decreases for ABC.
enum { POLE_PAIRS=14,
#if defined(SENSE_ONLY) && defined(PI_CENTER)
       EXCITE_MS=1800,
#else
       EXCITE_MS=800,
#endif
#ifdef HOLD_24
       TARGET_RPM=300, SPEED_TRIP10=3200,
#elif defined(SWEEP_500)
       TARGET_RPM=500, SPEED_TRIP10=5000,
#else
       TARGET_RPM=200, SPEED_TRIP10=2200,
#endif
#ifdef SWEEP_500
       ACCEL_RPM_S=5, LOG_MS=50,
#elif defined(PI_SLOW)
       ACCEL_RPM_S=5, LOG_MS=20,
#else
       ACCEL_RPM_S=19, LOG_MS=4,
#endif
#ifdef HOLD_24
       PLATEAU_MS=10000,
#else
       PLATEAU_MS=1000,
#endif
       RUN_MS=500+(TARGET_RPM-10)*1000/ACCEL_RPM_S+PLATEAU_MS,
#ifdef SYNC_R002
       REST_BEGIN=(EXCITE_MS+150)*20, REST_PAIRS=2048, ALIGN_MS=EXCITE_MS+260,
#else
       REST_BEGIN=780*20, REST_PAIRS=320, ALIGN_MS=EXCITE_MS,
#endif
       TOTAL_MS=ALIGN_MS+RUN_MS };
_Static_assert(REST_BEGIN+REST_PAIRS+64<=ALIGN_MS*20,"flush KCL before PI");
static inline unsigned electrical(unsigned zero,unsigned angle)
{
    return ((zero-angle)*POLE_PAIRS)&65535u;
}
// Q14 quarter-wave table, 256 samples per turn.
static inline int sine_bin(unsigned i)
{
    static const int16_t lut[65]={
        0,402,804,1205,1606,2006,2404,2801,
        3196,3590,3981,4370,4756,5139,5520,5897,
        6270,6639,7005,7366,7723,8076,8423,8765,
        9102,9434,9760,10080,10394,10702,11003,11297,
        11585,11866,12140,12406,12665,12916,13160,13395,
        13623,13842,14053,14256,14449,14635,14811,14978,
        15137,15286,15426,15557,15679,15791,15893,15986,
        16069,16143,16207,16261,16305,16340,16364,16379,
        16384,
    };
    i&=255;
    int v=lut[(i&64)?64-(i&63):(i&63)];
    return i&128?-v:v;
}
static inline int sine_q14(unsigned a)
{
    int x=sine_bin(a>>8),y=sine_bin((a>>8)+1);
    return x+(y-x)*(int)(a&255)/256;
}
#ifdef SWEEP_500
// PM6010 bench only. Conservative fit to 2/rev quadrature voltage error
// across sweep500a,b,d,f. 0.20 sin(2a)+0.78 cos(2a) mechanical degrees,
// in electrical counts. Leave the measured speed and travel guards raw.
static inline int rotor_correction(unsigned a)
{
    return (510*sine_q14(2*a)+1988*sine_q14(2*a+16384))/16384;
}
#endif
// Inverse Park and lowest-phase clamping. 28400 >= sqrt(3)*16384.
// d,q are timer ticks of line-to-line amplitude, not phase-to-ground duty.
static inline void modulate(unsigned theta,int d,int q,unsigned out[3])
{
    int phase[3],lo=0;
    for(unsigned i=0;i<3;i++) {
        unsigned t=theta-i*21845u;
        phase[i]=(d*sine_q14(t+16384)-q*sine_q14(t))/28400;
        if(!i || phase[i]<lo)lo=phase[i];
    }
    for(unsigned i=0;i<3;i++)out[i]=phase[i]-lo;
}
static inline void park_ma(unsigned theta,const int ma[3],int *id,int *iq)
{
    int d=0,q=0;
    for(unsigned i=0;i<3;i++){
        unsigned t=theta-i*21845u;
        d+=ma[i]*sine_q14(t+16384);
        q-=ma[i]*sine_q14(t);
    }
    *id=d/24576;
    *iq=q/24576;
}
static inline int clamp_i(int x,int lo,int hi){return x<lo?lo:x>hi?hi:x;}
static inline int direction_ok(int raw){return raw>=420 && raw<=1140;}
static inline int rpm10_ref(unsigned t)
{
    if(t<500)return 100;
    if(t>=RUN_MS-PLATEAU_MS)return TARGET_RPM*10;
    return 100+(int)(t-500)*ACCEL_RPM_S/100;
}
struct regulator {int acc,output;};
// 100 Hz velocity PI with conditional integration and amplitude slew limiting.
static inline int voltage_pi(struct regulator *p,int error10,int limit)
{
    int command=error10*2+p->acc/100;
    if((command<limit || error10<0) && (command>0 || error10>0))
        p->acc=clamp_i(p->acc+error10*5,0,limit*100);
    int desired=clamp_i(command,0,limit);
    p->output+=clamp_i(desired-p->output,-40,20);
    return p->output;
}
