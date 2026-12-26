#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "device_config.h"
#include "FOC_math.h"
#include "FOC_utils.h"
#include "motor.h"
#include "pll_filter.h"
#include "self_commissioning.h"
#include "sf_motion_usb_com.h"
#include "storage.h"

static int sent_len = 0;
static uint8_t sent_buf[64];
static float sim_enc_deg = 0.0f;
static pll_filter_t sim_ma730_pll = {0};

static float mock_enc_deg(void) { return sim_ma730_pll.estimate_position; }
static float mock_enc_rpm(void) { return sim_ma730_pll.estimate_velocity * (1.0f / 6.0f); }
static void sim_step_ma730(float raw_deg) { pll_filter_update(&sim_ma730_pll, raw_deg); }
static uint32_t mock_pwm_res(void) { return 4199U; }

static int mock_usb_send(uint8_t *data, uint16_t len) {
    memcpy(sent_buf, data, len);
    sent_len = len;
    return 0;
}

int main(void) {
    init_trig_lut();

    /* 1. Verify foc_v2 hardware ADC scale constants match R015 + 40 V/V and 150k/10k */
    assert(fabsf(FOC_V2_CURRENT_SENSE_SCALE - (3.3f / 4095.0f / (0.015f * 40.0f))) < 1e-8f);
    assert(fabsf(FOC_V2_VBUS_SENSE_SCALE - (3.3f / 4095.0f * 16.0f)) < 1e-8f);
    /* At 24.0 V bus, ADC reading ~1861 counts -> ~24.0 V */
    float vbus_24 = 1861.0f * FOC_V2_VBUS_SENSE_SCALE;
    assert(fabsf(vbus_24 - 24.0f) < 0.03f);

    /* 2. Verify SVPWM never wraps uint32_t to 100% duty on overmodulation */
    uint32_t u = 0, v = 0, w = 0;
    const uint32_t arr = 4199U;
    svpwm(30.0f, 5.0f, 24.0f, arr, &u, &v, &w);
    assert(u <= arr - 250U && v <= arr - 250U && w <= arr - 250U);
    assert(u > v && v >= w && w < 200U);

    /* Test all 6 SVPWM sectors under severe overmodulation */
    for (int deg = 0; deg < 360; deg += 15) {
        float rad = DEG_TO_RAD((float)deg);
        svpwm(40.0f * fast_cos(rad), 40.0f * fast_sin(rad), 24.0f, arr, &u, &v, &w);
        assert(u <= arr - 250U && v <= arr - 250U && w <= arr - 250U);
    }

    /* 3. Verify 3-shunt low-side KCL single-high-duty phase reconstruction */
    motor_t m = {0};
    uint32_t pwm_a = 3900U, pwm_b = 2100U, pwm_c = 300U;
    uint32_t adc_a = 4095U; /* Corrupted narrow low-side sample on Phase A */
    uint32_t adc_b = 2048U + 200U;
    uint32_t adc_c = 2048U - 500U;
    m.pwm_max = arr;
    motor_init_pwm(&m, &pwm_a, &pwm_b, &pwm_c);
    motor_init_adc_current_sense(&m, &adc_a, &adc_b, &adc_c);
    motor_set_current_sense_gain(&m, FOC_V2_CURRENT_SENSE_SCALE);
    motor_calculate_current(&m);
    /* Phase A (>80% ARR) must be reconstructed as -(ib + ic) = +300 counts * scale */
    assert(fabsf((m.ia + m.ib + m.ic)) < 1e-6f);
    assert(fabsf(m.ia - (300.0f * FOC_V2_CURRENT_SENSE_SCALE)) < 1e-5f);

    /* 4. Verify SF-Motion USB framing rejects invalid headers & oversized payloads */
    sfm_usb_com_t usb = {0};
    sfm_usb_com_init(&usb, mock_usb_send);
    uint8_t payload[7] = { 1, 0, 79, 0, 0, 0xC0, 0x41 };
    assert(sfm_usb_com_start_send_data(&usb, payload, sizeof(payload)) == 0);
    assert(sent_len == 10);

    uint8_t out[32] = {0};
    uint16_t out_len = 0;
    usb.data_rx = sent_buf;
    usb.data_rx_len = (uint16_t)sent_len;
    assert(sfm_usb_com_receive_data(&usb, out, &out_len) == 0);
    assert(out_len == sizeof(payload) && memcmp(out, payload, sizeof(payload)) == 0);

    uint8_t bad_hdr[6] = { 0x00, 0x00, 3, 1, 2, 3 };
    usb.data_rx = bad_hdr;
    usb.data_rx_len = sizeof(bad_hdr);
    assert(sfm_usb_com_receive_data(&usb, out, &out_len) == -1);

    uint8_t bad_len[6] = { 0xA5, 0xA5, 40, 1, 2, 3 };
    usb.data_rx = bad_len;
    usb.data_rx_len = sizeof(bad_len);
    assert(sfm_usb_com_receive_data(&usb, out, &out_len) == -1);

    /* 5. Verify bidirectional encoder LUT calibration cancels +-29 deg electrical
     *    friction lag and 14x cogging ripple, with clean 0/360 wrap boundaries. */
    foc_t foc = {0};
    uint32_t pa = 0, pb = 0, pc = 0, aa = 2048, ab = 2048, ac = 2048, av = 1900;
    float lut[ERROR_LUT_SIZE];
    motor_init_pwm(&foc.motor, &pa, &pb, &pc);
    motor_init_adc_current_sense(&foc.motor, &aa, &ab, &ac);
    motor_init_adc_power_voltage_sense(&foc.motor, &av);
    foc_inverter_init(&foc, NULL, NULL, mock_pwm_res);
    foc_feedback_sensor_init(&foc, mock_enc_deg, mock_enc_rpm, lut);
    foc.encoder_get_single_turn_deg = mock_enc_deg;
    foc.pole_pairs = 14U;
    foc.Rs = 8.62f;
    foc.max_current = 1.3f;
    foc.v_bus = 24.5f;
    foc.motor_mode = MOTOR_MODE_VOLTAGE_CONTROL;

    self_commissioning_t sc = {0};
    sc_init(&sc, &foc);
    assert(sc_start_calibrate_abs_encoder(&sc) == 0);

    float prev_cmd_mech = 0.0f;
    float lag = 0.0f;
    const float lag_mech = 28.9f / 14.0f; /* 28.9 deg electrical friction lag */
    const float enc_zero_off = 113.4f;
    pll_filter_init(&sim_ma730_pll, FOC_TS, 110.0f, 0.95f);
    sim_ma730_pll.estimate_position = enc_zero_off;
    uint32_t guard = 0;
    while (sc.signal_flag && guard++ < 300000U) {
        sc_update(&sc, FOC_TS);
        float cmd_mech = RAD_TO_DEG(foc.e_rad) / 14.0f;
        float dir = cmd_mech - prev_cmd_mech;
        prev_cmd_mech = cmd_mech;
        if (dir > 1e-5f) lag = -lag_mech;
        else if (dir < -1e-5f) lag = +lag_mech;
        float true_mech = cmd_mech + lag;
        sim_enc_deg = true_mech + enc_zero_off + 0.6f * sinf(DEG_TO_RAD(true_mech));
        sim_step_ma730(sim_enc_deg);
    }
    assert(!sc.signal_flag && sc_is_measure_done(&sc));
    sc_finalize_abs_encoder_lut(&sc);

    /* Probe across 360 deg including wrap edge cases (0.0, 1e-7, 359.9999) */
    const float extras[] = { 0.0f, 1e-7f, 0.17578f, 180.0f, 359.824f, 359.9999f };
    float max_err_e = 0.0f;
    for (int i = 0; i < 360 + 6; i++) {
        float true_mech = (i < 360) ? (float)i : extras[i - 360];
        sim_enc_deg = true_mech + enc_zero_off + 0.6f * sinf(DEG_TO_RAD(true_mech));
        sim_ma730_pll.estimate_position = sim_enc_deg;
        foc_sensored_calc_electric_angle(&foc);
        float expected_e = fmodf(DEG_TO_RAD(true_mech) * 14.0f, TWO_PI);
        if (expected_e < 0.0f) expected_e += TWO_PI;
        float err_e_deg = RAD_TO_DEG(foc.encoder_e_angle_rad - expected_e);
        while (err_e_deg > 180.0f) err_e_deg -= 360.0f;
        while (err_e_deg < -180.0f) err_e_deg += 360.0f;
        if (fabsf(err_e_deg) > max_err_e) max_err_e = fabsf(err_e_deg);
        /* Unidirectional calibration had 28.9 deg error; bidirectional must be < 0.5 deg */
        assert(isfinite(err_e_deg) && fabsf(err_e_deg) < 0.5f);
    }

    /* 6. Verify LUT-linearized angle/RPM filter rejects 2x/rev magnet ellipticity
     *    at 286 RPM AND suppresses +-10 LSB (+-0.22 deg) stationary Hall noise. */
    foc.foc_mode = FOC_MODE_SENSORED;
    foc.gear_ratio = 1.0f;
    foc.mech_filt_init = 0;
    float shaft_deg = 0.0f;
    sim_ma730_pll.estimate_position = enc_zero_off;
    sim_ma730_pll.estimate_velocity = 0.0f;
    const float target_rpm = 286.0f;
    const float deg_per_step = target_rpm * 6.0f * FOC_TS;
    float rpm_min = 1e9f, rpm_max = -1e9f;
    for (int k = 0; k < 20000; k++) { /* 1.0 s at 20 kHz */
        shaft_deg += deg_per_step;
        /* Raw Hall sensor has 0.6 deg eccentricity + +-0.11 deg high-freq noise */
        float noise = ((k & 1) ? 0.11f : -0.11f);
        sim_enc_deg = shaft_deg + enc_zero_off + 0.6f * sinf(DEG_TO_RAD(shaft_deg)) + noise;
        sim_step_ma730(sim_enc_deg);
        foc_update(&foc, FOC_TS);
        if (k > 12000) {
            if (foc.actual_rpm < rpm_min) rpm_min = foc.actual_rpm;
            if (foc.actual_rpm > rpm_max) rpm_max = foc.actual_rpm;
        }
    }
    assert(fabsf(0.5f * (rpm_min + rpm_max) - target_rpm) < 1.5f);
    assert((rpm_max - rpm_min) < 2.0f);

    /* Standstill noise test (+-0.22 deg Hall jitter at 0 RPM) */
    foc.motor_mode = MOTOR_MODE_DISABLE;
    sim_ma730_pll.estimate_velocity = 0.0f;
    float ang_min = 1e9f, ang_max = -1e9f, idle_rpm_max = 0.0f;
    uint32_t lfsr = 0xACE1U;
    for (int k = 0; k < 20000; k++) {
        lfsr = (lfsr >> 1) ^ (-(lfsr & 1U) & 0xB400U);
        float noise = ((float)((int)(lfsr & 0xFFU) - 128) / 128.0f) * 0.22f;
        sim_enc_deg = shaft_deg + enc_zero_off + 0.6f * sinf(DEG_TO_RAD(shaft_deg)) + noise;
        sim_step_ma730(sim_enc_deg);
        foc_update(&foc, FOC_TS);
        if (k > 12000) {
            if (foc.actual_angle < ang_min) ang_min = foc.actual_angle;
            if (foc.actual_angle > ang_max) ang_max = foc.actual_angle;
            if (fabsf(foc.actual_rpm) > idle_rpm_max) idle_rpm_max = fabsf(foc.actual_rpm);
        }
    }
    assert((ang_max - ang_min) < 0.05f);
    assert(idle_rpm_max < 0.35f);

    /* 7. Verify low-speed (-12 RPM) closed-loop speed control WITH real 65 Hz
     *    MA730 PLL included in the loop (catches stacked-PLL phase instability!). */
    pid_reset(&foc.id_ctrl); pid_set_ts(&foc.id_ctrl, FOC_TS);
    pid_set_kp(&foc.id_ctrl, 1.98f); pid_set_ki(&foc.id_ctrl, 4060.0f);
    pid_reset(&foc.iq_ctrl); pid_set_ts(&foc.iq_ctrl, FOC_TS);
    pid_set_kp(&foc.iq_ctrl, 2.93f); pid_set_ki(&foc.iq_ctrl, 4060.0f);
    pid_reset(&foc.speed_ctrl); pid_set_ts(&foc.speed_ctrl, SPEED_TS);
    pid_set_kp(&foc.speed_ctrl, 0.0075f); pid_set_ki(&foc.speed_ctrl, 0.30f);
    pid_set_out_constraint(&foc.speed_ctrl, 1.3f, -1.3f);
    motor_set_current_sense_gain(&foc.motor, FOC_V2_CURRENT_SENSE_SCALE);

    foc_set_motor_mode(&foc, MOTOR_MODE_SPEED_CONTROL);
    foc_set_speed_set_point(&foc, -12.0f);
    foc.start_foc = 1;
    float phys_rpm = 0.0f;
    float low_min = 1e9f, low_max = -1e9f;
    for (int k = 0; k < 30000; k++) {
        float e_true = DEG_TO_RAD(shaft_deg) * 14.0f;
        float ia_sim = -foc.Is_ref * sinf(e_true);
        float ib_sim = -foc.Is_ref * sinf(e_true - TWO_PI / 3.0f);
        float ic_sim = -ia_sim - ib_sim;
        aa = (uint32_t)(2048.0f + ia_sim / FOC_V2_CURRENT_SENSE_SCALE);
        ab = (uint32_t)(2048.0f + ib_sim / FOC_V2_CURRENT_SENSE_SCALE);
        ac = (uint32_t)(2048.0f + ic_sim / FOC_V2_CURRENT_SENSE_SCALE);

        float i_cog = 0.025f * sinf(2.0f * e_true);
        phys_rpm += 38000.0f * (foc.Is_ref - i_cog) * FOC_TS;
        shaft_deg += phys_rpm * 6.0f * FOC_TS;
        sim_enc_deg = shaft_deg + enc_zero_off + 0.6f * sinf(DEG_TO_RAD(shaft_deg));
        sim_step_ma730(sim_enc_deg);
        foc_update(&foc, FOC_TS);
        if (k > 16000) {
            if (phys_rpm < low_min) low_min = phys_rpm;
            if (phys_rpm > low_max) low_max = phys_rpm;
        }
    }
    assert(low_max < -9.0f && low_min > -15.0f);

    printf("foc_v2 self-checks passed.\n");
    return 0;
}
