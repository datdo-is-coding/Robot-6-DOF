#include "self_commissioning.h"
#include <string.h>

#pragma GCC optimize ("O2")

/* Static scratch buffers avoid 4 KB stack overflow in ISR and store reverse sweep */
static float sc_lut_temp[ERROR_LUT_SIZE];
static float sc_lut_rev[ERROR_LUT_SIZE];

void sc_init(self_commissioning_t *sc, foc_t *hfoc) {
    sc->p_foc = hfoc;
    sc->signal_t = 0U;
    sc->signal_flag = 0;
    sc->measure_done_flag = 0;
    sc->flip_encoder_dir = NULL;
}

void sc_set_encoder_dir_flip_cb(self_commissioning_t *sc, void (*flip_cb)(void)) {
    sc->flip_encoder_dir = flip_cb;
}

static int sc_start_signal_dc(self_commissioning_t *sc, float dc) {
    if (sc->signal_flag) return -1;
    sc->signal_offset = dc;
    sc->signal_t = 0U;
    sc->signal_start_t = 0U;
    sc->signal_delay_t = (uint32_t)(0.2f / FOC_TS);
    memset(sc->v_buffer, 0, sizeof(sc->v_buffer));
    memset(sc->i_buffer, 0, sizeof(sc->i_buffer));
    sc->signal_flag = 1;
    return 0;
}

static int sc_start_signal_sinusoidal(self_commissioning_t *sc, float amp, float freq, float offset) {
    if (sc->signal_flag) return -1;
    sc->signal_amplitude = amp;
    sc->signal_omega = TWO_PI * freq;
    sc->signal_offset = offset;
    sc->signal_t = 0U;
    sc->signal_start_t = 0U;
    sc->signal_delay_t = (uint32_t)(0.2f / FOC_TS);
    memset(sc->v_buffer, 0, sizeof(sc->v_buffer));
    memset(sc->i_buffer, 0, sizeof(sc->i_buffer));
    sc->signal_flag = 1;
    return 0;
}

int sc_start_measure_motor_resistance(self_commissioning_t *sc) {
    if (sc_start_signal_dc(sc, 1.0f) != 0) return -1;
    foc_set_motor_mode(sc->p_foc, MOTOR_MODE_VOLTAGE_CONTROL);
    sc->seq = SC_SEQUENCE_START_MEASURE_RS;
    return 0;
}

int sc_start_measure_motor_Ld(self_commissioning_t *sc) {
    if (sc_start_signal_sinusoidal(sc, 1.0f, 1000.0f, 1.0f) != 0) return -1;
    foc_set_motor_mode(sc->p_foc, MOTOR_MODE_VOLTAGE_CONTROL);
    sc->seq = SC_SEQUENCE_START_MEASURE_LD;
    return 0;
}

int sc_start_measure_motor_Lq(self_commissioning_t *sc) {
    if (sc_start_signal_sinusoidal(sc, 1.0f, 1000.0f, 0.0f) != 0) return -1;
    foc_set_motor_mode(sc->p_foc, MOTOR_MODE_VOLTAGE_CONTROL);
    sc->seq = SC_SEQUENCE_START_MEASURE_LQ;
    return 0;
}

int sc_start_calibrate_abs_encoder(self_commissioning_t *sc) {
    if (sc->signal_flag) return -1;
    sc->signal_calibrate_encoder_idx = 0U;
    sc->signal_t = 0U;
    sc->last_signal_t = 0U;
    sc->signal_start_t = 0U;
    sc->signal_delay_t = (uint32_t)(0.3f / FOC_TS);
    sc->dir_checked = 0;
    /* Use -1.0f sentinel so valid 0.0 deg sample is not mistaken for an empty LUT bin */
    for (int i = 0; i < ERROR_LUT_SIZE; i++) {
        sc_lut_rev[i] = -1.0f;
        if (sc->p_foc->p_abs_encoder_error_comp_deg != NULL) {
            sc->p_foc->p_abs_encoder_error_comp_deg[i] = -1.0f;
        }
    }
    foc_set_motor_mode(sc->p_foc, MOTOR_MODE_VOLTAGE_CONTROL);
    sc->seq = SC_SEQUENCE_START_CALIBRATE_ABS_ENCODER;
    sc->signal_flag = 1;
    return 0;
}

static float sc_estimate_resistance(self_commissioning_t *sc) {
    float mean_vd = 0.0f, mean_id = 0.0f;
    for (int i = 0; i < MAX_DATA_ACQ_BUFFER; i++) {
        mean_vd += sc->v_buffer[i];
        mean_id += sc->i_buffer[i];
    }
    mean_vd /= (float)MAX_DATA_ACQ_BUFFER;
    mean_id /= (float)MAX_DATA_ACQ_BUFFER;
    return (fabsf(mean_id) > 1e-4f) ? fabsf(mean_vd / mean_id) : 0.0f;
}

static float sc_estimate_inductance(self_commissioning_t *sc, float Ts) {
    float Vc = 0.0f, Vs = 0.0f, Ic = 0.0f, Is = 0.0f;
    float mean_v = 0.0f, mean_i = 0.0f;

    for (int i = 0; i < MAX_DATA_ACQ_BUFFER; i++) {
        mean_v += sc->v_buffer[i];
        mean_i += sc->i_buffer[i];
    }
    mean_v /= (float)MAX_DATA_ACQ_BUFFER;
    mean_i /= (float)MAX_DATA_ACQ_BUFFER;

    for (int i = 0; i < MAX_DATA_ACQ_BUFFER; i++) {
        float angle = sc->signal_omega * (float)i * Ts;
        float voltage = sc->v_buffer[i] - mean_v;
        float current = sc->i_buffer[i] - mean_i;

        Vc += voltage * fast_cos(angle);
        Vs += voltage * fast_sin(angle);
        Ic += current * fast_cos(angle);
        Is += current * fast_sin(angle);
    }

    float norm = 2.0f / (float)MAX_DATA_ACQ_BUFFER;
    Vc *= norm; Vs *= norm;
    Ic *= norm; Is *= norm;

    float V_mag = sqrtf(Vc * Vc + Vs * Vs);
    float I_mag = sqrtf(Ic * Ic + Is * Is);
    if (I_mag <= 1e-4f || sc->signal_omega <= 0.0f) return 0.0f;

    float phi = atan2f(Vs, Vc) - atan2f(Is, Ic);
    float Z_mag = V_mag / I_mag;
    return fabsf((Z_mag * fast_sin(phi)) / sc->signal_omega);
}

static void sc_measure_Rs_update(self_commissioning_t *sc) {
    float id = 0.0f, iq = 0.0f;
    uint32_t idx = 0U;
    if (sc->signal_t < sc->signal_delay_t) sc->signal_start_t = sc->signal_t;
    else idx = sc->signal_t - sc->signal_start_t;

    foc_get_idiq(sc->p_foc, &id, &iq);

    if (idx >= MAX_DATA_ACQ_BUFFER) {
        sc->i_buffer[idx - 1U] = id;
        sc->Rs = sc_estimate_resistance(sc);
        foc_set_open_loop_voltage(sc->p_foc, 0.0f, 0.0f, 0.0f);
        sc->signal_flag = 0;
        sc->measure_done_flag = 1;
        return;
    }

    float vd = sc->signal_offset;
    sc->v_buffer[idx] = vd;
    if (idx > 0U) sc->i_buffer[idx - 1U] = id;
    foc_set_open_loop_voltage(sc->p_foc, vd, 0.0f, 0.0f);
    sc->signal_t++;
}

static void sc_measure_Ld_update(self_commissioning_t *sc, float Ts) {
    float id = 0.0f, iq = 0.0f;
    uint32_t idx = 0U;
    if (sc->signal_t < sc->signal_delay_t) sc->signal_start_t = sc->signal_t;
    else idx = sc->signal_t - sc->signal_start_t;

    foc_get_idiq(sc->p_foc, &id, &iq);

    if (idx >= MAX_DATA_ACQ_BUFFER) {
        sc->i_buffer[idx - 1U] = id;
        sc->Ld = sc_estimate_inductance(sc, Ts);
        foc_set_open_loop_voltage(sc->p_foc, 0.0f, 0.0f, 0.0f);
        sc->signal_flag = 0;
        sc->measure_done_flag = 1;
        return;
    }

    float rad = sc->signal_omega * (float)sc->signal_t * Ts;
    float vd = sc->signal_offset + sc->signal_amplitude * fast_sin(rad);
    sc->v_buffer[idx] = vd;
    if (idx > 0U) sc->i_buffer[idx - 1U] = id;
    foc_set_open_loop_voltage(sc->p_foc, vd, 0.0f, 0.0f);
    sc->signal_t++;
}

static void sc_measure_Lq_update(self_commissioning_t *sc, float Ts) {
    float id = 0.0f, iq = 0.0f;
    uint32_t idx = 0U;
    if (sc->signal_t < sc->signal_delay_t) sc->signal_start_t = sc->signal_t;
    else idx = sc->signal_t - sc->signal_start_t;

    foc_get_idiq(sc->p_foc, &id, &iq);

    if (idx >= MAX_DATA_ACQ_BUFFER) {
        sc->i_buffer[idx - 1U] = iq;
        sc->Lq = sc_estimate_inductance(sc, Ts);
        foc_set_open_loop_voltage(sc->p_foc, 0.0f, 0.0f, 0.0f);
        sc->signal_flag = 0;
        sc->measure_done_flag = 1;
        return;
    }

    float rad = sc->signal_omega * (float)sc->signal_t * Ts;
    float vq = sc->signal_amplitude * fast_sin(rad);
    sc->v_buffer[idx] = vq;
    if (idx > 0U) sc->i_buffer[idx - 1U] = iq;
    foc_set_open_loop_voltage(sc->p_foc, 1.0f, vq, 0.0f);
    sc->signal_t++;
}

static float circular_mean_deg(float a, float b) {
    a = fmodf(a, 360.0f); if (a < 0.0f) a += 360.0f;
    b = fmodf(b, 360.0f); if (b < 0.0f) b += 360.0f;

    if (fabsf(a - b) > 180.0f) {
        if (a < b) a += 360.0f;
        else       b += 360.0f;
    }
    float mean = 0.5f * (a + b);
    mean = fmodf(mean, 360.0f);
    if (mean < 0.0f) mean += 360.0f;
    return mean;
}

static void fill_lut_holes(float *arr) {
    int changed = 1;
    int max_iter = ERROR_LUT_SIZE;
    while (changed && max_iter-- > 0) {
        changed = 0;
        memcpy(sc_lut_temp, arr, sizeof(sc_lut_temp));

        for (int i = 0; i < ERROR_LUT_SIZE; i++) {
            if (sc_lut_temp[i] < 0.0f) {
                int left  = (i - 1 + ERROR_LUT_SIZE) & (ERROR_LUT_SIZE - 1);
                int right = (i + 1) & (ERROR_LUT_SIZE - 1);
                float vl = sc_lut_temp[left];
                float vr = sc_lut_temp[right];

                if (vl >= 0.0f && vr >= 0.0f) {
                    arr[i] = circular_mean_deg(vl, vr);
                    changed = 1;
                } else if (vl >= 0.0f) {
                    arr[i] = vl;
                    changed = 1;
                } else if (vr >= 0.0f) {
                    arr[i] = vr;
                    changed = 1;
                }
            }
        }
    }
    for (int i = 0; i < ERROR_LUT_SIZE; i++) {
        if (arr[i] < 0.0f) arr[i] = 0.0f;
    }
}

void sc_finalize_abs_encoder_lut(self_commissioning_t *sc) {
    float *lut = (sc->p_foc != NULL) ? sc->p_foc->p_abs_encoder_error_comp_deg : NULL;
    if (lut == NULL) return;

    _Bool has_rev = 0;
    for (int i = 0; i < ERROR_LUT_SIZE; i++) {
        if (sc_lut_rev[i] >= 0.0f) {
            has_rev = 1;
            break;
        }
    }

    fill_lut_holes(lut);
    if (has_rev) {
        fill_lut_holes(sc_lut_rev);
    }

    /* Bidirectional circular vector average + 9-tap triangular smoothing:
     * cancels +delta/-delta friction load-angle lag (~29 deg elec on PM6010)
     * and removes 14-pole-pair cogging stick-slip steps with zero slope bias. */
    for (int i = 0; i < ERROR_LUT_SIZE; i++) {
        float sx = 0.0f, sy = 0.0f;
        for (int k = -4; k <= 4; k++) {
            int j = (i + k + ERROR_LUT_SIZE) & (ERROR_LUT_SIZE - 1);
            float w = (float)(5 - ((k < 0) ? -k : k));
            float rf = DEG_TO_RAD(lut[j]);
            sx += w * fast_cos(rf);
            sy += w * fast_sin(rf);
            if (has_rev) {
                float rr = DEG_TO_RAD(sc_lut_rev[j]);
                sx += w * fast_cos(rr);
                sy += w * fast_sin(rr);
            }
        }
        float deg = RAD_TO_DEG(atan2f(sy, sx));
        if (deg < 0.0f) deg += 360.0f;
        sc_lut_temp[i] = deg;
    }
    memcpy(lut, sc_lut_temp, sizeof(sc_lut_temp));
}

static float sc_calc_cal_vd(const foc_t *f) {
    if (f == NULL || f->Rs <= 0.05f) return 2.0f;
    float i_cal = 0.5f * ((f->max_current > 0.2f) ? f->max_current : 1.3f);
    if (i_cal < 0.35f) i_cal = 0.35f;
    if (i_cal > 0.75f) i_cal = 0.75f;
    float vd = i_cal * f->Rs;
    if (vd < 0.8f) vd = 0.8f;
    if (vd > 4.2f) vd = 4.2f;
    return vd;
}

static float sc_read_single_turn_deg(const foc_t *f) {
    float raw = (f->encoder_get_single_turn_deg != NULL)
                ? f->encoder_get_single_turn_deg()
                : f->encoder_get_mech_degre();
    float deg = fmodf(raw, 360.0f);
    return (deg < 0.0f) ? (deg + 360.0f) : deg;
}

static void sc_calibrate_abs_encoder_update(self_commissioning_t *sc) {
    const float vd_target = sc_calc_cal_vd(sc->p_foc);
    const float pp = (sc->p_foc->pole_pairs > 0U) ? (float)sc->p_foc->pole_pairs : 1.0f;
    const float margin = 1.0f / pp; /* Oversweep +-1 electrical cycle so all 1024 bins see steady-state drag */
    const float span = 1.0f + 2.0f * margin;
    const uint32_t t_align = (uint32_t)(0.35f / FOC_TS); /* 0.00..0.35s: soft ramp at e_rad = 0 */
    const uint32_t t_probe = (uint32_t)(0.65f / FOC_TS); /* 0.35..0.65s: +1 elec cycle dir check */
    const uint32_t t_pre   = (uint32_t)(0.95f / FOC_TS); /* 0.65..0.95s: move to -margin (-2*pi) */
    const uint32_t t_sweep = (uint32_t)(4.20f / FOC_TS); /* 4.20s per overswept pass */
    const uint32_t t_fwd   = t_pre + t_sweep;            /* forward: -margin -> 1 + margin */
    const uint32_t t_hold  = t_fwd + (uint32_t)(0.20f / FOC_TS);
    const uint32_t t_end   = t_hold + t_sweep;           /* reverse: 1 + margin -> -margin */

    uint32_t t = sc->signal_t;
    float vd = vd_target;
    float e_rad = 0.0f;
    const float full_e_rad = TWO_PI * pp;

    if (t < t_align) {
        vd = vd_target * ((float)(t + 1U) / (float)t_align);
        e_rad = 0.0f;
        if (t + 1U == t_align) {
            sc->abs_encoder_deg_initial = sc->p_foc->encoder_get_mech_degre();
        }
    } else if (t < t_probe) {
        float p = (float)(t - t_align) / (float)(t_probe - t_align);
        e_rad = p * TWO_PI;
        if (t + 1U == t_probe && !sc->dir_checked) {
            sc->dir_checked = 1;
            float moved_deg = sc->p_foc->encoder_get_mech_degre() - sc->abs_encoder_deg_initial;
            if (moved_deg < -2.0f && sc->flip_encoder_dir != NULL) {
                sc->flip_encoder_dir();
            }
        }
    } else if (t < t_pre) {
        /* Ramp smoothly from +2*pi back to -2*pi (-margin * full_e_rad) */
        float p = (float)(t - t_probe) / (float)(t_pre - t_probe);
        e_rad = TWO_PI * (1.0f - 2.0f * p);
    } else if (t < t_fwd) {
        float u = (float)(t - t_pre) / (float)t_sweep;
        float progress = -margin + u * span;
        e_rad = progress * full_e_rad;

        if (progress >= 0.0f && progress < 1.0f && sc->p_foc->p_abs_encoder_error_comp_deg != NULL) {
            float mech_degree = sc_read_single_turn_deg(sc->p_foc);
            int idx = (int)((mech_degree / 360.0f) * (float)ERROR_LUT_SIZE) & (ERROR_LUT_SIZE - 1);
            sc->p_foc->p_abs_encoder_error_comp_deg[idx] = progress * 360.0f;
        }
        sc->signal_calibrate_encoder_idx = (uint32_t)(u * 0.5f * (float)ERROR_LUT_SIZE);
    } else if (t < t_hold) {
        e_rad = (1.0f + margin) * full_e_rad;
    } else if (t < t_end) {
        float u = (float)(t_end - t) / (float)t_sweep;
        float progress = -margin + u * span;
        e_rad = progress * full_e_rad;

        if (progress >= 0.0f && progress < 1.0f) {
            float mech_degree = sc_read_single_turn_deg(sc->p_foc);
            int idx = (int)((mech_degree / 360.0f) * (float)ERROR_LUT_SIZE) & (ERROR_LUT_SIZE - 1);
            sc_lut_rev[idx] = progress * 360.0f;
        }
        sc->signal_calibrate_encoder_idx = (uint32_t)((0.5f + 0.5f * (1.0f - u)) * (float)ERROR_LUT_SIZE);
    } else {
        foc_set_open_loop_voltage(sc->p_foc, 0.0f, 0.0f, 0.0f);
        sc->signal_flag = 0;
        sc->measure_done_flag = 1;
        return;
    }

    foc_set_open_loop_voltage(sc->p_foc, vd, 0.0f, e_rad);
    sc->signal_t++;
}

void sc_update(self_commissioning_t *sc, float Ts) {
    if (!sc->signal_flag) return;

    switch (sc->seq) {
        case SC_SEQUENCE_START_MEASURE_RS:
            sc_measure_Rs_update(sc);
            break;
        case SC_SEQUENCE_START_MEASURE_LD:
            sc_measure_Ld_update(sc, Ts);
            break;
        case SC_SEQUENCE_START_MEASURE_LQ:
            sc_measure_Lq_update(sc, Ts);
            break;
        case SC_SEQUENCE_START_CALIBRATE_ABS_ENCODER:
            sc_calibrate_abs_encoder_update(sc);
            break;
        default:
            break;
    }
}

_Bool sc_is_measure_done(self_commissioning_t *sc) {
    if (sc->measure_done_flag) {
        sc->measure_done_flag = 0;
        return 1;
    }
    return 0;
}

sc_sequence_t sc_get_seq(self_commissioning_t *sc) { return sc->seq; }
float sc_get_Rs(self_commissioning_t *sc)          { return sc->Rs; }
float sc_get_Ld(self_commissioning_t *sc)          { return sc->Ld; }
float sc_get_Lq(self_commissioning_t *sc)          { return sc->Lq; }
