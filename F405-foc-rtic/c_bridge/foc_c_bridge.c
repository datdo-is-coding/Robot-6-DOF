#include "foc_c_bridge.h"

#include <math.h>
#include <string.h>

#include "FOC_math.h"
#include "FOC_utils.h"
#include "self_commissioning.h"
#include "storage.h"
#include "trajectory.h"

/* Single static C context reused by the Rust RTIC firmware. */
static storage_t            g_storage;
static foc_t                g_foc;
static self_commissioning_t g_sc;

static uint32_t g_flash_addr = 0x080E0000U;
static float    g_mech_cont_deg = 0.0f;
static float    g_mech_single_deg = 0.0f;
static uint8_t  g_flip_dir_pending = 0U;

static float bridge_get_mech_deg(void)       { return g_mech_cont_deg; }
static float bridge_get_single_deg(void)     { return g_mech_single_deg; }
static float bridge_get_rpm(void)            { return 0.0f; }
static uint32_t bridge_get_pwm_res(void)     { return 4199U; }
static void bridge_noop(void)                {}
static void bridge_flip_dir(void)            { g_flip_dir_pending = 1U; }

static int bridge_write_noop(void *data, uint32_t len) {
    (void)data;
    (void)len;
    /* Actual Sector 11 erase/program is performed by Rust Diagnostics task. */
    return 0;
}

static int bridge_read_flash(void *data, uint32_t len) {
    memcpy(data, (const void *)g_flash_addr, len);
    return 0;
}

void foc_c_init(uint32_t flash_addr) {
    g_flash_addr = flash_addr;
    memset(&g_foc, 0, sizeof(g_foc));
    memset(&g_storage, 0, sizeof(g_storage));
    memset(&g_sc, 0, sizeof(g_sc));

    init_trig_lut();
    storage_init(&g_storage, bridge_write_noop, bridge_read_flash);
    storage_read_config(&g_storage);
    storage_copy_to_local(&g_storage, &g_foc);

    /* Ensure boot always starts disabled regardless of persisted mode. */
    g_foc.motor_mode = MOTOR_MODE_DISABLE;

    foc_inverter_init(&g_foc, bridge_noop, bridge_noop, bridge_get_pwm_res);
    foc_feedback_sensor_init(&g_foc,
                             bridge_get_mech_deg,
                             bridge_get_rpm,
                             g_storage.memory.encoder_config.error_comp_deg);
    g_foc.encoder_get_single_turn_deg = bridge_get_single_deg;

    sc_init(&g_sc, &g_foc);
    sc_set_encoder_dir_flip_cb(&g_sc, bridge_flip_dir);

    s_curve_set_v_max(&g_foc.trajectory, 720.0f);
    s_curve_set_a_max(&g_foc.trajectory, 5000.0f);
    s_curve_set_j_max(&g_foc.trajectory, 50000.0f);
}

uint32_t foc_c_storage_size(void) {
    return (uint32_t)sizeof(g_storage.memory);
}

const uint8_t *foc_c_storage_ptr(void) {
    storage_copy_from_local(&g_storage, &g_foc);
    g_storage.memory.valid_SOF = SOF_FLAG;
    g_storage.memory.valid_EOF = EOF_FLAG;
    return (const uint8_t *)&g_storage.memory;
}

void foc_c_load_from_flash(void) {
    storage_read_config(&g_storage);
    storage_copy_to_local(&g_storage, &g_foc);
    g_foc.motor_mode = MOTOR_MODE_DISABLE;
}

void foc_c_default_config(void) {
    storage_default_config(&g_storage);
    storage_copy_to_local(&g_storage, &g_foc);
    g_foc.motor_mode = MOTOR_MODE_DISABLE;
}

static uint8_t bridge_is_lut_cal(void) {
    const float *lut = g_storage.memory.encoder_config.error_comp_deg;
    return (lut[0] >= 0.0f && lut[256] >= 0.0f && lut[512] >= 0.0f &&
            (lut[256] > 0.5f || lut[512] > 0.5f)) ? 1U : 0U;
}

void foc_c_get_params(foc_c_params_t *out) {
    if (out == NULL) return;
    memset(out, 0, sizeof(*out));
    out->device_id           = (uint8_t)(g_storage.memory.general.device_id & 0xFFU);
    out->foc_mode            = (uint8_t)g_foc.foc_mode;
    out->motor_mode          = (uint8_t)g_foc.motor_mode;
    out->pole_pairs          = g_foc.pole_pairs;
    out->kv                  = g_foc.kv;
    out->rs                  = g_foc.Rs;
    out->ld                  = g_foc.Ld;
    out->lq                  = g_foc.Lq;
    out->flux_linkage        = g_foc.flux_linkage;
    out->gear_ratio          = g_foc.gear_ratio;
    out->max_current         = g_foc.max_current;
    out->id_kp               = g_foc.id_ctrl.kp;
    out->id_ki               = g_foc.id_ctrl.ki;
    out->id_deadband         = g_foc.id_ctrl.e_deadband;
    out->iq_kp               = g_foc.iq_ctrl.kp;
    out->iq_ki               = g_foc.iq_ctrl.ki;
    out->iq_deadband         = g_foc.iq_ctrl.e_deadband;
    out->speed_kp            = g_foc.speed_ctrl.kp;
    out->speed_ki            = g_foc.speed_ctrl.ki;
    out->speed_out_max       = g_foc.speed_ctrl.out_max;
    out->speed_deadband      = g_foc.speed_ctrl.e_deadband;
    out->pos_kp              = g_foc.pos_ctrl.kp;
    out->pos_ki              = g_foc.pos_ctrl.ki;
    out->pos_kd              = g_foc.pos_ctrl.kd;
    out->pos_out_max         = g_foc.pos_ctrl.out_max;
    out->pos_deadband        = g_foc.pos_ctrl.e_deadband;
    out->pos_d_filter_fc     = g_foc.pos_ctrl.d_fc_lpf;
    out->imp_kp              = impedance_get_stiffness(&g_foc.impedance_ctrl);
    out->imp_kd              = impedance_get_damping(&g_foc.impedance_ctrl);
    out->fw_kp               = g_foc.fw_ctrl.kp;
    out->fw_ki               = g_foc.fw_ctrl.ki;
    out->fw_out_min          = g_foc.fw_ctrl.out_min;
    out->fw_enable           = g_foc.fw_enable ? 1U : 0U;
    out->mtpa_enable         = g_foc.mtpa_enable ? 1U : 0U;
    out->enc_dir_reverse     = g_storage.memory.encoder_config.is_dir_reverse ? 1U : 0U;
    out->enc_calibrated      = bridge_is_lut_cal();
    out->current_sense_scale = g_foc.motor.current_sense_gain;
    out->ia_offset           = g_foc.motor.ia_offset;
    out->ib_offset           = g_foc.motor.ib_offset;
    out->ic_offset           = g_foc.motor.ic_offset;
    out->vbus_sense_scale    = g_foc.motor.vbus_sense_gain;
    out->vbus_sense_offset   = g_foc.motor.vbus_sense_offset;
    out->pll_bw_hz           = g_storage.memory.encoder_config.pll_filt_bandwidth;
    out->pll_damping         = g_storage.memory.encoder_config.pll_filt_damping_ratio;
    out->traj_v_max          = g_foc.trajectory.v_max;
    out->traj_a_max          = g_foc.trajectory.a_max;
    out->traj_j_max          = g_foc.trajectory.j_max;
    out->pwm_freq            = g_storage.memory.motor_config.pwm_freq;
}

void foc_c_set_params(const foc_c_params_t *in) {
    if (in == NULL) return;
    g_storage.memory.general.device_id = in->device_id;
    g_foc.motor.device_id              = in->device_id;
    g_foc.foc_mode                     = (foc_mode_t)in->foc_mode;
    g_foc.pole_pairs                   = (in->pole_pairs > 0U) ? in->pole_pairs : 1U;
    g_foc.kv                           = in->kv;
    g_foc.Rs                           = in->rs;
    g_foc.Ld                           = in->ld;
    g_foc.Lq                           = in->lq;
    g_foc.flux_linkage                 = in->flux_linkage;
    g_foc.gear_ratio                   = (in->gear_ratio > 0.0f) ? in->gear_ratio : 1.0f;
    g_foc.max_current                  = in->max_current;
    g_foc.id_ctrl.kp                   = in->id_kp;
    g_foc.id_ctrl.ki                   = in->id_ki;
    g_foc.id_ctrl.e_deadband           = in->id_deadband;
    g_foc.iq_ctrl.kp                   = in->iq_kp;
    g_foc.iq_ctrl.ki                   = in->iq_ki;
    g_foc.iq_ctrl.e_deadband           = in->iq_deadband;
    g_foc.speed_ctrl.kp                = in->speed_kp;
    g_foc.speed_ctrl.ki                = in->speed_ki;
    g_foc.speed_ctrl.out_max           = in->speed_out_max;
    g_foc.speed_ctrl.e_deadband        = in->speed_deadband;
    g_foc.pos_ctrl.kp                  = in->pos_kp;
    g_foc.pos_ctrl.ki                  = in->pos_ki;
    g_foc.pos_ctrl.kd                  = in->pos_kd;
    g_foc.pos_ctrl.out_max             = in->pos_out_max;
    g_foc.pos_ctrl.e_deadband          = in->pos_deadband;
    g_foc.pos_ctrl.d_fc_lpf            = in->pos_d_filter_fc;
    impedance_set_stiffness(&g_foc.impedance_ctrl, in->imp_kp);
    impedance_set_damping(&g_foc.impedance_ctrl, in->imp_kd);
    g_foc.fw_ctrl.kp                   = in->fw_kp;
    g_foc.fw_ctrl.ki                   = in->fw_ki;
    g_foc.fw_ctrl.out_min              = in->fw_out_min;
    g_foc.fw_enable                    = in->fw_enable != 0U;
    g_foc.mtpa_enable                  = in->mtpa_enable != 0U;
    g_storage.memory.encoder_config.is_dir_reverse = in->enc_dir_reverse != 0U;
    g_foc.motor.current_sense_gain     = in->current_sense_scale;
    g_foc.motor.ia_offset              = in->ia_offset;
    g_foc.motor.ib_offset              = in->ib_offset;
    g_foc.motor.ic_offset              = in->ic_offset;
    g_foc.motor.vbus_sense_gain        = in->vbus_sense_scale;
    g_foc.motor.vbus_sense_offset      = in->vbus_sense_offset;
    g_storage.memory.encoder_config.pll_filt_bandwidth     = in->pll_bw_hz;
    g_storage.memory.encoder_config.pll_filt_damping_ratio = in->pll_damping;
    g_storage.memory.motor_config.pwm_freq                 = in->pwm_freq;
    s_curve_set_v_max(&g_foc.trajectory, in->traj_v_max);
    s_curve_set_a_max(&g_foc.trajectory, in->traj_a_max);
    s_curve_set_j_max(&g_foc.trajectory, in->traj_j_max);
}

const float *foc_c_encoder_lut_ptr(void) {
    return g_storage.memory.encoder_config.error_comp_deg;
}

void foc_c_set_encoder_dir_reverse(uint8_t rev) {
    g_storage.memory.encoder_config.is_dir_reverse = (rev != 0U);
}

int foc_c_sc_start_rs(void) {
    return sc_start_measure_motor_resistance(&g_sc);
}

int foc_c_sc_start_ld(void) {
    return sc_start_measure_motor_Ld(&g_sc);
}

int foc_c_sc_start_lq(void) {
    return sc_start_measure_motor_Lq(&g_sc);
}

int foc_c_sc_start_cal_enc(void) {
    g_flip_dir_pending = 0U;
    return sc_start_calibrate_abs_encoder(&g_sc);
}

uint8_t foc_c_sc_is_active(void) {
    return g_sc.signal_flag ? 1U : 0U;
}

void foc_c_sc_abort(void) {
    g_sc.signal_flag = 0;
    g_sc.measure_done_flag = 0;
    g_foc.motor_mode = MOTOR_MODE_DISABLE;
}

void foc_c_sc_step_20khz(float ts,
                         float id,
                         float iq,
                         float vbus,
                         float mech_deg_cont,
                         float mech_deg_single,
                         foc_c_sc_cmd_t *out) {
    g_mech_cont_deg = mech_deg_cont;
    g_mech_single_deg = mech_deg_single;
    g_foc.id = id;
    g_foc.iq = iq;
    g_foc.v_bus = vbus;

    if (g_sc.signal_flag) {
        sc_update(&g_sc, ts);
    }

    out->active     = g_sc.signal_flag ? 1U : 0U;
    out->done_event = g_sc.measure_done_flag ? 1U : 0U;
    out->seq        = (uint8_t)g_sc.seq;
    out->flip_dir   = g_flip_dir_pending;
    g_flip_dir_pending = 0U;
    out->vd         = g_foc.vd;
    out->vq         = g_foc.vq;
    out->e_rad      = g_foc.e_rad;
}

uint8_t foc_c_sc_poll_finalize(float *rs_out, float *ld_out, float *lq_out) {
    if (!sc_is_measure_done(&g_sc)) {
        return 0U;
    }
    uint8_t seq = (uint8_t)sc_get_seq(&g_sc);
    switch (g_sc.seq) {
        case SC_SEQUENCE_START_MEASURE_RS:
            g_foc.Rs = sc_get_Rs(&g_sc);
            break;
        case SC_SEQUENCE_START_MEASURE_LD:
            g_foc.Ld = sc_get_Ld(&g_sc);
            break;
        case SC_SEQUENCE_START_MEASURE_LQ:
            g_foc.Lq = sc_get_Lq(&g_sc);
            break;
        case SC_SEQUENCE_START_CALIBRATE_ABS_ENCODER:
            sc_finalize_abs_encoder_lut(&g_sc);
            break;
        default:
            break;
    }
    if (rs_out) *rs_out = g_foc.Rs;
    if (ld_out) *ld_out = g_foc.Ld;
    if (lq_out) *lq_out = g_foc.Lq;
    return (uint8_t)(seq + 1U);
}

void foc_c_traj_config(float v_max, float a_max, float j_max) {
    s_curve_set_v_max(&g_foc.trajectory, v_max);
    s_curve_set_a_max(&g_foc.trajectory, a_max);
    s_curve_set_j_max(&g_foc.trajectory, j_max);
}

int8_t foc_c_traj_start(float start_pos, float target_pos) {
    return s_curve_start(&g_foc.trajectory, start_pos, target_pos);
}

int8_t foc_c_traj_step_500hz(float ts, float *pos_out, float *vel_rpm_out) {
    if (s_curve_update(&g_foc.trajectory, ts) == 0) {
        if (pos_out)     *pos_out     = s_curve_get_pos(&g_foc.trajectory);
        if (vel_rpm_out) *vel_rpm_out = s_curve_get_vel(&g_foc.trajectory) / 6.0f;
        return 0;
    }
    return -1;
}
