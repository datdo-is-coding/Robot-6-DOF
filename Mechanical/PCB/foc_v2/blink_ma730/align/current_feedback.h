#pragma once
#include "current_pi.h"

// Board-specific ADC1 CABBAC relative gains from check_gain.py.
// Applied independently; no subtraction of the measured phase sum.
static inline int scale_phase(unsigned j,int ma)
{
#ifdef SHUNT_R015
    // R002 calibration does not transfer to replaced shunts.
    (void)j;
    return ma;
#else
    static const int gain[3]={858,1169,973};
    return (ma*gain[j]+(ma<0?-500:500))/1000;
#endif
}
// Reconstruct only for Park. Keep independent ADC C for all safety checks.
static inline int park_ab(unsigned theta,int a,int b,int *id,int *iq)
{
    const int control[3]={a,b,-a-b};
    park_ma(theta,control,id,iq);
    return control[2];
}
// Omit the phase with the shortest low-side interval in the PI path.
// All three raw channels remain independent for KCL and peak checks.
static inline int park_best_pair(unsigned theta,const unsigned pwm[3],
                                 const int measured[3],int *id,int *iq)
{
    unsigned j=pwm[0]>pwm[2]?0:2;
    if(pwm[1]>pwm[j])j=1;
    int control[3]={measured[0],measured[1],measured[2]};
    control[j]=-measured[(j+1)%3]-measured[(j+2)%3];
    park_ma(theta,control,id,iq);
    return control[j];
}
// Average all three measured channels over 20 PWM cycles for the 1 kHz loop.
struct phase_filter { int total[3], mean[3], sum; unsigned count; };
static inline int rounded_mean(int v,int n){return (v+(v<0?-n/2:n/2))/n;}
static inline int push_phases(struct phase_filter *f,const int ma[3])
{
    for(int j=0;j<3;j++)f->total[j]+=ma[j];
    if(++f->count!=20)return 0;
    f->sum=rounded_mean(f->total[0]+f->total[1]+f->total[2],20);
    for(int j=0;j<3;j++){
        f->mean[j]=rounded_mean(f->total[j],20);
        f->total[j]=0;
    }
    f->count=0;
    return 1;
}
// Reject wrong sign, absence of response and large quadrature current
// in the final 100 ms of each stationary d-axis excitation.
struct check_axis { int d,q,sum; unsigned n; };
static inline int valid_axis(const volatile struct check_axis *x)
{
    return x->n==100 && x->d>=5000 && x->d<=28000 &&
        magnitude(x->q)*2<x->d && magnitude(x->sum)<=4000;
}

// Exact 3.2 ms KCL check on every PWM tick. Independent of the faster
// feedback path. No non-overlapping window boundary or rounding blind spot.
struct kcl_guard { int16_t history[64]; unsigned pos; int sum; };
static inline int push_sum(struct kcl_guard *g,int sum)
{
    g->sum+=sum-g->history[g->pos];
    g->history[g->pos]=sum;
    g->pos=(g->pos+1)&63;
    return magnitude(g->sum)<=64*40;
}
