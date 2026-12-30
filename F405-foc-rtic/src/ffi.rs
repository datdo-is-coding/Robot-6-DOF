//! Audited C FFI bridge wrapping legacy App_User modules compiled by build.rs.

#[repr(C)]
#[derive(Copy, Clone, Debug, Default)]
pub struct FocCParams {
    pub device_id: u8,
    pub foc_mode: u8,
    pub motor_mode: u8,
    pub pole_pairs: u8,
    pub kv: f32,
    pub rs: f32,
    pub ld: f32,
    pub lq: f32,
    pub flux_linkage: f32,
    pub gear_ratio: f32,
    pub max_current: f32,
    pub id_kp: f32,
    pub id_ki: f32,
    pub id_deadband: f32,
    pub iq_kp: f32,
    pub iq_ki: f32,
    pub iq_deadband: f32,
    pub speed_kp: f32,
    pub speed_ki: f32,
    pub speed_out_max: f32,
    pub speed_deadband: f32,
    pub pos_kp: f32,
    pub pos_ki: f32,
    pub pos_kd: f32,
    pub pos_out_max: f32,
    pub pos_deadband: f32,
    pub pos_d_filter_fc: f32,
    pub imp_kp: f32,
    pub imp_kd: f32,
    pub fw_kp: f32,
    pub fw_ki: f32,
    pub fw_out_min: f32,
    pub fw_enable: u8,
    pub mtpa_enable: u8,
    pub enc_dir_reverse: u8,
    pub enc_calibrated: u8,
    pub current_sense_scale: f32,
    pub ia_offset: f32,
    pub ib_offset: f32,
    pub ic_offset: f32,
    pub vbus_sense_scale: f32,
    pub vbus_sense_offset: f32,
    pub pll_bw_hz: f32,
    pub pll_damping: f32,
    pub traj_v_max: f32,
    pub traj_a_max: f32,
    pub traj_j_max: f32,
    pub pwm_freq: u32,
}

#[repr(C)]
#[derive(Copy, Clone, Debug, Default)]
pub struct FocCScCmd {
    pub active: u8,
    pub done_event: u8,
    pub seq: u8,
    pub flip_dir: u8,
    pub vd: f32,
    pub vq: f32,
    pub e_rad: f32,
}

unsafe extern "C" {
    pub fn foc_c_init(flash_addr: u32);
    pub fn foc_c_storage_size() -> u32;
    pub fn foc_c_storage_ptr() -> *const u8;
    pub fn foc_c_default_config();
    pub fn foc_c_get_params(out: *mut FocCParams);
    pub fn foc_c_set_params(inp: *const FocCParams);
    pub fn foc_c_encoder_lut_ptr() -> *const f32;

    pub fn foc_c_sc_start_rs() -> i32;
    pub fn foc_c_sc_start_ld() -> i32;
    pub fn foc_c_sc_start_lq() -> i32;
    pub fn foc_c_sc_start_cal_enc() -> i32;
    pub fn foc_c_sc_abort();
    pub fn foc_c_sc_step_20khz(
        ts: f32,
        id: f32,
        iq: f32,
        vbus: f32,
        mech_deg_cont: f32,
        mech_deg_single: f32,
        out: *mut FocCScCmd,
    );
    pub fn foc_c_sc_poll_finalize(rs_out: *mut f32, ld_out: *mut f32, lq_out: *mut f32) -> u8;

    pub fn foc_c_traj_config(v_max: f32, a_max: f32, j_max: f32);
    pub fn foc_c_traj_start(start_pos: f32, target_pos: f32) -> i8;
    pub fn foc_c_traj_step_500hz(ts: f32, pos_out: *mut f32, vel_rpm_out: *mut f32) -> i8;
}
