#include "sliding_mode_observer.h"
#include "FOC_math.h"
#include <math.h>

#pragma GCC optimize ("O2")

static float smo_sign(float x, float deadband) {
    if (x >= deadband) return 1.0f;
    if (x <= -deadband) return -1.0f;
    return x / deadband;
}

void smo_update_R_L(smo_t *hsmo, float Rs, float Ls) {
    if (Rs <= 1e-6f || Ls <= 1e-9f || hsmo->Ts <= 0.0f) {
        hsmo->A = 0.0f;
        hsmo->b = 0.0f;
        hsmo->b_inv = 0.0f;
        return;
    }
    hsmo->A = expf(-(Rs / Ls) * hsmo->Ts);
    hsmo->b = (1.0f - hsmo->A) / Rs;
    hsmo->b_inv = (fabsf(hsmo->b) > 1e-9f) ? (1.0f / hsmo->b) : 0.0f;
}

void smo_init(smo_t *hsmo, float Rs, float Ls, float pole_pairs, float Ts) {
    hsmo->pole_pairs = pole_pairs;
    hsmo->Ts = Ts;
    smo_update_R_L(hsmo, Rs, Ls);

    hsmo->k_gain = 5.0f;
    hsmo->g = 0.1f;
    hsmo->omega_alpha_filter = 0.05f;
    hsmo->min_operating_emf = 0.25f;
    smo_reset(hsmo);
}

void smo_reset(smo_t *hsmo) {
    hsmo->theta_est = 0.0f;
    hsmo->omega_est = 0.0f;
    hsmo->e_theta = 0.0f;
    hsmo->last_e_theta = 0.0f;
    hsmo->rpm_est = 0.0f;
    hsmo->i_alpha_est = 0.0f;
    hsmo->i_beta_est = 0.0f;
    hsmo->e_alpha_est = 0.0f;
    hsmo->e_beta_est = 0.0f;
    hsmo->last_i_alpha_error = 0.0f;
    hsmo->last_i_beta_error = 0.0f;
}

void smo_set_min_emf(smo_t *hsmo, float min_emf) {
    hsmo->min_operating_emf = min_emf;
}

int smo_update_arctan(smo_t *hsmo, float v_alpha, float v_beta,
                      float i_alpha_meas, float i_beta_meas) {
    if (hsmo->b <= 0.0f) return 0;

    float i_alpha_error = hsmo->i_alpha_est - i_alpha_meas;
    float i_beta_error  = hsmo->i_beta_est  - i_beta_meas;

    float z_alpha = hsmo->k_gain * smo_sign(i_alpha_error, 0.1f);
    float z_beta  = hsmo->k_gain * smo_sign(i_beta_error, 0.1f);

    hsmo->i_alpha_est = hsmo->A * hsmo->i_alpha_est + hsmo->b * (v_alpha - hsmo->e_alpha_est) - z_alpha;
    hsmo->i_beta_est  = hsmo->A * hsmo->i_beta_est  + hsmo->b * (v_beta  - hsmo->e_beta_est)  - z_beta;

    float last_z_alpha = hsmo->k_gain * smo_sign(hsmo->last_i_alpha_error, 0.1f);
    float last_z_beta  = hsmo->k_gain * smo_sign(hsmo->last_i_beta_error, 0.1f);

    hsmo->e_alpha_est += hsmo->b_inv * hsmo->g * (i_alpha_error - hsmo->A * hsmo->last_i_alpha_error + last_z_alpha);
    hsmo->e_beta_est  += hsmo->b_inv * hsmo->g * (i_beta_error  - hsmo->A * hsmo->last_i_beta_error  + last_z_beta);

    hsmo->last_i_alpha_error = i_alpha_error;
    hsmo->last_i_beta_error  = i_beta_error;

    hsmo->emf_magnitude = sqrtf(hsmo->e_alpha_est * hsmo->e_alpha_est +
                                hsmo->e_beta_est  * hsmo->e_beta_est);

    if (hsmo->emf_magnitude > hsmo->min_operating_emf) {
        hsmo->e_theta = fast_atan2(hsmo->e_beta_est, hsmo->e_alpha_est);
        hsmo->theta_est = (hsmo->omega_est > 0.0f)
                          ? (hsmo->e_theta - 0.5f * PI)
                          : (hsmo->e_theta + 0.5f * PI);
        norm_angle_rad(&hsmo->theta_est);

        float delta_theta = hsmo->e_theta - hsmo->last_e_theta;
        if (delta_theta > PI) delta_theta -= TWO_PI;
        if (delta_theta < -PI) delta_theta += TWO_PI;

        float omega_instant = delta_theta / hsmo->Ts;
        hsmo->omega_est = hsmo->omega_est * (1.0f - hsmo->omega_alpha_filter) +
                          omega_instant * hsmo->omega_alpha_filter;
        hsmo->last_e_theta = hsmo->e_theta;
        return 1;
    } else {
        hsmo->omega_est = 0.0f;
        hsmo->rpm_est = 0.0f;
    }
    return 0;
}

float smo_get_rotor_angle(smo_t *hsmo) { return hsmo->theta_est; }
float smo_get_rotor_speed(smo_t *hsmo) { return hsmo->rpm_est; }
float smo_get_omega(smo_t *hsmo)       { return hsmo->omega_est; }
