#pragma once
#include "limits.h"
// Two readings per phase per PWM cycle. base is the sum of 64 such pairs.
// Retain fractional ADC counts until conversion to mA.
static inline int pair_ma(int pair, int base)
{
    int n=(64*pair-base)*8250;
    const int d=128*819;
    return (n+(n<0?-d/2:d/2))/d;
}
