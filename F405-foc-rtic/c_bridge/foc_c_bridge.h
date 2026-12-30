#ifndef FOC_C_BRIDGE_H
#define FOC_C_BRIDGE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Snapshot of shared motor/FOC parameters exposed to Rust RTIC tasks.
 * Kept layout-compatible with ../F405-foc/App_User/storage.h (Sector 11 @ 0x080E0000). */
typedef struct {
    uint8_t  device_id;
    uint8_t  foc_mode;
    uint8_t  motor_mode;
    uint8_t  pole_pairs;
    float    kv;
    float    rs;
    float    ld;
    float    lq;
    float    flux_linkage;
    float    gear_ratio;
    float    max_current;
    float    id_kp;
    float    id_ki;
    float    id_deadband;
    float    iq_kp;
    float    iq_ki;
    float    iq_deadband;
    float    speed_kp;
    float    speed_ki;
    float    speed_out_max;
    float    speed_deadband;
    float    pos_kp;
    float    pos_ki;
    float    pos_kd;
    float    pos_out_max;
    float    pos_deadband;
    float    pos_d_filter_fc;
    float    imp_kp;
    float    imp_kd;
    float    fw_kp;
    float    fw_ki;
    float    fw_out_min;
    uint8_t  fw_enable;
    uint8_t  mtpa_enable;
    uint8_t  enc_dir_reverse;
    uint8_t  enc_calibrated;
    float    current_sense_scale;
    float    ia_offset;
    float    ib_offset;
    float    ic_offset;
    float    vbus_sense_scale;
    float    vbus_sense_offset;
    float    pll_bw_hz;
    float    pll_damping;
    float    traj_v_max;
    float    traj_a_max;
    float    traj_j_max;
    uint32_t pwm_freq;
} foc_c_params_t;

/* Commissioning output applied directly by the 20 kHz Rust FOC task. */
typedef struct {
    uint8_t active;
    uint8_t done_event;
    uint8_t seq;         /* 0=Rs, 1=Ld, 2=Lq, 3=CalibEnc */
    uint8_t flip_dir;    /* 1 if calibration requested reversing MA730 dir */
    float   vd;
    float   vq;
    float   e_rad;
} foc_c_sc_cmd_t;

void     foc_c_init(uint32_t flash_addr);
uint32_t foc_c_storage_size(void);
const uint8_t *foc_c_storage_ptr(void);
void     foc_c_load_from_flash(void);
void     foc_c_default_config(void);
void     foc_c_get_params(foc_c_params_t *out);
void     foc_c_set_params(const foc_c_params_t *in);
const float *foc_c_encoder_lut_ptr(void);
void     foc_c_set_encoder_dir_reverse(uint8_t rev);

/* Self-commissioning C legacy module (Rs / Ld / Lq + bidirectional encoder LUT). */
int      foc_c_sc_start_rs(void);
int      foc_c_sc_start_ld(void);
int      foc_c_sc_start_lq(void);
int      foc_c_sc_start_cal_enc(void);
uint8_t  foc_c_sc_is_active(void);
void     foc_c_sc_abort(void);
void     foc_c_sc_step_20khz(float ts,
                             float id,
                             float iq,
                             float vbus,
                             float mech_deg_cont,
                             float mech_deg_single,
                             foc_c_sc_cmd_t *out);
/* Foreground finalizer (runs 9-tap circular LUT smoothing in Diagnostics task). */
uint8_t  foc_c_sc_poll_finalize(float *rs_out, float *ld_out, float *lq_out);

/* S-curve trajectory generator reused directly from App_User/trajectory.c. */
void     foc_c_traj_config(float v_max, float a_max, float j_max);
int8_t   foc_c_traj_start(float start_pos, float target_pos);
int8_t   foc_c_traj_step_500hz(float ts, float *pos_out, float *vel_rpm_out);

#ifdef __cplusplus
}
#endif

#endif /* FOC_C_BRIDGE_H */
