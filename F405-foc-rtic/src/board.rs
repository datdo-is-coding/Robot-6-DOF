//! Hardware abstraction for `foc_v2` (STM32F405RGT6, DRV8323RS, MA730, R015 shunts).
//! Motor-control peripherals use verified RM0090 register layouts matching `F405-foc`.

use core::ptr::{read_volatile, write_volatile};

use embassy_stm32::pac;
use embassy_stm32::rcc::{
    AHBPrescaler, APBPrescaler, Hse, HseMode, Pll, PllMul, PllPDiv, PllPreDiv, PllQDiv, PllSource,
    Sysclk,
};
use embassy_stm32::time::Hertz;

use foc_rtic::foc_core::{ADC_TRIG_LEAD, FLASH_SECTOR_11_ADDR, PWM_ARR, TIM1_DEADTIME_DTG};

// RCC register offsets from pac::RCC (0x4002_3800)
const RCC_AHB1ENR: usize = 0x30;
const RCC_APB1ENR: usize = 0x40;
const RCC_APB2ENR: usize = 0x44;

// TIM1 register offsets from pac::TIM1 (0x4001_0000)
const TIM_CR1: usize = 0x00;
const TIM_CR2: usize = 0x04;
const TIM_EGR: usize = 0x14;
const TIM_CCMR1: usize = 0x18;
const TIM_CCMR2: usize = 0x1C;
const TIM_CCER: usize = 0x20;
const TIM_PSC: usize = 0x28;
const TIM_ARR: usize = 0x2C;
const TIM_RCR: usize = 0x30;
const TIM_CCR1: usize = 0x34;
const TIM_CCR2: usize = 0x38;
const TIM_CCR3: usize = 0x3C;
const TIM_CCR4: usize = 0x40;
const TIM_BDTR: usize = 0x44;

// ADC1 register offsets from pac::ADC1 (0x4001_2000)
const ADC_SR: usize = 0x00;
const ADC_CR1: usize = 0x04;
const ADC_CR2: usize = 0x08;
const ADC_SMPR2: usize = 0x10;
const ADC_JSQR: usize = 0x38;
const ADC_JDR1: usize = 0x3C;
const ADC_JDR2: usize = 0x40;
const ADC_JDR3: usize = 0x44;
const ADC_JDR4: usize = 0x48;
const ADC_CCR: usize = 0x304;

// SPI register offsets from pac::SPI1 / pac::SPI3
const SPI_CR1: usize = 0x00;
const SPI_CR2: usize = 0x04;
const SPI_SR: usize = 0x08;
const SPI_DR: usize = 0x0C;

const SPI_SR_RXNE: u32 = 1 << 0;
const SPI_SR_BSY: u32 = 1 << 7;

// FLASH register offsets from pac::FLASH (0x4002_3C00)
const FLASH_KEYR: usize = 0x04;
const FLASH_SR: usize = 0x0C;
const FLASH_CR: usize = 0x10;
const FLASH_ERR_FLAGS: u32 = 0x00F3; // EOP|OPERR|WRPERR|PGAERR|PGPERR|PGSERR
const FLASH_SR_BSY: u32 = 1 << 16;
const FLASH_CR_PG: u32 = 1 << 0;
const FLASH_CR_SER: u32 = 1 << 1;
const FLASH_CR_SNB_11: u32 = 11 << 3;
const FLASH_CR_PSIZE_X32: u32 = 2 << 8;
const FLASH_CR_STRT: u32 = 1 << 16;
const FLASH_CR_LOCK: u32 = 1 << 31;

// DWT / CoreDebug registers (ARMv7-M architecture)
const DEMCR_ADDR: *mut u32 = 0xE000_EDFC as *mut u32;
const DWT_CTRL_ADDR: *mut u32 = 0xE000_1000 as *mut u32;
const DWT_CYCCNT_ADDR: *mut u32 = 0xE000_1004 as *mut u32;

// TIM1_CCER bits: CC1E(0), CC1NE(2), CC2E(4), CC2NE(6), CC3E(8), CC3NE(10), CC4E(12)
const TIM1_CCER_ALL_ON: u32 = 0x1555;
const TIM1_CCER_CH4_ONLY: u32 = 1 << 12;
const TIM1_BDTR_OSSI: u32 = 1 << 10;
const TIM1_BDTR_OSSR: u32 = 1 << 11;
const TIM1_BDTR_MOE: u32 = 1 << 15;

// GPIO pin masks
const PIN_DRV_CS: u32 = 1 << 10; // PC10
const PIN_EN_GATE: u32 = 1 << 9; // PC9
const PIN_CSA_CAL: u32 = 1 << 4; // PC4
const PIN_LED_R: u32 = 1 << 13; // PC13 (active-low)
const PIN_LED_G: u32 = 1 << 14; // PC14 (active-low)
const PIN_NFAULT: usize = 11; // PB11
const PIN_HALL_CS: u32 = 1 << 15; // PA15
const PIN_ENC2_CS: u32 = 1 << 12; // PB12

pub const TIM2_CLOCK_HZ: u32 = 84_000_000; // APB1=42 MHz (DIV4) -> TIM2 x2

#[inline]
unsafe fn reg_r(base: *mut (), off: usize) -> u32 {
    unsafe { read_volatile((base as usize + off) as *const u32) }
}

#[inline]
unsafe fn reg_w(base: *mut (), off: usize, val: u32) {
    unsafe { write_volatile((base as usize + off) as *mut u32, val) }
}

/// 8 MHz HSE -> 168 MHz SYSCLK, 48 MHz USB (PLLQ=7), APB1=42 MHz, APB2=84 MHz.
pub fn clock_config() -> embassy_stm32::Config {
    let mut cfg = embassy_stm32::Config::default();
    cfg.rcc.hsi = false;
    cfg.rcc.hse = Some(Hse {
        freq: Hertz(8_000_000),
        mode: HseMode::Oscillator,
    });
    cfg.rcc.pll_src = PllSource::HSE;
    cfg.rcc.pll = Some(Pll {
        prediv: PllPreDiv::DIV4,
        mul: PllMul::MUL168,
        divp: Some(PllPDiv::DIV2),
        divq: Some(PllQDiv::DIV7),
        divr: None,
    });
    cfg.rcc.ahb_pre = AHBPrescaler::DIV1;
    cfg.rcc.apb1_pre = APBPrescaler::DIV4;
    cfg.rcc.apb2_pre = APBPrescaler::DIV2;
    cfg.rcc.sys = Sysclk::PLL1_P;
    cfg
}

#[inline]
pub fn enable_dwt() {
    unsafe {
        write_volatile(DEMCR_ADDR, read_volatile(DEMCR_ADDR) | (1 << 24));
        write_volatile(DWT_CYCCNT_ADDR, 0);
        write_volatile(DWT_CTRL_ADDR, read_volatile(DWT_CTRL_ADDR) | 1);
    }
}

#[inline]
pub fn read_cyccnt() -> u32 {
    unsafe { read_volatile(DWT_CYCCNT_ADDR) }
}

#[inline]
pub fn delay_us(us: u32) {
    let ticks = us.saturating_mul(168);
    let start = read_cyccnt();
    while read_cyccnt().wrapping_sub(start) < ticks {
        cortex_m::asm::nop();
    }
}

/// Configure GPIO, TIM1, ADC1, SPI1 (DRV8323RS), SPI3 (MA730), and EXTI11 (nFAULT).
pub fn init_peripherals() {
    use pac::gpio::vals::{Moder, Ospeedr, Ot, Pupdr};

    unsafe {
        let rcc = pac::RCC.as_ptr();
        // Enable GPIOA/B/C, SPI3, TIM1, ADC1, SPI1, SYSCFG clocks.
        reg_w(rcc, RCC_AHB1ENR, reg_r(rcc, RCC_AHB1ENR) | (1 << 0) | (1 << 1) | (1 << 2));
        reg_w(rcc, RCC_APB1ENR, reg_r(rcc, RCC_APB1ENR) | (1 << 15));
        reg_w(
            rcc,
            RCC_APB2ENR,
            reg_r(rcc, RCC_APB2ENR) | (1 << 0) | (1 << 8) | (1 << 12) | (1 << 14),
        );
        let _ = reg_r(rcc, RCC_APB2ENR);
    }

    let gpioa = pac::GPIOA;
    let gpiob = pac::GPIOB;
    let gpioc = pac::GPIOC;

    // Helper closures for GPIO setup (matches foc_v2 gpio.c / tim.c / adc.c / spi.c).
    let set_af = |port: pac::gpio::Gpio, pin: usize, af: u8, pull: Pupdr| {
        port.moder().modify(|w| w.set_moder(pin, Moder::ALTERNATE));
        port.otyper().modify(|w| w.set_ot(pin, Ot::PUSH_PULL));
        port.ospeedr().modify(|w| w.set_ospeedr(pin, Ospeedr::VERY_HIGH_SPEED));
        port.pupdr().modify(|w| w.set_pupdr(pin, pull));
        port.afr(pin / 8).modify(|w| w.set_afr(pin % 8, af));
    };
    let set_out = |port: pac::gpio::Gpio, pin: usize, pull: Pupdr, high: bool| {
        port.bsrr().write(|w| {
            if high {
                w.set_bs(pin, true);
            } else {
                w.set_br(pin, true);
            }
        });
        port.moder().modify(|w| w.set_moder(pin, Moder::OUTPUT));
        port.otyper().modify(|w| w.set_ot(pin, Ot::PUSH_PULL));
        port.ospeedr().modify(|w| w.set_ospeedr(pin, Ospeedr::LOW_SPEED));
        port.pupdr().modify(|w| w.set_pupdr(pin, pull));
    };

    // ADC1 analog inputs: PA1(IN1), PA3(IN3), PA4(IN4), PA6(IN6)
    for pin in [1, 3, 4, 6] {
        gpioa.moder().modify(|w| w.set_moder(pin, Moder::ANALOG));
        gpioa.pupdr().modify(|w| w.set_pupdr(pin, Pupdr::FLOATING));
    }
    // PA5: SPI1_SCK (AF5); PA8..10: TIM1_CH1..3 (AF1); PA15: HALL_CS
    set_af(gpioa, 5, 5, Pupdr::FLOATING);
    for pin in [8, 9, 10] {
        set_af(gpioa, pin, 1, Pupdr::FLOATING);
    }
    set_out(gpioa, 15, Pupdr::PULL_UP, true);

    // PB3: SPI3_SCK (AF6); PB4: SPI1_MISO (AF5 + pull-up diag); PB5: SPI1_MOSI (AF5)
    set_af(gpiob, 3, 6, Pupdr::FLOATING);
    set_af(gpiob, 4, 5, Pupdr::PULL_UP);
    set_af(gpiob, 5, 5, Pupdr::FLOATING);
    // PB11: NFAULT1 input + EXTI11 falling-edge trigger
    gpiob.moder().modify(|w| w.set_moder(PIN_NFAULT, Moder::INPUT));
    gpiob.pupdr().modify(|w| w.set_pupdr(PIN_NFAULT, Pupdr::FLOATING));
    // PB12: ENC2_CS (unused SPI2 kept deselected)
    set_out(gpiob, 12, Pupdr::PULL_UP, true);
    // PB13..15: TIM1_CH1N..3N (AF1)
    for pin in [13, 14, 15] {
        set_af(gpiob, pin, 1, Pupdr::FLOATING);
    }

    // PC4: CSA_CAL1 (LOW), PC9: EN_GATE1 (LOW), PC10: SPI_CS (HIGH)
    set_out(gpioc, 4, Pupdr::FLOATING, false);
    set_out(gpioc, 9, Pupdr::FLOATING, false);
    set_out(gpioc, 10, Pupdr::FLOATING, true);
    // PC11/PC12: SPI3_MISO/MOSI (AF6)
    set_af(gpioc, 11, 6, Pupdr::FLOATING);
    set_af(gpioc, 12, 6, Pupdr::FLOATING);
    // PC13: LED_R (active-low -> HIGH=OFF), PC14: LED_G (active-low -> HIGH=OFF)
    set_out(gpioc, 13, Pupdr::FLOATING, true);
    set_out(gpioc, 14, Pupdr::FLOATING, true);

    // Route PB11 to EXTI11 falling edge for immediate hardware fault Hi-Z trip.
    pac::SYSCFG.exticr(2).modify(|w| w.set_exti(3, 1)); // EXTI11 -> Port B (0b0001)
    pac::EXTI.pr(0).write(|w| w.set_line(PIN_NFAULT, true));
    pac::EXTI.rtsr(0).modify(|w| w.set_line(PIN_NFAULT, false));
    pac::EXTI.ftsr(0).modify(|w| w.set_line(PIN_NFAULT, true));
    pac::EXTI.imr(0).modify(|w| w.set_line(PIN_NFAULT, true));

    // TIM1: 20 kHz center-aligned1, DTG=34 (~202 ns), TRGO=UPDATE, CH4 falling edge ADC trigger.
    unsafe {
        let tim1 = pac::TIM1.as_ptr();
        reg_w(tim1, TIM_CR1, 0);
        reg_w(tim1, TIM_CR2, 2 << 4); // MMS = UPDATE
        reg_w(tim1, TIM_PSC, 0);
        reg_w(tim1, TIM_ARR, PWM_ARR);
        reg_w(tim1, TIM_RCR, 0);
        reg_w(tim1, TIM_CCMR1, 0x6868); // CH1/CH2 PWM1 + preload
        reg_w(tim1, TIM_CCMR2, 0x6868); // CH3/CH4 PWM1 + preload
        reg_w(tim1, TIM_CCR1, 0);
        reg_w(tim1, TIM_CCR2, 0);
        reg_w(tim1, TIM_CCR3, 0);
        reg_w(tim1, TIM_CCR4, PWM_ARR - ADC_TRIG_LEAD);
        // OSSR=1, OSSI=1, DTG=34, AOE=0 (software controls MOE for latched Hi-Z fault trip).
        reg_w(
            tim1,
            TIM_BDTR,
            TIM1_BDTR_OSSI | TIM1_BDTR_OSSR | (TIM1_DEADTIME_DTG as u32),
        );
        reg_w(tim1, TIM_CCER, TIM1_CCER_CH4_ONLY);
        reg_w(tim1, TIM_EGR, 1); // UG: load shadow registers
        reg_w(tim1, TIM_CR1, (1 << 5) | 1); // CMS=01 (center-aligned1), CEN=1
    }

    // ADC1: PCLK2/4 (21 MHz), injected 4-ch IN1/3/4/6, 28 cycles, T1_CC4 falling edge (JEXTSEL=0000).
    unsafe {
        let adc1 = pac::ADC1.as_ptr();
        reg_w(adc1, ADC_CCR, 1 << 16); // ADCPRE = DIV4
        reg_w(adc1, ADC_CR1, (1 << 8) | (1 << 7)); // SCAN | JEOCIE
        reg_w(adc1, ADC_SMPR2, (2 << 3) | (2 << 9) | (2 << 12) | (2 << 18)); // 28 cycles on ch 1,3,4,6
        // JL=3 (4 conv), JSQ1=1, JSQ2=3, JSQ3=4, JSQ4=6
        reg_w(
            adc1,
            ADC_JSQR,
            (3 << 20) | (1 << 0) | (3 << 5) | (4 << 10) | (6 << 15),
        );
        reg_w(adc1, ADC_SR, 0);
        // JEXTEN=10 (falling), JEXTSEL=0000 (T1_CC4), ADON=1
        reg_w(adc1, ADC_CR2, (2 << 20) | 1);
    }

    // SPI1 (DRV8323RS): 16-bit Mode 1 (CPOL=0, CPHA=1), PCLK2/256 = 328 kHz.
    unsafe {
        let spi1 = pac::SPI1.as_ptr();
        reg_w(spi1, SPI_CR1, 0);
        reg_w(spi1, SPI_CR2, 0);
        reg_w(
            spi1,
            SPI_CR1,
            (1 << 11) | (1 << 9) | (1 << 8) | (7 << 3) | (1 << 2) | (1 << 0) | (1 << 6),
        );
    }

    // SPI3 (MA730): 16-bit Mode 3 (CPOL=1, CPHA=1), PCLK1/8 = 5.25 MHz.
    unsafe {
        let spi3 = pac::SPI3.as_ptr();
        reg_w(spi3, SPI_CR1, 0);
        reg_w(spi3, SPI_CR2, 0);
        reg_w(
            spi3,
            SPI_CR1,
            (1 << 11) | (1 << 9) | (1 << 8) | (2 << 3) | (1 << 2) | (1 << 1) | (1 << 0) | (1 << 6),
        );
    }

    // Ensure unused CS pins stay high.
    unsafe {
        write_volatile(0x4002_0418 as *mut u32, PIN_ENC2_CS); // GPIOB->BSRR
        write_volatile(0x4002_0018 as *mut u32, PIN_HALL_CS); // GPIOA->BSRR
    }
}

#[inline]
pub fn enable_pwm() {
    unsafe {
        let tim1 = pac::TIM1.as_ptr();
        reg_w(tim1, TIM_CCR1, 0);
        reg_w(tim1, TIM_CCR2, 0);
        reg_w(tim1, TIM_CCR3, 0);
        reg_w(tim1, TIM_CCR4, PWM_ARR - ADC_TRIG_LEAD);
        reg_w(tim1, TIM_CCER, TIM1_CCER_ALL_ON);
        let bdtr = reg_r(tim1, TIM_BDTR);
        reg_w(tim1, TIM_BDTR, bdtr | TIM1_BDTR_MOE);
    }
}

/// Disable CH1..3 and CH1N..3N so all 6 MOSFETs coast Hi-Z; keep CH4 + MOE active for ADC telemetry.
#[inline]
pub fn disable_pwm_coast() {
    unsafe {
        let tim1 = pac::TIM1.as_ptr();
        reg_w(tim1, TIM_CCR1, 0);
        reg_w(tim1, TIM_CCR2, 0);
        reg_w(tim1, TIM_CCR3, 0);
        reg_w(tim1, TIM_CCER, TIM1_CCER_CH4_ONLY);
        let bdtr = reg_r(tim1, TIM_BDTR);
        reg_w(tim1, TIM_BDTR, bdtr | TIM1_BDTR_MOE);
    }
}

/// Immediate lock-free hardware fault kill (called from EXTI11 priority 15 ISR): clears MOE too.
#[inline]
pub fn trip_emergency_hiz() {
    unsafe {
        let tim1 = pac::TIM1.as_ptr();
        reg_w(tim1, TIM_CCR1, 0);
        reg_w(tim1, TIM_CCR2, 0);
        reg_w(tim1, TIM_CCR3, 0);
        reg_w(tim1, TIM_CCER, TIM1_CCER_CH4_ONLY);
        let bdtr = reg_r(tim1, TIM_BDTR);
        reg_w(tim1, TIM_BDTR, bdtr & !TIM1_BDTR_MOE);
    }
}

#[inline]
pub fn set_ccr(a: u32, b: u32, c: u32) {
    unsafe {
        let tim1 = pac::TIM1.as_ptr();
        reg_w(tim1, TIM_CCR1, a);
        reg_w(tim1, TIM_CCR2, b);
        reg_w(tim1, TIM_CCR3, c);
    }
}

#[inline]
pub fn clear_exti11_pending() {
    pac::EXTI.pr(0).write(|w| w.set_line(PIN_NFAULT, true));
}

#[inline]
pub fn nfault_is_low() -> bool {
    (unsafe { read_volatile(0x4002_0410 as *const u32) } & (1 << PIN_NFAULT)) == 0
}

#[inline]
pub fn adc_read_and_clear_jeoc() -> (u32, u32, u32, u32) {
    unsafe {
        let adc1 = pac::ADC1.as_ptr();
        reg_w(adc1, ADC_SR, !(1 << 2));
        (
            reg_r(adc1, ADC_JDR1),
            reg_r(adc1, ADC_JDR2),
            reg_r(adc1, ADC_JDR3),
            reg_r(adc1, ADC_JDR4),
        )
    }
}

#[inline]
pub fn set_adc_jeocie(enable: bool) {
    unsafe {
        let adc1 = pac::ADC1.as_ptr();
        let cr1 = reg_r(adc1, ADC_CR1);
        let next = if enable { cr1 | (1 << 7) } else { cr1 & !(1 << 7) };
        reg_w(adc1, ADC_CR1, next);
        if enable {
            reg_w(adc1, ADC_SR, !(1 << 2));
        }
    }
}

#[inline]
pub fn set_led_red(on: bool) {
    unsafe {
        // Active-low PC13
        write_volatile(
            0x4002_0818 as *mut u32,
            if on { PIN_LED_R << 16 } else { PIN_LED_R },
        );
    }
}

#[inline]
pub fn toggle_led_green() {
    unsafe {
        let odr = read_volatile(0x4002_0814 as *const u32);
        let next = if (odr & PIN_LED_G) != 0 {
            PIN_LED_G << 16
        } else {
            PIN_LED_G
        };
        write_volatile(0x4002_0818 as *mut u32, next);
    }
}

// --- Pipelined MA730 on SPI3 (PA15 CS) ---

#[inline]
pub fn ma730_begin_sample() {
    unsafe {
        write_volatile(0x4002_0018 as *mut u32, PIN_HALL_CS << 16); // PA15 low
        // t_csL >= 80 ns; 20 NOPs at 168 MHz is ~120 ns.
        for _ in 0..20 {
            cortex_m::asm::nop();
        }
        let spi3 = pac::SPI3.as_ptr();
        if (reg_r(spi3, SPI_SR) & SPI_SR_RXNE) != 0 {
            let _ = reg_r(spi3, SPI_DR);
        }
        reg_w(spi3, SPI_DR, 0x0000);
    }
}

#[inline]
pub fn ma730_end_sample() -> Option<u16> {
    unsafe {
        let spi3 = pac::SPI3.as_ptr();
        let mut timeout = 600u32;
        while (reg_r(spi3, SPI_SR) & SPI_SR_RXNE) == 0 {
            timeout -= 1;
            if timeout == 0 {
                write_volatile(0x4002_0018 as *mut u32, PIN_HALL_CS);
                return None;
            }
        }
        let frame = reg_r(spi3, SPI_DR) as u16;
        let mut bsy_timeout = 300u32;
        while (reg_r(spi3, SPI_SR) & SPI_SR_BSY) != 0 && bsy_timeout > 0 {
            bsy_timeout -= 1;
        }
        for _ in 0..6 {
            cortex_m::asm::nop();
        }
        write_volatile(0x4002_0018 as *mut u32, PIN_HALL_CS); // PA15 high
        Some(frame >> 2)
    }
}

// --- DRV8323RS on SPI1 (PC10 CS, PC9 EN_GATE, PC4 CSA_CAL) ---

pub struct Drv8323State {
    pub initialized: bool,
    pub fault: bool,
    pub last_err: u8,
    pub sdo_idle: u8,
    pub fault1: u16,
    pub fault2: u16,
    pub regs: [u16; 7],
}

impl Drv8323State {
    pub const fn new() -> Self {
        Self {
            initialized: false,
            fault: false,
            last_err: 0,
            sdo_idle: 0,
            fault1: 0,
            fault2: 0,
            regs: [0; 7],
        }
    }

    fn xfer(&mut self, word: u16) -> Option<u16> {
        unsafe {
            let spi1 = pac::SPI1.as_ptr();
            write_volatile(0x4002_0818 as *mut u32, PIN_DRV_CS << 16); // PC10 low
            delay_us(2);
            if (reg_r(spi1, SPI_SR) & SPI_SR_RXNE) != 0 {
                let _ = reg_r(spi1, SPI_DR);
            }
            reg_w(spi1, SPI_DR, word as u32);
            let mut timeout = 25_000u32;
            while (reg_r(spi1, SPI_SR) & (SPI_SR_BSY | SPI_SR_RXNE)) != SPI_SR_RXNE {
                timeout -= 1;
                if timeout == 0 {
                    write_volatile(0x4002_0818 as *mut u32, PIN_DRV_CS);
                    return None;
                }
            }
            let rx = reg_r(spi1, SPI_DR) as u16;
            delay_us(2);
            write_volatile(0x4002_0818 as *mut u32, PIN_DRV_CS); // PC10 high
            delay_us(4);
            Some(rx & 0x07FF)
        }
    }

    pub fn read_reg(&mut self, reg: u8) -> Option<u16> {
        let cmd = 0x8000u16 | (((reg as u16) & 0x0F) << 11);
        let val = self.xfer(cmd)?;
        if (reg as usize) < self.regs.len() {
            self.regs[reg as usize] = val;
        }
        Some(val)
    }

    pub fn write_reg(&mut self, reg: u8, val: u16) {
        let cmd = (((reg as u16) & 0x0F) << 11) | (val & 0x07FF);
        let _ = self.xfer(cmd);
    }

    pub fn read_faults(&mut self) {
        if let Some(f1) = self.read_reg(0) {
            self.fault1 = f1;
        }
        if let Some(f2) = self.read_reg(1) {
            self.fault2 = f2;
        }
    }

    pub fn clear_faults(&mut self) {
        self.write_reg(2, 0x081);
        delay_us(50);
        self.read_faults();
        self.fault = nfault_is_low();
    }

    pub fn init(&mut self) -> Result<(), u8> {
        self.initialized = false;
        unsafe {
            write_volatile(0x4002_0818 as *mut u32, PIN_DRV_CS); // CS high
            write_volatile(0x4002_0818 as *mut u32, PIN_CSA_CAL << 16); // CAL low
            let was_en = (read_volatile(0x4002_0814 as *const u32) & PIN_EN_GATE) != 0;
            write_volatile(0x4002_0818 as *mut u32, PIN_EN_GATE); // EN_GATE high
            if !was_en {
                delay_us(5_000);
            }
            delay_us(20);
            // PB4 open-drain pull-up diagnostic (1 = OK, 0 = missing R51 / short to GND)
            self.sdo_idle = ((read_volatile(0x4002_0410 as *const u32) & (1 << 4)) != 0) as u8;
        }

        // Exact foc_v2 config: regs 2..6 (40 V/V CSA gain in reg 6 = 0x2C0)
        const CFG: [u16; 7] = [0x000, 0x000, 0x080, 0x344, 0x644, 0x215, 0x2C0];
        for r in 2..=6u8 {
            self.write_reg(r, CFG[r as usize]);
        }
        for r in 0..=6u8 {
            let _ = self.read_reg(r);
        }
        for r in 2..=6usize {
            if self.regs[r] != CFG[r] {
                self.last_err = 1;
                self.fault = true;
                return Err(1);
            }
        }
        self.clear_faults();
        unsafe {
            write_volatile(0x4002_0818 as *mut u32, PIN_CSA_CAL);
            delay_us(200);
            write_volatile(0x4002_0818 as *mut u32, PIN_CSA_CAL << 16);
            delay_us(500);
        }
        self.initialized = true;
        self.fault = nfault_is_low();
        self.last_err = if self.fault { 2 } else { 0 };
        if self.fault {
            Err(2)
        } else {
            Ok(())
        }
    }
}

/// Erase and program Flash Sector 11 (`0x080E0000`, voltage range 3, 32-bit words) with verify.
pub fn write_sector11(data: &[u8]) -> Result<(), ()> {
    if data.is_empty() || data.len() > 128 * 1024 {
        return Err(());
    }
    set_adc_jeocie(false);
    let res = unsafe {
        let flash = pac::FLASH.as_ptr();
        while (reg_r(flash, FLASH_SR) & FLASH_SR_BSY) != 0 {}
        // Unlock Flash
        if (reg_r(flash, FLASH_CR) & FLASH_CR_LOCK) != 0 {
            reg_w(flash, FLASH_KEYR, 0x4567_0123);
            reg_w(flash, FLASH_KEYR, 0xCDEF_89AB);
        }
        // Clear pending flags
        reg_w(flash, FLASH_SR, FLASH_ERR_FLAGS);
        // Erase Sector 11 (SNB=11, PSIZE=32-bit, SER=1, STRT=1)
        reg_w(flash, FLASH_CR, FLASH_CR_PSIZE_X32 | FLASH_CR_SNB_11 | FLASH_CR_SER);
        reg_w(
            flash,
            FLASH_CR,
            FLASH_CR_PSIZE_X32 | FLASH_CR_SNB_11 | FLASH_CR_SER | FLASH_CR_STRT,
        );
        cortex_m::asm::dsb();
        while (reg_r(flash, FLASH_SR) & FLASH_SR_BSY) != 0 {}
        let mut ok = (reg_r(flash, FLASH_SR) & (FLASH_ERR_FLAGS & !1)) == 0;
        reg_w(flash, FLASH_CR, FLASH_CR_PSIZE_X32);

        if ok {
            reg_w(flash, FLASH_CR, FLASH_CR_PSIZE_X32 | FLASH_CR_PG);
            let mut off = 0usize;
            while off < data.len() {
                let mut w_bytes = [0xFFu8; 4];
                let n = (data.len() - off).min(4);
                w_bytes[..n].copy_from_slice(&data[off..off + n]);
                let word = u32::from_le_bytes(w_bytes);
                write_volatile((FLASH_SECTOR_11_ADDR as usize + off) as *mut u32, word);
                cortex_m::asm::dsb();
                while (reg_r(flash, FLASH_SR) & FLASH_SR_BSY) != 0 {}
                if (reg_r(flash, FLASH_SR) & (FLASH_ERR_FLAGS & !1)) != 0 {
                    ok = false;
                    break;
                }
                off += 4;
            }
            reg_w(flash, FLASH_CR, FLASH_CR_PSIZE_X32);
        }
        reg_w(flash, FLASH_CR, FLASH_CR_LOCK);

        if ok {
            let flash_slice =
                core::slice::from_raw_parts(FLASH_SECTOR_11_ADDR as *const u8, data.len());
            ok = flash_slice == data;
        }
        if ok { Ok(()) } else { Err(()) }
    };
    set_adc_jeocie(true);
    res
}

/// Non-blocking CAN1 init-exit step (avoids embassy `can.enable()` busy `yield_now` starving lower tasks).
#[inline]
pub fn can1_poll_enable() -> bool {
    unsafe {
        let can1 = 0x4000_6400usize as *mut u32; // CAN1_MCR
        let msr = (0x4000_6404usize) as *const u32; // CAN1_MSR
        let mcr = read_volatile(can1);
        if (mcr & 0x03) != 0 {
            write_volatile(can1, mcr & !0x03); // clear INRQ(0) and SLEEP(1)
        }
        (read_volatile(msr) & 0x03) == 0 // ready when INAK==0 && SLAK==0
    }
}

#[inline]
pub fn system_reset() -> ! {
    cortex_m::peripheral::SCB::sys_reset()
}
