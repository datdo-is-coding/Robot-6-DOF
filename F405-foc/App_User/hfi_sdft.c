#include "hfi_sdft.h"
#include <math.h>
#include <string.h>

#pragma GCC optimize ("O2")

void hfi_init(hfi_t *hhfi, float v_h, float f_h, float sampling_freq) {
    hhfi->omega_h = TWO_PI * f_h;
    hhfi->v_h = v_h;
    hhfi->f_h = f_h;
    pll_init(&hhfi->pll, 2000.0f, 6000.0f, 1.0f, 50000.0f);

    int N = (f_h > 0.0f) ? (int)(sampling_freq / f_h) : 10;
    if (N < 2) N = 2;
    if (N > 128) N = 128;
    hhfi->sdft_window_size = N;
    hhfi->sdft_buff_idx = 0;

    float theta = TWO_PI / (float)N;
    hhfi->sdft_rotation_factor.real = fast_cos(theta);
    hhfi->sdft_rotation_factor.imag = fast_sin(theta);

    memset(hhfi->sdft_iq_buffer, 0, sizeof(hhfi->sdft_iq_buffer));
    hhfi->last_Xk_iq.real = 0.0f;
    hhfi->last_Xk_iq.imag = 0.0f;
    hhfi->phase_h = 0.0f;
    hhfi->last_phase_h = 0.0f;
    hhfi->s = 0;
}

void hfi_update_estimate_position(hfi_t *hhfi, float iq, float Ts) {
    int N = hhfi->sdft_window_size;
    if (N <= 0) return;

    int idx = hhfi->sdft_buff_idx;
    float oldest_iq = hhfi->sdft_iq_buffer[idx];
    hhfi->sdft_iq_buffer[idx] = iq;
    hhfi->sdft_buff_idx = (idx + 1 >= N) ? 0 : (idx + 1);

    float delta = iq - oldest_iq;
    complex_t delta_complex = { delta, 0.0f };
    complex_t sum = complex_add(hhfi->last_Xk_iq, delta_complex);

    complex_t Xk_new = complex_multiply(sum, hhfi->sdft_rotation_factor);
    hhfi->last_Xk_iq = Xk_new;

    hhfi->sdft_amplitude = 2.0f * sqrtf(Xk_new.real * Xk_new.real + Xk_new.imag * Xk_new.imag) / (float)N;

    float theta_0 = fast_atan2(Xk_new.imag, Xk_new.real);
    float phase_correction = ((float)(N - 1) / (float)N) * TWO_PI;
    float i_gamma1 = hhfi->sdft_amplitude * fast_cos(theta_0 + phase_correction);
    hhfi->sdft_fundamental = i_gamma1;

    float sign_product = i_gamma1 * fast_cos(hhfi->last_phase_h);
    hhfi->sdft_phase = sign_product;
    int8_t p;
    if (sign_product >= 0.0f) {
        hhfi->s++;
        if (hhfi->s >= 1) { hhfi->s = 1; p = 1; }
        else { hhfi->s = 0; p = -1; }
    } else {
        hhfi->s--;
        if (hhfi->s <= -1) { hhfi->s = -1; p = -1; }
        else { hhfi->s = 0; p = 1; }
    }

    float hfi_error = (p > 0) ? -hhfi->sdft_amplitude : hhfi->sdft_amplitude;
    pll_update(&hhfi->pll, hfi_error, Ts);

    hhfi->last_phase_h = hhfi->phase_h;
    hhfi->phase_h += hhfi->omega_h * Ts;
    if (hhfi->phase_h >= TWO_PI) hhfi->phase_h -= TWO_PI;
}

float hfi_get_v_inj(hfi_t *hhfi)             { return hhfi->v_h * fast_sin(hhfi->phase_h); }
float hfi_get_estimate_position(hfi_t *hhfi) { return hhfi->pll.theta_est; }
float hfi_get_estimate_omega(hfi_t *hhfi)    { return hhfi->pll.omega_est; }
void hfi_force_estimate_position(hfi_t *hhfi, float theta) { hhfi->pll.theta_est = theta; }

void hfi_reset(hfi_t *hhfi) {
    pll_reset(&hhfi->pll);
    hhfi->phase_h = 0.0f;
    hhfi->last_phase_h = 0.0f;
    hhfi->sdft_buff_idx = 0;
    hhfi->s = 0;
    memset(hhfi->sdft_iq_buffer, 0, sizeof(hhfi->sdft_iq_buffer));
    hhfi->last_Xk_iq.real = 0.0f;
    hhfi->last_Xk_iq.imag = 0.0f;
}
