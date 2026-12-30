// SWD-only bench test on foc_v2. No startup torque or persistent commands.
#include "stm32f4xx.h"
#ifdef SERVO_USB
#include "servo_wire.h"
#endif
#include "limits.h"
extern volatile uint32_t ms, spi_errors, samples;
extern volatile uint16_t ma730_frame;
#define ENABLE (1u<<9)
#define NSS (1u<<10)
#define NF (1u<<11)
#define CMD_CHECK 0x4348454bu
#define CMD_ALIGN 0x414c474eu

enum { IDLE, CHECKING, CHECKED, DRIVING, DONE, FAULT };
enum { OK, BUS, SPI, DRIVER, ADC_TIMEOUT, OFFSET, CURRENT, SENSOR, DEADLINE,
       STOP, NO_CURRENT, POLARITY, DIVIDER, CLOCK, HARDWARE_LOCK, SUM_ERROR, LINK_LOST, TRAVEL, PWM_WINDOW, PWM_LEVEL };
volatile struct {
    uint32_t state, error, mv, nf, angle, before, held, after, peak_ma, cycles,
             duty_max, off[3], reg[7], fault1, fault2, avg_ma, tick, gate, moe;
#ifdef DRV_CHECK_ONLY
    uint32_t nf_start, nf_end, ripple[3];
    uint32_t ref_test[3][3];
#ifdef STATIC_NOISE
    uint32_t stats[2][5][4];
#endif
#endif
} report;
volatile uint32_t command, abort_test;
static unsigned checked_at;
static int spi_failed;

static void pin(GPIO_TypeDef *g,unsigned n,unsigned mode,unsigned af)
{
    unsigned shift=4*(n%8);
    g->AFR[n/8]=(g->AFR[n/8]&~(15u<<shift)) | (af<<shift);
    g->MODER=(g->MODER&~(3u<<(2*n))) | (mode<<(2*n));
}

static void off(void)
{
    TIM1->BDTR &= ~TIM_BDTR_MOE;
    GPIOC->BSRR=ENABLE<<16;
    TIM1->CR1=0;
    for (unsigned i=0;i<3;i++) {
        pin(GPIOA,8+i,1,0);
        pin(GPIOB,13+i,1,0);
    }
}

static void delay_us(unsigned us)
{
    unsigned start=DWT->CYCCNT;
    while ((unsigned)(DWT->CYCCNT-start)<168*us) {}
}

static unsigned drv(unsigned word)
{
    GPIOC->BSRR=NSS<<16;
    delay_us(1);
    SPI1->DR=word;
    unsigned start=DWT->CYCCNT;
    while ((SPI1->SR & (SPI_SR_BSY|SPI_SR_RXNE))!=SPI_SR_RXNE) {
        if (DWT->CYCCNT-start>168*100) { spi_failed=1; break; }
    }
    unsigned v=SPI1->DR;
    delay_us(1);
    GPIOC->BSRR=NSS;
    delay_us(2);
    return v&0x7ff;
}

static int adc(unsigned ch)
{
    ADC1->SQR3=ch;
    ADC1->SR=0;
    ADC1->CR2|=ADC_CR2_SWSTART;
    unsigned start=DWT->CYCCNT;
    while (!(ADC1->SR & ADC_SR_EOC))
        if (DWT->CYCCNT-start>168*10) return -1;
    return ADC1->DR;
}

static unsigned bus_check(void)
{
    int raw=adc(6);
    if (raw<0) return ADC_TIMEOUT;
    report.mv=bus_mv(raw);
    return bus_ok(report.mv)?OK:BUS;
}

// An open PA6 can float into the acceptable voltage range. Discharge
// C64 through the internal pulldown, then check recovery through R53/R54.
volatile unsigned pa6_loaded, pa6_recovered;
static unsigned divider_check(void)
{
    GPIOA->PUPDR=(GPIOA->PUPDR&~(3u<<12))|(2u<<12);
    pin(GPIOA,6,0,0);
    delay_us(3000);
    // Measure under load, before analog mode releases the pull-down.
    int loaded=adc(6);
    pin(GPIOA,6,3,0);
    GPIOA->PUPDR&=~(3u<<12);
    delay_us(1200);
    int recovered=adc(6);
    pa6_loaded=loaded;
    pa6_recovered=recovered;
    if (loaded<0 || recovered<0) return ADC_TIMEOUT;
    report.mv=bus_mv(recovered);
    // Expect an appreciable drop under load, and recovery within 12 RC.
    if (recovered<100 || loaded*100 < recovered*55 ||
        loaded*100 > recovered*96) return DIVIDER;
    return bus_ok(report.mv)?OK:BUS;
}

#if defined(LOW_SIDE_PROBE) || defined(DRV_CHECK_ONLY)
#ifndef DRIFT_TEST
#include "diag.h"
#endif
#endif
static const unsigned channel[]={1,3,4};
#ifdef PAIRED
#include "paired.h"
volatile int pair_base[3];
#ifdef SYNC_FOUR
#define PHASE_SAMPLES 4
#else
#define PHASE_SAMPLES 2
#endif
static int pair_raw[3][PHASE_SAMPLES];
#ifdef SYNC_R002
#include "adc_sync.h"
#endif
static int read_pair(void)
{
#ifdef SYNC_R002
    if(sync_active)return sync_pair();
#endif
#if defined(BENCH24_PARALLEL) || defined(SERVO_USB)
    // ADC1 also measures the bus. Restore PA1 before each pair.
    ADC1->SQR3=1;
    for(int j=0;j<2;j++) {
        ADC1->SR=ADC2->SR=ADC3->SR=0;
        unsigned start=DWT->CYCCNT;
        const unsigned go=ADC_CR2_ADON|ADC_CR2_SWSTART;
        ADC1->CR2=go;
        ADC2->CR2=go;
        ADC3->CR2=go;
        while(!(ADC1->SR & ADC2->SR & ADC3->SR & ADC_SR_EOC))
            if(DWT->CYCCNT-start>168*10) return 0;
        pair_raw[0][j]=ADC1->DR;
        pair_raw[1][j]=ADC3->DR;
        pair_raw[2][j]=ADC2->DR;
    }
#else
    for(int n=0;n<6;n++) {
        int i=n<3?n:5-n;
#ifdef EARLY_C
        i=(i+2)%3; // C A B B A C, retain physical array indices.
#endif
#ifdef SENSE_ADC2
        ADC2->SQR3=channel[i];
        ADC2->SR=0;
        ADC2->CR2|=ADC_CR2_SWSTART;
        unsigned t=DWT->CYCCNT;
        while (!(ADC2->SR&ADC_SR_EOC))
            if (DWT->CYCCNT-t>1680) return 0;
        int v=ADC2->DR;
#else
        int v=adc(channel[i]);
#endif
        if(v<0) return 0;
        pair_raw[i][n/3]=v;
    }
#endif
    return 1;
}
#endif
#if !defined(LOW_SIDE_PROBE) && !defined(DRV_CHECK_ONLY)
// ADC1 PA1=A, ADC3 PA3=B, ADC2 PA4=C. Independent ADCs, back-to-back
// triggers. Compare PA3 after switching ADC1 from A and without switching ADC3.
#ifndef VECTOR_TEST
volatile int16_t b_trace[STEPS][2] __attribute__((section(".trace")));
#endif

volatile unsigned zero[5], ripple[5];
static int read_phases(int raw[5])
{
#ifdef VECTOR_TEST
#ifdef PAIRED
    if(!read_pair()) return 0;
    for (unsigned j=0;j<3;j++) raw[j]=(pair_raw[j][0]+pair_raw[j][1]+1)/2;
#else
    for (unsigned i=0;i<3;i++) {
        raw[i]=adc(channel[i]);
        if (raw[i]<0) return 0;
    }
#endif
    // Only three physical samples. Leave the two diagnostic slots unused.
    raw[3]=raw[4]=0;
    return 1;
#else
    ADC1->SQR3=1;
    ADC1->SR=ADC2->SR=ADC3->SR=0;
    const unsigned go=ADC_CR2_ADON|ADC_CR2_SWSTART;
    unsigned start=DWT->CYCCNT;
    ADC1->CR2=go;
    ADC3->CR2=go;
    ADC2->CR2=go;
    while (!(ADC1->SR & ADC2->SR & ADC3->SR & ADC_SR_EOC))
        if (DWT->CYCCNT-start>168*8) return 0;
    raw[0]=ADC1->DR;
    raw[1]=ADC3->DR;
    raw[2]=ADC2->DR;
    ADC1->SQR3=3;
    ADC1->CR2=go;
    ADC3->CR2=go;
    while (!(ADC1->SR & ADC3->SR & ADC_SR_EOC))
        if (DWT->CYCCNT-start>168*14) return 0;
    raw[3]=ADC1->DR;
    raw[4]=ADC3->DR;
    return 1;
#endif
}

#ifdef VECTOR_TEST
#define PHASE_READS 3
#else
#define PHASE_READS 5
#endif
static unsigned calibrate_phases(void)
{
    unsigned sums[5]={0};
#ifdef SERVO_USB
    unsigned raw_sum[3]={0};
#endif
    int lo[5]={4095,4095,4095,4095,4095}, hi[5]={0};
    for (int j=0;j<128;j++) {
        int raw[5];
        if (!read_phases(raw)) return ADC_TIMEOUT;
#ifdef SERVO_USB
        // Compare 256 raw samples on each phase ADC with injected offsets in 1/128 counts.
        // Avoid rounding every odd pair upwards and then rounding again.
        for(int i=0;i<3;i++)raw_sum[i]+=pair_raw[i][0]+pair_raw[i][1];
#endif
        for (int i=0;i<PHASE_READS;i++) {
            sums[i]+=raw[i];
            if (raw[i]<lo[i]) lo[i]=raw[i];
            if (raw[i]>hi[i]) hi[i]=raw[i];
        }
    }
    for (int i=0;i<PHASE_READS;i++) {
#ifdef SERVO_USB
        coarse128[i]=(raw_sum[i]+1)/2;
        zero[i]=(raw_sum[i]+128)/256;
#else
        zero[i]=(sums[i]+64)/128;
#endif
        ripple[i]=hi[i]-lo[i];
        if (i<3) report.off[i]=zero[i];
        if (magnitude((int)zero[i]-2048)>150 || ripple[i]>32) return OFFSET;
    }
    return bus_check();
}
#endif
#if !defined(LOW_SIDE_PROBE) && !defined(DRV_CHECK_ONLY)
static const volatile unsigned board_validated = BOARD_VALIDATED;
#endif
#ifdef STATIC_NOISE
#include "noise.h"
#endif
#ifdef WAVE_CAPTURE
#include "scope.h"
#endif
#ifdef ADC_COMPARE
#include "adc_compare.h"
#endif
#if defined(DRIFT_TEST) || defined(OFF_BASE)
#ifdef OFF_BASE
#define DRIFT_MS 40
#else
#define DRIFT_MS 400
#endif
volatile uint32_t drift[DRIFT_MS][3];
static unsigned drift_check(unsigned length)
{
#ifdef PI_CENTER
    // Compare offsets on the same ADC, rank and sampling aperture as PI.
    TIM1->CCER=0;
    unsigned rc=sync_start();
    if(rc)return rc;
    TIM1->EGR=TIM_EGR_UG;
    TIM1->SR=0;
    TIM1->CR1|=TIM_CR1_CEN;
#endif
    for(unsigned ms_i=0;ms_i<length;ms_i++) {
        unsigned totals[3]={0};
        for(unsigned n=0;n<20;n++) {
            unsigned t=DWT->CYCCNT;
#ifdef SERVO_USB
            control_service();
#endif
            if (abort_test || !(GPIOB->IDR&NF) || (GPIOA->IDR&0x700) ||
                (GPIOB->IDR&0xe000) || (TIM1->BDTR&TIM_BDTR_MOE)) return STOP;
            if (!read_pair()) return ADC_TIMEOUT;
            for(unsigned i=0;i<3;i++) totals[i]+=pair_raw[i][0]+pair_raw[i][1];
#ifdef PI_CENTER
            while(!(TIM1->SR&TIM_SR_UIF))
                if(DWT->CYCCNT-t>2*8400)return DEADLINE;
            TIM1->SR=0;
#else
            while(DWT->CYCCNT-t<8400) {}
#endif
        }
        for(unsigned i=0;i<3;i++) drift[ms_i][i]=totals[i];
        IWDG->KR=0xaaaa;
#ifdef PI_CENTER
        report.mv=bus_mv(scan_stats.vbus);
        if(!bus_ok(report.mv))return BUS;
#else
        unsigned rc=bus_check();
        if(rc) return rc;
#endif
    }
#ifdef PI_CENTER
    TIM1->CR1=0;
    sync_stop();
#endif
    return OK;
}
#endif
static unsigned prepare(void)
{
#if !defined(LOW_SIDE_PROBE) && !defined(DRV_CHECK_ONLY)
    if (!board_validated) return HARDWARE_LOCK;
#endif
    unsigned rc=divider_check();
    if (rc) return rc;
    IWDG->KR=0xaaaa;
    if (spi_errors || samples<300) return SENSOR;
    if (!(RCC->CR & RCC_CR_HSERDY) || SystemCoreClock!=168000000) return CLOCK;
    spi_failed=0;
    // Inputs INHx/INLx remain GPIO low throughout gate driver setup.
    GPIOC->BSRR=ENABLE;
    delay_us(5000);
#if defined(LOW_SIDE_PROBE) || defined(DRV_CHECK_ONLY)
#ifndef DRIFT_TEST
    slow_check();
#endif
#if defined(DRV_CHECK_ONLY) && !defined(DRIFT_TEST)
    for (unsigned i=0;i<12;i++) { IWDG->KR=0xaaaa; delay_us(5000); }
#endif
    IWDG->KR=0xaaaa;
#endif
    // 6PWM, report OTW, 120/240 mA, 2 us TDRIVE, latched OCP,
    // 200 ns driver deadtime, 60 mV VDS threshold, bidirectional CSA.
    static const unsigned config[]={0,0,0x080,0x344,0x644,0x200,0x2c0};
    for (unsigned i=2;i<=6;i++) drv((i<<11)|config[i]);
    for (unsigned i=0;i<=6;i++) report.reg[i]=drv(0x8000|(i<<11));
    if (spi_failed) return SPI;
    for (unsigned i=2;i<=6;i++) if (report.reg[i]!=config[i]) return SPI;
#ifdef DRV_CHECK_ONLY
    // Collect all three zero-current readings even when nFAULT is low.
    unsigned err=OK;
    report.nf_start=!!(GPIOB->IDR&NF);
    if (!report.nf_start || report.reg[0] || report.reg[1]) err=DRIVER;
    IWDG->KR=0xaaaa;
#else
    if (!(GPIOB->IDR&NF) || report.reg[0] || report.reg[1]) return DRIVER;
#endif
    delay_us(1000);
#ifdef DRIFT_TEST
    if (err) return err;
    return drift_check(DRIFT_MS);
#endif
#if !defined(LOW_SIDE_PROBE) && !defined(DRV_CHECK_ONLY)
#ifdef WAVE_CAPTURE
    rc=scope_cal();
    if (rc) return rc;
#endif
#ifdef SYNC_R002
    rc=calibrate_phases();
    return rc?rc:sync_bias();
#else
    return calibrate_phases();
#endif
#else
    for (int i=0;i<3;i++) {
        unsigned sum=0;
        int low=4095,high=0;
        for (int j=0;j<128;j++) {
            int x=adc(channel[i]);
            if (x<0) return ADC_TIMEOUT;
            if (x<low) low=x;
            if (x>high) high=x;
            sum+=x;
        }
        report.off[i]=(sum+64)/128;
#ifdef DRV_CHECK_ONLY
        report.ripple[i]=high-low;
        if (!err && (magnitude((int)report.off[i]-2048)>150 || high-low>32)) err=OFFSET;
#else
        if (magnitude((int)report.off[i]-2048)>150 || high-low>32) return OFFSET;
#endif
    }
#ifdef DRV_CHECK_ONLY
    report.nf_end=!!(GPIOB->IDR&NF);
    if (!report.nf_end) return DRIVER;
    if (err) return err;
    // No PWM in this target. Exercise SOA/B/C -> ADC1 at two reference
    // settings, reversing the scan order in the middle. Restore VREF/2.
    for (int t=0;t<3;t++) {
        IWDG->KR=0xaaaa;
        for (int i=0;i<3;i++) report.ref_test[t][i]=0;
        unsigned setting=t==1 ? 0x0c0 : 0x2c0;
        drv(0x3000|setting);
        delay_us(500);
        if (drv(0xb000)!=setting || spi_failed) err=SPI;
        for (int j=0;j<64;j++) {
            for (int i=0;i<3;i++) {
                unsigned n=t==1 ? 2-i : i;
                int v=adc(channel[n]);
                if (v<0) err=ADC_TIMEOUT;
                else report.ref_test[t][n]+=v;
            }
        }
        for (int i=0;i<3;i++)
            report.ref_test[t][i]=(report.ref_test[t][i]+32)/64;
        if (err) break;
    }
    drv(0x32c0);
    if (drv(0xb000)!=0x2c0 || spi_failed) return SPI;
    if (err) return err;

#ifdef ADC_COMPARE
    err=compare_adc();
    if (err) return err;
#endif
#ifdef STATIC_NOISE
    err=static_noise();
    if (err) return err;
#endif
#endif
    return bus_check();
#endif
}

#ifdef DRV_CHECK_ONLY
static unsigned drive(void) { return HARDWARE_LOCK; }
#elif defined(LOW_SIDE_PROBE)
// Only PB13 (INLA) can be muxed to the timer in this build.
// PWM1 inverted by CH1N. CNT resets to 0 on update and stays there.
static unsigned drive(void)
{
    const unsigned mask=1u<<13;
    if (abort_test || !(GPIOB->IDR&NF)) return STOP;
    if ((GPIOA->IDR&0x700) || (GPIOB->IDR&0xe000)) return DRIVER;
    report.state=DRIVING;
    TIM1->CR1=TIM_CR1_OPM;
    TIM1->PSC=0;
    TIM1->RCR=0;
    TIM1->ARR=1679;
    TIM1->CCR1=840;
    TIM1->CCMR1=0x68;
    TIM1->CCER=TIM_CCER_CC1NE;
    TIM1->BDTR=TIM_BDTR_OSSI|TIM_BDTR_OSSR;
    TIM1->EGR=TIM_EGR_UG;
    TIM1->SR=0;
    pin(GPIOB,13,2,1);
    TIM1->BDTR|=TIM_BDTR_MOE;
    unsigned t=DWT->CYCCNT;
    TIM1->CR1=TIM_CR1_OPM|TIM_CR1_CEN;
    while (TIM1->CR1 & TIM_CR1_CEN) {
        unsigned pins=GPIOB->IDR;
        if ((pins&mask)) {
            if (!report.before) report.before=TIM1->CNT;
            report.held=TIM1->CNT;
        }
        if (!(pins&NF) || (GPIOA->IDR&0x700) || (pins&0xc000)) return DRIVER;
        if (DWT->CYCCNT-t>5000) return DEADLINE;
    }
    TIM1->BDTR &= ~TIM_BDTR_MOE;
    report.cycles=!!(TIM1->SR&TIM_SR_UIF);
    delay_us(10);
    if (!report.cycles || !report.before || (GPIOB->IDR&mask) || !(GPIOB->IDR&NF)) return DRIVER;
    return OK;
}
#else
#ifdef PULSE_B
#ifdef BURST_B
#include "burst_b.h"
#else
#include "pulse_b.h"
#endif
#else
#ifdef OPEN24
#include "vector.h"
#ifdef RUN24
volatile unsigned heartbeat;
volatile struct { unsigned elapsed,angle,peak,mv; } turns[RUN_BLOCKS*SECTORS/6];
#endif
#define MOTION_SAMPLES (VECTOR_TICKS/20)
#define TRACE_SAMPLES 4096u
volatile struct {
    unsigned polarity, missing8, missing64, sum64;
} warnings[SECTORS];
#else
#define MOTION_SAMPLES (STEPS/20)
#define TRACE_SAMPLES STEPS
#endif
// One sample per millisecond, retained in RAM until reset.
volatile struct {
    uint16_t angle;
    int16_t ia, ib, ic;
    uint16_t ccr, mv;
} motion[MOTION_SAMPLES];
// Capture the exact 20 kHz sample even if a trip falls between logged points.
volatile struct {
    int32_t ma[3], sum_ma;
    uint32_t cycle, ccr;
} last_current;
// Preserve 3.2 ms before a trip, including the sample that triggered it.
volatile struct {
    int16_t ma[3];
    uint16_t ccr;
} current_history[64];

// Preserve all real shunt readings, including B. Do not reconstruct B from A+C.
volatile int16_t phase_trace[TRACE_SAMPLES][3];
volatile unsigned trip_mask;

#ifdef C_10K
#define PWM_PERIOD 16800u
#define LOG_DIV 10u
#else
#define PWM_PERIOD 8400u
#define LOG_DIV 20u
#endif
static void pwm_init(void)
{
#ifndef PI_CENTER
    // Edge aligned. Compare registers start at zero.
    TIM1->CR1=TIM_CR1_ARPE;
    TIM1->ARR=PWM_PERIOD-1;
#endif
    TIM1->CCR1=TIM1->CCR2=TIM1->CCR3=0;
    TIM1->CCMR1=0x6868;
#ifndef PI_CENTER
    TIM1->CCMR2=0x68;
#endif
    TIM1->CCER=0x555;
    TIM1->BDTR=TIM_BDTR_OSSI|TIM_BDTR_OSSR|100u;
    for (int i=0;i<3;i++) {
        pin(GPIOA,8+i,2,1);
        pin(GPIOB,13+i,2,1);
    }
    TIM1->EGR=TIM_EGR_UG;
    TIM1->SR=0;
    TIM1->CR1|=TIM_CR1_CEN;
    TIM1->BDTR|=TIM_BDTR_MOE;
}

#ifdef PI_CENTER
#define SAMPLE_TICK 3800u
#elif defined(PI_ADC_WINDOW)
#define SAMPLE_TICK (PI_TRIGGER_TICKS-168u)
_Static_assert(SAMPLE_TICK>PI_MAX_CCR+100 && SAMPLE_TICK<4200,"GPIO sample window");
#elif defined(OPEN_CAP20)
#define SAMPLE_TICK 2688u
_Static_assert(PWM_PERIOD==8400 && SAMPLE_TICK>=1680+1008,"6 us low-side settling");
#elif defined(CURRENT_DQ)
#define SAMPLE_TICK 2100u
#elif defined(BENCH24_45)
// Wait for switching transients to settle. Same timing for zero and load.
#define SAMPLE_TICK 2100u
#elif defined(C_10K)
#define SAMPLE_TICK 2100u
#elif defined(EARLY_C)
#define SAMPLE_TICK 1344u
#elif defined(SENSE_ADC2)
#define SAMPLE_TICK 1680u
#else
#define SAMPLE_TICK 3000u
#endif
#ifdef VECTOR_TEST
#include "vector.h"
#ifdef LOAD_CHECK
#include "load_check.h"
#endif
#ifdef B_FIRST
#define ACTIVE_STEPS SECTOR_TICKS
#define VECTOR_MASK(k) 2u
volatile unsigned b_high_cycles,b_high_full,b_high_max;
#else
#define ACTIVE_STEPS VECTOR_TICKS
#ifdef TWO_LEGS
#define VECTOR_MASK(k) (1u<<bridge[(k)/SECTOR_TICKS][0])
static unsigned select_legs(unsigned s)
{
    TIM1->BDTR &= ~TIM_BDTR_MOE;
    TIM1->CCER=0;
    delay_us(3);
    if ((GPIOA->IDR&0x700) || (GPIOB->IDR&0xe000) || !(GPIOB->IDR&NF)) return DRIVER;
    if (abort_test) return STOP;
    unsigned bits=0;
    for (unsigned i=0;i<3;i++) {
        // Both controls on unused phase are held low by GPIO.
        if (legs(s)&(1u<<i)) bits|=5u<<(4*i);
        pin(GPIOA,8+i,1,0);
        pin(GPIOB,13+i,1,0);
    }
    TIM1->CCER=bits;
    for (unsigned i=0;i<3;i++) if (legs(s)&(1u<<i)) {
        pin(GPIOB,13+i,2,1);
        if (i==bridge[s][0]) pin(GPIOA,8+i,2,1);
    }
    TIM1->BDTR|=TIM_BDTR_MOE;
    return OK;
}
#else
#define VECTOR_MASK(k) vectors[(k)/SECTOR_TICKS]
#endif
#endif
#else
#define ACTIVE_STEPS STEPS
#endif
#ifdef LOAD_CHECK
static unsigned measure_floor(unsigned k)
{
    unsigned worst=0;
    for (unsigned m=k?0:8;m<(k?8:DRIFT_MS);m++) {
        int pos=0,neg=0;
        for(unsigned i=0;i<3;i++){
            int raw128=(drift[m][i]*16+2)/5;
            int diff=(raw128-pair_base[i])*MA_NUM/(MA_DEN*128);
            if (VECTOR_MASK(k)&(1u<<i)) pos+=diff; else neg+=diff;
        }
        unsigned noise=max3(magnitude(pos),magnitude(neg),0);
        if (noise>worst) worst=noise;
    }
    return load_floor(report.mv,worst);
}
#endif
#ifdef ROTOR_VOLTAGE
#include "rotor_drive.h"
#ifdef SERVO_USB
#include "servo_usb.h"
#endif
#elif defined(RAMP200)
#include "ramp_drive.h"
#endif
static unsigned drive(void)
{
    unsigned start=ms, duty=0, sum=0;
#ifdef VECTOR_TEST
    int group[3]={0}, short_group[3]={0};
    unsigned base[3]={0};
#endif
    if (abort_test || !(GPIOB->IDR&NF)) return STOP;
    if ((GPIOA->IDR&0x700) || (GPIOB->IDR&0xe000)) return DRIVER;
    extern void sample_angle(void);
    sample_angle();
    if (spi_errors) return SENSOR;
    report.before=ma730_frame;
#ifdef OFF_BASE
    // Open bridge reference, measured independently for each sensor on this boot.
    unsigned drc=drift_check(DRIFT_MS);
    if (drc) return drc;
    for(unsigned i=0;i<3;i++) {
        unsigned total=0;
        for(unsigned j=8;j<DRIFT_MS;j++) {
            if (magnitude((int)drift[j][i]-40*(int)zero[i])>400) return OFFSET;
            total+=drift[j][i];
        }
        pair_base[i]=(total+5)/10; // 32*20*2 samples -> 128-count equivalent
    }
    sample_angle();
    if(spi_errors) return SENSOR;
    if (magnitude((int16_t)(ma730_frame-report.before))>128) return STOP;
    report.before=ma730_frame;
#ifdef LOAD_CHECK
    unsigned first_floor=measure_floor(0);
#ifdef MATCH_LOW
    int low_delta[3];
#endif
#endif
    start=ms;
#endif
#ifdef SYNC_R002
    for(unsigned i=0;i<3;i++){
        int reference=scan_stats.offset128[i];
        if(magnitude(reference-pair_base[i])>3*128)return OFFSET;
        pair_base[i]=reference;
    }
    unsigned sync_rc=sync_start();
    if(sync_rc)return sync_rc;
#endif
    report.state=DRIVING;
    pwm_init();
#ifdef VECTOR_TEST
    // Measure zero with all lows conducting and no drive. Match ADC timing.
#ifdef CURRENT_DQ
    enum { zero_pairs=256 };
#else
    enum { zero_pairs=64 };
#endif
    for (unsigned n=0;n<zero_pairs;n++) {
        unsigned begin=DWT->CYCCNT;
        TIM1->SR=0;
#ifdef SYNC_R002
        while ((n && !(TIM1->SR&TIM_SR_UIF)) || TIM1->CNT<SAMPLE_TICK)
#else
        while (!(TIM1->SR&TIM_SR_UIF) || TIM1->CNT<SAMPLE_TICK)
#endif
            if (DWT->CYCCNT-begin>2*PWM_PERIOD) return DEADLINE;
        if (abort_test || !(GPIOB->IDR&NF)) return STOP;
        if ((GPIOA->IDR&0x700) || (GPIOB->IDR&0xe000)!=0xe000) return DRIVER;
#ifdef PAIRED
        if(!read_pair()) return ADC_TIMEOUT;
        for(unsigned i=0;i<3;i++) {
            for(unsigned j=0;j<PHASE_SAMPLES;j++) {
                if(magnitude(pair_raw[i][j]-(int)zero[i])>10) return OFFSET;
                base[i]+=pair_raw[i][j];
            }
        }
#else
        int raw[5];
        if (!read_phases(raw)) return ADC_TIMEOUT;
        for(unsigned i=0;i<3;i++){
            if (magnitude(raw[i]-(int)zero[i])>10) return OFFSET;
            base[i]+=raw[i];
        }
#endif
        IWDG->KR=0xaaaa;
    }
    for(unsigned i=0;i<3;i++){
#ifdef PAIRED
#ifdef OFF_BASE
        base[i]=(base[i]+zero_pairs*PHASE_SAMPLES/256)/(zero_pairs*PHASE_SAMPLES/128);
        if (magnitude((int)base[i]-pair_base[i])>5*128) return OFFSET;
#ifdef MATCH_LOW
        // Characterize the state change once, at rest, before any active vectors.
        low_delta[i]=(int)base[i]-pair_base[i];
        pair_base[i]=base[i];
#endif
#else
        pair_base[i]=base[i];
#endif
        unsigned z=(base[i]+64)/128;
#else
        unsigned z=(base[i]+32)/64;
#endif
        if(magnitude((int)z-(int)zero[i])>5) return OFFSET;
        zero[i]=z;
    }

    TIM1->SR=0;
    unsigned boundary=DWT->CYCCNT;
    while (!(TIM1->SR&TIM_SR_UIF)) if(DWT->CYCCNT-boundary>PWM_PERIOD) return DEADLINE;
#endif
#ifdef STEP_ZERO
#ifdef C_LEAD
    static volatile unsigned highs[SECTORS] __attribute__((used));
#endif
    static volatile int offsets[SECTORS][3] __attribute__((used));
#ifdef LOAD_CHECK
    static volatile unsigned floors[SECTORS] __attribute__((used));
    unsigned floor_ma=floors[0]=first_floor;
#endif
    int original[3];
    for(unsigned i=0;i<3;i++) original[i]=offsets[0][i]=pair_base[i];
#endif
#ifdef RUN24
#ifdef ROTOR_VOLTAGE
    return rotor_drive(start);
#elif defined(RAMP200)
    return ramp_drive(start);
#endif
    unsigned last_beat=heartbeat, last_seen=ms, prev_angle=report.before;
    if(!last_beat) return LINK_LOST;
    for(unsigned block=0;block<RUN_BLOCKS;block++) {
        sum=0;
#endif
    for (unsigned k=0;k<ACTIVE_STEPS;k++) {
#ifdef STEP_ZERO
        if(!(k%SECTOR_TICKS) && (k
#ifdef RUN24
            || block
#endif
        )) {
            if (duty || TIM1->CCR1 || TIM1->CCR2 || TIM1->CCR3) return STOP;
            TIM1->BDTR &= ~TIM_BDTR_MOE;
            TIM1->CR1=0;
            delay_us(300);
            unsigned rc=drift_check(8);
            if (rc) return rc;
            for(unsigned i=0;i<3;i++) {
                unsigned sum1=0,sum2=0;
                for(unsigned j=0;j<4;j++) {
                    sum1+=drift[j][i];
                    sum2+=drift[j+4][i];
                }
                if(magnitude((int)sum1-(int)sum2)>160*3) return OFFSET;
                int measured=((sum1+sum2)*2+2)/5;
#ifdef MATCH_LOW
                if (magnitude(measured+low_delta[i]-original[i])>5*128) return OFFSET;
#else
                if (magnitude(measured-original[i])>5*128) return OFFSET;
#endif
                offsets[k/SECTOR_TICKS][i]=pair_base[i]=measured;
            }
#ifdef LOAD_CHECK
            floor_ma=floors[k/SECTOR_TICKS]=measure_floor(k);
#ifdef MATCH_LOW
            for(unsigned i=0;i<3;i++) {
                pair_base[i]+=low_delta[i];
                offsets[k/SECTOR_TICKS][i]=pair_base[i];
            }
#endif
#endif
            if (abort_test || !(GPIOB->IDR&NF)) return STOP;
            TIM1->EGR=TIM_EGR_UG;
            TIM1->SR=0;
            TIM1->CR1|=TIM_CR1_CEN;
            TIM1->BDTR|=TIM_BDTR_MOE;
        }
#endif
#ifdef TWO_LEGS
        unsigned sector=k/SECTOR_TICKS;
        if (!(k%SECTOR_TICKS)) {
            if (duty || TIM1->CCR1 || TIM1->CCR2 || TIM1->CCR3) return STOP;
            unsigned change=select_legs(sector);
            if(change) return change;
        }
#endif
        // Sample during freewheel.
        unsigned mark=DWT->CYCCNT;
#ifdef B_FIRST
        unsigned seen=0;
#endif
#ifdef C_LEAD
        unsigned high=0;
#endif
        while (TIM1->CNT<SAMPLE_TICK) {
#ifdef C_LEAD
#ifdef RUN24
            // Bracket both GPIO reads. A SysTick between the old IDR read
            // and CNT could associate a dead-time level with mid-pulse.
            unsigned t0=TIM1->CNT;
            unsigned actual=(GPIOA->IDR>>8)&7;
            unsigned pins_b=GPIOB->IDR;
            unsigned t1=TIM1->CNT;
            if (!(pins_b&NF)) return DRIVER;
            if (actual & ~VECTOR_MASK(k)) return PWM_LEVEL;
            if (duty==MAX_CCR && t0>MAX_CCR*4/10 && t1<MAX_CCR*7/10 && t1>=t0) {
                if (actual!=VECTOR_MASK(k) || ((pins_b>>13)&7)!=(7u^VECTOR_MASK(k)))
                    return PWM_LEVEL;
                high|=actual;
            }
#else
            unsigned actual=(GPIOA->IDR>>8)&7;
#ifdef C_RESPONSE
            // At 9% the pulse is expected to be present around its midpoint.
            unsigned cnt=TIM1->CNT;
            if (duty==MAX_CCR && cnt>MAX_CCR*4/10 && cnt<MAX_CCR*7/10) {
                if (actual!=VECTOR_MASK(k) || ((GPIOB->IDR>>13)&7)!=(7u^VECTOR_MASK(k)))
                    return DRIVER;
                high|=actual;
            }
            if (actual & ~VECTOR_MASK(k)) return DRIVER;
#else
            high|=actual;
#endif
            if (!(GPIOB->IDR&NF)) return DRIVER;
#endif
#endif
#ifdef B_FIRST
            unsigned pins=GPIOA->IDR;
            if ((pins&0x500) || !(GPIOB->IDR&NF)) return DRIVER;
            if ((pins&0x200) && !seen) {
                seen=1;
                b_high_cycles++;
                if (duty==MAX_CCR) b_high_full++;
                if (duty>b_high_max) b_high_max=duty;
            }
#endif
            if (DWT->CYCCNT-mark>8400) return DEADLINE;
        }
        if (abort_test) return STOP;
        if (!(GPIOB->IDR&NF)) return DRIVER;
#ifdef B_FIRST
        if (ms-start>66 || (duty==MAX_CCR && !seen) || (GPIOA->IDR&0x700)) return DEADLINE;
#endif
#ifdef STEP_ZERO
#ifdef C_LEAD
        if(high&~VECTOR_MASK(k)) return DRIVER;
        if(duty==MAX_CCR) {
#ifdef RUN24
            if(high!=VECTOR_MASK(k)) return PWM_WINDOW;
#else
            if(high!=VECTOR_MASK(k)) return DRIVER;
#endif
            highs[k/SECTOR_TICKS]++;
        }
#endif
#ifdef RUN24
        if (ms-start>31000 || TIM1->CNT>4200) return DEADLINE;
#elif defined(OPEN24)
        if (ms-start>1300 || TIM1->CNT>4200) return DEADLINE;
#elif defined(BENCH24_REPEAT)
        if (ms-start>455 || TIM1->CNT>4200) return DEADLINE;
#elif defined(C_RESPONSE) && !defined(BENCH24_SLOW)
        if (ms-start>185 || TIM1->CNT>4200) return DEADLINE;
#else
        if (ms-start>415 || TIM1->CNT>4200) return DEADLINE;
#endif
#else
        if (ms-start>405 || TIM1->CNT>4200) return DEADLINE;
#endif
#ifdef PAIRED
        int ma[3];
#ifdef TWO_LEGS
        if ((GPIOA->IDR&0x700) || (GPIOB->IDR&0xe000)!=(legs(sector)<<13)) return DRIVER;
#else
        if ((GPIOA->IDR&0x700) || (GPIOB->IDR&0xe000)!=0xe000) return DRIVER;
#endif
        if (!read_pair()) return ADC_TIMEOUT;
        for(unsigned i=0;i<3;i++) {
            for(unsigned j=0;j<2;j++) {
                unsigned v=magnitude(pair_ma(2*pair_raw[i][j],pair_base[i]));
                if(v>report.peak_ma) report.peak_ma=v;
                if(v>=350) return CURRENT;
            }
            ma[i]=pair_ma(pair_raw[i][0]+pair_raw[i][1],pair_base[i]);
        }
#else
        int ma[5], raw[5];
        if (!read_phases(raw)) return ADC_TIMEOUT;
        for (unsigned i=0;i<5;i++) ma[i]=current_ma(raw[i]-(int)zero[i]);
#endif
#ifndef VECTOR_TEST
        b_trace[k][0]=ma[3];
        b_trace[k][1]=ma[4];
#endif
        for (unsigned i=0;i<3;i++) {
            last_current.ma[i]=ma[i];
            phase_trace[k%TRACE_SAMPLES][i]=ma[i];
        }
        last_current.sum_ma=ma[0]+ma[1]+ma[2];
        last_current.cycle=k;
        last_current.ccr=duty;
        for (unsigned i=0;i<3;i++) current_history[k&63].ma[i]=ma[i];
        current_history[k&63].ccr=duty;
        unsigned peak=max3(magnitude(ma[0]),magnitude(ma[1]),magnitude(ma[2]));
        if (peak>report.peak_ma) report.peak_ma=peak;
#ifndef VECTOR_TEST
        if (peak>=750 || magnitude(ma[3])>=750 || magnitude(ma[4])>=750) return CURRENT;
#else
        if (peak>=350) return CURRENT;
#endif
#ifdef VECTOR_TEST
        unsigned tick=k%SECTOR_TICKS, mask=VECTOR_MASK(k);
        trip_mask=vector_fault(mask,ma);
#ifdef TWO_LEGS
        unsigned idle=3-bridge[sector][0]-bridge[sector][1];
        if (magnitude(ma[idle])>100) trip_mask|=1u<<idle;
#endif
#ifdef OPEN24
        unsigned sector_index=k/SECTOR_TICKS;
        if (trip_mask) warnings[sector_index].polarity++;
#else
        if (trip_mask) return POLARITY;
#endif
        if (tick>=RISE && tick<HOLD_END) {
            for(unsigned i=0;i<3;i++) {
                group[i]+=ma[i];
                short_group[i]+=ma[i];
            }
            if ((tick&7)==7) {
                int src=0,sink=0;
                for(unsigned i=0;i<3;i++){
                    if(mask&(1u<<i)) src+=short_group[i]; else sink+=short_group[i];
                    short_group[i]=0;
                }
#ifdef LOAD_CHECK
                if (src<8*15 || sink>-8*15) {
#ifdef OPEN24
                    warnings[sector_index].missing8++;
#else
                    return NO_CURRENT;
#endif
                }
#else
                if (src<=0 || sink>=0 || (src<480 && sink>-480)) return NO_CURRENT;
#endif
            }
            if ((tick-RISE)%WINDOW==WINDOW-1) {
                if (magnitude(group[0]+group[1]+group[2])>40*WINDOW) {
#ifdef OPEN24
                    warnings[sector_index].sum64++;
#else
                    return SUM_ERROR;
#endif
                }
#ifdef TWO_LEGS
                if (magnitude(group[idle])>40*WINDOW) return SUM_ERROR;
                if (group[bridge[sector][0]]<60*WINDOW || group[bridge[sector][1]]>-60*WINDOW)
                    return NO_CURRENT;
#endif
#ifdef LOAD_CHECK
                int supply=0,ret=0;
                for (unsigned i=0;i<3;i++) {
                    if(mask&(1u<<i)) supply+=group[i]; else ret+=group[i];
                }
#ifdef OPEN24
                // Log missing current separately from the sum check.
                if (supply<(int)(floor_ma*WINDOW) || ret>-(int)(floor_ma*WINDOW))
                    warnings[sector_index].missing64++;
#else
                if (!load_proven(supply,ret,floor_ma)) return NO_CURRENT;
#endif
#else
                if (!balanced(mask,group)) return NO_CURRENT;
#endif
                for(unsigned i=0;i<3;i++) group[i]=0;
            }
            sum+=peak;
        }
        report.avg_ma=sum/((ACTIVE_STEPS/SECTOR_TICKS)*(HOLD_END-RISE));
#else
        trip_mask=phase_fault(ma[0],ma[1],ma[2]);
        if (trip_mask) return POLARITY;
        if (k<6000 && duty==MAX_CCR && peak<60) return NO_CURRENT;
        if (k>=2000 && k<6000) sum+=peak;
        if (k==5999) report.avg_ma=sum/4000;
#endif
        if (!(k%LOG_DIV)) {
            unsigned rc=bus_check();
            if (rc) return rc;
            extern void sample_angle(void);
            sample_angle();
            if (spi_errors) return SENSOR;
            report.angle=ma730_frame;
#ifdef RUN24
            unsigned beat=heartbeat;
            if(beat!=last_beat) { last_seen=ms; last_beat=beat; }
            if(ms-last_seen>=LINK_TIMEOUT_MS) return LINK_LOST;
            if((k+LOG_DIV)%(6*SECTOR_TICKS)==0) {
                unsigned slot=block*(SECTORS/6)+k/(6*SECTOR_TICKS);
                turns[slot].elapsed=ms-start;
                turns[slot].angle=ma730_frame;
                turns[slot].peak=report.peak_ma;
                turns[slot].mv=report.mv;
                if(!travel_ok(prev_angle,ma730_frame)) return TRAVEL;
                prev_angle=ma730_frame;
            }
#endif
            unsigned index=k/LOG_DIV;
            motion[index].angle=ma730_frame;
            motion[index].ia=ma[0];
            motion[index].ib=ma[1];
            motion[index].ic=ma[2];
            motion[index].ccr=duty;
            motion[index].mv=report.mv;
            if (k==5980) report.held=ma730_frame;
        }
#ifdef VECTOR_TEST
        duty=vector_duty(k+1);
        unsigned next=k+1<ACTIVE_STEPS?VECTOR_MASK(k+1):0;
        TIM1->CCR1=(next&1)?duty:0;
        TIM1->CCR2=(next&2)?duty:0;
        TIM1->CCR3=(next&4)?duty:0;
#else
        duty=regulate(duty,peak,setpoint(k));
        TIM1->CCR1=duty;
#endif
        if (duty>report.duty_max) report.duty_max=duty;
#ifdef RUN24
        report.cycles=block*ACTIVE_STEPS+k+1;
#else
        report.cycles=k+1;
#endif
        IWDG->KR=0xaaaa;
        if (TIM1->CNT>=PWM_PERIOD-400) return DEADLINE;
        TIM1->SR=0;
        while (!(TIM1->SR&TIM_SR_UIF)) {
            if (!(GPIOB->IDR&NF)) return DRIVER;
            if (DWT->CYCCNT-mark>2*PWM_PERIOD) return DEADLINE;
        }
    }
#ifdef RUN24
    } // block
#endif
#ifdef OPEN24
    return OK; // Completion indicates timing only. Check warnings and angle.
#else
    return report.avg_ma<60?NO_CURRENT:OK;
#endif
}
#endif

#endif

void align_init(void)
{
    CoreDebug->DEMCR|=CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CTRL|=DWT_CTRL_CYCCNTENA_Msk;
    RCC->APB2ENR|=RCC_APB2ENR_TIM1EN|RCC_APB2ENR_SPI1EN|RCC_APB2ENR_ADC1EN;
    (void)RCC->APB2ENR;
    GPIOA->BSRR=0x700u<<16;
    GPIOB->BSRR=0xe000u<<16;
    GPIOC->BSRR=NSS|(1u<<20);
    pin(GPIOC,10,1,0);
    pin(GPIOC,4,1,0);
    off();
    pin(GPIOA,5,2,5);
    pin(GPIOB,4,2,5);
    pin(GPIOB,5,2,5);
    GPIOA->OSPEEDR|=3u<<10;
    GPIOB->OSPEEDR|=3u<<10;
    SPI1->CR1=SPI_CR1_MSTR|SPI_CR1_SSM|SPI_CR1_SSI|SPI_CR1_DFF|
              SPI_CR1_CPHA|SPI_CR1_BR|SPI_CR1_SPE;
    for (unsigned i=0;i<3;i++) pin(GPIOA,channel[i],3,0);
    pin(GPIOA,6,3,0);
    ADC->CCR=ADC_CCR_ADCPRE_0;
    ADC1->SMPR2=(2<<3)|(2<<9)|(2<<12)|(3<<18);
#if !defined(LOW_SIDE_PROBE) && !defined(DRV_CHECK_ONLY)
    RCC->APB2ENR|=RCC_APB2ENR_ADC2EN|RCC_APB2ENR_ADC3EN;
    (void)RCC->APB2ENR;
    ADC2->SQR3=4;
    ADC3->SQR3=3;
    ADC2->SMPR2=ADC3->SMPR2=ADC1->SMPR2;
    ADC2->CR2=ADC3->CR2=ADC_CR2_ADON;
#endif
    ADC1->CR2=ADC_CR2_ADON;
    delay_us(10);
    // Independent watchdog. No motor command survives reset.
    DBGMCU->APB1FZ&=~DBGMCU_APB1_FZ_DBG_IWDG_STOP;
    IWDG->KR=0xcccc;
    IWDG->KR=0x5555;
    IWDG->PR=0;
    IWDG->RLR=200;
    while (IWDG->SR) {}
    IWDG->KR=0xaaaa;
}

#ifdef PIN_CHECK
#include "pincheck.h"
#endif
void align_poll(void)
{
#ifdef PIN_CHECK
    IWDG->KR=0xaaaa;
    if(command==0x50494e36u && !logic6.state && SystemCoreClock==168000000) {
        command=0;
        unsigned result=check_pads();
        off();
        logic6.state=result?result:0x600d;
    }
    return;
#endif
    IWDG->KR=0xaaaa;
    report.tick=ms;
    report.angle=ma730_frame;
    report.nf=!!(GPIOB->IDR&NF);
    report.gate=!!(GPIOC->ODR&ENABLE);
    report.moe=!!(TIM1->BDTR&TIM_BDTR_MOE);
    if (report.state==IDLE && ms-checked_at>=250) {
        report.error=divider_check();
        checked_at=ms;
    }
#ifdef SERVO_USB
    dispatch_usb();
#endif
    unsigned cmd=command;
    if (!cmd) return;
    command=0;
#ifdef DRV_CHECK_ONLY
    const int run=0;
#elif defined(LOW_SIDE_PROBE)
    int run=cmd==0x50554c53u && report.state==CHECKED && ms-checked_at<60000;
#else
#ifdef PULSE_B
#ifdef BURST_B
    int run=cmd==BURST_CMD && report.state==CHECKED && ms-checked_at<60000;
#else
    int run=cmd==0x42504c53u && report.state==CHECKED && ms-checked_at<60000;
#endif
#else
#ifdef VECTOR_TEST
#ifdef B_FIRST
    int run=cmd==0x42464952u && report.state==CHECKED && ms-checked_at<60000;
#else
#ifdef RUN24
#if defined(PI_CENTER) && defined(SENSE_ONLY)
    int run=cmd==0x43503135u && heartbeat && report.state==CHECKED && ms-checked_at<60000;
#elif defined(PI_CENTER)
#ifdef SERVO24
    bench=bench_input;
    int run=cmd==0x53525631u && heartbeat && !abort_test && request_ok(bench) &&
            report.state==CHECKED && ms-checked_at<60000;
#elif defined(HOLD_24)
    int run=cmd==0x48323430u && heartbeat && report.state==CHECKED && ms-checked_at<60000;
#elif defined(SWEEP_500)
    int run=cmd==0x434E3530u && heartbeat && report.state==CHECKED && ms-checked_at<60000;
#else
    int run=cmd==0x434E3135u && heartbeat && report.state==CHECKED && ms-checked_at<60000;
#endif
#elif defined(PI_ADC_WINDOW)
    int run=cmd==0x50415731u && heartbeat && report.state==CHECKED && ms-checked_at<60000;
#elif defined(PI_SLOW)
    int run=cmd==0x50493135u && heartbeat && report.state==CHECKED && ms-checked_at<60000;
#elif defined(SENSE_ONLY)
    int run=cmd==0x534E3135u && heartbeat && report.state==CHECKED && ms-checked_at<60000;
#elif defined(SHUNT_R015) && defined(OPEN_CAP20)
    int run=cmd==0x4F4C3135u && heartbeat && report.state==CHECKED && ms-checked_at<60000;
#elif defined(SHUNT_R015) && defined(TWO_SHUNT_AB)
    int run=cmd==0x41423135u && heartbeat && report.state==CHECKED && ms-checked_at<60000;
#elif defined(TWO_SHUNT_AB)
    int run=cmd==0x41425049u && heartbeat && report.state==CHECKED && ms-checked_at<60000;
#elif defined(CURRENT_DQ)
    int run=cmd==0x44515049u && heartbeat && report.state==CHECKED && ms-checked_at<60000;
#elif defined(ROTOR_VOLTAGE)
    int run=cmd==0x524f5431u && heartbeat && report.state==CHECKED && ms-checked_at<60000;
#elif defined(OPEN_CAP20)
    int run=cmd==0x4F4C3230u && heartbeat && report.state==CHECKED && ms-checked_at<60000;
#elif defined(SLOW_RPM)
    int run=cmd==0x534C4F57u && heartbeat && report.state==CHECKED && ms-checked_at<60000;
#elif defined(RAMP200)
    int run=cmd==0x52323030u && heartbeat && report.state==CHECKED && ms-checked_at<60000;
#else
    int run=cmd==0x52554e32u && heartbeat && report.state==CHECKED && ms-checked_at<60000;
#endif
#else
    int run=cmd==0x56454336u && report.state==CHECKED && ms-checked_at<60000;
#endif
#endif
#else
    int run=cmd==CMD_ALIGN && report.state==CHECKED && ms-checked_at<60000;
#endif
#endif
#endif
    if (!run && !(cmd==CMD_CHECK && (report.state==IDLE || report.state==CHECKED))) {
#ifdef SERVO_USB
        if (cmd==0x53525631u) {
            NVIC_DisableIRQ(OTG_FS_IRQn);
            if (!start_requested) session_live=0;
            NVIC_EnableIRQ(OTG_FS_IRQn);
        }
#endif
        return;
    }
    report.state=CHECKING;
#ifdef SERVO_USB
    // Both CHECK and START calibrate using timed injected ADC conversions.
    // Service USB synchronously from the early half of each period.
    NVIC_DisableIRQ(OTG_FS_IRQn);
#endif
    unsigned err=prepare();
    if (!err && run) err=drive();
    TIM1->BDTR &= ~TIM_BDTR_MOE;
#ifdef SYNC_R002
    if(sync_active)sync_stop();
#endif
    if (GPIOC->ODR&ENABLE) {
        report.fault1=drv(0x8000);
        report.fault2=drv(0x8800);
        if (!err && (report.fault1 || report.fault2 || spi_failed)) err=DRIVER;
    }
    off();
    if (run) {
        extern void sample_angle(void);
        sample_angle();
        report.after=ma730_frame;
    }
    checked_at=ms;
    report.error=err;
    report.state=err?FAULT:(run?DONE:CHECKED);
#ifdef SERVO_USB
    if(run)session_live=0;
    NVIC_EnableIRQ(OTG_FS_IRQn);
#endif
}
