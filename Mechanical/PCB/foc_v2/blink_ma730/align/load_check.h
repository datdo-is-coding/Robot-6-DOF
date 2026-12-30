#pragma once
#include "vector.h"
// Commissioning only. 12 V, 9%, estimated 10.58 ohm per phase, star.
// Standstill active-vector mean: Vbus * 9/100 * 2/(3*10.58).
// Require half of that ideal value on BOTH paths per 64-sample window.
// Also reject readings inside the measured zero-current envelope.
static inline unsigned load_floor(unsigned mv, unsigned noise_ma)
{
#ifdef BENCH24_45
    // 4.5% at 24 V. Keep at least the previous 12.52 V trial floor.
    unsigned half=(mv*9u+6347u)/6348u;
    if(half<36) half=36;
#else
    unsigned half=(mv*9u+3173u)/3174u;
#endif
    unsigned min=half>35?half:35;
    return min>noise_ma+10?min:noise_ma+10;
}
static inline int load_proven(int src,int sink,unsigned floor_ma)
{
    return src >= (int)(floor_ma*WINDOW) && sink <= -(int)(floor_ma*WINDOW)
           && magnitude(src+sink)<=40*WINDOW;
}
