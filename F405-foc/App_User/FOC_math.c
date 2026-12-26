#include "FOC_math.h"
#include <math.h>

#pragma GCC optimize ("O2")

float sin_lut[LUT_SIZE];
float cos_lut[LUT_SIZE];

void init_trig_lut(void) {
    for (int i = 0; i < LUT_SIZE; ++i) {
        float angle = (float)i * LUT_STEP;
        sin_lut[i] = sinf(angle);
        cos_lut[i] = cosf(angle);
    }
}

void norm_angle_rad(float *theta) {
    float a = fmodf(*theta, TWO_PI);
    if (a < 0.0f) {
        a += TWO_PI;
    }
    *theta = a;
}

float fast_sin(float theta) {
    norm_angle_rad(&theta);
    float index_f = theta * ((float)LUT_SIZE / TWO_PI);
    int index = (int)index_f & (LUT_SIZE - 1);
    float frac = index_f - (float)((int)index_f);
    int next_index = (index + 1) & (LUT_SIZE - 1);
    return sin_lut[index] + (sin_lut[next_index] - sin_lut[index]) * frac;
}

float fast_cos(float theta) {
    norm_angle_rad(&theta);
    float index_f = theta * ((float)LUT_SIZE / TWO_PI);
    int index = (int)index_f & (LUT_SIZE - 1);
    float frac = index_f - (float)((int)index_f);
    int next_index = (index + 1) & (LUT_SIZE - 1);
    return cos_lut[index] + (cos_lut[next_index] - cos_lut[index]) * frac;
}

float fast_atan2(float y, float x) {
    if (x == 0.0f) {
        if (y > 0.0f) return PI * 0.5f;
        if (y < 0.0f) return -PI * 0.5f;
        return 0.0f;
    }
    float abs_x = fabsf(x);
    float abs_y = fabsf(y);
    float a = fminf(abs_x, abs_y) / fmaxf(abs_x, abs_y);
    float s = a * a;
    float r = ((-0.0464964749f * s + 0.15931422f) * s - 0.327622764f) * s * a + a;
    if (abs_y > abs_x) r = PI * 0.5f - r;
    if (x < 0.0f) r = PI - r;
    if (y < 0.0f) r = -r;
    return r;
}

float fast_sqrt(float x) {
    return (x <= 0.0f) ? 0.0f : sqrtf(x);
}

void pre_calc_sin_cos(float theta, float *sin_theta, float *cos_theta) {
    *sin_theta = fast_sin(theta);
    *cos_theta = fast_cos(theta);
}

void clarke_transform(float ia, float ib, float *i_alpha, float *i_beta) {
    *i_alpha = ia;
    *i_beta  = ONE_BY_SQRT3 * ia + TWO_BY_SQRT3 * ib;
}

void clarke_transform_3input(float ia, float ib, float ic, float *i_alpha, float *i_beta) {
    *i_alpha = 0.6666667f * (ia - 0.5f * ib - 0.5f * ic);
    *i_beta  = 0.6666667f * SQRT3_BY_TWO * (ib - ic);
}

void park_transform(float i_alpha, float i_beta, float sin_theta, float cos_theta, float *id, float *iq) {
    *id = i_alpha * cos_theta + i_beta * sin_theta;
    *iq = i_beta * cos_theta - i_alpha * sin_theta;
}

void clarke_park_transform(float ia, float ib, float sin_theta, float cos_theta, float *id, float *iq) {
    float i_alpha = ia;
    float i_beta  = ONE_BY_SQRT3 * ia + TWO_BY_SQRT3 * ib;
    *id = i_alpha * cos_theta + i_beta * sin_theta;
    *iq = i_beta * cos_theta - i_alpha * sin_theta;
}

void clarke_park_transform_3input(float ia, float ib, float ic, float sin_theta, float cos_theta, float *id, float *iq) {
    float i_alpha = 0.6666667f * (ia - 0.5f * ib - 0.5f * ic);
    float i_beta  = 0.6666667f * SQRT3_BY_TWO * (ib - ic);
    *id = i_alpha * cos_theta + i_beta * sin_theta;
    *iq = i_beta * cos_theta - i_alpha * sin_theta;
}

void inverse_park_transform(float vd, float vq, float sin_theta, float cos_theta, float *valpha, float *vbeta) {
    *valpha = vd * cos_theta - vq * sin_theta;
    *vbeta  = vd * sin_theta + vq * cos_theta;
}

void inverse_clarke_transform(float valpha, float vbeta, float *va, float *vb, float *vc) {
    *va = valpha;
    *vb = -0.5f * valpha + SQRT3_BY_TWO * vbeta;
    *vc = -0.5f * valpha - SQRT3_BY_TWO * vbeta;
}

void vabc_to_vdq(float va, float vb, float vc, float sin_theta, float cos_theta, float *vd, float *vq) {
    float v0 = (va + vb + vc) * 0.3333333f;
    float v_alpha = va - v0;
    float v_beta  = ONE_BY_SQRT3 * (vb - vc);
    *vd = v_alpha * cos_theta + v_beta * sin_theta;
    *vq = v_beta * cos_theta - v_alpha * sin_theta;
}

static inline uint32_t clamp_pwm_i32(int32_t val, int32_t max_val) {
    if (val < 0) return 0U;
    if (val > max_val) return (uint32_t)max_val;
    return (uint32_t)val;
}

void svpwm(float valpha, float vbeta, float vbus, uint32_t pwm_period,
           uint32_t *pwm_u, uint32_t *pwm_v, uint32_t *pwm_w) {
    if (vbus <= 0.1f || pwm_period == 0U) {
        *pwm_u = pwm_period / 2U;
        *pwm_v = pwm_period / 2U;
        *pwm_w = pwm_period / 2U;
        return;
    }

    float alpha = valpha / vbus;
    float beta  = vbeta / vbus;
    int32_t period = (int32_t)pwm_period;

    uint8_t sector;
    if (beta >= 0.0f) {
        if (alpha >= 0.0f) {
            sector = (ONE_BY_SQRT3 * beta > alpha) ? 2U : 1U;
        } else {
            sector = (-ONE_BY_SQRT3 * beta > alpha) ? 3U : 2U;
        }
    } else {
        if (alpha >= 0.0f) {
            sector = (-ONE_BY_SQRT3 * beta > alpha) ? 5U : 6U;
        } else {
            sector = (ONE_BY_SQRT3 * beta > alpha) ? 4U : 5U;
        }
    }

    int32_t t1 = 0, t2 = 0;
    switch (sector) {
        case 1U:
            t1 = (int32_t)((alpha - ONE_BY_SQRT3 * beta) * (float)period);
            t2 = (int32_t)(TWO_BY_SQRT3 * beta * (float)period);
            break;
        case 2U:
            t1 = (int32_t)((alpha + ONE_BY_SQRT3 * beta) * (float)period);
            t2 = (int32_t)((-alpha + ONE_BY_SQRT3 * beta) * (float)period);
            break;
        case 3U:
            t1 = (int32_t)(TWO_BY_SQRT3 * beta * (float)period);
            t2 = (int32_t)((-alpha - ONE_BY_SQRT3 * beta) * (float)period);
            break;
        case 4U:
            t1 = (int32_t)((-alpha + ONE_BY_SQRT3 * beta) * (float)period);
            t2 = (int32_t)(-TWO_BY_SQRT3 * beta * (float)period);
            break;
        case 5U:
            t1 = (int32_t)((-alpha - ONE_BY_SQRT3 * beta) * (float)period);
            t2 = (int32_t)((alpha - ONE_BY_SQRT3 * beta) * (float)period);
            break;
        default: /* sector 6 */
            t1 = (int32_t)(-TWO_BY_SQRT3 * beta * (float)period);
            t2 = (int32_t)((alpha + ONE_BY_SQRT3 * beta) * (float)period);
            break;
    }

    /* Scale proportionally into the SVPWM hexagon on overmodulation instead of wrapping uint32_t */
    if (t1 < 0) t1 = 0;
    if (t2 < 0) t2 = 0;
    if (t1 + t2 > period) {
        int32_t sum = t1 + t2;
        t1 = (int32_t)(((int64_t)t1 * period) / sum);
        t2 = period - t1;
    }

    int32_t u = 0, v = 0, w = 0;
    switch (sector) {
        case 1U:
            u = (period + t1 + t2) / 2;
            v = u - t1;
            w = v - t2;
            break;
        case 2U:
            v = (period + t1 + t2) / 2;
            u = v - t2;
            w = u - t1;
            break;
        case 3U:
            v = (period + t1 + t2) / 2;
            w = v - t1;
            u = w - t2;
            break;
        case 4U:
            w = (period + t1 + t2) / 2;
            v = w - t2;
            u = v - t1;
            break;
        case 5U:
            w = (period + t1 + t2) / 2;
            u = w - t1;
            v = u - t2;
            break;
        default:
            u = (period + t1 + t2) / 2;
            w = u - t2;
            v = w - t1;
            break;
    }

    /* Preserve minimum low-side conduction window (~3 us at 168 MHz) for 3-shunt sampling */
    int32_t max_cmp = (period > 512) ? (period - 250) : period;
    *pwm_u = clamp_pwm_i32(u, max_cmp);
    *pwm_v = clamp_pwm_i32(v, max_cmp);
    *pwm_w = clamp_pwm_i32(w, max_cmp);
}

complex_t complex_multiply(complex_t a, complex_t b) {
    complex_t r = { a.real * b.real - a.imag * b.imag,
                    a.real * b.imag + a.imag * b.real };
    return r;
}

complex_t complex_add(complex_t a, complex_t b) {
    complex_t r = { a.real + b.real, a.imag + b.imag };
    return r;
}

complex_t complex_subtract(complex_t a, complex_t b) {
    complex_t r = { a.real - b.real, a.imag - b.imag };
    return r;
}
