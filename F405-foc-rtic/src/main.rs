//! Hybrid Rust + C RTIC 2 + Embassy firmware for `foc_v2` (STM32F405RGT6).
//!
//! Architecture layers:
//! - Hardware Protection: DRV8323RS + TIM1 202 ns deadtime + PB11 EXTI11 Hi-Z (prio 15)
//! - FOC Current Loop:    RTIC ADC ISR (20 kHz, prio 12)
//! - Velocity Loop:       RTIC task (1 kHz, prio 8)
//! - Position Loop:       RTIC task (500 Hz, prio 7)
//! - CAN1 / USB CDC:      Embassy event-driven tasks (500 kbps CAN, 0xA5A5 USB, prio 4)
//! - Telemetry:           RTIC async task (100 Hz, prio 3, updates 96B `dbg` + plotter)
//! - Diagnostics:         RTIC async task (10 Hz, prio 2, DRV8323/LED/Flash/SC/dbg.cmd)

#![no_std]
#![no_main]

mod board;
mod ffi;
mod math_shims;

use core::ptr::{addr_of_mut, read_volatile, write_volatile};
use core::sync::atomic::{AtomicBool, Ordering};

use embassy_futures::join::join;
use embassy_stm32::can::filter::Mask32;
use embassy_stm32::can::{Can, Fifo, Frame as CanFrame, StandardId};
use embassy_stm32::{Peri, bind_interrupts, peripherals, usb};
use embassy_sync::blocking_mutex::raw::CriticalSectionRawMutex;
use embassy_sync::channel::Channel;
use embassy_sync::signal::Signal;
use embassy_usb::class::cdc_acm::{CdcAcmClass, State as CdcState};
use embassy_usb::{Builder, Config as UsbConfig};
use foc_rtic::foc_core::{
    BiquadLpf, CURRENT_SENSE_SCALE, ERROR_LUT_SIZE, FOC_TS, FocDebug, MechEstimator, MotorMode,
    POS_DIV, POS_TS, PWM_ARR, PiController, PidController, SQRT3_BY_TWO, TrigLut, VBUS_SENSE_SCALE,
    VEL_DIV, VEL_TS, apply_deadtime_comp, clarke_3, inv_park, park, reconstruct_kcl_currents,
    sqrtf_hw, svpwm,
};
use foc_rtic::protocol::{
    COM_DISABLE_STREAMING, COM_ENABLE_STREAMING, COM_READ, COM_WRITE, FW_VERSION, Frame,
    FrameDecoder, MAX_PLOTTER_LINES, is_streamable_addr,
};
use panic_halt as _;
use rtic_monotonics::stm32::prelude::*;

stm32_tim2_monotonic!(Mono, 1_000_000);

bind_interrupts!(struct Irqs {
    OTG_FS => usb::InterruptHandler<peripherals::USB_OTG_FS>;
    CAN1_TX => embassy_stm32::can::TxInterruptHandler<peripherals::CAN1>;
    CAN1_RX0 => embassy_stm32::can::Rx0InterruptHandler<peripherals::CAN1>;
    CAN1_RX1 => embassy_stm32::can::Rx1InterruptHandler<peripherals::CAN1>;
    CAN1_SCE => embassy_stm32::can::SceInterruptHandler<peripherals::CAN1>;
});

/// 96-byte packed telemetry symbol exposed verbatim for `stm32-forge` and Live Expressions.
#[unsafe(no_mangle)]
pub static mut dbg: FocDebug = FocDebug::new();

static FAULT_TRIPPED: AtomicBool = AtomicBool::new(false);
static SC_ACTIVE: AtomicBool = AtomicBool::new(false);
static SC_DONE_PENDING: AtomicBool = AtomicBool::new(false);
static OFFSET_CAL_DONE: AtomicBool = AtomicBool::new(false);

static USB_TX_CH: Channel<CriticalSectionRawMutex, ([u8; 36], usize), 16> = Channel::new();
static SAVE_DONE_SIG: Signal<CriticalSectionRawMutex, i8> = Signal::new();

const OFFSET_CAL_SAMPLES: u32 = 256;
const FOC_MODE_SENSORED: u8 = 0;

#[derive(Copy, Clone)]
pub struct ControlState {
    pub params: ffi::FocCParams,
    pub mode: MotorMode,
    pub is_ref: f32,
    pub rpm_ref: f32,
    pub pos_ref: f32,
    pub vd_cmd: f32,
    pub vq_cmd: f32,
    pub e_rad_cmd: f32,
    pub cff_ref: f32,
    pub speed_ctrl: PiController,
    pub pos_ctrl: PidController,
    pub gains_dirty: bool,
    pub pwm_enable_req: bool,
    pub pwm_disable_req: bool,
    pub sc_start_req: u8, // 1=Rs, 2=Ld, 3=Lq, 4=EncCal
    pub save_flash_req: bool,
    pub load_default_req: bool,
    pub clear_fault_req: bool,
    pub reset_req: bool,
    pub zero_angle_req: bool,
    pub traj_start_req: Option<f32>,
    pub traj_dirty: bool,
    pub traj_active: bool,
    pub pending_mode_after_cal: MotorMode,
    pub pending_target_after_cal: f32,
    pub plotter: [u8; MAX_PLOTTER_LINES],
    pub plotter_len: usize,
    pub last_dbg_mode: u8,
    pub last_foc_mode: u8,
    pub last_dbg_target: f32,
    pub sync_init: bool,
}

impl ControlState {
    fn from_params(mut p: ffi::FocCParams) -> Self {
        if p.current_sense_scale <= 0.0 || !p.current_sense_scale.is_finite() {
            p.current_sense_scale = CURRENT_SENSE_SCALE;
        }
        if p.vbus_sense_scale <= 0.0 || !p.vbus_sense_scale.is_finite() {
            p.vbus_sense_scale = VBUS_SENSE_SCALE;
        }
        if p.gear_ratio <= 0.0 || !p.gear_ratio.is_finite() {
            p.gear_ratio = 1.0;
        }
        if p.pole_pairs == 0 {
            p.pole_pairs = 14;
        }
        if p.pll_bw_hz < 85.0 || p.pll_bw_hz > 140.0 || !p.pll_bw_hz.is_finite() {
            p.pll_bw_hz = 110.0;
            p.pll_damping = 0.95;
        }
        // Migrate legacy Flash where `max_current` was raised above 1.3 A while `speed_out_max` stayed 1.3 A.
        if (p.speed_out_max - 1.30).abs() < 0.02 && p.max_current > 1.35 {
            p.speed_out_max = p.max_current;
        }
        if p.speed_out_max <= 0.0 || p.speed_out_max > p.max_current {
            p.speed_out_max = p.max_current;
        }
        let mut speed_ctrl = PiController::new(p.speed_kp, p.speed_ki, VEL_TS, p.speed_out_max.max(0.0));
        speed_ctrl.deadband = p.speed_deadband;
        let mut pos_ctrl = PidController::new(p.pos_kp, p.pos_ki, p.pos_kd, POS_TS, p.pos_out_max.max(0.0));
        pos_ctrl.deadband = p.pos_deadband;
        pos_ctrl.set_d_filter_fc(p.pos_d_filter_fc);
        Self {
            params: p,
            mode: MotorMode::Disable,
            is_ref: 0.0,
            rpm_ref: 0.0,
            pos_ref: 0.0,
            vd_cmd: 0.0,
            vq_cmd: 0.0,
            e_rad_cmd: 0.0,
            cff_ref: 0.0,
            speed_ctrl,
            pos_ctrl,
            gains_dirty: true,
            pwm_enable_req: false,
            pwm_disable_req: false,
            sc_start_req: 0,
            save_flash_req: false,
            load_default_req: false,
            clear_fault_req: false,
            reset_req: false,
            zero_angle_req: false,
            traj_start_req: None,
            traj_dirty: true,
            traj_active: false,
            pending_mode_after_cal: MotorMode::Disable,
            pending_target_after_cal: 0.0,
            plotter: [0; MAX_PLOTTER_LINES],
            plotter_len: 0,
            last_dbg_mode: MotorMode::Disable as u8,
            last_foc_mode: MotorMode::Disable as u8,
            last_dbg_target: 0.0,
            sync_init: false,
        }
    }

    fn sync_controllers(&mut self) {
        let p = &self.params;
        self.speed_ctrl.kp = p.speed_kp;
        self.speed_ctrl.ki = p.speed_ki;
        self.speed_ctrl.out_max = p.speed_out_max.max(0.0);
        self.speed_ctrl.out_min = -self.speed_ctrl.out_max;
        self.speed_ctrl.deadband = p.speed_deadband;
        self.pos_ctrl.kp = p.pos_kp;
        self.pos_ctrl.ki = p.pos_ki;
        self.pos_ctrl.kd = p.pos_kd;
        self.pos_ctrl.out_max = p.pos_out_max.max(0.0);
        self.pos_ctrl.out_min = -self.pos_ctrl.out_max;
        self.pos_ctrl.deadband = p.pos_deadband;
        self.pos_ctrl.set_d_filter_fc(p.pos_d_filter_fc);
        self.gains_dirty = true;
    }

    fn active_target(&self) -> f32 {
        match self.mode {
            MotorMode::Torque => self.is_ref,
            MotorMode::Speed => self.rpm_ref,
            MotorMode::Position | MotorMode::Impedance => self.pos_ref,
            MotorMode::Voltage => self.vq_cmd,
            _ => 0.0,
        }
    }

    fn apply_target(&mut self, val: f32) {
        match self.mode {
            MotorMode::Torque => self.is_ref = val,
            MotorMode::Speed => self.rpm_ref = val,
            MotorMode::Position | MotorMode::Impedance => self.pos_ref = val,
            MotorMode::Voltage => self.vq_cmd = val,
            _ => {}
        }
    }

    fn request_zero_angle(&mut self) {
        self.zero_angle_req = true;
        self.traj_active = false;
        self.traj_start_req = None;
        self.pos_ref = 0.0;
        self.pos_ctrl.reset();
    }

    fn set_mode(&mut self, next: MotorMode, _snap: &TelemetrySnapshot) {
        if next == self.mode {
            return;
        }
        self.traj_active = false;
        self.mode = next;
        match next {
            MotorMode::Disable => {
                board::disable_pwm_coast();
                self.is_ref = 0.0;
                self.rpm_ref = 0.0;
                self.vd_cmd = 0.0;
                self.vq_cmd = 0.0;
                self.speed_ctrl.reset();
                self.pos_ctrl.reset();
                self.pwm_disable_req = true;
            }
            MotorMode::Torque => {
                self.is_ref = 0.0;
                self.pwm_enable_req = true;
            }
            MotorMode::Speed => {
                self.speed_ctrl.reset();
                self.rpm_ref = 0.0;
                self.is_ref = 0.0;
                self.pwm_enable_req = true;
            }
            MotorMode::Position => {
                // Auto-zero multi-turn angle when entering Position mode so 0 deg = current shaft pose.
                self.zero_angle_req = true;
                self.pos_ctrl.reset();
                self.speed_ctrl.reset();
                self.pos_ref = 0.0;
                self.rpm_ref = 0.0;
                self.is_ref = 0.0;
                self.pwm_enable_req = true;
            }
            MotorMode::Impedance => {
                self.zero_angle_req = true;
                self.pos_ref = 0.0;
                self.rpm_ref = 0.0;
                self.is_ref = 0.0;
                self.pwm_enable_req = true;
            }
            MotorMode::Voltage => {
                self.vd_cmd = 0.0;
                self.vq_cmd = 0.0;
                self.pwm_enable_req = true;
            }
            _ => {
                self.pwm_enable_req = true;
            }
        }
    }

    fn mode_needs_lut(&self, m: MotorMode) -> bool {
        (self.params.foc_mode == FOC_MODE_SENSORED || self.params.foc_mode == 3)
            && matches!(
                m,
                MotorMode::Torque | MotorMode::Speed | MotorMode::Position | MotorMode::Impedance
            )
    }

    fn enable_plotter(&mut self, addr: u8) -> i8 {
        if !is_streamable_addr(addr) {
            return -1;
        }
        for i in 0..self.plotter_len {
            if self.plotter[i] == addr {
                return 0;
            }
        }
        if self.plotter_len >= MAX_PLOTTER_LINES {
            return -1;
        }
        self.plotter[self.plotter_len] = addr;
        self.plotter_len += 1;
        0
    }

    fn disable_plotter(&mut self, addr: u8) -> i8 {
        if let Some(pos) = (0..self.plotter_len).find(|&i| self.plotter[i] == addr) {
            for i in pos..self.plotter_len - 1 {
                self.plotter[i] = self.plotter[i + 1];
            }
            self.plotter_len -= 1;
            self.plotter[self.plotter_len] = 0;
            0
        } else {
            -1
        }
    }
}

#[derive(Copy, Clone, Default)]
pub struct TelemetrySnapshot {
    pub enc_raw: u16,
    pub spi_err: u32,
    pub vbus: f32,
    pub ia: f32,
    pub ib: f32,
    pub ic: f32,
    pub i_alpha: f32,
    pub i_beta: f32,
    pub id: f32,
    pub iq: f32,
    pub iq_ref: f32,
    pub va: f32,
    pub vb: f32,
    pub vc: f32,
    pub v_alpha: f32,
    pub v_beta: f32,
    pub vd: f32,
    pub vq: f32,
    pub e_rad: f32,
    pub ctrl_rpm: f32,
    pub ctrl_angle_deg: f32,
    pub display_rpm: f32,
    pub display_angle_deg: f32,
    pub single_turn_deg: f32,
    pub mech_deg_comp: f32,
}

#[derive(Copy, Clone, Default)]
pub struct DrvSnapshot {
    pub drv_ok: u8,
    pub drv_fault: u8,
    pub drv_err: u8,
    pub sdo_idle: u8,
    pub fault1: u16,
    pub fault2: u16,
}

fn read_stream_val(addr: u8, c: &ControlState, s: &TelemetrySnapshot) -> f32 {
    match addr {
        42 => c.cff_ref,
        54 => c.is_ref,
        55 => c.rpm_ref,
        56 => c.pos_ref,
        57 => s.ia,
        58 => s.ib,
        59 => s.ic,
        60 => s.i_alpha,
        61 => s.i_beta,
        62 => s.id,
        63 => s.iq,
        64 => s.va,
        65 => s.vb,
        66 => s.vc,
        67 => s.v_alpha,
        68 => s.v_beta,
        69 => s.vd,
        70 => s.vq,
        71 => s.e_rad,
        72 => s.display_rpm,
        73 => s.display_angle_deg,
        74 => c.is_ref,
        75 => c.rpm_ref,
        76 => c.pos_ref,
        77 => s.single_turn_deg * core::f32::consts::PI / 180.0,
        78 => s.mech_deg_comp * core::f32::consts::PI / 180.0,
        79 => s.vbus,
        _ => 0.0,
    }
}

fn f32_arg(fr: &Frame) -> Option<f32> {
    if fr.data_len == 4 {
        Some(f32::from_le_bytes(fr.data[..4].try_into().ok()?))
    } else {
        None
    }
}

fn u32_arg(fr: &Frame) -> Option<u32> {
    if fr.data_len == 4 {
        Some(u32::from_le_bytes(fr.data[..4].try_into().ok()?))
    } else {
        None
    }
}

/// Dispatch SF-Motion binary command (registers 0..=83, matching `F405-foc/App_User/sf_motion_com.c`).
/// Returns `(response_frame, request_save_flash_wait)`.
fn dispatch_sfm(fr: &Frame, c: &mut ControlState, s: &TelemetrySnapshot) -> (Frame, bool) {
    let nid = c.params.device_id;
    let addr = fr.addr;
    if fr.com_type == COM_ENABLE_STREAMING {
        return (Frame::response_i8(nid, addr, c.enable_plotter(addr)), false);
    }
    if fr.com_type == COM_DISABLE_STREAMING {
        return (Frame::response_i8(nid, addr, c.disable_plotter(addr)), false);
    }

    match fr.com_type {
        COM_READ => {
            let p = &c.params;
            let resp = match addr {
                1 => Frame::response_bytes(nid, addr, &FW_VERSION),
                2 => Frame::response_bytes(nid, addr, &[p.device_id]),
                13 => Frame::response_bytes(nid, addr, &[p.foc_mode]),
                14 => Frame::response_bytes(nid, addr, &[c.mode as u8]),
                15 => Frame::response_bytes(nid, addr, &[p.pole_pairs]),
                16 => Frame::response_bytes(nid, addr, &p.kv.to_le_bytes()),
                17 => Frame::response_bytes(nid, addr, &p.rs.to_le_bytes()),
                18 => Frame::response_bytes(nid, addr, &p.ld.to_le_bytes()),
                19 => Frame::response_bytes(nid, addr, &p.lq.to_le_bytes()),
                20 => Frame::response_bytes(nid, addr, &p.flux_linkage.to_le_bytes()),
                21 => Frame::response_bytes(nid, addr, &p.pwm_freq.to_le_bytes()),
                22 => Frame::response_bytes(nid, addr, &p.gear_ratio.to_le_bytes()),
                23 => Frame::response_bytes(nid, addr, &p.max_current.to_le_bytes()),
                24 => Frame::response_bytes(nid, addr, &p.id_kp.to_le_bytes()),
                25 => Frame::response_bytes(nid, addr, &p.id_ki.to_le_bytes()),
                26 => Frame::response_bytes(nid, addr, &p.id_deadband.to_le_bytes()),
                27 => Frame::response_bytes(nid, addr, &p.iq_kp.to_le_bytes()),
                28 => Frame::response_bytes(nid, addr, &p.iq_ki.to_le_bytes()),
                29 => Frame::response_bytes(nid, addr, &p.iq_deadband.to_le_bytes()),
                30 => Frame::response_bytes(nid, addr, &p.speed_kp.to_le_bytes()),
                31 => Frame::response_bytes(nid, addr, &p.speed_ki.to_le_bytes()),
                32 => Frame::response_bytes(nid, addr, &p.speed_out_max.to_le_bytes()),
                33 => Frame::response_bytes(nid, addr, &p.speed_deadband.to_le_bytes()),
                34 => Frame::response_bytes(nid, addr, &p.pos_kp.to_le_bytes()),
                35 => Frame::response_bytes(nid, addr, &p.pos_ki.to_le_bytes()),
                36 => Frame::response_bytes(nid, addr, &p.pos_kd.to_le_bytes()),
                37 => Frame::response_bytes(nid, addr, &p.pos_out_max.to_le_bytes()),
                38 => Frame::response_bytes(nid, addr, &p.pos_deadband.to_le_bytes()),
                39 => Frame::response_bytes(nid, addr, &p.pos_d_filter_fc.to_le_bytes()),
                40 => Frame::response_bytes(nid, addr, &p.imp_kp.to_le_bytes()),
                41 => Frame::response_bytes(nid, addr, &p.imp_kd.to_le_bytes()),
                42 => Frame::response_bytes(nid, addr, &c.cff_ref.to_le_bytes()),
                43 => Frame::response_bytes(nid, addr, &p.fw_kp.to_le_bytes()),
                44 => Frame::response_bytes(nid, addr, &p.fw_ki.to_le_bytes()),
                45 => Frame::response_bytes(nid, addr, &p.fw_out_min.to_le_bytes()),
                46 => Frame::response_bytes(nid, addr, &[p.fw_enable]),
                47 => Frame::response_bytes(nid, addr, &[p.mtpa_enable]),
                48 => Frame::response_bytes(nid, addr, &p.current_sense_scale.to_le_bytes()),
                49 => Frame::response_bytes(nid, addr, &p.ia_offset.to_le_bytes()),
                50 => Frame::response_bytes(nid, addr, &p.ib_offset.to_le_bytes()),
                51 => Frame::response_bytes(nid, addr, &p.ic_offset.to_le_bytes()),
                52 => Frame::response_bytes(nid, addr, &p.vbus_sense_scale.to_le_bytes()),
                53 => Frame::response_bytes(nid, addr, &p.vbus_sense_offset.to_le_bytes()),
                54..=79 => {
                    let v = read_stream_val(addr, c, s);
                    Frame::response_bytes(nid, addr, &v.to_le_bytes())
                }
                80 => Frame::response_bytes(nid, addr, &p.traj_v_max.to_le_bytes()),
                81 => Frame::response_bytes(nid, addr, &p.traj_a_max.to_le_bytes()),
                82 => Frame::response_bytes(nid, addr, &p.traj_j_max.to_le_bytes()),
                _ => Frame::response_i8(nid, addr, -1),
            };
            (resp, false)
        }
        COM_WRITE => {
            let mut wait_save = false;
            let status: i8 = match addr {
                2 if fr.data_len == 1 => {
                    c.params.device_id = fr.data[0];
                    0
                }
                5 if fr.data_len == 0 => {
                    c.request_zero_angle();
                    0
                }
                6 if fr.data_len == 0 => {
                    c.reset_req = true;
                    0
                }
                7 if fr.data_len == 0 => {
                    c.load_default_req = true;
                    0
                }
                8 if fr.data_len == 0 => {
                    c.mode = MotorMode::Disable;
                    c.pwm_disable_req = true;
                    c.save_flash_req = true;
                    wait_save = true;
                    0
                }
                9 if fr.data_len == 0 => {
                    c.mode = MotorMode::Voltage;
                    c.sc_start_req = 1;
                    0
                }
                10 if fr.data_len == 0 => {
                    c.mode = MotorMode::Voltage;
                    c.sc_start_req = 2;
                    0
                }
                11 if fr.data_len == 0 => {
                    c.mode = MotorMode::Voltage;
                    c.sc_start_req = 3;
                    0
                }
                12 if fr.data_len == 0 => {
                    c.mode = MotorMode::Voltage;
                    c.sc_start_req = 4;
                    0
                }
                13 if fr.data_len == 1 => {
                    c.params.foc_mode = fr.data[0];
                    0
                }
                14 if fr.data_len == 1 => {
                    let next = MotorMode::from_u8(fr.data[0]);
                    c.set_mode(next, s);
                    0
                }
                15 if fr.data_len == 1 => {
                    c.params.pole_pairs = fr.data[0].max(1);
                    0
                }
                16 => f32_arg(fr).map(|v| { c.params.kv = v; 0 }).unwrap_or(-1),
                17 => f32_arg(fr).map(|v| { c.params.rs = v; 0 }).unwrap_or(-1),
                18 => f32_arg(fr).map(|v| { c.params.ld = v; 0 }).unwrap_or(-1),
                19 => f32_arg(fr).map(|v| { c.params.lq = v; 0 }).unwrap_or(-1),
                20 => f32_arg(fr).map(|v| { c.params.flux_linkage = v; 0 }).unwrap_or(-1),
                21 => u32_arg(fr).map(|v| { c.params.pwm_freq = v; 0 }).unwrap_or(-1),
                22 => f32_arg(fr).map(|v| { c.params.gear_ratio = v.max(1e-4); 0 }).unwrap_or(-1),
                23 => f32_arg(fr).map(|v| {
                    let lim = v.max(0.0);
                    c.params.max_current = lim;
                    c.params.speed_out_max = lim;
                    c.sync_controllers();
                    0
                }).unwrap_or(-1),
                24 => f32_arg(fr).map(|v| { c.params.id_kp = v; c.gains_dirty = true; 0 }).unwrap_or(-1),
                25 => f32_arg(fr).map(|v| { c.params.id_ki = v; c.gains_dirty = true; 0 }).unwrap_or(-1),
                26 => f32_arg(fr).map(|v| { c.params.id_deadband = v; c.gains_dirty = true; 0 }).unwrap_or(-1),
                27 => f32_arg(fr).map(|v| { c.params.iq_kp = v; c.gains_dirty = true; 0 }).unwrap_or(-1),
                28 => f32_arg(fr).map(|v| { c.params.iq_ki = v; c.gains_dirty = true; 0 }).unwrap_or(-1),
                29 => f32_arg(fr).map(|v| { c.params.iq_deadband = v; c.gains_dirty = true; 0 }).unwrap_or(-1),
                30 => f32_arg(fr).map(|v| { c.params.speed_kp = v; c.sync_controllers(); 0 }).unwrap_or(-1),
                31 => f32_arg(fr).map(|v| { c.params.speed_ki = v; c.sync_controllers(); 0 }).unwrap_or(-1),
                32 => f32_arg(fr).map(|v| { c.params.speed_out_max = v; c.sync_controllers(); 0 }).unwrap_or(-1),
                33 => f32_arg(fr).map(|v| { c.params.speed_deadband = v; c.sync_controllers(); 0 }).unwrap_or(-1),
                34 => f32_arg(fr).map(|v| { c.params.pos_kp = v; c.sync_controllers(); 0 }).unwrap_or(-1),
                35 => f32_arg(fr).map(|v| { c.params.pos_ki = v; c.sync_controllers(); 0 }).unwrap_or(-1),
                36 => f32_arg(fr).map(|v| { c.params.pos_kd = v; c.sync_controllers(); 0 }).unwrap_or(-1),
                37 => f32_arg(fr).map(|v| { c.params.pos_out_max = v; c.sync_controllers(); 0 }).unwrap_or(-1),
                38 => f32_arg(fr).map(|v| { c.params.pos_deadband = v; c.sync_controllers(); 0 }).unwrap_or(-1),
                39 => f32_arg(fr).map(|v| { c.params.pos_d_filter_fc = v; c.sync_controllers(); 0 }).unwrap_or(-1),
                40 => f32_arg(fr).map(|v| { c.params.imp_kp = v; 0 }).unwrap_or(-1),
                41 => f32_arg(fr).map(|v| { c.params.imp_kd = v; 0 }).unwrap_or(-1),
                42 => f32_arg(fr).map(|v| { c.cff_ref = v; 0 }).unwrap_or(-1),
                43 => f32_arg(fr).map(|v| { c.params.fw_kp = v; c.gains_dirty = true; 0 }).unwrap_or(-1),
                44 => f32_arg(fr).map(|v| { c.params.fw_ki = v; c.gains_dirty = true; 0 }).unwrap_or(-1),
                45 => f32_arg(fr).map(|v| { c.params.fw_out_min = v; c.gains_dirty = true; 0 }).unwrap_or(-1),
                46 if fr.data_len == 1 => { c.params.fw_enable = fr.data[0]; c.gains_dirty = true; 0 }
                47 if fr.data_len == 1 => { c.params.mtpa_enable = fr.data[0]; c.gains_dirty = true; 0 }
                48 => f32_arg(fr).map(|v| { c.params.current_sense_scale = v; 0 }).unwrap_or(-1),
                49 => f32_arg(fr).map(|v| { c.params.ia_offset = v; 0 }).unwrap_or(-1),
                50 => f32_arg(fr).map(|v| { c.params.ib_offset = v; 0 }).unwrap_or(-1),
                51 => f32_arg(fr).map(|v| { c.params.ic_offset = v; 0 }).unwrap_or(-1),
                52 => f32_arg(fr).map(|v| { c.params.vbus_sense_scale = v; 0 }).unwrap_or(-1),
                53 => f32_arg(fr).map(|v| { c.params.vbus_sense_offset = v; 0 }).unwrap_or(-1),
                54 | 74 => f32_arg(fr).map(|v| { c.is_ref = v; 0 }).unwrap_or(-1),
                55 | 75 => f32_arg(fr).map(|v| { c.rpm_ref = v; 0 }).unwrap_or(-1),
                56 | 76 => f32_arg(fr).map(|v| { c.pos_ref = v; 0 }).unwrap_or(-1),
                69 => f32_arg(fr).map(|v| { c.vd_cmd = v; 0 }).unwrap_or(-1),
                70 => f32_arg(fr).map(|v| { c.vq_cmd = v; 0 }).unwrap_or(-1),
                71 => f32_arg(fr).map(|v| { c.e_rad_cmd = v; 0 }).unwrap_or(-1),
                80 => f32_arg(fr).map(|v| { c.params.traj_v_max = v; c.traj_dirty = true; 0 }).unwrap_or(-1),
                81 => f32_arg(fr).map(|v| { c.params.traj_a_max = v; c.traj_dirty = true; 0 }).unwrap_or(-1),
                82 => f32_arg(fr).map(|v| { c.params.traj_j_max = v; c.traj_dirty = true; 0 }).unwrap_or(-1),
                83 => f32_arg(fr).map(|v| { c.traj_start_req = Some(v); 0 }).unwrap_or(-1),
                _ => -1,
            };
            (Frame::response_i8(nid, addr, status), wait_save)
        }
        _ => (Frame::response_i8(nid, addr, -2), false),
    }
}

#[rtic::app(
    device = embassy_stm32::pac,
    peripherals = false,
    dispatchers = [USART1, USART2, USART3, UART4, UART5]
)]
mod app {
    use super::*;

    #[shared]
    struct Shared {
        ctrl: ControlState,
        snap: TelemetrySnapshot,
        drv_snap: DrvSnapshot,
    }

    #[local]
    struct Local {
        // FOC 20 kHz ISR locals (zero lock overhead in hot path)
        trig: TrigLut,
        est: MechEstimator,
        vbus_lpf: BiquadLpf,
        id_ctrl: PiController,
        iq_ctrl: PiController,
        fw_ctrl: PiController,
        id_filt: f32,
        iq_filt: f32,
        prev_da: u32,
        prev_db: u32,
        prev_dc: u32,
        off_count: u32,
        off_sum_a: u32,
        off_sum_b: u32,
        off_sum_c: u32,
        vel_div: u32,
        pos_div: u32,
        // Low-priority task locals
        drv: board::Drv8323State,
        can: Can<'static>,
        usb_peri: Option<(
            Peri<'static, peripherals::USB_OTG_FS>,
            Peri<'static, peripherals::PA12>,
            Peri<'static, peripherals::PA11>,
        )>,
    }

    #[init]
    fn init(cx: init::Context) -> (Shared, Local) {
        let mut core = cx.core;
        // 1. Clocks: 8 MHz HSE -> 168 MHz SYSCLK, 48 MHz USB, APB1=42 MHz, APB2=84 MHz.
        let p = embassy_stm32::init(board::clock_config());

        // 2. Enable DWT cycle counter + configure foc_v2 GPIO/TIM1/ADC1/SPI1/SPI3/EXTI11.
        board::enable_dwt();
        board::init_peripherals();

        // 3. Load legacy C Flash Sector 11 config (defaults if blank/invalid).
        unsafe { ffi::foc_c_init(foc_rtic::foc_core::FLASH_SECTOR_11_ADDR) };
        let mut params = ffi::FocCParams::default();
        unsafe { ffi::foc_c_get_params(&mut params) };
        let ctrl = ControlState::from_params(params);

        // 4. Initialize DRV8323RS (SPI1, 40 V/V CSA gain). Safe if 24V VM is off; retried at 10 Hz.
        let mut drv = board::Drv8323State::new();
        let _ = drv.init();
        let drv_snap = DrvSnapshot {
            drv_ok: drv.initialized as u8,
            drv_fault: drv.fault as u8,
            drv_err: drv.last_err,
            sdo_idle: drv.sdo_idle,
            fault1: drv.fault1,
            fault2: drv.fault2,
        };

        // 5. Initialize CAN1 (PB8 RX, PB9 TX, 500 kbps, filter accepts device_id across com_type[2:0]).
        let mut can = Can::new(p.CAN1, p.PB8, p.PB9, Irqs);
        can.modify_config().set_bitrate(500_000);
        let id_filt = StandardId::new(ctrl.params.device_id as u16).unwrap_or(StandardId::ZERO);
        let id_mask = StandardId::new(0x0FF).unwrap();
        can.modify_filters().enable_bank(0, Fifo::Fifo0, Mask32::frames_with_std_id(id_filt, id_mask));

        // 6. Save USB OTG FS pins for `usb_cdc_task` (UsbDevice/CdcAcmClass stay local to that task).
        let usb_peri = Some((p.USB_OTG_FS, p.PA12, p.PA11));

        // 7. Set Embassy IRQ priorities strictly below EXTI15_10 (15), ADC (12), vel (8), pos (7).
        // STM32F405 has 4 NVIC prio bits: logical 4 -> hw (16-4)<<4 = 0xC0.
        unsafe {
            for irq in [
                embassy_stm32::pac::Interrupt::OTG_FS,
                embassy_stm32::pac::Interrupt::CAN1_TX,
                embassy_stm32::pac::Interrupt::CAN1_RX0,
                embassy_stm32::pac::Interrupt::CAN1_RX1,
                embassy_stm32::pac::Interrupt::CAN1_SCE,
                embassy_stm32::pac::Interrupt::TIM5,
            ] {
                core.NVIC.set_priority(irq, 0xC0);
            }
        }

        // 8. Start TIM2 monotonic (84 MHz input -> 1 MHz tick).
        Mono::start(board::TIM2_CLOCK_HZ, rtic_monotonics::stm32::Priority::rtic_default());

        // 9. Build FOC hot-path state.
        let mut trig = TrigLut::empty();
        trig.init();
        let mut est = MechEstimator::new();
        est.set_pll(ctrl.params.pll_bw_hz, ctrl.params.pll_damping, FOC_TS);
        let mut vbus_lpf = BiquadLpf::empty();
        vbus_lpf.init(20.0, 20_000.0);
        let mut id_ctrl = PiController::new(ctrl.params.id_kp, ctrl.params.id_ki, FOC_TS, 12.0);
        id_ctrl.deadband = ctrl.params.id_deadband;
        let mut iq_ctrl = PiController::new(ctrl.params.iq_kp, ctrl.params.iq_ki, FOC_TS, 12.0);
        iq_ctrl.deadband = ctrl.params.iq_deadband;
        let mut fw_ctrl = PiController::new(ctrl.params.fw_kp, ctrl.params.fw_ki, FOC_TS, 0.0);
        fw_ctrl.out_max = 0.0;
        fw_ctrl.out_min = ctrl.params.fw_out_min.min(0.0);

        // 10. Spawn async layers.
        can_task::spawn().ok();
        usb_cdc_task::spawn().ok();
        telemetry_task::spawn().ok();
        diagnostics_task::spawn().ok();

        // 11. Arm TIM1 (CCR1..3 = 0, low-sides ON at trigger) for 256 zero-current offset samples.
        board::enable_pwm();

        (
            Shared {
                ctrl,
                snap: TelemetrySnapshot::default(),
                drv_snap,
            },
            Local {
                trig,
                est,
                vbus_lpf,
                id_ctrl,
                iq_ctrl,
                fw_ctrl,
                id_filt: 0.0,
                iq_filt: 0.0,
                prev_da: 0,
                prev_db: 0,
                prev_dc: 0,
                off_count: 0,
                off_sum_a: 0,
                off_sum_b: 0,
                off_sum_c: 0,
                vel_div: 0,
                pos_div: 0,
                drv,
                can,
                usb_peri,
            },
        )
    }

    /// Layer 1: Independent hardware fault protection (PB11 nFAULT falling edge -> instant Hi-Z).
    #[task(binds = EXTI15_10, priority = 15)]
    fn hw_fault_trip(_cx: hw_fault_trip::Context) {
        board::clear_exti11_pending();
        if board::nfault_is_low() {
            board::trip_emergency_hiz();
            FAULT_TRIPPED.store(true, Ordering::Release);
        }
    }

    /// Layer 2: FOC Current Loop (20 kHz, triggered by TIM1_CH4 falling edge -> ADC1 JEOC).
    #[task(
        binds = ADC,
        priority = 12,
        shared = [ctrl, snap],
        local = [
            trig, est, vbus_lpf, id_ctrl, iq_ctrl, fw_ctrl, id_filt, iq_filt,
            prev_da, prev_db, prev_dc,
            off_count, off_sum_a, off_sum_b, off_sum_c,
            vel_div, pos_div
        ]
    )]
    fn foc_current_loop(mut cx: foc_current_loop::Context) {
        let t0 = board::read_cyccnt();

        // Pipeline SPI3 MA730 clock immediately so transfer overlaps ADC/LPF math.
        board::ma730_begin_sample();

        let (adc_a, adc_b, adc_c, adc_vbus) = board::adc_read_and_clear_jeoc();

        // Pull minimal control snapshot under short BASEPRI mask.
        let (mode, p, is_ref, rpm_ref, vd_cmd, vq_cmd, e_rad_cmd, gains_dirty, zero_angle_req) =
            cx.shared.ctrl.lock(|c| {
                let gd = c.gains_dirty;
                let za = c.zero_angle_req;
                c.gains_dirty = false;
                c.zero_angle_req = false;
                (c.mode, c.params, c.is_ref, c.rpm_ref, c.vd_cmd, c.vq_cmd, c.e_rad_cmd, gd, za)
            });

        if gains_dirty {
            cx.local.id_ctrl.kp = p.id_kp;
            cx.local.id_ctrl.ki = p.id_ki;
            cx.local.id_ctrl.deadband = p.id_deadband;
            cx.local.iq_ctrl.kp = p.iq_kp;
            cx.local.iq_ctrl.ki = p.iq_ki;
            cx.local.iq_ctrl.deadband = p.iq_deadband;
            cx.local.fw_ctrl.kp = p.fw_kp;
            cx.local.fw_ctrl.ki = p.fw_ki;
            cx.local.fw_ctrl.out_max = 0.0;
            cx.local.fw_ctrl.out_min = p.fw_out_min.min(0.0);
            if p.fw_enable == 0 {
                cx.local.fw_ctrl.reset();
            }
            cx.local.est.set_pll(p.pll_bw_hz, p.pll_damping, FOC_TS);
        }

        let vbus_raw = (adc_vbus as f32) * p.vbus_sense_scale - p.vbus_sense_offset;
        let vbus = cx.local.vbus_lpf.update(vbus_raw);
        let mut s = TelemetrySnapshot {
            vbus,
            ..Default::default()
        };

        if !OFFSET_CAL_DONE.load(Ordering::Relaxed) {
            *cx.local.off_sum_a += adc_a;
            *cx.local.off_sum_b += adc_b;
            *cx.local.off_sum_c += adc_c;
            *cx.local.off_count += 1;

            if let Some(raw14) = board::ma730_end_sample() {
                let lut = unsafe { &*(ffi::foc_c_encoder_lut_ptr() as *const [f32; ERROR_LUT_SIZE]) };
                cx.local.est.update_raw14(raw14, p.enc_dir_reverse != 0, p.pole_pairs, p.gear_ratio, lut, false);
            } else {
                cx.local.est.advance_on_spi_error();
            }

            if *cx.local.off_count >= OFFSET_CAL_SAMPLES {
                let inv_n = 1.0 / (OFFSET_CAL_SAMPLES as f32);
                let avg_a = (*cx.local.off_sum_a as f32) * inv_n;
                let avg_b = (*cx.local.off_sum_b as f32) * inv_n;
                let avg_c = (*cx.local.off_sum_c as f32) * inv_n;
                if (avg_a - 2048.0).abs() < 200.0
                    && (avg_b - 2048.0).abs() < 200.0
                    && (avg_c - 2048.0).abs() < 200.0
                {
                    let g = p.current_sense_scale;
                    cx.shared.ctrl.lock(|c| {
                        c.params.ia_offset = (avg_a - 2048.0) * g;
                        c.params.ib_offset = (avg_b - 2048.0) * g;
                        c.params.ic_offset = (avg_c - 2048.0) * g;
                    });
                }
                board::disable_pwm_coast();
                OFFSET_CAL_DONE.store(true, Ordering::Release);
            }
        } else {
            // Check latched EXTI11 fault or active nFAULT low.
            if mode != MotorMode::Disable && (FAULT_TRIPPED.load(Ordering::Acquire) || board::nfault_is_low()) {
                board::trip_emergency_hiz();
                FAULT_TRIPPED.store(true, Ordering::Release);
                cx.shared.ctrl.lock(|c| {
                    c.mode = MotorMode::Disable;
                    c.is_ref = 0.0;
                    c.rpm_ref = 0.0;
                    c.vd_cmd = 0.0;
                    c.vq_cmd = 0.0;
                });
            }

            let lut = unsafe { &*(ffi::foc_c_encoder_lut_ptr() as *const [f32; ERROR_LUT_SIZE]) };
            let want_spin = match mode {
                MotorMode::Speed | MotorMode::Position | MotorMode::Impedance => rpm_ref.abs() >= 0.5,
                MotorMode::Torque => is_ref.abs() >= 0.05,
                MotorMode::Voltage => vd_cmd.abs() >= 0.1 || vq_cmd.abs() >= 0.1,
                _ => false,
            };
            let mut spi_err_inc = 0u32;
            if let Some(raw14) = board::ma730_end_sample() {
                cx.local.est.update_raw14(raw14, p.enc_dir_reverse != 0, p.pole_pairs, p.gear_ratio, lut, want_spin);
            } else {
                spi_err_inc = 1;
                cx.local.est.advance_on_spi_error();
            }
            if zero_angle_req {
                cx.local.est.zero_angle(p.gear_ratio);
            }

            let (ia, ib, ic) = reconstruct_kcl_currents(
                adc_a,
                adc_b,
                adc_c,
                p.current_sense_scale,
                p.ia_offset,
                p.ib_offset,
                p.ic_offset,
                *cx.local.prev_da,
                *cx.local.prev_db,
                *cx.local.prev_dc,
                PWM_ARR,
            );
            let (i_alpha, i_beta) = clarke_3(ia, ib, ic);
            let e_rad = if mode == MotorMode::Voltage { e_rad_cmd } else { cx.local.est.e_rad };
            let (sin_t, cos_t) = cx.local.trig.sin_cos(e_rad);
            let (id, iq) = park(i_alpha, i_beta, sin_t, cos_t);

            // ~1.5 kHz 1-pole LPF (<6 deg lag @ 150 Hz BW).
            *cx.local.id_filt += 0.32 * (id - *cx.local.id_filt);
            *cx.local.iq_filt += 0.32 * (iq - *cx.local.iq_filt);

            let v_bus_safe = vbus.max(0.5);
            let pwm_to_v = v_bus_safe / (PWM_ARR as f32);
            let vs_max = v_bus_safe * SQRT3_BY_TWO;

            s.enc_raw = cx.local.est.raw_count;
            s.spi_err = spi_err_inc;
            s.ia = ia;
            s.ib = ib;
            s.ic = ic;
            s.i_alpha = i_alpha;
            s.i_beta = i_beta;
            s.id = id;
            s.iq = iq;
            s.e_rad = e_rad;
            s.ctrl_rpm = cx.local.est.ctrl_rpm;
            s.ctrl_angle_deg = cx.local.est.ctrl_angle_deg;
            s.display_rpm = cx.local.est.display_rpm;
            s.display_angle_deg = cx.local.est.display_angle_deg;
            s.single_turn_deg = cx.local.est.single_turn_deg;
            s.mech_deg_comp = cx.local.est.mech_deg_comp;

            if SC_ACTIVE.load(Ordering::Acquire) {
                let mut sc_cmd = ffi::FocCScCmd::default();
                unsafe {
                    ffi::foc_c_sc_step_20khz(
                        FOC_TS,
                        id,
                        iq,
                        v_bus_safe,
                        cx.local.est.continuous_deg_raw(),
                        cx.local.est.single_turn_deg,
                        &mut sc_cmd,
                    );
                }
                if sc_cmd.flip_dir != 0 {
                    cx.local.est.reset_direction();
                    cx.shared.ctrl.lock(|c| {
                        c.params.enc_dir_reverse = (c.params.enc_dir_reverse == 0) as u8;
                    });
                }
                let (ss, cc) = cx.local.trig.sin_cos(sc_cmd.e_rad);
                let (va, vb) = inv_park(sc_cmd.vd, sc_cmd.vq, ss, cc);
                let (da, db, dc) = svpwm(va, vb, v_bus_safe, PWM_ARR);
                board::set_ccr(da, db, dc);
                *cx.local.prev_da = da;
                *cx.local.prev_db = db;
                *cx.local.prev_dc = dc;
                s.e_rad = sc_cmd.e_rad;
                s.vd = sc_cmd.vd;
                s.vq = sc_cmd.vq;
                s.v_alpha = va;
                s.v_beta = vb;
                s.va = (da as f32) * pwm_to_v;
                s.vb = (db as f32) * pwm_to_v;
                s.vc = (dc as f32) * pwm_to_v;
                if sc_cmd.active == 0 {
                    SC_ACTIVE.store(false, Ordering::Release);
                    if sc_cmd.done_event != 0 {
                        SC_DONE_PENDING.store(true, Ordering::Release);
                    }
                }
            } else {
                match mode {
                    MotorMode::Disable | MotorMode::Audio => {
                        cx.local.id_ctrl.reset();
                        cx.local.iq_ctrl.reset();
                        cx.local.fw_ctrl.reset();
                    }
                    MotorMode::Voltage => {
                        let (va, vb) = inv_park(vd_cmd, vq_cmd, sin_t, cos_t);
                        let (da, db, dc) = svpwm(va, vb, v_bus_safe, PWM_ARR);
                        board::set_ccr(da, db, dc);
                        *cx.local.prev_da = da;
                        *cx.local.prev_db = db;
                        *cx.local.prev_dc = dc;
                        s.vd = vd_cmd;
                        s.vq = vq_cmd;
                        s.v_alpha = va;
                        s.v_beta = vb;
                        s.va = (da as f32) * pwm_to_v;
                        s.vb = (db as f32) * pwm_to_v;
                        s.vc = (dc as f32) * pwm_to_v;
                    }
                    _ => {
                        // MTPA + optional Field Weakening + circular current limit (matches FOC_utils.c).
                        let (mut id_ref, mut iq_ref) = if p.mtpa_enable != 0
                            && (p.lq - p.ld) > 1e-9
                            && p.ld > 0.0
                            && p.lq > 0.0
                        {
                            let l_diff = p.lq - p.ld;
                            let is_sq = is_ref * is_ref;
                            let tmp = sqrtf_hw(p.flux_linkage * p.flux_linkage + 8.0 * l_diff * l_diff * is_sq);
                            let id_m = (p.flux_linkage - tmp) / (4.0 * l_diff);
                            let mut iq_m = sqrtf_hw(is_sq - id_m * id_m);
                            if is_ref < 0.0 {
                                iq_m = -iq_m;
                            }
                            (id_m, iq_m)
                        } else {
                            (0.0, is_ref)
                        };

                        if p.fw_enable != 0 {
                            let prev_vs = cx.shared.snap.lock(|st| sqrtf_hw(st.vd * st.vd + st.vq * st.vq));
                            let fw_id = cx.local.fw_ctrl.update(0.90 * vs_max - prev_vs);
                            if fw_id < 0.0 {
                                id_ref += fw_id;
                            }
                        }
                        id_ref = id_ref.clamp(-p.max_current, p.max_current);
                        let iq_lim = sqrtf_hw(p.max_current * p.max_current - id_ref * id_ref);
                        iq_ref = iq_ref.clamp(-iq_lim, iq_lim);

                        cx.local.id_ctrl.out_max = vs_max;
                        cx.local.id_ctrl.out_min = -vs_max;
                        let vd_ref = cx.local.id_ctrl.update(id_ref - *cx.local.id_filt).clamp(-vs_max, vs_max);
                        let vq_rem = vs_max * vs_max - vd_ref * vd_ref;
                        let vq_max = sqrtf_hw(vq_rem);
                        cx.local.iq_ctrl.out_max = vq_max;
                        cx.local.iq_ctrl.out_min = -vq_max;
                        let vq_ref = cx.local.iq_ctrl.update(iq_ref - *cx.local.iq_filt);

                        let (va, vb) = inv_park(vd_ref, vq_ref, sin_t, cos_t);
                        let (da0, db0, dc0) = svpwm(va, vb, v_bus_safe, PWM_ARR);
                        let (da, db, dc) = apply_deadtime_comp(da0, db0, dc0, ia, ib, ic, PWM_ARR);
                        board::set_ccr(da, db, dc);
                        *cx.local.prev_da = da;
                        *cx.local.prev_db = db;
                        *cx.local.prev_dc = dc;

                        s.iq_ref = iq_ref;
                        s.vd = vd_ref;
                        s.vq = vq_ref;
                        s.v_alpha = va;
                        s.v_beta = vb;
                        s.va = (da as f32) * pwm_to_v;
                        s.vb = (db as f32) * pwm_to_v;
                        s.vc = (dc as f32) * pwm_to_v;
                    }
                }
            }

            // Publish telemetry snapshot & schedule outer loops (1 kHz vel, 500 Hz pos).
            cx.shared.snap.lock(|dst| {
                let err_acc = dst.spi_err.wrapping_add(s.spi_err);
                *dst = s;
                dst.spi_err = err_acc;
            });

            *cx.local.vel_div += 1;
            if *cx.local.vel_div >= VEL_DIV {
                *cx.local.vel_div = 0;
                velocity_loop::spawn().ok();
            }
            *cx.local.pos_div += 1;
            if *cx.local.pos_div >= POS_DIV {
                *cx.local.pos_div = 0;
                position_loop::spawn().ok();
            }
        }

        // Single-writer DWT profiling directly into `dbg` for stm32-forge.
        let cycles = board::read_cyccnt().wrapping_sub(t0);
        unsafe {
            let pdbg = addr_of_mut!(dbg);
            let seq = read_volatile(addr_of_mut!((*pdbg).isr_seq)).wrapping_add(1);
            write_volatile(addr_of_mut!((*pdbg).isr_seq), seq);
            write_volatile(addr_of_mut!((*pdbg).isr_cycles), cycles);
            let max_c = read_volatile(addr_of_mut!((*pdbg).isr_cycles_max));
            if cycles > max_c {
                write_volatile(addr_of_mut!((*pdbg).isr_cycles_max), cycles);
            }
        }
    }

    /// Layer 3: Velocity Loop (1 kHz, zero-lag LUT-Jacobian `ctrl_rpm` + voltage-ceiling anti-windup).
    #[task(priority = 8, shared = [ctrl, snap])]
    async fn velocity_loop(mut cx: velocity_loop::Context) {
        let (fb_rpm, vbus, vd, vq) = cx.shared.snap.lock(|s| (s.ctrl_rpm, s.vbus, s.vd, s.vq));
        let vs_sat = vbus.max(0.5) * SQRT3_BY_TWO * 0.98;
        let vs_now = sqrtf_hw(vd * vd + vq * vq);
        cx.shared.ctrl.lock(|c| {
            if matches!(c.mode, MotorMode::Speed | MotorMode::Position) {
                let err = c.rpm_ref - fb_rpm;
                let prev_i = c.speed_ctrl.integral;
                let out = c.speed_ctrl.update(err);
                // Freeze speed integrator windup when inverter voltage hits SVPWM hexagon ceiling.
                if vs_now >= vs_sat && ((err > 0.0 && vq > 0.0) || (err < 0.0 && vq < 0.0)) {
                    c.speed_ctrl.integral = prev_i;
                }
                c.is_ref = out;
            }
        });
    }

    /// Layer 4: Position & Impedance Loop + C S-curve trajectory (500 Hz).
    #[task(priority = 7, shared = [ctrl, snap])]
    async fn position_loop(mut cx: position_loop::Context) {
        let (fb_ang, fb_rpm) = cx.shared.snap.lock(|s| (s.ctrl_angle_deg, s.ctrl_rpm));
        cx.shared.ctrl.lock(|c| {
            if c.traj_dirty {
                c.traj_dirty = false;
                unsafe {
                    ffi::foc_c_traj_config(
                        c.params.traj_v_max,
                        c.params.traj_a_max,
                        c.params.traj_j_max,
                    );
                }
            }
            if let Some(target) = c.traj_start_req.take() {
                let rc = unsafe { ffi::foc_c_traj_start(c.pos_ref, target) };
                c.traj_active = rc == 0;
            }
            if c.traj_active {
                let mut pos_out = c.pos_ref;
                let mut vel_rpm = c.rpm_ref;
                if unsafe { ffi::foc_c_traj_step_500hz(POS_TS, &mut pos_out, &mut vel_rpm) } == 0 {
                    c.pos_ref = pos_out;
                    c.rpm_ref = vel_rpm;
                } else {
                    c.traj_active = false;
                }
            }
            match c.mode {
                MotorMode::Position => {
                    let err = c.pos_ref - fb_ang;
                    c.rpm_ref = c.pos_ctrl.update(err);
                }
                MotorMode::Impedance => {
                    let e = c.pos_ref - fb_ang;
                    let ed = c.rpm_ref - fb_rpm;
                    let lim = c.params.max_current;
                    c.is_ref = (e * c.params.imp_kp + ed * c.params.imp_kd + c.cff_ref).clamp(-lim, lim);
                }
                _ => {}
            }
        });
    }

    /// Layer 5a: Event-driven CAN1 task (500 kbps, SF-Motion `StdId = (com_type << 8) | node_id`).
    #[task(priority = 4, shared = [ctrl, snap], local = [can])]
    async fn can_task(mut cx: can_task::Context) {
        let can = cx.local.can;
        // Poll CAN1 bus-idle sync with sleep so disconnected/held-low RX never starves prio 2/3 tasks.
        while !board::can1_poll_enable() {
            Mono::delay(20.millis()).await;
        }
        loop {
            let Ok(env) = can.read().await else {
                continue;
            };
            let embassy_stm32::can::Id::Standard(std_id) = *env.frame.id() else {
                continue;
            };
            let raw_id = std_id.as_raw();
            let com_type = ((raw_id >> 8) & 0x07) as u8;
            let node_id = (raw_id & 0xFF) as u8;
            let payload = env.frame.data();
            if payload.is_empty() {
                continue;
            }
            let mut data = [0u8; 32];
            let dlen = (payload.len() - 1).min(8);
            data[..dlen].copy_from_slice(&payload[1..1 + dlen]);
            let fr = Frame {
                com_type,
                node_id,
                addr: payload[0],
                data,
                data_len: dlen,
            };
            let snap = cx.shared.snap.lock(|s| *s);
            let (resp, _) = cx.shared.ctrl.lock(|c| dispatch_sfm(&fr, c, &snap));
            let resp_id = ((resp.com_type as u16 & 0x07) << 8) | (resp.node_id as u16);
            let mut out = [0u8; 8];
            out[0] = resp.addr;
            let n = resp.data_len.min(7);
            out[1..1 + n].copy_from_slice(&resp.data[..n]);
            if let Ok(cf) = CanFrame::new_standard(resp_id, &out[..1 + n]) {
                let _ = can.try_write(&cf);
            }
        }
    }

    /// Layer 5b: Event-driven USB OTG FS CDC-ACM task (`0xA5A5` binary protocol).
    #[task(priority = 4, shared = [ctrl, snap], local = [usb_peri])]
    async fn usb_cdc_task(mut cx: usb_cdc_task::Context) {
        let Some((otg_fs, pa12, pa11)) = cx.local.usb_peri.take() else {
            return;
        };
        // SOUND: `usb_cdc_task` runs exactly once; buffers never escape this task.
        static mut EP_OUT_BUF: [u8; 256] = [0; 256];
        static mut CFG_DESC: [u8; 256] = [0; 256];
        static mut BOS_DESC: [u8; 256] = [0; 256];
        static mut MSOS_DESC: [u8; 128] = [0; 128];
        static mut CTRL_BUF: [u8; 64] = [0; 64];
        static mut CDC_STATE: CdcState<'static> = CdcState::new();

        let mut usb_drv_cfg = usb::Config::default();
        usb_drv_cfg.vbus_detection = false;
        let driver = unsafe {
            usb::Driver::new_fs(
                otg_fs,
                Irqs,
                pa12,
                pa11,
                &mut *addr_of_mut!(EP_OUT_BUF),
                usb_drv_cfg,
            )
        };
        let mut usb_cfg = UsbConfig::new(0x0483, 0x5740);
        usb_cfg.manufacturer = Some("Robot-6-DOF");
        usb_cfg.product = Some("F405 FOC RTIC");
        usb_cfg.serial_number = Some("FOCV2-001");
        usb_cfg.max_power = 100;
        usb_cfg.max_packet_size_0 = 64;
        usb_cfg.device_class = 0xEF;
        usb_cfg.device_sub_class = 0x02;
        usb_cfg.device_protocol = 0x01;
        usb_cfg.composite_with_iads = true;

        let mut builder = unsafe {
            Builder::new(
                driver,
                usb_cfg,
                &mut *addr_of_mut!(CFG_DESC),
                &mut *addr_of_mut!(BOS_DESC),
                &mut *addr_of_mut!(MSOS_DESC),
                &mut *addr_of_mut!(CTRL_BUF),
            )
        };
        let cdc = unsafe { CdcAcmClass::new(&mut builder, &mut *addr_of_mut!(CDC_STATE), 64) };
        let mut usb_dev = builder.build();

        let usb_fut = usb_dev.run();
        let cdc_fut = async {
            let (mut tx, mut rx) = cdc.split();
            let mut dec = FrameDecoder::new();
            let mut rx_buf = [0u8; 64];
            loop {
                rx.wait_connection().await;
                cx.shared.ctrl.lock(|c| c.plotter_len = 0);
                let tx_loop = async {
                    let mut pkt = [0u8; 63]; // < 64 B max_packet_size so host never waits for ZLP
                    loop {
                        let (wire, n) = USB_TX_CH.receive().await;
                        pkt[..n].copy_from_slice(&wire[..n]);
                        let mut len = n;
                        while let Ok((w2, n2)) = USB_TX_CH.try_receive() {
                            if len + n2 <= pkt.len() {
                                pkt[len..len + n2].copy_from_slice(&w2[..n2]);
                                len += n2;
                            } else {
                                if tx.write_packet(&pkt[..len]).await.is_err() {
                                    return;
                                }
                                pkt[..n2].copy_from_slice(&w2[..n2]);
                                len = n2;
                            }
                        }
                        if tx.write_packet(&pkt[..len]).await.is_err() {
                            break;
                        }
                    }
                };
                let rx_loop = async {
                    loop {
                        let Ok(n) = rx.read_packet(&mut rx_buf).await else {
                            break;
                        };
                        let mut frames = heapless::Vec::<Frame, 4>::new();
                        dec.push_and_pop(&rx_buf[..n], |fr| {
                            let _ = frames.push(fr);
                        });
                        for fr in frames {
                            let snap = cx.shared.snap.lock(|s| *s);
                            let (mut resp, wait_save) =
                                cx.shared.ctrl.lock(|c| dispatch_sfm(&fr, c, &snap));
                            if wait_save {
                                let status = SAVE_DONE_SIG.wait().await;
                                resp = Frame::response_i8(resp.node_id, resp.addr, status);
                            }
                            let mut wire = [0u8; 36];
                            if let Some(wn) = resp.encode_usb(&mut wire) {
                                let _ = USB_TX_CH.try_send((wire, wn));
                            }
                        }
                    }
                };
                embassy_futures::select::select(tx_loop, rx_loop).await;
            }
        };
        join(usb_fut, cdc_fut).await;
    }

    /// Layer 6: Telemetry task (100 Hz, updates 96B `dbg` + emits enabled plotter frames).
    #[task(priority = 3, shared = [ctrl, snap, drv_snap])]
    async fn telemetry_task(mut cx: telemetry_task::Context) {
        loop {
            Mono::delay(10.millis()).await;
            let s = cx.shared.snap.lock(|st| *st);
            let ds = cx.shared.drv_snap.lock(|d| *d);
            let (nid, p, sc_busy, list, list_len, vals) = cx.shared.ctrl.lock(|c| {
                let mut v = [0.0f32; MAX_PLOTTER_LINES];
                for i in 0..c.plotter_len {
                    v[i] = read_stream_val(c.plotter[i], c, &s);
                }
                (
                    c.params.device_id,
                    c.params,
                    SC_ACTIVE.load(Ordering::Relaxed) as u8,
                    c.plotter,
                    c.plotter_len,
                    v,
                )
            });

            // Snapshot fields owned by telemetry (isr_seq/cycles/max written solely by ADC ISR).
            unsafe {
                let pdbg = addr_of_mut!(dbg);
                write_volatile(addr_of_mut!((*pdbg).drv_ok), ds.drv_ok);
                write_volatile(addr_of_mut!((*pdbg).drv_fault), ds.drv_fault);
                write_volatile(addr_of_mut!((*pdbg).enc_cal), p.enc_calibrated);
                write_volatile(addr_of_mut!((*pdbg).cal_busy), sc_busy);
                write_volatile(addr_of_mut!((*pdbg).enc_raw), s.enc_raw);
                write_volatile(addr_of_mut!((*pdbg).fault1), ds.fault1);
                write_volatile(addr_of_mut!((*pdbg).fault2), ds.fault2);
                write_volatile(addr_of_mut!((*pdbg).spi_err), s.spi_err);
                write_volatile(addr_of_mut!((*pdbg).vbus), s.vbus);
                write_volatile(addr_of_mut!((*pdbg).angle_deg), s.display_angle_deg);
                write_volatile(addr_of_mut!((*pdbg).rpm), s.display_rpm);
                write_volatile(addr_of_mut!((*pdbg).e_rad), s.e_rad);
                write_volatile(addr_of_mut!((*pdbg).id), s.id);
                write_volatile(addr_of_mut!((*pdbg).iq), s.iq);
                write_volatile(addr_of_mut!((*pdbg).iq_ref), s.iq_ref);
                write_volatile(addr_of_mut!((*pdbg).ia), s.ia);
                write_volatile(addr_of_mut!((*pdbg).ib), s.ib);
                write_volatile(addr_of_mut!((*pdbg).ic), s.ic);
                write_volatile(addr_of_mut!((*pdbg).vd), s.vd);
                write_volatile(addr_of_mut!((*pdbg).vq), s.vq);
                write_volatile(addr_of_mut!((*pdbg).rs), p.rs);
                write_volatile(addr_of_mut!((*pdbg).ld), p.ld);
                write_volatile(addr_of_mut!((*pdbg).lq), p.lq);
                write_volatile(addr_of_mut!((*pdbg).drv_err), ds.drv_err);
                write_volatile(addr_of_mut!((*pdbg).sdo_idle), ds.sdo_idle);
            }

            for i in 0..list_len {
                let fr = Frame::streaming_f32(nid, list[i], vals[i]);
                let mut wire = [0u8; 36];
                if let Some(wn) = fr.encode_usb(&mut wire) {
                    if USB_TX_CH.try_send((wire, wn)).is_err() {
                        break;
                    }
                }
            }
        }
    }

    /// Layer 7: Diagnostics task (10 Hz: DRV8323 auto-init/fault latch, LEDs, SC finalize, Flash, dbg.cmd).
    #[task(priority = 2, shared = [ctrl, snap, drv_snap], local = [drv])]
    async fn diagnostics_task(mut cx: diagnostics_task::Context) {
        let mut tick: u32 = 0;
        let mut fault_latched = false;
        let drv = cx.local.drv;

        loop {
            Mono::delay(100.millis()).await;
            tick = tick.wrapping_add(1);

            // Green heartbeat every 500 ms.
            if tick % 5 == 0 {
                board::toggle_led_green();
            }

            let snap = cx.shared.snap.lock(|s| *s);

            // Process one-shot requests & Live Expressions `dbg` bidirectional sync.
            let (cmd, dbg_mode, dbg_target) = unsafe {
                let pdbg = addr_of_mut!(dbg);
                let c = read_volatile(addr_of_mut!((*pdbg).cmd));
                if c != 0 {
                    write_volatile(addr_of_mut!((*pdbg).cmd), 0);
                }
                (
                    c,
                    read_volatile(addr_of_mut!((*pdbg).mode)),
                    read_volatile(addr_of_mut!((*pdbg).target)),
                )
            };

            let (
                do_enable,
                do_disable,
                do_clear_fault,
                do_save,
                do_default,
                do_reset,
                sc_req,
                params_for_c,
                mode_after_sync,
                target_after_sync,
            ) = cx.shared.ctrl.lock(|c| {
                if !c.sync_init {
                    c.last_dbg_mode = dbg_mode;
                    c.last_foc_mode = c.mode as u8;
                    c.last_dbg_target = dbg_target;
                    c.sync_init = true;
                }

                // dbg.cmd (1=Rs, 2=Ld, 3=Lq, 4=EncCal, 5=Save Flash, 6=Clear Fault, 7=Reset ISR max)
                match cmd {
                    1..=4 => {
                        c.mode = MotorMode::Voltage;
                        c.sc_start_req = cmd;
                    }
                    5 => c.save_flash_req = true,
                    6 => c.clear_fault_req = true,
                    7 => unsafe {
                        write_volatile(addr_of_mut!((*addr_of_mut!(dbg)).isr_cycles_max), 0);
                    },
                    8 => c.request_zero_angle(),
                    _ => {}
                }

                // Bidirectional sync: GUI changes override `dbg`; otherwise `dbg` edits drive FOC.
                let mut gui_mode_changed = false;
                if (c.mode as u8) != c.last_foc_mode {
                    c.last_foc_mode = c.mode as u8;
                    c.last_dbg_mode = c.mode as u8;
                    c.last_dbg_target = c.active_target();
                    gui_mode_changed = true;
                } else if dbg_mode != c.last_dbg_mode {
                    let req = MotorMode::from_u8(dbg_mode);
                    if c.mode_needs_lut(req) && c.params.enc_calibrated == 0 {
                        c.pending_mode_after_cal = req;
                        c.pending_target_after_cal = dbg_target;
                        c.mode = MotorMode::Voltage;
                        c.sc_start_req = 4;
                    } else {
                        c.pending_mode_after_cal = MotorMode::Disable;
                        c.set_mode(req, &snap);
                        if dbg_target != 0.0 {
                            c.apply_target(dbg_target);
                        }
                    }
                    c.last_foc_mode = c.mode as u8;
                    c.last_dbg_mode = c.mode as u8;
                    c.last_dbg_target = c.active_target();
                    gui_mode_changed = true;
                }

                if !gui_mode_changed {
                    if SC_ACTIVE.load(Ordering::Relaxed) {
                        if c.pending_mode_after_cal != MotorMode::Disable
                            && dbg_target != c.last_dbg_target
                        {
                            c.pending_target_after_cal = dbg_target;
                            c.last_dbg_target = dbg_target;
                        }
                    } else if dbg_target != c.last_dbg_target {
                        c.apply_target(dbg_target);
                        c.last_dbg_target = dbg_target;
                    } else {
                        c.last_dbg_target = c.active_target();
                    }
                }

                let en = c.pwm_enable_req;
                let dis = c.pwm_disable_req;
                let cf = c.clear_fault_req;
                let sv = c.save_flash_req;
                let ld = c.load_default_req;
                let rs = c.reset_req;
                let sc = c.sc_start_req;
                c.pwm_enable_req = false;
                c.pwm_disable_req = false;
                c.clear_fault_req = false;
                c.save_flash_req = false;
                c.load_default_req = false;
                c.reset_req = false;
                c.sc_start_req = 0;

                (
                    en,
                    dis,
                    cf,
                    sv,
                    ld,
                    rs,
                    sc,
                    c.params,
                    c.mode as u8,
                    c.last_dbg_target,
                )
            });

            unsafe {
                let pdbg = addr_of_mut!(dbg);
                write_volatile(addr_of_mut!((*pdbg).mode), mode_after_sync);
                write_volatile(addr_of_mut!((*pdbg).target), target_after_sync);
            }

            if do_reset {
                board::disable_pwm_coast();
                board::system_reset();
            }

            if do_clear_fault {
                drv.clear_faults();
                if !board::nfault_is_low() {
                    FAULT_TRIPPED.store(false, Ordering::Release);
                }
            }

            if do_disable {
                board::disable_pwm_coast();
            } else if do_enable {
                if drv.fault || board::nfault_is_low() {
                    drv.clear_faults();
                }
                if !board::nfault_is_low() {
                    FAULT_TRIPPED.store(false, Ordering::Release);
                    board::enable_pwm();
                }
            }

            // Auto-initialize DRV8323RS if 24V VM was switched on after MCU boot.
            if !drv.initialized && mode_after_sync == MotorMode::Disable as u8 && snap.vbus > 8.0 && tick % 10 == 0 {
                if drv.init().is_ok() {
                    FAULT_TRIPPED.store(false, Ordering::Release);
                }
            }

            // Fault-edge SPI1 register latch & active-low LED_R (PC13).
            let has_fault = board::nfault_is_low() || !drv.initialized;
            drv.fault = has_fault;
            if !has_fault {
                fault_latched = false;
                board::set_led_red(false);
            } else {
                if drv.initialized && !fault_latched {
                    fault_latched = true;
                    drv.read_faults();
                }
                board::set_led_red(true);
            }

            cx.shared.drv_snap.lock(|d| {
                d.drv_ok = drv.initialized as u8;
                d.drv_fault = drv.fault as u8;
                d.drv_err = drv.last_err;
                d.sdo_idle = drv.sdo_idle;
                d.fault1 = drv.fault1;
                d.fault2 = drv.fault2;
            });

            // Self-commissioning start (safe when SC_ACTIVE == false).
            if sc_req != 0 && !SC_ACTIVE.load(Ordering::Acquire) {
                unsafe { ffi::foc_c_set_params(&params_for_c) };
                let rc = unsafe {
                    match sc_req {
                        1 => ffi::foc_c_sc_start_rs(),
                        2 => ffi::foc_c_sc_start_ld(),
                        3 => ffi::foc_c_sc_start_lq(),
                        4 => ffi::foc_c_sc_start_cal_enc(),
                        _ => -1,
                    }
                };
                if rc == 0 {
                    board::enable_pwm();
                    SC_ACTIVE.store(true, Ordering::Release);
                } else {
                    cx.shared.ctrl.lock(|c| c.set_mode(MotorMode::Disable, &snap));
                }
            }

            // Self-commissioning finalization (9-tap circular LUT smoothing outside ISR).
            if SC_DONE_PENDING.swap(false, Ordering::AcqRel) {
                let mut rs = params_for_c.rs;
                let mut ld = params_for_c.ld;
                let mut lq = params_for_c.lq;
                let evt = unsafe { ffi::foc_c_sc_poll_finalize(&mut rs, &mut ld, &mut lq) };
                let mut updated = ffi::FocCParams::default();
                unsafe { ffi::foc_c_get_params(&mut updated) };
                cx.shared.ctrl.lock(|c| {
                    c.params.rs = rs;
                    c.params.ld = ld;
                    c.params.lq = lq;
                    c.params.enc_calibrated = updated.enc_calibrated;
                    c.params.enc_dir_reverse = updated.enc_dir_reverse;
                    if evt == 4 && c.pending_mode_after_cal != MotorMode::Disable {
                        let next_m = c.pending_mode_after_cal;
                        let next_t = c.pending_target_after_cal;
                        c.pending_mode_after_cal = MotorMode::Disable;
                        c.set_mode(next_m, &snap);
                        c.apply_target(next_t);
                        c.pwm_enable_req = true;
                    } else {
                        c.set_mode(MotorMode::Disable, &snap);
                        board::disable_pwm_coast();
                    }
                });
            }

            if do_default && !SC_ACTIVE.load(Ordering::Acquire) {
                unsafe { ffi::foc_c_default_config() };
                let mut def = ffi::FocCParams::default();
                unsafe { ffi::foc_c_get_params(&mut def) };
                cx.shared.ctrl.lock(|c| {
                    c.params = def;
                    c.sync_controllers();
                });
            }

            // Deferred Flash Sector 11 save (disable PWM coast first!).
            if do_save {
                board::disable_pwm_coast();
                if SC_ACTIVE.load(Ordering::Acquire) {
                    SC_ACTIVE.store(false, Ordering::Release);
                    unsafe { ffi::foc_c_sc_abort() };
                }
                let ok = unsafe {
                    ffi::foc_c_set_params(&params_for_c);
                    let ptr = ffi::foc_c_storage_ptr();
                    let sz = ffi::foc_c_storage_size() as usize;
                    let slice = core::slice::from_raw_parts(ptr, sz);
                    board::write_sector11(slice).is_ok()
                };
                SAVE_DONE_SIG.signal(if ok { 0 } else { -1 });
            }
        }
    }
}
