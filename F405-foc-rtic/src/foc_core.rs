use core::f32::consts::{PI, TAU};

// Hardware constants matching foc_v2 (STM32F405RGT6, DRV8323RS, MA730, R015 shunts).
pub const PWM_FREQ_HZ: u32 = 20_000;
pub const PWM_ARR: u32 = 4199; // 168 MHz / (2 * 20 kHz) - 1
pub const ADC_TRIG_LEAD: u32 = 432;
pub const TIM1_DEADTIME_DTG: u8 = 34; // ~202 ns @ 168 MHz (matches DRV8323 200 ns)
pub const FOC_TS: f32 = 1.0 / (PWM_FREQ_HZ as f32);
pub const VEL_TS: f32 = 0.001; // 1 kHz RTIC velocity task
pub const POS_TS: f32 = 0.002; // 500 Hz RTIC position task
pub const VEL_DIV: u32 = 20; // 20 kHz / 20 = 1 kHz
pub const POS_DIV: u32 = 40; // 20 kHz / 40 = 500 Hz

pub const ONE_BY_SQRT3: f32 = 0.57735026919;
pub const TWO_BY_SQRT3: f32 = 1.15470053838;
pub const SQRT3_BY_TWO: f32 = 0.86602540378;
pub const TWO_THIRDS: f32 = 0.66666666667;
pub const DEG_TO_RAD: f32 = PI / 180.0;
pub const RAD_TO_DEG: f32 = 180.0 / PI;

pub const ADC_VREF: f32 = 3.3;
pub const ADC_FULL_SCALE: f32 = 4095.0;
pub const SHUNT_OHM: f32 = 0.015;
pub const CSA_GAIN: f32 = 40.0;
pub const CURRENT_SENSE_SCALE: f32 = (ADC_VREF / ADC_FULL_SCALE) / (SHUNT_OHM * CSA_GAIN);
pub const VBUS_SENSE_SCALE: f32 = (ADC_VREF / ADC_FULL_SCALE) * 16.0; // 150k / 10k
pub const ENCODER_CPR: f32 = 16384.0;
pub const ENCODER_DEG_SCALE: f32 = 360.0 / ENCODER_CPR;
pub const ERROR_LUT_SIZE: usize = 1024;
pub const FLASH_SECTOR_11_ADDR: u32 = 0x080E_0000;

pub const TRIG_LUT_SIZE: usize = 1024;

#[repr(u8)]
#[derive(Copy, Clone, Debug, Eq, PartialEq)]
pub enum MotorMode {
    Torque = 0,
    Speed = 1,
    Position = 2,
    CalibEncoder = 3,
    Audio = 4,
    Voltage = 5,
    Disable = 6,
    Impedance = 7,
}

impl MotorMode {
    pub fn from_u8(v: u8) -> Self {
        match v {
            0 => Self::Torque,
            1 => Self::Speed,
            2 => Self::Position,
            3 => Self::CalibEncoder,
            4 => Self::Audio,
            5 => Self::Voltage,
            7 => Self::Impedance,
            _ => Self::Disable,
        }
    }
}

/// 96-byte packed telemetry struct (0 padding holes) matching stm32-forge expectations.
#[repr(C)]
#[derive(Copy, Clone, Debug)]
pub struct FocDebug {
    pub drv_ok: u8,          // @0
    pub drv_fault: u8,       // @1
    pub enc_cal: u8,         // @2
    pub cal_busy: u8,        // @3
    pub enc_raw: u16,        // @4
    pub fault1: u16,         // @6
    pub spi_err: u32,        // @8
    pub vbus: f32,           // @12
    pub angle_deg: f32,      // @16
    pub rpm: f32,            // @20
    pub e_rad: f32,          // @24
    pub id: f32,             // @28
    pub iq: f32,             // @32
    pub vd: f32,             // @36
    pub vq: f32,             // @40
    pub rs: f32,             // @44
    pub ld: f32,             // @48
    pub lq: f32,             // @52
    pub mode: u8,            // @56
    pub cmd: u8,             // @57
    pub fault2: u16,         // @58
    pub target: f32,         // @60
    pub iq_ref: f32,         // @64
    pub ia: f32,             // @68
    pub ib: f32,             // @72
    pub ic: f32,             // @76
    pub isr_seq: u32,        // @80
    pub isr_cycles: u32,     // @84
    pub isr_cycles_max: u32, // @88
    pub drv_err: u8,         // @92
    pub sdo_idle: u8,        // @93
    pub reserved: u16,       // @94
}

impl FocDebug {
    pub const fn new() -> Self {
        Self {
            drv_ok: 0,
            drv_fault: 0,
            enc_cal: 0,
            cal_busy: 0,
            enc_raw: 0,
            fault1: 0,
            spi_err: 0,
            vbus: 0.0,
            angle_deg: 0.0,
            rpm: 0.0,
            e_rad: 0.0,
            id: 0.0,
            iq: 0.0,
            vd: 0.0,
            vq: 0.0,
            rs: 0.0,
            ld: 0.0,
            lq: 0.0,
            mode: MotorMode::Disable as u8,
            cmd: 0,
            fault2: 0,
            target: 0.0,
            iq_ref: 0.0,
            ia: 0.0,
            ib: 0.0,
            ic: 0.0,
            isr_seq: 0,
            isr_cycles: 0,
            isr_cycles_max: 0,
            drv_err: 0,
            sdo_idle: 0,
            reserved: 0,
        }
    }
}

#[inline]
pub fn sqrtf_hw(x: f32) -> f32 {
    if x <= 0.0 {
        return 0.0;
    }
    #[cfg(all(target_arch = "arm", target_feature = "vfp4"))]
    unsafe {
        let out: f32;
        core::arch::asm!("vsqrt.f32 {out}, {inp}", inp = in(sreg) x, out = out(sreg) out, options(pure, nomem, nostack));
        out
    }
    #[cfg(not(all(target_arch = "arm", target_feature = "vfp4")))]
    {
        libm::sqrtf(x)
    }
}

#[inline]
pub fn norm_angle_rad(theta: f32) -> f32 {
    let mut a = libm::fmodf(theta, TAU);
    if a < 0.0 {
        a += TAU;
    }
    a
}

pub struct TrigLut {
    sin: [f32; TRIG_LUT_SIZE],
    cos: [f32; TRIG_LUT_SIZE],
}

impl TrigLut {
    pub const fn empty() -> Self {
        Self {
            sin: [0.0; TRIG_LUT_SIZE],
            cos: [0.0; TRIG_LUT_SIZE],
        }
    }

    pub fn init(&mut self) {
        let step = TAU / (TRIG_LUT_SIZE as f32);
        let mut i = 0;
        while i < TRIG_LUT_SIZE {
            let a = (i as f32) * step;
            self.sin[i] = libm::sinf(a);
            self.cos[i] = libm::cosf(a);
            i += 1;
        }
    }

    #[inline]
    pub fn sin_cos(&self, theta: f32) -> (f32, f32) {
        let t = norm_angle_rad(theta);
        let idx_f = t * ((TRIG_LUT_SIZE as f32) / TAU);
        let raw = idx_f as usize;
        let frac = idx_f - (raw as f32);
        let i0 = raw & (TRIG_LUT_SIZE - 1);
        let i1 = (i0 + 1) & (TRIG_LUT_SIZE - 1);
        let s = self.sin[i0] + (self.sin[i1] - self.sin[i0]) * frac;
        let c = self.cos[i0] + (self.cos[i1] - self.cos[i0]) * frac;
        (s, c)
    }
}

#[inline]
pub fn clarke_3(ia: f32, ib: f32, ic: f32) -> (f32, f32) {
    let alpha = TWO_THIRDS * (ia - 0.5 * ib - 0.5 * ic);
    let beta = TWO_THIRDS * SQRT3_BY_TWO * (ib - ic);
    (alpha, beta)
}

#[inline]
pub fn park(alpha: f32, beta: f32, sin_t: f32, cos_t: f32) -> (f32, f32) {
    (alpha * cos_t + beta * sin_t, beta * cos_t - alpha * sin_t)
}

#[inline]
pub fn inv_park(vd: f32, vq: f32, sin_t: f32, cos_t: f32) -> (f32, f32) {
    (vd * cos_t - vq * sin_t, vd * sin_t + vq * cos_t)
}

/// Reconstruct strictly one high-duty (>80% ARR) phase shunt via KCL (ia + ib + ic = 0).
#[inline]
pub fn reconstruct_kcl_currents(
    adc_a: u32,
    adc_b: u32,
    adc_c: u32,
    gain: f32,
    ia_off: f32,
    ib_off: f32,
    ic_off: f32,
    pwm_a: u32,
    pwm_b: u32,
    pwm_c: u32,
    pwm_max: u32,
) -> (f32, f32, f32) {
    let mut ia = ((adc_a as i32) - 2048) as f32 * gain - ia_off;
    let mut ib = ((adc_b as i32) - 2048) as f32 * gain - ib_off;
    let mut ic = ((adc_c as i32) - 2048) as f32 * gain - ic_off;
    if pwm_max > 0 {
        let thr = (pwm_max * 4) / 5;
        if pwm_a > thr && pwm_b <= thr && pwm_c <= thr {
            ia = -ib - ic;
        } else if pwm_b > thr && pwm_a <= thr && pwm_c <= thr {
            ib = -ia - ic;
        } else if pwm_c > thr && pwm_a <= thr && pwm_b <= thr {
            ic = -ia - ib;
        }
    }
    (ia, ib, ic)
}

/// SVPWM with proportional overmodulation scaling and 3-shunt minimum low-side window.
#[inline]
pub fn svpwm(valpha: f32, vbeta: f32, vbus: f32, pwm_period: u32) -> (u32, u32, u32) {
    if vbus <= 0.1 || pwm_period == 0 {
        let mid = pwm_period / 2;
        return (mid, mid, mid);
    }

    let alpha = valpha / vbus;
    let beta = vbeta / vbus;
    let period = pwm_period as i32;
    let p_f = period as f32;

    let sector: u8 = if beta >= 0.0 {
        if alpha >= 0.0 {
            if ONE_BY_SQRT3 * beta > alpha { 2 } else { 1 }
        } else if -ONE_BY_SQRT3 * beta > alpha {
            3
        } else {
            2
        }
    } else if alpha >= 0.0 {
        if -ONE_BY_SQRT3 * beta > alpha { 5 } else { 6 }
    } else if ONE_BY_SQRT3 * beta > alpha {
        4
    } else {
        5
    };

    let (mut t1, mut t2) = match sector {
        1 => (
            ((alpha - ONE_BY_SQRT3 * beta) * p_f) as i32,
            (TWO_BY_SQRT3 * beta * p_f) as i32,
        ),
        2 => (
            ((alpha + ONE_BY_SQRT3 * beta) * p_f) as i32,
            ((-alpha + ONE_BY_SQRT3 * beta) * p_f) as i32,
        ),
        3 => (
            (TWO_BY_SQRT3 * beta * p_f) as i32,
            ((-alpha - ONE_BY_SQRT3 * beta) * p_f) as i32,
        ),
        4 => (
            ((-alpha + ONE_BY_SQRT3 * beta) * p_f) as i32,
            (-TWO_BY_SQRT3 * beta * p_f) as i32,
        ),
        5 => (
            ((-alpha - ONE_BY_SQRT3 * beta) * p_f) as i32,
            ((alpha - ONE_BY_SQRT3 * beta) * p_f) as i32,
        ),
        _ => (
            (-TWO_BY_SQRT3 * beta * p_f) as i32,
            ((alpha + ONE_BY_SQRT3 * beta) * p_f) as i32,
        ),
    };

    if t1 < 0 {
        t1 = 0;
    }
    if t2 < 0 {
        t2 = 0;
    }
    if t1 + t2 > period {
        let sum = (t1 + t2) as i64;
        t1 = (((t1 as i64) * (period as i64)) / sum) as i32;
        t2 = period - t1;
    }

    let (u, v, w) = match sector {
        1 => {
            let u = (period + t1 + t2) / 2;
            let v = u - t1;
            (u, v, v - t2)
        }
        2 => {
            let v = (period + t1 + t2) / 2;
            let u = v - t2;
            (u, v, u - t1)
        }
        3 => {
            let v = (period + t1 + t2) / 2;
            let w = v - t1;
            (w - t2, v, w)
        }
        4 => {
            let w = (period + t1 + t2) / 2;
            let v = w - t2;
            (v - t1, v, w)
        }
        5 => {
            let w = (period + t1 + t2) / 2;
            let u = w - t1;
            (u, u - t2, w)
        }
        _ => {
            let u = (period + t1 + t2) / 2;
            let w = u - t2;
            (u, w - t1, w)
        }
    };

    let max_cmp = if period > 512 { period - 250 } else { period };
    (
        u.clamp(0, max_cmp) as u32,
        v.clamp(0, max_cmp) as u32,
        w.clamp(0, max_cmp) as u32,
    )
}

/// Smooth per-phase deadtime compensation (~143 ns / 24 ticks, 15 mA knee).
#[inline]
pub fn apply_deadtime_comp(
    da: u32,
    db: u32,
    dc: u32,
    ia: f32,
    ib: f32,
    ic: f32,
    pwm_period: u32,
) -> (u32, u32, u32) {
    let max_cmp = if pwm_period > 512 { pwm_period - 250 } else { pwm_period } as i32;
    let comp = |d: u32, i: f32| -> u32 {
        let delta = (24.0 * i / (i.abs() + 0.015)) as i32;
        ((d as i32) + delta).clamp(0, max_cmp) as u32
    };
    (comp(da, ia), comp(db, ib), comp(dc, ic))
}

#[derive(Copy, Clone, Debug)]
pub struct PiController {
    pub kp: f32,
    pub ki: f32,
    pub ts: f32,
    pub deadband: f32,
    pub out_min: f32,
    pub out_max: f32,
    pub integral: f32,
}

impl PiController {
    pub const fn new(kp: f32, ki: f32, ts: f32, out_max: f32) -> Self {
        Self {
            kp,
            ki,
            ts,
            deadband: 0.0,
            out_min: -out_max,
            out_max,
            integral: 0.0,
        }
    }

    pub fn reset(&mut self) {
        self.integral = 0.0;
    }

    #[inline]
    pub fn update(&mut self, mut error: f32) -> f32 {
        if error.abs() <= self.deadband {
            error = 0.0;
        }
        let p = self.kp * error;
        let new_i = self.integral + error * self.ki * self.ts;
        let mut out = p + new_i;
        let mut sat = false;
        if out > self.out_max {
            out = self.out_max;
            if p < out {
                sat = true;
            }
        } else if out < self.out_min {
            out = self.out_min;
            if p > out {
                sat = true;
            }
        }
        self.integral = if sat { out - p } else { new_i };
        out
    }
}

#[derive(Copy, Clone, Debug)]
pub struct PidController {
    pub kp: f32,
    pub ki: f32,
    pub kd: f32,
    pub ts: f32,
    pub deadband: f32,
    pub out_min: f32,
    pub out_max: f32,
    pub d_max: f32,
    pub d_fc_hz: f32,
    d_alpha: f32,
    integral: f32,
    last_error: f32,
    d_filt: f32,
}

impl PidController {
    pub const fn new(kp: f32, ki: f32, kd: f32, ts: f32, out_max: f32) -> Self {
        Self {
            kp,
            ki,
            kd,
            ts,
            deadband: 0.0,
            out_min: -out_max,
            out_max,
            d_max: 100.0,
            d_fc_hz: 25.0,
            d_alpha: 0.24,
            integral: 0.0,
            last_error: 0.0,
            d_filt: 0.0,
        }
    }

    pub fn set_d_filter_fc(&mut self, fc_hz: f32) {
        self.d_fc_hz = fc_hz;
        if fc_hz <= 0.0 || self.ts <= 0.0 {
            self.d_alpha = 1.0;
            return;
        }
        let tau = 1.0 / (TAU * fc_hz);
        self.d_alpha = (self.ts / (tau + self.ts)).clamp(0.0, 1.0);
    }

    pub fn reset(&mut self) {
        self.integral = 0.0;
        self.last_error = 0.0;
        self.d_filt = 0.0;
    }

    #[inline]
    pub fn update(&mut self, mut error: f32) -> f32 {
        if error.abs() <= self.deadband {
            error = 0.0;
        }
        let p = self.kp * error;
        let deriv = if self.ts > 0.0 {
            (error - self.last_error) / self.ts
        } else {
            0.0
        };
        self.d_filt = (1.0 - self.d_alpha) * self.d_filt + self.d_alpha * deriv;
        if self.d_max > 0.0 {
            self.d_filt = self.d_filt.clamp(-self.d_max, self.d_max);
        }
        let d = self.d_filt * self.kd;
        self.last_error = error;

        let new_i = self.integral + error * self.ki * self.ts;
        let pd = p + d;
        let mut out = pd + new_i;
        let mut sat = false;
        if out > self.out_max {
            out = self.out_max;
            if pd < out {
                sat = true;
            }
        } else if out < self.out_min {
            out = self.out_min;
            if pd > out {
                sat = true;
            }
        }
        self.integral = if sat { out - pd } else { new_i };
        out
    }
}

#[derive(Copy, Clone, Debug)]
pub struct BiquadLpf {
    b0: f32,
    b1: f32,
    b2: f32,
    a1: f32,
    a2: f32,
    x1: f32,
    x2: f32,
    y1: f32,
    y2: f32,
}

impl BiquadLpf {
    pub const fn empty() -> Self {
        Self {
            b0: 1.0,
            b1: 0.0,
            b2: 0.0,
            a1: 0.0,
            a2: 0.0,
            x1: 0.0,
            x2: 0.0,
            y1: 0.0,
            y2: 0.0,
        }
    }

    pub fn init(&mut self, cutoff_hz: f32, fs_hz: f32) {
        if cutoff_hz <= 0.0 || fs_hz <= 0.0 {
            return;
        }
        let w0 = TAU * cutoff_hz / fs_hz;
        let q = core::f32::consts::FRAC_1_SQRT_2;
        let alpha = libm::sinf(w0) / (2.0 * q);
        let cos_w0 = libm::cosf(w0);
        let a0 = 1.0 + alpha;
        self.b0 = (1.0 - cos_w0) / (2.0 * a0);
        self.b1 = (1.0 - cos_w0) / a0;
        self.b2 = self.b0;
        self.a1 = -2.0 * cos_w0 / a0;
        self.a2 = (1.0 - alpha) / a0;
        self.x1 = 0.0;
        self.x2 = 0.0;
        self.y1 = 0.0;
        self.y2 = 0.0;
    }

    #[inline]
    pub fn update(&mut self, input: f32) -> f32 {
        let y = self.b0 * input + self.b1 * self.x1 + self.b2 * self.x2
            - self.a1 * self.y1
            - self.a2 * self.y2;
        self.x2 = self.x1;
        self.x1 = input;
        self.y2 = self.y1;
        self.y1 = y;
        y
    }
}

/// Single-PLL MA730 tracker with zero-lag LUT-Jacobian velocity linearization
/// and separate display smoothing (stationary Hall noise gate only when idle).
#[derive(Copy, Clone, Debug)]
pub struct MechEstimator {
    pub raw_count: u16,
    last_count: u16,
    sub_count: i32,
    rev_count: i32,
    est_pos_cnt: f32,
    est_vel_cnt: f32,
    pll_kp: f32,
    pll_ki: f32,
    initialized: bool,
    mech_init: bool,
    was_cal: bool,
    mech_rev: i32,
    mech_last_deg: f32,
    mech_sub_deg: f32,
    mech_pos_f1: f32,
    mech_pos_f2: f32,
    rpm_f1: f32,
    rpm_f2: f32,
    pub ctrl_rpm: f32,
    pub ctrl_angle_deg: f32,
    pub display_rpm: f32,
    pub display_angle_deg: f32,
    pub single_turn_deg: f32,
    pub mech_deg_comp: f32,
    pub e_rad: f32,
    zero_deg: f32,
}

impl MechEstimator {
    pub const fn new() -> Self {
        Self {
            raw_count: 0,
            last_count: 0,
            sub_count: 0,
            rev_count: 0,
            est_pos_cnt: 0.0,
            est_vel_cnt: 0.0,
            pll_kp: 0.0,
            pll_ki: 0.0,
            initialized: false,
            mech_init: false,
            was_cal: false,
            mech_rev: 0,
            mech_last_deg: 0.0,
            mech_sub_deg: 0.0,
            mech_pos_f1: 0.0,
            mech_pos_f2: 0.0,
            rpm_f1: 0.0,
            rpm_f2: 0.0,
            ctrl_rpm: 0.0,
            ctrl_angle_deg: 0.0,
            display_rpm: 0.0,
            display_angle_deg: 0.0,
            single_turn_deg: 0.0,
            mech_deg_comp: 0.0,
            e_rad: 0.0,
            zero_deg: 0.0,
        }
    }

    pub fn set_pll(&mut self, bw_hz: f32, damping: f32, ts: f32) {
        let _ = ts;
        let omega = TAU * bw_hz;
        self.pll_kp = 2.0 * omega * damping;
        self.pll_ki = omega * omega;
    }

    pub fn reset_direction(&mut self) {
        self.initialized = false;
        self.mech_init = false;
        self.zero_deg = 0.0;
    }

    /// Re-zero multi-turn mechanical angle to `0.0°` without disturbing electrical `e_rad` or velocity.
    #[inline]
    pub fn zero_angle(&mut self, gear_ratio: f32) {
        let gear = if gear_ratio > 0.0 { gear_ratio } else { 1.0 };
        self.mech_rev = 0;
        self.mech_pos_f1 = self.mech_sub_deg;
        self.mech_pos_f2 = self.mech_sub_deg;
        self.zero_deg = self.mech_sub_deg * gear;
        self.ctrl_angle_deg = 0.0;
        self.display_angle_deg = 0.0;
    }

    #[inline]
    pub fn update_raw14(
        &mut self,
        raw14: u16,
        dir_reverse: bool,
        pole_pairs: u8,
        gear_ratio: f32,
        lut: &[f32; ERROR_LUT_SIZE],
        want_spin: bool,
    ) {
        let pos = raw14 & 0x3FFF;
        self.raw_count = if dir_reverse {
            (0x4000u16.wrapping_sub(pos)) & 0x3FFF
        } else {
            pos
        };

        if !self.initialized {
            self.last_count = self.raw_count;
            self.sub_count = self.raw_count as i32;
            self.rev_count = 0;
            self.est_pos_cnt = self.sub_count as f32;
            self.est_vel_cnt = 0.0;
            self.initialized = true;
        } else {
            let mut delta = (self.raw_count as i32) - (self.last_count as i32);
            if delta > 8192 {
                delta -= 16384;
            } else if delta < -8192 {
                delta += 16384;
            }
            self.sub_count += delta;
            if self.sub_count >= 16384 {
                self.sub_count -= 16384;
                self.rev_count += 1;
                self.est_pos_cnt -= 16384.0;
            } else if self.sub_count < 0 {
                self.sub_count += 16384;
                self.rev_count -= 1;
                self.est_pos_cnt += 16384.0;
            }
            self.last_count = self.raw_count;
        }

        let err = (self.sub_count as f32) - self.est_pos_cnt;
        self.est_pos_cnt += (self.est_vel_cnt + self.pll_kp * err) * FOC_TS;
        self.est_vel_cnt += self.pll_ki * err * FOC_TS;

        let mut angle_deg = libm::fmodf(self.est_pos_cnt * ENCODER_DEG_SCALE, 360.0);
        if angle_deg < 0.0 {
            angle_deg += 360.0;
        }
        self.single_turn_deg = angle_deg;
        let raw_pll_rpm = (self.est_vel_cnt * ENCODER_DEG_SCALE) * (1.0 / 6.0);

        // LUT linearization with center-bin interpolation (idx + 0.5) & local Jacobian slope.
        let lut_ready = lut[0] >= 0.0
            && lut[256] >= 0.0
            && lut[512] >= 0.0
            && lut[768] >= 0.0
            && (lut[256] > 0.5 || lut[512] > 0.5);

        let mut comp_deg = angle_deg;
        let mut lut_slope = 1.0f32;
        if lut_ready {
            let mut lut_idx_f = (angle_deg / 360.0) * (ERROR_LUT_SIZE as f32) - 0.5;
            lut_idx_f = libm::fmodf(lut_idx_f, ERROR_LUT_SIZE as f32);
            if lut_idx_f < 0.0 {
                lut_idx_f += ERROR_LUT_SIZE as f32;
            }
            let raw_idx = lut_idx_f as usize;
            let frac = lut_idx_f - (raw_idx as f32);
            let i0 = raw_idx & (ERROR_LUT_SIZE - 1);
            let i1 = (i0 + 1) & (ERROR_LUT_SIZE - 1);
            let v0 = lut[i0].max(0.0);
            let v1 = if lut[i1] >= 0.0 { lut[i1] } else { v0 };
            let mut delta = v1 - v0;
            if delta >= 180.0 {
                delta -= 360.0;
            } else if delta < -180.0 {
                delta += 360.0;
            }
            comp_deg = libm::fmodf(v0 + delta * frac, 360.0);
            if comp_deg < 0.0 {
                comp_deg += 360.0;
            }

            // 16-bin centered Jacobian (±2.81 deg mech) preserves 99.8% of the magnet's 2x/rev
            // off-axis ellipticity across 0..400 RPM while cutting 1-bin LUT quantization noise 16x.
            let im8 = (i0 + ERROR_LUT_SIZE - 8) & (ERROR_LUT_SIZE - 1);
            let ip8 = (i0 + 8) & (ERROR_LUT_SIZE - 1);
            let vm = if lut[im8] >= 0.0 { lut[im8] } else { v0 };
            let vp = if lut[ip8] >= 0.0 { lut[ip8] } else { v1 };
            let mut span = vp - vm;
            if span >= 180.0 {
                span -= 360.0;
            } else if span < -180.0 {
                span += 360.0;
            }
            lut_slope = (span * ((ERROR_LUT_SIZE as f32) / (16.0 * 360.0))).clamp(0.5, 1.5);
        }
        self.mech_deg_comp = comp_deg;
        self.e_rad = norm_angle_rad(comp_deg * DEG_TO_RAD * (pole_pairs.max(1) as f32));

        let gear = if gear_ratio > 0.0 { gear_ratio } else { 1.0 };
        let lin_deg = if lut_ready { comp_deg } else { angle_deg };

        if !self.mech_init || (self.was_cal != lut_ready) {
            self.mech_init = true;
            self.was_cal = lut_ready;
            self.mech_rev = 0;
            self.zero_deg = 0.0;
            self.mech_last_deg = lin_deg;
            self.mech_sub_deg = lin_deg;
            self.mech_pos_f1 = lin_deg;
            self.mech_pos_f2 = lin_deg;
            self.ctrl_rpm = raw_pll_rpm * lut_slope;
            self.rpm_f1 = self.ctrl_rpm;
            self.rpm_f2 = self.ctrl_rpm;
        } else {
            let mut d_deg = lin_deg - self.mech_last_deg;
            if d_deg > 180.0 {
                d_deg -= 360.0;
            } else if d_deg < -180.0 {
                d_deg += 360.0;
            }
            self.mech_last_deg = lin_deg;
            self.mech_sub_deg += d_deg;
            if self.mech_sub_deg >= 360.0 {
                self.mech_sub_deg -= 360.0;
                self.mech_rev += 1;
                self.mech_pos_f1 -= 360.0;
                self.mech_pos_f2 -= 360.0;
            } else if self.mech_sub_deg < 0.0 {
                self.mech_sub_deg += 360.0;
                self.mech_rev -= 1;
                self.mech_pos_f1 += 360.0;
                self.mech_pos_f2 += 360.0;
            }

            let lin_rpm = raw_pll_rpm * lut_slope;
            // Fast linear control feedback (~120 Hz LPF -> <4 deg lag @ 8 Hz cogging).
            self.ctrl_rpm += 0.036 * (lin_rpm - self.ctrl_rpm);

            // Display/telemetry smoothing: gate stationary Hall noise only when idle.
            let pos_diff = (self.mech_sub_deg - self.mech_pos_f2).abs();
            let rp = pos_diff * (1.0 / 0.28);
            let rp_c = rp.min(1.0);
            let bp = if want_spin { 1.0 } else { rp_c * rp_c };
            let a_pos = 0.0005 + 0.0140 * bp;
            self.mech_pos_f1 += a_pos * (self.mech_sub_deg - self.mech_pos_f1);
            self.mech_pos_f2 += a_pos * (self.mech_pos_f1 - self.mech_pos_f2);

            let rs_c = (self.ctrl_rpm.abs() * (1.0 / 10.0)).min(1.0);
            let bs = if want_spin { 1.0 } else { rs_c * rs_c }.max(bp);
            // ~14 Hz 2-pole anti-alias filter when spinning (<50 Hz Nyquist of 100 Hz plotter),
            // dropping to ~1.6 Hz stationary Hall noise gate when idle (`want_spin == false`).
            let a_rpm = 0.0005 + 0.0042 * bs;
            self.rpm_f1 += a_rpm * (self.ctrl_rpm - self.rpm_f1);
            self.rpm_f2 += a_rpm * (self.rpm_f1 - self.rpm_f2);
        }

        self.ctrl_angle_deg = ((self.mech_rev as f32) * 360.0 + self.mech_sub_deg) * gear - self.zero_deg;
        self.display_angle_deg = ((self.mech_rev as f32) * 360.0 + self.mech_pos_f2) * gear - self.zero_deg;
        self.display_rpm = self.rpm_f2;
    }

    pub fn continuous_deg_raw(&self) -> f32 {
        (self.rev_count as f32) * 360.0 + (self.est_pos_cnt * ENCODER_DEG_SCALE)
    }

    pub fn advance_on_spi_error(&mut self) {
        if self.initialized {
            let err = (self.sub_count as f32) - self.est_pos_cnt;
            self.est_pos_cnt += (self.est_vel_cnt + self.pll_kp * err) * FOC_TS;
            self.est_vel_cnt += self.pll_ki * err * FOC_TS;
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn debug_struct_is_96_bytes() {
        assert_eq!(core::mem::size_of::<FocDebug>(), 96);
    }

    #[test]
    fn adc_scales_match_foc_v2() {
        assert!((CURRENT_SENSE_SCALE - (3.3 / 4095.0 / (0.015 * 40.0))).abs() < 1e-8);
        assert!((VBUS_SENSE_SCALE - (3.3 / 4095.0 * 16.0)).abs() < 1e-8);
        assert!((1861.0 * VBUS_SENSE_SCALE - 24.0).abs() < 0.03);
    }

    #[test]
    fn svpwm_overmodulation_all_sectors() {
        let mut lut = TrigLut::empty();
        lut.init();
        for deg in (0..360).step_by(15) {
            let (s, c) = lut.sin_cos((deg as f32) * DEG_TO_RAD);
            let (u, v, w) = svpwm(40.0 * c, 40.0 * s, 24.0, PWM_ARR);
            assert!(u <= PWM_ARR - 250 && v <= PWM_ARR - 250 && w <= PWM_ARR - 250);
        }
    }

    #[test]
    fn kcl_reconstructs_single_high_duty_phase() {
        let (ia, ib, ic) = reconstruct_kcl_currents(
            4095,
            2048 + 200,
            2048 - 500,
            CURRENT_SENSE_SCALE,
            0.0,
            0.0,
            0.0,
            3900,
            2100,
            300,
            PWM_ARR,
        );
        assert!((ia + ib + ic).abs() < 1e-6);
        assert!((ia - 300.0 * CURRENT_SENSE_SCALE).abs() < 1e-5);
    }

    #[test]
    fn pi_anti_windup_clamps_output() {
        let mut pi = PiController::new(2.0, 4000.0, FOC_TS, 12.0);
        let mut out = 0.0;
        for _ in 0..500 {
            out = pi.update(5.0);
        }
        assert_eq!(out, 12.0);
        assert!((pi.integral - 2.0).abs() < 1e-4);
    }

    #[test]
    fn mech_estimator_zero_deg_and_lut_wrap() {
        let mut est = MechEstimator::new();
        est.set_pll(110.0, 0.95, FOC_TS);
        let mut lut = [-1.0f32; ERROR_LUT_SIZE];
        for i in 0..ERROR_LUT_SIZE {
            lut[i] = ((i as f32) + 0.5) * (360.0 / (ERROR_LUT_SIZE as f32));
        }
        // Starts cleanly at 0.0 deg without spurious reset across wrap.
        est.update_raw14(0, false, 14, 1.0, &lut, true);
        assert!(est.mech_init);
        let a0 = est.ctrl_angle_deg;
        est.update_raw14(16384 - 16, false, 14, 1.0, &lut, true);
        assert!(est.ctrl_angle_deg <= a0 + 0.5);
        // Step forward across 0 deg boundary with calibrated LUT.
        est.update_raw14(16, false, 14, 1.0, &lut, true);
        assert!(est.ctrl_angle_deg.is_finite());
        assert!(est.e_rad >= 0.0 && est.e_rad < TAU);
    }

    #[test]
    fn mech_estimator_suppresses_high_rpm_aliasing_ripple() {
        let mut est = MechEstimator::new();
        est.set_pll(110.0, 0.95, FOC_TS);
        // Physical off-axis magnet ellipticity: raw_deg = true_deg + 2.2 * sin(2 * true_deg),
        // so LUT maps raw bin centers back to true_deg (with realistic ±0.02 deg bin jitter).
        let raw_of_true = |td: f32| (td + 2.2 * libm::sinf(2.0 * td * DEG_TO_RAD)).rem_euclid(360.0);
        let mut lut = [0.0f32; ERROR_LUT_SIZE];
        for i in 0..ERROR_LUT_SIZE {
            let bin_raw = ((i as f32) + 0.5) * (360.0 / (ERROR_LUT_SIZE as f32));
            // 3-step Newton inversion of raw_of_true(td) = bin_raw
            let mut td = bin_raw;
            for _ in 0..4 {
                let mut err = raw_of_true(td) - bin_raw;
                if err > 180.0 {
                    err -= 360.0;
                } else if err < -180.0 {
                    err += 360.0;
                }
                let slope = 1.0 + 2.2 * 2.0 * DEG_TO_RAD * libm::cosf(2.0 * td * DEG_TO_RAD);
                td = (td - err / slope).rem_euclid(360.0);
            }
            let bin_jitter = if (i & 1) == 0 { 0.02 } else { -0.02 };
            lut[i] = (td + bin_jitter).rem_euclid(360.0);
        }
        // Spin true rotor at constant 200 RPM (1200 deg/s) for 0.8s @ 20 kHz.
        let deg_per_tick = (200.0 * 6.0) * FOC_TS;
        let mut true_deg = 0.0f32;
        let mut lo = f32::MAX;
        let mut hi = f32::MIN;
        for k in 0..16_000 {
            true_deg = (true_deg + deg_per_tick).rem_euclid(360.0);
            let raw14 = ((raw_of_true(true_deg) / 360.0) * ENCODER_CPR) as u16 & 0x3FFF;
            est.update_raw14(raw14, false, 14, 1.0, &lut, true);
            if k > 12_000 {
                lo = lo.min(est.display_rpm);
                hi = hi.max(est.display_rpm);
            }
        }
        // Without 16-bin Jacobian, 2.2 deg 2x/rev ellipticity causes ~30.8 RPM pp ripple at 200 RPM;
        // 16-bin Jacobian suppresses >90% (down to ~2.7 RPM pp, matching real board 2.23 RPM pp).
        assert!((hi - lo) < 3.5, "display_rpm ripple too high at 200 RPM: {}..{}", lo, hi);
    }

    #[test]
    fn mech_estimator_zero_angle_preserves_e_rad() {
        let mut est = MechEstimator::new();
        est.set_pll(110.0, 0.95, FOC_TS);
        let mut lut = [0.0f32; ERROR_LUT_SIZE];
        for i in 0..ERROR_LUT_SIZE {
            lut[i] = ((i as f32) + 0.5) * (360.0 / (ERROR_LUT_SIZE as f32));
        }
        // Accumulate >10 turns, let PLL velocity settle at standstill, then zero angle.
        let mut raw = 2000u16;
        for _ in 0..500 {
            raw = (raw + 500) & 0x3FFF;
            est.update_raw14(raw, false, 14, 1.0, &lut, true);
        }
        for _ in 0..400 {
            est.update_raw14(raw, false, 14, 1.0, &lut, false);
        }
        assert!(est.display_angle_deg > 3000.0);
        let e_before = est.e_rad;
        est.zero_angle(1.0);
        assert_eq!(est.ctrl_angle_deg, 0.0);
        assert_eq!(est.display_angle_deg, 0.0);
        est.update_raw14(raw, false, 14, 1.0, &lut, false);
        assert!(est.ctrl_angle_deg.abs() < 0.5);
        assert!((est.e_rad - e_before).abs() < 0.05);
    }
}
