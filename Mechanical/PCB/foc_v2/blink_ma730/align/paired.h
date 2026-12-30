#pragma once
#include "limits.h"
// Two readings per phase per PWM cycle. base is the sum of 64 such pairs.
// Retain fractional ADC counts until conversion to mA.
static inline int delta128_ma(int delta128)
{
    int n=delta128*MA_NUM;
    const int d=128*MA_DEN;
    return (n+(n<0?-d/2:d/2))/d;
}

static inline int pair_ma(int pair,int base)
{
    return delta128_ma(64*pair-base);
}
static inline int raw_peak_ma(const int *raw,unsigned count,int base)
{
    int worst=0;
    for(unsigned j=0;j<count;j++){
        int delta=magnitude(128*raw[j]-base);
        if(delta>worst)worst=delta;
    }
    return delta128_ma(worst);
}
