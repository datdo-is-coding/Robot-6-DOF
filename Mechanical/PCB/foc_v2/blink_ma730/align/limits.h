#pragma once
#include <stdint.h>
#ifdef PI_CENTER
// Keep the controller in full-period ticks. Center PWM halves CCR.
enum { CENTER_TOP=4200, PI_TRIGGER_TICKS=4140, PI_SCAN_TICKS=(40*2+68)*8,
       PI_MAX_CCR=6720, PI_SETTLE_TICKS=4*168 };
_Static_assert(PI_MAX_CCR/2+100+PI_SETTLE_TICKS<=PI_TRIGGER_TICKS,"settling");
_Static_assert(PI_TRIGGER_TICKS+2*40*8+100<8400-PI_MAX_CCR/2,"current window");
_Static_assert(PI_TRIGGER_TICKS+PI_SCAN_TICKS+256<6000,"scan deadline");
#elif defined(PI_ADC_WINDOW)
// TIM1 168 MHz, TIM2 84 MHz, ADC 21 MHz. Leave time for DMA and
// the control calculation before the next PWM period.
enum {
    PI_SCAN_TICKS=(6*(15+12)+(56+12))*8,
    PI_TRIGGER_TICKS=23*168,
    PI_SETTLE_TICKS=6*168,
    PI_MAX_CCR=PI_TRIGGER_TICKS-PI_SETTLE_TICKS
};
_Static_assert(PI_TRIGGER_TICKS+PI_SCAN_TICKS+256<=6000,"ADC timeout margin");
#endif

// R53/R54 = 150k/10k. DRV8323 gain 40 V/V.
// mA per ADC count at 3.3 V. Reduced fractions fit 32-bit at Q7.
#ifdef SHUNT_R015
enum { MA_NUM=1100, MA_DEN=819 };
#else
enum { MA_NUM=2750, MA_DEN=273 };
#endif
// Values are estimates based on VDDA = 3.3 V.
static inline unsigned bus_mv(unsigned adc) { return (adc*52800u+2047)/4095; }
// TI DRV8323 Fig 8-26: current towards GND = (Vzero - VSO)/(gain*R).
// During all-low freewheel, positive motor phase current flows from GND
// through the shunt into the winding, so its sign is ADC - zero.
static inline int current_ma(int delta) { return delta*MA_NUM/MA_DEN; }

#ifdef BENCH24_45
#if !defined(VECTOR_TEST) || !defined(MATCH_LOW) || !defined(C_RESPONSE) || defined(C_10K) || defined(LOW_SIDE_PROBE)
#error Invalid 24 V test configuration
#endif
static inline int bus_ok(unsigned mv) { return mv>=23000 && mv<=25000; }
#elif defined(LOW_SIDE_PROBE)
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
#ifdef BENCH24_45
#define MAX_CCR 378u
#elif defined(VECTOR_TEST) && defined(VECTOR_9PCT)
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
