#pragma once
#include <stdint.h>

// R53/R54 = 150k/10k. 2 mOhm shunts and DRV8323 gain 40 V/V.
// Values are estimates based on VDDA = 3.3 V.
static inline unsigned bus_mv(unsigned adc) { return (adc*52800u+2047)/4095; }
// TI DRV8323 Fig 8-26: current towards GND = (Vzero - VSO)/(gain*R).
// During all-low freewheel, positive motor phase current flows from GND
// through the shunt into the winding, so its sign is ADC - zero.
static inline int current_ma(int delta) { return delta*8250/819; }

#ifdef LOW_SIDE_PROBE
// Only for the isolated single low-side pulse. ADC uses nominal 3.3V.
static inline int bus_ok(unsigned mv) { return mv>=32000 && mv<=39500; }
#else
static inline int bus_ok(unsigned mv) { return mv>=10500 && mv<=13500; }
#endif
static inline int magnitude(int x) { return x<0 ? -x : x; }
// A sources the alignment vector. Keep 100 mA reverse and 200 mA sum trips.
static inline unsigned phase_fault(int a, int b, int c)
{
    return (a < -100 ? 1u : 0u) | (b > 100 ? 2u : 0u) |
           (c > 100 ? 4u : 0u) | (magnitude(a+b+c)>200 ? 8u : 0u);
}
static inline int max3(int a,int b,int c) { return a>b ? (a>c?a:c) : (b>c?b:c); }
#ifndef BOARD_VALIDATED
#define BOARD_VALIDATED 0
#endif
#define STEPS 8000u
#if defined(VECTOR_TEST) && defined(VECTOR_9PCT)
#ifdef C_10K
#define MAX_CCR 1512u
#else
#define MAX_CCR 756u
#endif
#elif defined(ALIGN_6PCT)
#define MAX_CCR 504u  // 6% of 8400 ticks, 12 V RAM trial only
#else
#define MAX_CCR 420u
#endif
// 100 ms up, 200 ms hold, 100 ms down. Fixed positive alpha vector.
static inline unsigned setpoint(unsigned k)
{
    if (k>=STEPS) return 0;
    unsigned s=k<2000?k:(k>6000?STEPS-k:2000);
    return s*350/2000;
}
static inline unsigned regulate(unsigned duty,int ma,unsigned target)
{
    if (ma>(int)target+25) return duty>4?duty-4:0;
    if (ma+20<(int)target && duty<MAX_CCR) return duty+1;
    return duty;
}
