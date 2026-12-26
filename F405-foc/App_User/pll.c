#include "pll.h"
#include "FOC_math.h"

#pragma GCC optimize ("O2")

void pll_init(pll_t *pll, float kp, float ki, float k_h, float omega_max) {
    pll->kp = kp;
    pll->ki = ki;
    pll->k_h = k_h;
    pll->integral = 0.0f;
    pll->omega_est = 0.0f;
    pll->theta_est = 0.0f;
    pll->last_theta_est = 0.0f;
    pll->omega_max = omega_max;
}

float pll_update(pll_t *pll, float error, float Ts) {
    float scaled_error = pll->k_h * error;
    pll->integral += scaled_error * Ts;

    if (pll->ki > 1e-6f) {
        float integral_max = pll->omega_max / pll->ki;
        if (pll->integral > integral_max) pll->integral = integral_max;
        if (pll->integral < -integral_max) pll->integral = -integral_max;
    }

    float omega_e = pll->kp * scaled_error + pll->ki * pll->integral;
    if (omega_e > pll->omega_max) omega_e = pll->omega_max;
    if (omega_e < -pll->omega_max) omega_e = -pll->omega_max;

    const float alpha = 0.03f;
    pll->omega_est = (1.0f - alpha) * pll->omega_est + alpha * omega_e;

    pll->theta_est += omega_e * Ts;
    norm_angle_rad(&pll->theta_est);
    return pll->theta_est;
}

void pll_reset(pll_t *pll) {
    pll->integral = 0.0f;
    pll->omega_est = 0.0f;
    pll->theta_est = 0.0f;
    pll->last_theta_est = 0.0f;
}
