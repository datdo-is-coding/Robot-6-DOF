#pragma once
#include "vector.h"
// Commissioning only. 12 V, 9%, estimated 10.58 ohm per phase, star.
// Standstill active-vector mean: Vbus * 9/100 * 2/(3*10.58).
// Require half of that ideal value on BOTH paths per 64-sample window.
// Also reject readings inside the measured zero-current envelope.
static inline unsigned load_floor(unsigned mv, unsigned noise_ma)
{
    unsigned half=(mv*9u+3173u)/3174u;
    unsigned min=half>35?half:35;
    return min>noise_ma+10?min:noise_ma+10;
}
static inline int load_proven(int src,int sink,unsigned floor_ma)
{
    return src >= (int)(floor_ma*WINDOW) && sink <= -(int)(floor_ma*WINDOW)
           && magnitude(src+sink)<=40*WINDOW;
}
