#ifndef __LPF_H__
#define __LPF_H__

#include <stdint.h>

typedef struct {
    float b0, b1, b2;
    float a1, a2;
    float x1, x2;
    float y1, y2;
} SecondOrderLPF;

void second_order_lpf_init(SecondOrderLPF *lpf, float cutoff_freq, float sampling_freq);
float second_order_lpf_update(SecondOrderLPF *lpf, float input);

#endif /* __LPF_H__ */
