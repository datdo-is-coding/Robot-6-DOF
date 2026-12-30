#pragma once
// TIM1 update resets TIM2 over ITR0. TIM2_CC2 at 84 MHz triggers ADC1.
#ifndef PI_CENTER
#ifdef SYNC_FOUR
// 12 x (15+12) + (56+12) at 21 MHz. Scan from 8.5 to 27.2 us.
enum { ADC_DELAY=714, SCAN_WORDS=13, BIAS_PAIRS=1024 };
#elif defined(PI_ADC_WINDOW)
// Use 15-cycle acquisition on the six current ranks, 56 on Vbus.
enum { ADC_DELAY=PI_TRIGGER_TICKS/2, SCAN_WORDS=7, BIAS_PAIRS=2048 };
_Static_assert(ADC_DELAY*2-PI_MAX_CCR>=PI_SETTLE_TICKS,"low-side margin");
#elif defined(TWO_SHUNT_AB)
// Start at 9 us. Seven 68-cycle conversions finish around 31.7 us.
enum { ADC_DELAY=756, SCAN_WORDS=7, BIAS_PAIRS=2048 };
#else
// 6 x (28+12) + (56+12) cycles at 21 MHz, complete around 27.2 us.
enum { ADC_DELAY=1050, SCAN_WORDS=7, BIAS_PAIRS=2048 };
#endif
_Static_assert(BIAS_PAIRS*PHASE_SAMPLES==4096,"bias normalization");
_Static_assert(SCAN_WORDS==3*PHASE_SAMPLES+1,"ADC ranks");
static volatile uint16_t scan_words[SCAN_WORDS];
#endif
#ifdef SERVO_USB
static unsigned coarse128[3];
#endif
static unsigned sync_active;
volatile struct {
    unsigned scans,earliest,latest,bad_flags,ndtr,adc_sr;
    unsigned sum[3],squares[3],min[3],max[3],offset128[3],vbus;
} scan_stats;
#ifdef PI_CENTER
#include "adc_center.h"
#else
static void sync_stop(void)
{
    TIM2->CR1=0;
    TIM2->SMCR=0;
    TIM1->CR2=0;
    ADC1->CR2=0;
    DMA2_Stream0->CR&=~DMA_SxCR_EN;
    ADC1->CR1=0;
    ADC1->SMPR2=(2<<3)|(2<<9)|(2<<12)|(3<<18);
    ADC1->SQR1=ADC1->SQR2=0;
    ADC1->SR=0;
    ADC1->CR2=ADC_CR2_ADON;
    sync_active=0;
    delay_us(10);
    (void)adc(6); // Discard the first conversion after re-enabling ADC1.
}
static unsigned sync_start(void)
{
    RCC->APB1ENR|=RCC_APB1ENR_TIM2EN;
    RCC->AHB1ENR|=RCC_AHB1ENR_DMA2EN;
    (void)RCC->AHB1ENR;
    DMA_Stream_TypeDef *s=DMA2_Stream0;
    if((s->CR&DMA_SxCR_EN) || (TIM1->CR1&TIM_CR1_CEN) ||
       (TIM1->BDTR&TIM_BDTR_MOE))return STOP;
    TIM2->CR1=0;
    TIM2->PSC=0; TIM2->ARR=0xffffffffu;
    TIM2->CCR2=ADC_DELAY;
    TIM2->CCMR1=TIM_CCMR1_OC2M;
    TIM2->CCER=TIM_CCER_CC2E;
    TIM2->EGR=TIM_EGR_UG;
    TIM2->CNT=ADC_DELAY+1;
    TIM2->SR=0;
    DMA2->LIFCR=0x3du;
    s->PAR=(uint32_t)&ADC1->DR;
    s->M0AR=(uint32_t)scan_words;
    s->NDTR=SCAN_WORDS;
    s->FCR=0;
    s->CR=DMA_SxCR_MSIZE_0|DMA_SxCR_PSIZE_0|DMA_SxCR_MINC|
          DMA_SxCR_PL_1|DMA_SxCR_CIRC|DMA_SxCR_EN;
    ADC1->CR2=0;
    ADC1->CR1=ADC_CR1_SCAN;
    ADC1->SQR1=(SCAN_WORDS-1u)<<20;
#ifdef SYNC_FOUR
    ADC1->SMPR2=(1<<3)|(1<<9)|(1<<12)|(3<<18);
    ADC1->SQR1|=6;
    ADC1->SQR2=4u|(1u<<5)|(3u<<10)|(3u<<15)|(1u<<20)|(4u<<25);
#else
#ifdef PI_ADC_WINDOW
    ADC1->SMPR2=(1<<3)|(1<<9)|(1<<12)|(3<<18);
#elif defined(TWO_SHUNT_AB)
    ADC1->SMPR2=(3<<3)|(3<<9)|(3<<12)|(3<<18);
#endif
    ADC1->SQR2=6; // PA6 last; no software conversion during a scan
#endif
    ADC1->SQR3=4u|(1u<<5)|(3u<<10)|(3u<<15)|(1u<<20)|(4u<<25);
    ADC1->SR=0;
    ADC1->CR2=ADC_CR2_ADON|ADC_CR2_DMA|ADC_CR2_DDS|
              ADC_CR2_EXTSEL_0|ADC_CR2_EXTSEL_1|ADC_CR2_EXTEN_0;
    delay_us(10);
    TIM1->CR2=TIM_CR2_MMS_1;
    TIM2->SMCR=TIM_SMCR_SMS_2;
    TIM2->CR1=TIM_CR1_CEN;
    sync_active=1;
    return OK;
}
static int sync_pair(void)
{
    unsigned start=DWT->CYCCNT;
    while(!(DMA2->LISR&DMA_LISR_TCIF0)){
        if(DWT->CYCCNT-start>6000 || abort_test || !(GPIOB->IDR&NF))break;
    }
    unsigned f=DMA2->LISR,t=TIM1->CNT;
    if((f&0x3du)!=(DMA_LISR_TCIF0|DMA_LISR_HTIF0) ||
       (ADC1->SR&ADC_SR_OVR) || DMA2_Stream0->NDTR!=SCAN_WORDS ||
       t<4400 || t>6100 || !(GPIOB->IDR&NF) || abort_test){
        scan_stats.bad_flags=f;scan_stats.ndtr=DMA2_Stream0->NDTR;
        scan_stats.adc_sr=ADC1->SR|(t<<16);
        return 0;
    }
    __DMB();
    pair_raw[0][0]=scan_words[1];pair_raw[0][1]=scan_words[4];
    pair_raw[1][0]=scan_words[2];pair_raw[1][1]=scan_words[3];
    pair_raw[2][0]=scan_words[0];pair_raw[2][1]=scan_words[5];
#ifdef SYNC_FOUR
    pair_raw[0][2]=scan_words[7];pair_raw[0][3]=scan_words[10];
    pair_raw[1][2]=scan_words[8];pair_raw[1][3]=scan_words[9];
    pair_raw[2][2]=scan_words[6];pair_raw[2][3]=scan_words[11];
#endif
    scan_stats.vbus=scan_words[SCAN_WORDS-1];
    DMA2->LIFCR=0x3du;
    if(t<scan_stats.earliest)scan_stats.earliest=t;
    if(t>scan_stats.latest)scan_stats.latest=t;
    scan_stats.scans++;
    return 1;
}
#endif
// GPIO low, MOE disabled. No phase drive, even during timer updates.
static unsigned sync_bias(void)
{
    if((GPIOA->IDR&0x700)||(GPIOB->IDR&0xe000))return DRIVER;
    scan_stats.bad_flags=scan_stats.adc_sr=0;
    scan_stats.scans=scan_stats.latest=0;
    scan_stats.earliest=8400;
    for(int i=0;i<3;i++){
        scan_stats.sum[i]=scan_stats.squares[i]=scan_stats.max[i]=0;
        scan_stats.min[i]=4095;
    }
    TIM1->CCER=0;
#ifndef PI_CENTER
    TIM1->CR1=TIM_CR1_ARPE;
    TIM1->ARR=8399;
#endif
    unsigned rc=sync_start();
    if(rc)return rc;
    TIM1->EGR=TIM_EGR_UG;
    TIM1->SR=0;
    TIM1->CR1|=TIM_CR1_CEN;
    for(unsigned n=0;n<BIAS_PAIRS;n++){
        if(n){
            unsigned start=DWT->CYCCNT;
            while(!(TIM1->SR&TIM_SR_UIF))if(DWT->CYCCNT-start>8400)return DEADLINE;
            TIM1->SR=0;
        }
#ifdef SERVO_USB
        control_service();
        if(abort_test)return STOP;
#endif
        if(!sync_pair())return ADC_TIMEOUT;
        if((GPIOA->IDR&0x700)||(GPIOB->IDR&0xe000)||(TIM1->BDTR&TIM_BDTR_MOE))return DRIVER;
        report.mv=bus_mv(scan_stats.vbus);
        if(!bus_ok(report.mv))return BUS;
        for(int i=0;i<3;i++)for(int j=0;j<PHASE_SAMPLES;j++){
            unsigned x=pair_raw[i][j];
            int delta=(int)x-2048;
            if(magnitude(delta)>150)return OFFSET;
            scan_stats.sum[i]+=x;
            scan_stats.squares[i]+=delta*delta;
            if(x<scan_stats.min[i])scan_stats.min[i]=x;
            if(x>scan_stats.max[i])scan_stats.max[i]=x;
        }
        IWDG->KR=0xaaaa;
    }
    TIM1->CR1=0;
    sync_stop();
    for(int i=0;i<3;i++){
        unsigned ref=(scan_stats.sum[i]+16)/32;
        scan_stats.offset128[i]=ref;
#ifdef SERVO_USB
        int baseline=(int)coarse128[i];
#else
        int baseline=128*(int)report.off[i];
#endif
        if(scan_stats.max[i]-scan_stats.min[i]>32 ||
           magnitude((int)ref-baseline)>5*128)return OFFSET;
    }
#ifdef PI_CENTER
    // The coarse software-triggered check is independent. Use the injected
    // offset of each physical ADC for all subsequent drift/zero checks.
    extern volatile unsigned zero[5];
    for(int i=0;i<3;i++)zero[i]=(scan_stats.offset128[i]+64)/128;
#endif
    return OK;
}
