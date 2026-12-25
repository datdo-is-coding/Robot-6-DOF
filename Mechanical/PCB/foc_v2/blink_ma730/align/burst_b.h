// Keep ADC storage in physical A,B,C order. Only the selected pair is driven.
#ifdef SIX_STEP
#include "six_step.h"
enum { BURST_CMD=0x53544550 };
static unsigned SOURCE,RETURN_PHASE,FLOATING,LOW_MASK;
volatile struct {
    unsigned sector, block, accepted, elapsed_us;
    int mean[3];
    unsigned angle[SECTORS*BLOCKS];
} spin;
#else
#if defined(BURST_B_TO_C)
enum { SOURCE=1, RETURN_PHASE=2, BURST_CMD=0x42435253 };
#elif defined(BURST_C_TO_B)
enum { SOURCE=2, RETURN_PHASE=1, BURST_CMD=0x43425253 };
#elif defined(BURST_A_TO_C)
enum { SOURCE=0, RETURN_PHASE=2, BURST_CMD=0x41435253 };
#elif defined(BURST_C_TO_A)
enum { SOURCE=2, RETURN_PHASE=0, BURST_CMD=0x43415253 };
#elif defined(BURST_A_TO_B)
enum { SOURCE=0, RETURN_PHASE=1, BURST_CMD=0x41425253 };
#else
enum { SOURCE=1, RETURN_PHASE=0, BURST_CMD=0x42425253 };
#endif
enum { FLOATING=3-SOURCE-RETURN_PHASE,
       LOW_MASK=(1u<<(13+SOURCE))|(1u<<(13+RETURN_PHASE)) };
_Static_assert(SOURCE<3 && RETURN_PHASE<3 && SOURCE!=RETURN_PHASE, "Distinct phases");
#endif
// Each OPM update triggers all three injected ADCs directly or through TIM2.
// No subsequent pulse without an accepted sample from the previous one.
enum { BURST_N=8 };
volatile struct {
    unsigned seen, count;
    int ma[BURST_N+1][3];
    unsigned start[BURST_N];
#ifdef DELAY_SCAN
    unsigned completed[BURST_N];
#endif
} burst;
#ifdef DELAY_SCAN
// Balanced early/late positions. TIM2 at 84 MHz, triggered by TIM1 update.
static const unsigned wait_us[BURST_N]={4,12,12,4,4,12,12,4};
#define ADC_LIMIT_US 21
#else
#define ADC_LIMIT_US 9
#endif
#ifdef SERIAL_SHUNTS
// ADC1 injected scan on one trigger. JL=2 starts at JSQ2.
// Allow 12 us delay plus three 40-cycle conversions at 21 MHz.
static int read_injected(int x[3])
{
    unsigned t=DWT->CYCCNT;
    while (!(ADC1->SR&ADC_SR_JEOC))
        if (DWT->CYCCNT-t>168*ADC_LIMIT_US) return 0;
    x[0]=ADC1->JDR1;
    x[1]=ADC1->JDR2;
    x[2]=ADC1->JDR3;
    ADC1->SR=0;
    return 1;
}
#endif
static unsigned capture_b(unsigned row)
{
#ifdef SERIAL_SHUNTS
    int raw[3];
    if (!read_injected(raw)) return ADC_TIMEOUT;
    if (row) burst.completed[row-1]=DWT->CYCCNT-burst.start[row-1];
    if (!(TIM2->SR&TIM_SR_UIF) || (TIM2->CR1&TIM_CR1_CEN)) return DEADLINE;
#else
    unsigned t=DWT->CYCCNT;
    while (!(ADC1->SR & ADC2->SR & ADC3->SR & ADC_SR_JEOC))
        if (DWT->CYCCNT-t>168*ADC_LIMIT_US) return ADC_TIMEOUT;
#ifdef DELAY_SCAN
    if (row) burst.completed[row-1]=DWT->CYCCNT-burst.start[row-1];
    if (!(TIM2->SR&TIM_SR_UIF) || (TIM2->CR1&TIM_CR1_CEN)) return DEADLINE;
#endif
    int raw[]={ADC1->JDR1, ADC3->JDR1, ADC2->JDR1};
    ADC1->SR=ADC2->SR=ADC3->SR=0;
#endif
    unsigned peak=0;
    for (unsigned i=0;i<3;i++) {
        int v=current_ma(raw[i]-(int)zero[i]);
        burst.ma[row][i]=v;
        if ((unsigned)magnitude(v)>peak) peak=magnitude(v);
    }
    burst.count=row+1;
    if (peak>report.peak_ma) report.peak_ma=peak;
    if (peak>=750) return CURRENT;
    if (phase_fault(burst.ma[row][SOURCE],burst.ma[row][RETURN_PHASE],burst.ma[row][FLOATING])
        || magnitude(burst.ma[row][FLOATING])>100) return POLARITY;
    if (!(GPIOB->IDR&NF) || (GPIOA->IDR&0x700) ||
        (GPIOB->IDR&0xe000)!=LOW_MASK) return DRIVER;
    return abort_test?STOP:OK;
}
static unsigned arm_pair(void)
{
    if (abort_test || !(GPIOB->IDR&NF)) return STOP;
    if ((GPIOA->IDR&0x700) || (GPIOB->IDR&0xe000)) return DRIVER;
    report.state=DRIVING;
    TIM1->CR2=0;
    TIM1->CR1=TIM_CR1_OPM;
    TIM1->PSC=TIM1->RCR=0;
    TIM1->ARR=2099;
    // PWM2 on source, PWM1 at zero on return. Disable both outputs on floating phase.
    TIM1->CCR1=SOURCE==0 ? 1680 : 0;
    TIM1->CCR2=SOURCE==1 ? 1680 : 0;
    TIM1->CCR3=SOURCE==2 ? 1680 : 0;
    TIM1->CCMR1=(SOURCE==0 ? 0x78 : 0x68) | (SOURCE==1 ? 0x7800 : 0x6800);
    TIM1->CCMR2=SOURCE==2 ? 0x78 : 0x68;
    TIM1->CCER=(TIM_CCER_CC1E|TIM_CCER_CC1NE) << (4*SOURCE) |
               (TIM_CCER_CC1E|TIM_CCER_CC1NE) << (4*RETURN_PHASE);
    TIM1->BDTR=TIM_BDTR_OSSI|TIM_BDTR_OSSR|100u;
    TIM1->EGR=TIM_EGR_UG;
    TIM1->CR2=TIM_CR2_MMS_1;
    ADC1->JSQR=1u<<15;
    ADC3->JSQR=3u<<15;
    ADC2->JSQR=4u<<15;
    ADC1->SR=ADC2->SR=ADC3->SR=0;
#ifdef DELAY_SCAN
    RCC->APB1ENR|=RCC_APB1ENR_TIM2EN;
    (void)RCC->APB1ENR;
    TIM2->CR1=TIM_CR1_OPM;
    TIM2->PSC=0;
    TIM2->ARR=84*4-1;
    TIM2->EGR=TIM_EGR_UG;
    TIM2->SR=0;
    TIM2->CR2=TIM_CR2_MMS_1;
    TIM2->SMCR=TIM_SMCR_SMS_2|TIM_SMCR_SMS_1; // trigger mode ITR0
    ADC1->CR2=ADC2->CR2=ADC3->CR2=ADC_CR2_ADON|ADC_CR2_JEXTSEL_1|ADC_CR2_JEXTSEL_0|ADC_CR2_JEXTEN_0;
#else
    ADC1->CR2=ADC2->CR2=ADC3->CR2=ADC_CR2_ADON|ADC_CR2_JEXTSEL_0|ADC_CR2_JEXTEN_0;
#endif
#ifdef SERIAL_SHUNTS
    ADC2->CR2=ADC3->CR2=0;
    ADC1->CR1|=ADC_CR1_SCAN;
    ADC1->JSQR=(2u<<20)|(1u<<5)|(3u<<10)|(4u<<15);
#endif
    // Match trigger and sample timing for offset calibration. All gates off.
    unsigned sum[3]={0},lo[3]={4095,4095,4095},hi[3]={0};
    for (unsigned j=0;j<64;j++) {
#ifdef DELAY_SCAN
        TIM2->ARR=84*wait_us[j%8]-1;
        TIM2->SR=0;
#endif
        TIM1->EGR=TIM_EGR_UG;
#ifdef SERIAL_SHUNTS
        int scan[3];
        if (!read_injected(scan)) return ADC_TIMEOUT;
        unsigned raw[]={scan[0],scan[1],scan[2]};
#else
        unsigned t=DWT->CYCCNT;
        while (!(ADC1->SR & ADC2->SR & ADC3->SR & ADC_SR_JEOC))
            if (DWT->CYCCNT-t>168*ADC_LIMIT_US) return ADC_TIMEOUT;
        unsigned raw[]={ADC1->JDR1,ADC3->JDR1,ADC2->JDR1};
        ADC1->SR=ADC2->SR=ADC3->SR=0;
#endif
        for (unsigned i=0;i<3;i++) {
            sum[i]+=raw[i];
            if (raw[i]<lo[i]) lo[i]=raw[i];
            if (raw[i]>hi[i]) hi[i]=raw[i];
        }
        delay_us(6);
    }
    for (unsigned i=0;i<3;i++) {
        zero[i]=(sum[i]+32)/64;
        ripple[i]=hi[i]-lo[i];
        if (magnitude((int)zero[i]-2048)>150 || ripple[i]>32 ||
            magnitude((int)zero[i]-(int)report.off[i])>12) return OFFSET;
    }
    if (abort_test || !(GPIOB->IDR&NF)) return STOP;
    pin(GPIOB,13+SOURCE,2,1);
    pin(GPIOB,13+RETURN_PHASE,2,1);
    pin(GPIOA,8+SOURCE,2,1);
    TIM1->BDTR|=TIM_BDTR_MOE;
    delay_us(10);
#ifdef DELAY_SCAN
    TIM2->SR=0;
#endif
    TIM1->EGR=TIM_EGR_UG; // baseline with both low sides on, timer stopped
    unsigned rc=capture_b(0);
    if (rc) return rc;
    for (int i=0;i<3;i++) if (magnitude(burst.ma[0][i])>=60) return STOP;
    return OK;
}
static unsigned pulse_block(void)
{
    unsigned rc;
    burst.seen=0;
#ifdef WAVE_CAPTURE
    rc=scope_start();
    if (rc) return rc;
#endif
    for (unsigned n=0;n<BURST_N;n++) {
#ifdef DELAY_SCAN
        TIM2->ARR=84*wait_us[n]-1;
        TIM2->SR=0;
#endif
        if (n) {
            while (DWT->CYCCNT-burst.start[n-1]<8400u)
                if (abort_test || !(GPIOB->IDR&NF)) return STOP;
            if (DWT->CYCCNT-burst.start[n-1]>8800u) return DEADLINE;
        }
        if (abort_test || !(GPIOB->IDR&NF) || (GPIOA->IDR&0x700)
            || (GPIOB->IDR&0xe000)!=LOW_MASK) return STOP;
        TIM1->SR=0;
#ifdef WAVE_CAPTURE
        wave.mark[n]=WAVE_N-DMA2_Stream0->NDTR;
#endif
        burst.start[n]=DWT->CYCCNT;
        TIM1->CR1=TIM_CR1_OPM|TIM_CR1_CEN;
        while (TIM1->CR1&TIM_CR1_CEN) {
            unsigned pins=GPIOA->IDR;
            if (pins&(0x100u<<SOURCE)) burst.seen|=1u<<n;
            if ((pins&(0x700u ^ (0x100u<<SOURCE))) || !(GPIOB->IDR&NF)) return DRIVER;
            if (DWT->CYCCNT-burst.start[n]>5000) return DEADLINE;
        }
        if (!(TIM1->SR&TIM_SR_UIF)) return DEADLINE;
        report.cycles++;
        rc=capture_b(n+1);
        if (rc) return rc;
        if (!(burst.seen&(1u<<n))) return DRIVER;
    }
    TIM1->BDTR &= ~TIM_BDTR_MOE;
    return OK;
}

#ifndef SIX_STEP
static unsigned drive(void)
{
    unsigned rc=arm_pair();
    if (!rc) rc=pulse_block();
#ifdef WAVE_CAPTURE
    TIM1->BDTR &= ~TIM_BDTR_MOE;
    delay_us(100);
    unsigned end=scope_end();
    if (!rc) rc=end;
#endif
    return rc;
}
#else
// One electrical revolution. Commutation is timed, angle is telemetry only.
// Fixed 1 ms slots, eight individually guarded one-shots, coast between blocks.
static unsigned spin_once(unsigned start)
{
    extern void sample_angle(void);
    sample_angle();
    if (spi_errors) return SENSOR;
    report.before=ma730_frame;
    for (unsigned k=0;k<SECTORS;k++) {
        spin.sector=k;
        spin.block=0;
        SOURCE=pair[k][0];
        RETURN_PHASE=pair[k][1];
        FLOATING=3-SOURCE-RETURN_PHASE;
        LOW_MASK=(1u<<(13+SOURCE))|(1u<<(13+RETURN_PHASE));
        IWDG->KR=0xaaaa;
        unsigned rc=arm_pair();
        if (rc) return rc;
        for (unsigned b=0;b<BLOCKS;b++) {
            spin.block=b;
            unsigned t=DWT->CYCCNT;
            if (t-start>168u*320000u) return DEADLINE;
            if (abort_test || !(GPIOB->IDR&NF)) return STOP;
            if (b) {
                TIM1->BDTR|=TIM_BDTR_MOE;
                delay_us(10);
            }
            rc=pulse_block();
            if (rc) return rc;
            for (unsigned i=0;i<3;i++) {
                int total=0;
                for (unsigned n=1;n<=BURST_N;n++) total+=burst.ma[n][i];
                spin.mean[i]=total/BURST_N;
            }
            sample_angle();
            spin.angle[k*BLOCKS+b]=ma730_frame;
            if (spi_errors) return SENSOR;
            if (!resolved(spin.mean[SOURCE],spin.mean[RETURN_PHASE],spin.mean[FLOATING]))
                return NO_CURRENT;
            spin.accepted++;
            rc=bus_check();
            if (rc) return rc;
            if (DWT->CYCCNT-t>=168000) return DEADLINE;
            while (DWT->CYCCNT-t<168000)
                if (abort_test || !(GPIOB->IDR&NF)) return STOP;
            IWDG->KR=0xaaaa;
        }
        TIM1->CCER=0;
        TIM1->CR2=0;
        TIM2->SMCR=0;
        ADC1->CR2=ADC2->CR2=ADC3->CR2=ADC_CR2_ADON;
        for (unsigned i=0;i<3;i++) {
            pin(GPIOA,8+i,1,0);
            pin(GPIOB,13+i,1,0);
        }
        delay_us(100);
    }
    return OK;
}
static unsigned drive(void)
{
    unsigned start=DWT->CYCCNT;
    unsigned rc=spin_once(start);
    TIM1->BDTR &= ~TIM_BDTR_MOE;
    spin.elapsed_us=(DWT->CYCCNT-start)/168;
    return rc;
}
#endif
