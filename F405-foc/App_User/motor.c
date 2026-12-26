#include "motor.h"

#pragma GCC optimize ("O2")

void motor_init_pwm(motor_t *hmotor, volatile uint32_t *pwm_a, volatile uint32_t *pwm_b, volatile uint32_t *pwm_c) {
    hmotor->p_pwm_va = pwm_a;
    hmotor->p_pwm_vb = pwm_b;
    hmotor->p_pwm_vc = pwm_c;
}

void motor_init_adc_current_sense(motor_t *hmotor, uint32_t *adc_a, uint32_t *adc_b, uint32_t *adc_c) {
    hmotor->p_adc_ia = adc_a;
    hmotor->p_adc_ib = adc_b;
    hmotor->p_adc_ic = adc_c;
}

void motor_init_adc_power_voltage_sense(motor_t *hmotor, uint32_t *adc_v) {
    hmotor->p_adc_vbus = adc_v;
}

void motor_init_lpf_current_sense(motor_t *hmotor, float cutoff_freq, float sampling_freq) {
    second_order_lpf_init(&hmotor->ia_lpf, cutoff_freq, sampling_freq);
    second_order_lpf_init(&hmotor->ib_lpf, cutoff_freq, sampling_freq);
    second_order_lpf_init(&hmotor->ic_lpf, cutoff_freq, sampling_freq);
}

void motor_init_lpf_power_voltage_sense(motor_t *hmotor, float cutoff_freq, float sampling_freq) {
    second_order_lpf_init(&hmotor->vbus_lpf, cutoff_freq, sampling_freq);
}

void motor_set_current_sense_gain(motor_t *hmotor, float gain) {
    hmotor->current_sense_gain = gain;
}

void motor_set_power_voltage_sense_gain(motor_t *hmotor, float gain) {
    hmotor->vbus_sense_gain = gain;
}

void motor_set_power_voltage_sense_offset(motor_t *hmotor, float offset) {
    hmotor->vbus_sense_offset = offset;
}

void motor_set_current_sense_offset(motor_t *hmotor, float ia_offset, float ib_offset, float ic_offset) {
    hmotor->ia_offset = ia_offset;
    hmotor->ib_offset = ib_offset;
    hmotor->ic_offset = ic_offset;
}

void motor_set_pwm(motor_t *hmotor, uint32_t pwm_a, uint32_t pwm_b, uint32_t pwm_c) {
    *hmotor->p_pwm_va = pwm_a;
    *hmotor->p_pwm_vb = pwm_b;
    *hmotor->p_pwm_vc = pwm_c;
}

void motor_get_current(motor_t *hmotor, float *ia, float *ib, float *ic) {
    *ia = hmotor->ia;
    *ib = hmotor->ib;
    *ic = hmotor->ic;
}

void motor_get_power_voltage(motor_t *hmotor, float *pv) {
    *pv = hmotor->vbus_actual_filtered;
}

void motor_calculate_current(motor_t *hmotor) {
    float gain = hmotor->current_sense_gain;
    float ia = (float)((int32_t)*hmotor->p_adc_ia - 2048) * gain - hmotor->ia_offset;
    float ib = (float)((int32_t)*hmotor->p_adc_ib - 2048) * gain - hmotor->ib_offset;
    float ic = hmotor->p_adc_ic
               ? ((float)((int32_t)*hmotor->p_adc_ic - 2048) * gain - hmotor->ic_offset)
               : (-ia - ib);

    /* On foc_v2 3-shunt low-side sensing, if strictly one phase has a short low-side
     * window (CCR > 80% ARR while the other two are <= 80% ARR), reconstruct that
     * phase from the two clean low-duty shunts via KCL (ia + ib + ic = 0). */
    if (hmotor->p_adc_ic && hmotor->pwm_max > 0U &&
        hmotor->p_pwm_va && hmotor->p_pwm_vb && hmotor->p_pwm_vc) {
        uint32_t thr = (hmotor->pwm_max * 4U) / 5U;
        uint32_t ca = *hmotor->p_pwm_va;
        uint32_t cb = *hmotor->p_pwm_vb;
        uint32_t cc = *hmotor->p_pwm_vc;

        if (ca > thr && cb <= thr && cc <= thr) {
            ia = -ib - ic;
        } else if (cb > thr && ca <= thr && cc <= thr) {
            ib = -ia - ic;
        } else if (cc > thr && ca <= thr && cb <= thr) {
            ic = -ia - ib;
        }
    }

    hmotor->ia = ia;
    hmotor->ib = ib;
    hmotor->ic = ic;
}

void motor_calculate_power_voltage(motor_t *hmotor) {
    hmotor->vbus_actual = (float)*hmotor->p_adc_vbus * hmotor->vbus_sense_gain - hmotor->vbus_sense_offset;
    hmotor->vbus_actual_filtered = second_order_lpf_update(&hmotor->vbus_lpf, hmotor->vbus_actual);
}
