#include "FOC_utils.h"
#include <math.h>
#include <string.h>

#pragma GCC optimize ("O2")

void foc_inverter_init(foc_t *hfoc, void (*enable_motor)(void), void (*disable_motor)(void), uint32_t (*get_pwm_res)(void)) {
    hfoc->enable_motor = enable_motor;
    hfoc->disable_motor = disable_motor;
    hfoc->get_pwm_res = get_pwm_res;
    if (get_pwm_res != NULL) {
        hfoc->motor.pwm_max = get_pwm_res();
    }
}

void foc_feedback_sensor_init(foc_t *hfoc, float (*get_mech_degre)(void), float (*get_rpm)(void), float *p_abs_encoder_error_LUT) {
    hfoc->encoder_get_mech_degre = get_mech_degre;
    hfoc->encoder_get_rpm = get_rpm;
    hfoc->p_abs_encoder_error_comp_deg = p_abs_encoder_error_LUT;
}

void foc_motor_init(foc_t *hfoc, uint8_t pole_pairs, float kv) {
    if (hfoc == NULL || pole_pairs == 0U || kv <= 0.0f) return;
    hfoc->pole_pairs = pole_pairs;
    hfoc->kv = kv;
}

void foc_gear_reducer_init(foc_t *hfoc, float ratio) {
    if (hfoc != NULL) hfoc->gear_ratio = ratio;
}

void foc_set_limit_current(foc_t *hfoc, float i_limit) {
    if (hfoc != NULL) hfoc->max_current = i_limit;
}

void foc_reset(foc_t *hfoc) {
    pid_reset(&hfoc->id_ctrl);
    pid_reset(&hfoc->iq_ctrl);
    pid_reset(&hfoc->speed_ctrl);
    pid_reset(&hfoc->pos_ctrl);
    pid_reset(&hfoc->fw_ctrl);
    hfoc->id_sens_filt = 0.0f;
    hfoc->iq_sens_filt = 0.0f;

    if (hfoc->foc_mode != FOC_MODE_SENSORED) {
        if (hfoc->foc_mode == FOC_MODE_SENSORLESS_SMO_HFI_NEW) {
            hfi_reset(&hfoc->hfi);
        } else if (hfoc->foc_mode == FOC_MODE_SENSORLESS_SMO_HFI) {
            hfi_lpf_reset(&hfoc->hfi_lpf);
        }
        hfoc->pd_time = 20U;
        hfoc->pd_v_pulse = 0.0f;
        hfoc->pd_state = P_DET_START;
    }

    switch (hfoc->motor_mode) {
        case MOTOR_MODE_TORQUE_CONTROL:
            foc_set_current_set_point(hfoc, 0.0f);
            break;
        case MOTOR_MODE_SPEED_CONTROL:
            foc_set_speed_set_point(hfoc, 0.0f);
            break;
        case MOTOR_MODE_POSITION_CONTROL:
            foc_set_position_set_point(hfoc, hfoc->actual_angle);
            break;
        case MOTOR_MODE_VOLTAGE_CONTROL:
            foc_set_open_loop_voltage(hfoc, 0.0f, 0.0f, 0.0f);
            break;
        case MOTOR_MODE_IMPEDANCE_CONTROL:
            foc_set_impedance_set_point(hfoc, hfoc->actual_angle, 0.0f, 0.0f);
            break;
        default:
            break;
    }
}

void foc_speed_control_update(foc_t *hfoc, float Ts) {
    hfoc->speed_control_loop_count++;
    if (hfoc->speed_control_loop_count >= SPEED_CONTROL_CYCLE) {
        hfoc->speed_control_loop_count = 0U;
        float fb_rpm = ((hfoc->foc_mode == FOC_MODE_SENSORED || hfoc->foc_mode == FOC_MODE_HYBRID) &&
                        hfoc->mech_filt_init) ? hfoc->ctrl_rpm : hfoc->actual_rpm;
        float error = hfoc->rpm_ref - fb_rpm;
        hfoc->Is_ref = pi_control(&hfoc->speed_ctrl, error);
    }
    foc_current_control_update(hfoc, Ts);
}

void foc_position_control_update(foc_t *hfoc, float Ts) {
    hfoc->position_control_loop_count++;
    if (hfoc->position_control_loop_count >= POSITION_CONTROL_CYCLE) {
        hfoc->position_control_loop_count = 0U;
        float fb_ang = ((hfoc->foc_mode == FOC_MODE_SENSORED || hfoc->foc_mode == FOC_MODE_HYBRID) &&
                        hfoc->mech_filt_init) ? hfoc->ctrl_angle : hfoc->actual_angle;
        float error = hfoc->pos_ref - fb_ang;
        hfoc->rpm_ref = pid_control(&hfoc->pos_ctrl, error);
    }
    foc_speed_control_update(hfoc, Ts);
}

static void foc_impedance_control_update(foc_t *hfoc, float Ts) {
    hfoc->position_control_loop_count++;
    if (hfoc->position_control_loop_count >= IMPEDANCE_CONTROL_CYCLE) {
        hfoc->position_control_loop_count = 0U;
        _Bool use_fast = ((hfoc->foc_mode == FOC_MODE_SENSORED || hfoc->foc_mode == FOC_MODE_HYBRID) &&
                          hfoc->mech_filt_init);
        float error = hfoc->pos_ref - (use_fast ? hfoc->ctrl_angle : hfoc->actual_angle);
        float error_dot = hfoc->rpm_ref - (use_fast ? hfoc->ctrl_rpm : hfoc->actual_rpm);
        hfoc->Is_ref = impedance_control_update(&hfoc->impedance_ctrl, error, error_dot, hfoc->cff_ref);
    }
    foc_current_control_update(hfoc, Ts);
}

void foc_sensored_calc_electric_angle(foc_t *hfoc) {
    if (hfoc == NULL || hfoc->pole_pairs == 0U ||
        (hfoc->encoder_get_mech_degre == NULL && hfoc->encoder_get_single_turn_deg == NULL) ||
        hfoc->foc_mode == FOC_MODE_SENSORLESS_SMO_HFI ||
        hfoc->foc_mode == FOC_MODE_SENSORLESS_SMO_HFI_NEW) {
        return;
    }

    float raw_deg = (hfoc->encoder_get_single_turn_deg != NULL)
                    ? hfoc->encoder_get_single_turn_deg()
                    : hfoc->encoder_get_mech_degre();
    float angle_deg = fmodf(raw_deg, 360.0f);
    if (angle_deg < 0.0f) angle_deg += 360.0f;

    hfoc->m_angle_rad = DEG_TO_RAD(angle_deg);
    norm_angle_rad(&hfoc->m_angle_rad);

    float comp_deg = angle_deg;
    float lut_slope = 1.0f;
    _Bool lut_ready = 0;
    if (hfoc->p_abs_encoder_error_comp_deg != NULL) {
        const float *lut = hfoc->p_abs_encoder_error_comp_deg;
        lut_ready = (lut[0] >= 0.0f && lut[256] >= 0.0f &&
                     lut[512] >= 0.0f && lut[768] >= 0.0f &&
                     (lut[256] > 0.5f || lut[512] > 0.5f));
        /* Bin idx covers [idx, idx+1), so interpolate around bin centers (idx + 0.5) */
        float lut_idx_f = (angle_deg / 360.0f) * (float)ERROR_LUT_SIZE - 0.5f;
        lut_idx_f = fmodf(lut_idx_f, (float)ERROR_LUT_SIZE);
        if (lut_idx_f < 0.0f) lut_idx_f += (float)ERROR_LUT_SIZE;

        int raw_idx = (int)lut_idx_f;
        float frac = lut_idx_f - (float)raw_idx;
        int idx0 = raw_idx & (ERROR_LUT_SIZE - 1);
        int idx1 = (idx0 + 1) & (ERROR_LUT_SIZE - 1);
        float v0 = lut[idx0];
        float v1 = lut[idx1];

        if (v0 < 0.0f) v0 = 0.0f;
        if (v1 < 0.0f) v1 = v0;

        float delta = v1 - v0;
        if (delta >= 180.0f) delta -= 360.0f;
        else if (delta < -180.0f) delta += 360.0f;

        if (lut_ready) {
            float s = delta * ((float)ERROR_LUT_SIZE / 360.0f);
            if (s < 0.5f) s = 0.5f;
            else if (s > 1.5f) s = 1.5f;
            lut_slope = s;
        }

        comp_deg = fmodf(v0 + delta * frac, 360.0f);
        if (comp_deg < 0.0f) comp_deg += 360.0f;
        hfoc->m_angle_deg_comp = comp_deg;
        hfoc->m_angle_rad_comp = DEG_TO_RAD(comp_deg);
    } else {
        hfoc->m_angle_rad_comp = 0.0f;
    }

    /* Zero-lag chain-rule velocity linearization: multiply single-PLL velocity by
     * exact local LUT Jacobian d(comp_deg)/d(raw_deg) instead of stacking a 2nd PLL. */
    float lin_deg = lut_ready ? comp_deg : angle_deg;
    float gear = (hfoc->gear_ratio > 0.0f) ? hfoc->gear_ratio : 1.0f;
    float raw_pll_rpm = (hfoc->encoder_get_rpm != NULL) ? hfoc->encoder_get_rpm() : 0.0f;
    if (!hfoc->mech_filt_init || (lut_ready != hfoc->mech_was_cal)) {
        hfoc->mech_was_cal = lut_ready;
        hfoc->mech_rev_count = 0;
        hfoc->mech_last_deg = lin_deg;
        hfoc->mech_sub_deg = lin_deg;
        hfoc->mech_pos_f1 = lin_deg;
        hfoc->mech_pos_f2 = lin_deg;
        hfoc->ctrl_rpm = raw_pll_rpm * lut_slope;
        hfoc->ctrl_angle = lin_deg * gear;
        hfoc->rpm_f1 = hfoc->ctrl_rpm;
        hfoc->rpm_f2 = hfoc->ctrl_rpm;
        hfoc->mech_filt_init = 1;
    } else {
        float d_deg = lin_deg - hfoc->mech_last_deg;
        if (d_deg > 180.0f) d_deg -= 360.0f;
        else if (d_deg < -180.0f) d_deg += 360.0f;
        hfoc->mech_last_deg = lin_deg;
        hfoc->mech_sub_deg += d_deg;

        if (hfoc->mech_sub_deg >= 360.0f) {
            hfoc->mech_sub_deg -= 360.0f;
            hfoc->mech_rev_count++;
            hfoc->mech_pos_f1 -= 360.0f;
            hfoc->mech_pos_f2 -= 360.0f;
        } else if (hfoc->mech_sub_deg < 0.0f) {
            hfoc->mech_sub_deg += 360.0f;
            hfoc->mech_rev_count--;
            hfoc->mech_pos_f1 += 360.0f;
            hfoc->mech_pos_f2 += 360.0f;
        }

        float lin_rpm = raw_pll_rpm * lut_slope;
        /* Fast linear ~120 Hz 1-pole LPF for closed-loop control (<4 deg lag @ 8 Hz cogging) */
        hfoc->ctrl_rpm += 0.036f * (lin_rpm - hfoc->ctrl_rpm);
        hfoc->ctrl_angle = ((float)hfoc->mech_rev_count * 360.0f + hfoc->mech_sub_deg) * gear;

        /* Display/telemetry smoothing: gate stationary Hall noise ONLY when not commanded to spin */
        _Bool want_spin = (hfoc->motor_mode == MOTOR_MODE_SPEED_CONTROL && fabsf(hfoc->rpm_ref) >= 0.5f) ||
                          (hfoc->motor_mode == MOTOR_MODE_TORQUE_CONTROL && fabsf(hfoc->Is_ref) >= 0.05f);
        float pos_diff = fabsf(hfoc->mech_sub_deg - hfoc->mech_pos_f2);
        float rp = pos_diff * (1.0f / 0.28f);
        float bp = want_spin ? 1.0f : ((rp >= 1.0f) ? 1.0f : (rp * rp));
        float a_pos = 0.0005f + 0.0140f * bp;
        hfoc->mech_pos_f1 += a_pos * (hfoc->mech_sub_deg - hfoc->mech_pos_f1);
        hfoc->mech_pos_f2 += a_pos * (hfoc->mech_pos_f1 - hfoc->mech_pos_f2);

        float rs = fabsf(hfoc->ctrl_rpm) * (1.0f / 10.0f);
        float bs = want_spin ? 1.0f : ((rs >= 1.0f) ? 1.0f : (rs * rs));
        if (bp > bs) bs = bp;
        float a_rpm = 0.0005f + 0.0092f * bs;
        hfoc->rpm_f1 += a_rpm * (hfoc->ctrl_rpm - hfoc->rpm_f1);
        hfoc->rpm_f2 += a_rpm * (hfoc->rpm_f1 - hfoc->rpm_f2);
    }

    float e_rad = hfoc->m_angle_rad_comp * (float)hfoc->pole_pairs;
    norm_angle_rad(&e_rad);
    hfoc->encoder_e_angle_rad = e_rad;
}

void foc_set_torque_control_bandwidth(foc_t *hfoc, float bandwidth) {
    hfoc->I_ctrl_bandwidth = bandwidth;
}

void open_loop_voltage_control(foc_t *hfoc, float vd_ref, float vq_ref, float angle_rad) {
    uint32_t da, db, dc;
    float sin_theta, cos_theta;
    pre_calc_sin_cos(angle_rad, &sin_theta, &cos_theta);
    inverse_park_transform(vd_ref, vq_ref, sin_theta, cos_theta, &hfoc->v_alpha, &hfoc->v_beta);
    svpwm(hfoc->v_alpha, hfoc->v_beta, hfoc->v_bus, hfoc->get_pwm_res(), &da, &db, &dc);
    motor_set_pwm(&hfoc->motor, da, db, dc);
}

void foc_sensorless_init(foc_t *hfoc, float sampling_freq) {
    float Ls = 0.5f * (hfoc->Ld + hfoc->Lq);
    smo_init(&hfoc->smo, hfoc->Rs, Ls, (float)hfoc->pole_pairs, 1.0f / sampling_freq);

    second_order_lpf_init(&hfoc->id_lpf, HFI_ID_LPF_FC, sampling_freq);
    second_order_lpf_init(&hfoc->iq_lpf, HFI_IQ_LPF_FC, sampling_freq);

    if (hfoc->foc_mode == FOC_MODE_SENSORLESS_SMO_HFI_NEW) {
        hfi_init(&hfoc->hfi, HFI_AMP, HFI_FREQ, sampling_freq);
    } else if (hfoc->foc_mode == FOC_MODE_SENSORLESS_SMO_HFI) {
        hfi_lpf_init(&hfoc->hfi_lpf, hfoc->Ld, HFI_AMP, HFI_FREQ, HFI_I_ALPHA_BETA_LPF_FC, sampling_freq);
    }

    hfoc->pd_time = 20U;
    hfoc->pd_v_pulse = 0.0f;
    hfoc->pd_count = 0U;
    hfoc->pd_state = P_DET_START;
    hfoc->state = (hfoc->foc_mode == FOC_MODE_HYBRID) ? MOTOR_STATE_SENSORED : MOTOR_STATE_HFI;
}

void foc_sensorless_polarity_detection(foc_t *hfoc) {
    if (hfoc->pd_state == P_DET_STOP) return;

    if (hfoc->pd_state > P_DET_START) {
        if (hfoc->pd_i_p < hfoc->id) hfoc->pd_i_p = hfoc->id;
        if (hfoc->pd_i_n > hfoc->id) hfoc->pd_i_n = hfoc->id;
    }

    hfoc->pd_count++;
    if (hfoc->pd_count >= hfoc->pd_time && hfoc->pd_state < P_DET_STOP) {
        hfoc->pd_count = 0U;
        switch (hfoc->pd_state) {
            case P_DET_START:
                hfoc->pd_v_pulse = 0.0f;
                hfoc->pd_time = PD_WAITING_TIME;
                hfoc->pd_state = P_DET_POSITIVE;
                break;
            case P_DET_POSITIVE:
                hfoc->pd_v_pulse = PD_V_PULSE;
                hfoc->pd_time = PD_PULSE_TIME;
                hfoc->pd_state = P_DET_WAITING_POSITIVE;
                break;
            case P_DET_WAITING_POSITIVE:
                hfoc->pd_v_pulse = 0.0f;
                hfoc->pd_time = PD_WAITING_TIME;
                hfoc->pd_state = P_DET_NEGATIVE;
                break;
            case P_DET_NEGATIVE:
                hfoc->pd_v_pulse = -PD_V_PULSE;
                hfoc->pd_time = PD_PULSE_TIME;
                hfoc->pd_state = P_DET_WAITING_NEGATIVE;
                break;
            case P_DET_WAITING_NEGATIVE:
                hfoc->pd_v_pulse = 0.0f;
                hfoc->pd_time = PD_PULSE_TIME;
                if (hfoc->pd_i_p < fabsf(hfoc->pd_i_n)) {
                    hfi_force_estimate_position(&hfoc->hfi, hfoc->e_rad + PI);
                }
                hfoc->pd_i_p = 0.0f;
                hfoc->pd_i_n = 0.0f;
                hfoc->pd_state = P_DET_STOP;
                break;
            default:
                break;
        }
    }
}

static void foc_MTPA(foc_t *hfoc, float Is, float *Id_ref, float *Iq_ref) {
    float L_diff = hfoc->Lq - hfoc->Ld;
    if (!hfoc->mtpa_enable || L_diff <= 1e-9f || hfoc->Ld <= 0.0f || hfoc->Lq <= 0.0f) {
        *Id_ref = 0.0f;
        *Iq_ref = Is;
        return;
    }
    float Is_sq = Is * Is;
    float temp = sqrtf(hfoc->flux_linkage * hfoc->flux_linkage + 8.0f * (L_diff * L_diff) * Is_sq);
    float id = (hfoc->flux_linkage - temp) / (4.0f * L_diff);
    float rem = Is_sq - id * id;
    float iq = (rem > 0.0f) ? sqrtf(rem) : 0.0f;
    if (Is < 0.0f) iq = -iq;
    *Id_ref = id;
    *Iq_ref = iq;
}

static void foc_fw_set_vs_ref(foc_t *hfoc, float vs_ref) {
    hfoc->fw_vs_ref = vs_ref;
}

static float foc_fw_update(foc_t *hfoc) {
    if (!hfoc->fw_enable) return 0.0f;
    float vs = sqrtf(hfoc->vd * hfoc->vd + hfoc->vq * hfoc->vq);
    float mv = pi_control(&hfoc->fw_ctrl, hfoc->fw_vs_ref - vs);
    return (mv > 0.0f) ? 0.0f : mv;
}

static void foc_current_limit(float *id_ref, float *iq_ref, float max_current) {
    if (*id_ref > max_current) *id_ref = max_current;
    else if (*id_ref < -max_current) *id_ref = -max_current;

    float rem = max_current * max_current - (*id_ref) * (*id_ref);
    float max_iq = (rem > 0.0f) ? sqrtf(rem) : 0.0f;
    if (*iq_ref > max_iq) *iq_ref = max_iq;
    else if (*iq_ref < -max_iq) *iq_ref = -max_iq;
}

static void foc_voltage_control_update(foc_t *hfoc) {
    if (hfoc->motor_mode != MOTOR_MODE_VOLTAGE_CONTROL) return;

    uint32_t pwm_res = hfoc->get_pwm_res();
    hfoc->motor.pwm_max = pwm_res;

    uint32_t da, db, dc;
    float sin_theta, cos_theta;
    pre_calc_sin_cos(hfoc->e_rad, &sin_theta, &cos_theta);
    inverse_park_transform(hfoc->vd, hfoc->vq, sin_theta, cos_theta, &hfoc->v_alpha, &hfoc->v_beta);
    svpwm(hfoc->v_alpha, hfoc->v_beta, hfoc->v_bus, pwm_res, &da, &db, &dc);
    motor_set_pwm(&hfoc->motor, da, db, dc);

    motor_calculate_current(&hfoc->motor);
    motor_get_current(&hfoc->motor, &hfoc->ia, &hfoc->ib, &hfoc->ic);
    clarke_park_transform_3input(hfoc->ia, hfoc->ib, hfoc->ic, sin_theta, cos_theta, &hfoc->id, &hfoc->iq);
}

void foc_current_control_update(foc_t *hfoc, float Ts) {
    if (hfoc == NULL || Ts <= 0.0f || hfoc->motor_mode == MOTOR_MODE_AUDIO) {
        if (hfoc != NULL) {
            hfoc->id_ctrl.integral = 0.0f;
            hfoc->id_ctrl.last_error = 0.0f;
            hfoc->iq_ctrl.integral = 0.0f;
            hfoc->iq_ctrl.last_error = 0.0f;
        }
        return;
    }

    const float v_bus = (hfoc->v_bus > 0.5f) ? hfoc->v_bus : 0.5f;
    /* svpwm() in FOC_math.c uses line-to-line normalization where t1+t2 = period
     * at |V_ab| = (sqrt(3)/2) * v_bus; ONE_BY_SQRT3 wasted 33% of bus voltage. */
    const float vs_max = v_bus * SQRT3_BY_TWO;

    uint32_t pwm_res = hfoc->get_pwm_res();
    hfoc->motor.pwm_max = pwm_res;
    const float pwm_to_v = (pwm_res > 0U) ? (v_bus / (float)pwm_res) : 0.0f;

    float id_ref = 0.0f, iq_ref = 0.0f;
    foc_MTPA(hfoc, hfoc->Is_ref, &id_ref, &iq_ref);
    foc_fw_set_vs_ref(hfoc, 0.90f * vs_max);
    id_ref += foc_fw_update(hfoc);
    foc_current_limit(&id_ref, &iq_ref, hfoc->max_current);

    float ia, ib, ic;
    motor_calculate_current(&hfoc->motor);
    motor_get_current(&hfoc->motor, &ia, &ib, &ic);

    float sin_theta, cos_theta;
    pre_calc_sin_cos(hfoc->e_rad, &sin_theta, &cos_theta);

    float i_alpha, i_beta, id, iq;
    clarke_transform_3input(ia, ib, ic, &i_alpha, &i_beta);
    park_transform(i_alpha, i_beta, sin_theta, cos_theta, &id, &iq);

    hfoc->id_filtered = second_order_lpf_update(&hfoc->id_lpf, id);
    hfoc->iq_filtered = second_order_lpf_update(&hfoc->iq_lpf, iq);
    /* ~1.5 kHz 1st-order LPF (<6 deg lag @ 150 Hz BW) attenuates 20 kHz CSA/ADC switching noise */
    hfoc->id_sens_filt += 0.32f * (id - hfoc->id_sens_filt);
    hfoc->iq_sens_filt += 0.32f * (iq - hfoc->iq_sens_filt);

    float id_error = 0.0f, iq_error = 0.0f;
    float vd_ref = 0.0f, vq_ref = 0.0f;

    if (hfoc->foc_mode == FOC_MODE_SENSORLESS_SMO_HFI ||
        hfoc->foc_mode == FOC_MODE_SENSORLESS_SMO_HFI_NEW) {
        foc_sensorless_polarity_detection(hfoc);
        if (hfoc->foc_mode == FOC_MODE_SENSORLESS_SMO_HFI_NEW) {
            hfi_update_estimate_position(&hfoc->hfi, iq, Ts);
        } else {
            hfi_lpf_update_estimate_position(&hfoc->hfi_lpf, i_alpha, i_beta, Ts);
        }

        _Bool smo_ret = (_Bool)smo_update_arctan(&hfoc->smo, hfoc->v_alpha, hfoc->v_beta, i_alpha, i_beta);

        switch (hfoc->state) {
            case MOTOR_STATE_HFI: {
                id_error = id_ref - hfoc->id_filtered;
                iq_error = iq_ref - hfoc->iq_filtered;

                float v_inj;
                if (hfoc->foc_mode == FOC_MODE_SENSORLESS_SMO_HFI_NEW) {
                    v_inj = hfi_get_v_inj(&hfoc->hfi);
                    hfoc->e_rad = hfi_get_estimate_position(&hfoc->hfi);
                    hfoc->e_omega = hfi_get_estimate_omega(&hfoc->hfi);
                } else {
                    v_inj = hfi_lpf_get_v_inj(&hfoc->hfi_lpf);
                    hfoc->e_rad = hfi_lpf_get_estimate_position(&hfoc->hfi_lpf);
                    hfoc->e_omega = hfi_lpf_get_estimate_omega(&hfoc->hfi_lpf);
                }

                if (hfoc->pd_state > P_DET_START && hfoc->pd_state < P_DET_STOP) {
                    vd_ref = hfoc->pd_v_pulse;
                } else {
                    vd_ref = v_inj;
                    hfoc->actual_rpm = (hfoc->e_omega * 60.0f / TWO_PI) / (float)hfoc->pole_pairs;
                    if (fabsf(hfoc->actual_rpm) > HFI_TO_SMO_THRESHOLD) {
                        hfoc->state = MOTOR_STATE_SMO;
                    }
                }
                break;
            }
            case MOTOR_STATE_SMO: {
                id_error = id_ref - id;
                iq_error = iq_ref - iq;
                if (!smo_ret) {
                    hfoc->state = MOTOR_STATE_HFI;
                    break;
                }
                hfoc->e_rad = smo_get_rotor_angle(&hfoc->smo);
                hfoc->e_omega = smo_get_omega(&hfoc->smo);
                hfoc->actual_rpm = (hfoc->e_omega * 60.0f / TWO_PI) / (float)hfoc->pole_pairs;
                if (hfoc->foc_mode == FOC_MODE_SENSORLESS_SMO_HFI_NEW) {
                    hfi_force_estimate_position(&hfoc->hfi, hfoc->e_rad);
                } else {
                    hfi_lpf_force_estimate_position(&hfoc->hfi_lpf, hfoc->e_rad);
                }
                break;
            }
            default:
                break;
        }
    } else if (hfoc->foc_mode == FOC_MODE_HYBRID) {
        id_error = id_ref - hfoc->id_sens_filt;
        iq_error = iq_ref - hfoc->iq_sens_filt;
        _Bool smo_ret = (_Bool)smo_update_arctan(&hfoc->smo, hfoc->v_alpha, hfoc->v_beta, i_alpha, i_beta);
        switch (hfoc->state) {
            case MOTOR_STATE_SENSORED:
                hfoc->e_rad = hfoc->encoder_e_angle_rad;
                hfoc->actual_rpm = hfoc->mech_filt_init ? hfoc->rpm_f2 : hfoc->encoder_get_rpm();
                if (smo_ret && fabsf(hfoc->actual_rpm) > 500.0f) {
                    hfoc->state = MOTOR_STATE_SMO;
                }
                break;
            case MOTOR_STATE_SMO:
                if (!smo_ret) {
                    hfoc->state = MOTOR_STATE_SENSORED;
                    break;
                }
                hfoc->e_rad = smo_get_rotor_angle(&hfoc->smo);
                hfoc->e_omega = smo_get_omega(&hfoc->smo);
                hfoc->actual_rpm = (hfoc->e_omega * 60.0f / TWO_PI) / (float)hfoc->pole_pairs;
                break;
            default:
                break;
        }
    } else {
        id_error = id_ref - hfoc->id_sens_filt;
        iq_error = iq_ref - hfoc->iq_sens_filt;
        hfoc->e_rad = hfoc->encoder_e_angle_rad;
        hfoc->actual_rpm = hfoc->mech_filt_init ? hfoc->rpm_f2 : hfoc->encoder_get_rpm();
    }

    pid_set_out_constraint(&hfoc->id_ctrl, vs_max, -vs_max);
    vd_ref += pi_control(&hfoc->id_ctrl, id_error);
    if (vd_ref > vs_max) vd_ref = vs_max;
    else if (vd_ref < -vs_max) vd_ref = -vs_max;

    float vq_rem = vs_max * vs_max - vd_ref * vd_ref;
    float vq_max = (vq_rem > 0.0f) ? sqrtf(vq_rem) : 0.0f;
    pid_set_out_constraint(&hfoc->iq_ctrl, vq_max, -vq_max);
    vq_ref = pi_control(&hfoc->iq_ctrl, iq_error);

    uint32_t da, db, dc;
    inverse_park_transform(vd_ref, vq_ref, sin_theta, cos_theta, &hfoc->v_alpha, &hfoc->v_beta);
    svpwm(hfoc->v_alpha, hfoc->v_beta, v_bus, pwm_res, &da, &db, &dc);

    /* Smooth per-phase deadtime compensation (~143 ns / 24 TIM1 ticks, 15 mA knee)
     * prevents zero-crossing current clamping ("six-step" detents) at <20 RPM. */
    uint32_t max_cmp = (pwm_res > 512U) ? (pwm_res - 250U) : pwm_res;
    int32_t ca = (int32_t)da + (int32_t)(24.0f * ia / (fabsf(ia) + 0.015f));
    int32_t cb = (int32_t)db + (int32_t)(24.0f * ib / (fabsf(ib) + 0.015f));
    int32_t cc = (int32_t)dc + (int32_t)(24.0f * ic / (fabsf(ic) + 0.015f));
    da = (ca < 0) ? 0U : ((uint32_t)ca > max_cmp ? max_cmp : (uint32_t)ca);
    db = (cb < 0) ? 0U : ((uint32_t)cb > max_cmp ? max_cmp : (uint32_t)cb);
    dc = (cc < 0) ? 0U : ((uint32_t)cc > max_cmp ? max_cmp : (uint32_t)cc);
    motor_set_pwm(&hfoc->motor, da, db, dc);

    hfoc->ia = ia;
    hfoc->ib = ib;
    hfoc->ic = ic;
    hfoc->i_alpha = i_alpha;
    hfoc->i_beta = i_beta;
    hfoc->id = id;
    hfoc->iq = iq;
    hfoc->id_ref = id_ref;
    hfoc->iq_ref = iq_ref;

    hfoc->va = (float)da * pwm_to_v;
    hfoc->vb = (float)db * pwm_to_v;
    hfoc->vc = (float)dc * pwm_to_v;
    hfoc->vd = vd_ref;
    hfoc->vq = vq_ref;
}

static void foc_get_mech_degree(foc_t *hfoc) {
    if (hfoc->foc_mode == FOC_MODE_SENSORED || hfoc->foc_mode == FOC_MODE_HYBRID) {
        if (hfoc->mech_filt_init) {
            float gear = (hfoc->gear_ratio > 0.0f) ? hfoc->gear_ratio : 1.0f;
            hfoc->actual_angle = ((float)hfoc->mech_rev_count * 360.0f + hfoc->mech_pos_f2) * gear;
            hfoc->actual_rpm = hfoc->rpm_f2;
        } else if (hfoc->encoder_get_mech_degre != NULL) {
            hfoc->actual_angle = hfoc->encoder_get_mech_degre();
        }
    } else {
        float rad_diff = hfoc->e_rad - hfoc->last_e_rad;
        hfoc->last_e_rad = hfoc->e_rad;

        if (rad_diff < -PI) hfoc->m_angle_overflow_count++;
        else if (rad_diff > PI) hfoc->m_angle_overflow_count--;

        float total_e_angle = hfoc->e_rad + (float)hfoc->m_angle_overflow_count * TWO_PI;
        hfoc->actual_angle = RAD_TO_DEG(total_e_angle) / (float)hfoc->pole_pairs * hfoc->gear_ratio;
    }
}

static void foc_trajectory_update(foc_t *hfoc, float Ts) {
    hfoc->trj_tick++;
    if (hfoc->trj_tick >= TRAJECTORY_CYCLE) {
        hfoc->trj_tick = 0U;
        if (s_curve_update(&hfoc->trajectory, Ts * (float)TRAJECTORY_CYCLE) == 0) {
            hfoc->pos_ref = s_curve_get_pos(&hfoc->trajectory);
            hfoc->rpm_ref = s_curve_get_vel(&hfoc->trajectory) / 6.0f;
        }
    }
}

int8_t foc_move_s_curve(foc_t *hfoc, float target_pos) {
    return s_curve_start(&hfoc->trajectory, foc_get_position_set_point(hfoc), target_pos);
}

void foc_update(foc_t *hfoc, float Ts) {
    foc_sensored_calc_electric_angle(hfoc);
    foc_get_mech_degree(hfoc);
    foc_trajectory_update(hfoc, Ts);

    if (!hfoc->start_foc) {
        hfoc->init_tick++;
        if (hfoc->init_tick > 100U) {
            hfoc->start_foc = 1;
            foc_reset(hfoc);
        }
        return;
    }

    switch (hfoc->motor_mode) {
        case MOTOR_MODE_TORQUE_CONTROL:
            foc_current_control_update(hfoc, Ts);
            break;
        case MOTOR_MODE_VOLTAGE_CONTROL:
            foc_voltage_control_update(hfoc);
            break;
        case MOTOR_MODE_SPEED_CONTROL:
            foc_speed_control_update(hfoc, Ts);
            break;
        case MOTOR_MODE_POSITION_CONTROL:
            foc_position_control_update(hfoc, Ts);
            break;
        case MOTOR_MODE_IMPEDANCE_CONTROL:
            foc_impedance_control_update(hfoc, Ts);
            break;
        default:
            break;
    }
}

void foc_set_mode(foc_t *hfoc, foc_mode_t mode) {
    if (mode == hfoc->foc_mode) return;
    hfoc->foc_mode = mode;
    foc_sensorless_init(hfoc, (float)BLDC_PWM_FREQ);
}

foc_mode_t foc_get_mode(foc_t *hfoc) { return hfoc->foc_mode; }

void foc_set_motor_mode(foc_t *hfoc, motor_mode_t mode) {
    if (hfoc->motor_mode == mode) return;
    if (mode == MOTOR_MODE_DISABLE) {
        foc_disable(hfoc);
        return;
    }
    if (hfoc->motor_mode == MOTOR_MODE_DISABLE && hfoc->enable_motor != NULL) {
        hfoc->enable_motor();
    }
    hfoc->motor_mode = mode;
    foc_reset(hfoc);
}

motor_mode_t foc_get_motor_mode(foc_t *hfoc) { return hfoc->motor_mode; }

void foc_set_motor_pole_pairs(foc_t *hfoc, uint8_t pole_pairs) {
    if (pole_pairs > 0U) {
        hfoc->pole_pairs = pole_pairs;
        hfoc->smo.pole_pairs = (float)pole_pairs;
    }
}
uint8_t foc_get_motor_pole_pairs(foc_t *hfoc) { return hfoc->pole_pairs; }

void foc_set_motor_kv(foc_t *hfoc, float kv) { hfoc->kv = kv; }
float foc_get_motor_kv(foc_t *hfoc) { return hfoc->kv; }

void foc_set_motor_Rs(foc_t *hfoc, float Rs) {
    hfoc->Rs = Rs;
    smo_update_R_L(&hfoc->smo, hfoc->Rs, 0.5f * (hfoc->Ld + hfoc->Lq));
}
float foc_get_motor_Rs(foc_t *hfoc) { return hfoc->Rs; }

void foc_set_motor_Ld(foc_t *hfoc, float Ld) {
    hfoc->Ld = Ld;
    smo_update_R_L(&hfoc->smo, hfoc->Rs, 0.5f * (hfoc->Ld + hfoc->Lq));
}
float foc_get_motor_Ld(foc_t *hfoc) { return hfoc->Ld; }

void foc_set_motor_Lq(foc_t *hfoc, float Lq) {
    hfoc->Lq = Lq;
    smo_update_R_L(&hfoc->smo, hfoc->Rs, 0.5f * (hfoc->Ld + hfoc->Lq));
}
float foc_get_motor_Lq(foc_t *hfoc) { return hfoc->Lq; }

void foc_set_motor_flux_linkage(foc_t *hfoc, float flux_linkage) { hfoc->flux_linkage = flux_linkage; }
float foc_get_motor_flux_linkage(foc_t *hfoc) { return hfoc->flux_linkage; }

void foc_disable(foc_t *hfoc) {
    hfoc->motor_mode = MOTOR_MODE_DISABLE;
    foc_reset(hfoc);
    motor_set_pwm(&hfoc->motor, 0U, 0U, 0U);
    if (hfoc->disable_motor != NULL) {
        hfoc->disable_motor();
    }
}

void foc_enable(foc_t *hfoc) {
    if (hfoc->enable_motor != NULL) {
        hfoc->enable_motor();
    }
}

void foc_set_fw_enable(foc_t *hfoc, _Bool enable) {
    hfoc->fw_enable = enable;
    if (!enable) pid_reset(&hfoc->fw_ctrl);
}
_Bool foc_get_fw_enable(foc_t *hfoc) { return hfoc->fw_enable; }

void foc_set_mtpa_enable(foc_t *hfoc, _Bool enable) { hfoc->mtpa_enable = enable; }
_Bool foc_get_mtpa_enable(foc_t *hfoc) { return hfoc->mtpa_enable; }

void foc_set_open_loop_voltage(foc_t *hfoc, float vd, float vq, float e_rad) {
    if (hfoc->motor_mode != MOTOR_MODE_VOLTAGE_CONTROL) return;
    hfoc->vd = vd;
    hfoc->vq = vq;
    hfoc->e_rad = e_rad;
}

void foc_set_current_set_point(foc_t *hfoc, float Is) {
    if (hfoc->motor_mode != MOTOR_MODE_TORQUE_CONTROL) return;
    hfoc->Is_ref = Is;
}

void foc_set_speed_set_point(foc_t *hfoc, float rpm) {
    if (hfoc->motor_mode != MOTOR_MODE_SPEED_CONTROL) return;
    hfoc->rpm_ref = rpm;
}

void foc_set_position_set_point(foc_t *hfoc, float pos_deg) {
    if (hfoc->motor_mode != MOTOR_MODE_POSITION_CONTROL) return;
    hfoc->pos_ref = pos_deg;
}

void foc_set_impedance_set_point(foc_t *hfoc, float pos_deg, float rpm, float cff) {
    if (hfoc->motor_mode != MOTOR_MODE_IMPEDANCE_CONTROL) return;
    hfoc->pos_ref = pos_deg;
    hfoc->rpm_ref = rpm;
    hfoc->cff_ref = cff;
}

void foc_get_idiq(foc_t *hfoc, float *id, float *iq) {
    *id = hfoc->id;
    *iq = hfoc->iq;
}

float foc_get_current_set_point(foc_t *hfoc)  { return hfoc->Is_ref; }
float foc_get_speed_set_point(foc_t *hfoc)    { return hfoc->rpm_ref; }
float foc_get_position_set_point(foc_t *hfoc) { return hfoc->pos_ref; }
float foc_get_actual_e_rad(foc_t *hfoc)       { return hfoc->encoder_e_angle_rad; }
