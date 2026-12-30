#pragma once
// TIM1 center-aligned PWM2 on internal CH4. OC4REF rises on the up
// count and falls on the down count. Only the rising edge triggers ADCs.
enum { BIAS_PAIRS=2048 };
static void center_timer(void)
{
    TIM1->CR1=0;
    TIM1->CNT=0;
    TIM1->CR1=TIM_CR1_ARPE|TIM_CR1_CMS_1;
    TIM1->ARR=CENTER_TOP;
    TIM1->RCR=1; // UG initializes the counter, next update at the valley.
    TIM1->CCMR2=0x7868;
    TIM1->CCR4=PI_TRIGGER_TICKS;
    TIM1->CR2=TIM_CR2_MMS;
}
static void sync_stop(void)
{
    TIM1->CR2=0;
    TIM1->RCR=0;
    ADC1->CR2=ADC2->CR2=ADC3->CR2=0;
    ADC1->CR1=ADC2->CR1=ADC3->CR1=0;
    ADC1->SR=ADC2->SR=ADC3->SR=0;
    ADC1->SMPR2=ADC2->SMPR2=ADC3->SMPR2=(2<<3)|(2<<9)|(2<<12)|(3<<18);
    ADC1->CR2=ADC2->CR2=ADC3->CR2=ADC_CR2_ADON;
    sync_active=0;
    delay_us(10);
    (void)adc(6);
}
static unsigned sync_start(void)
{
    if((TIM1->CR1&TIM_CR1_CEN)||(TIM1->BDTR&TIM_BDTR_MOE))return STOP;
    center_timer();
    ADC_TypeDef *const units[]={ADC1,ADC3,ADC2};
    for(unsigned i=0;i<3;i++){
        ADC_TypeDef *a=units[i];
        unsigned ch=channel[i];
        a->CR2=0;
        a->CR1=ADC_CR1_SCAN;
        a->SMPR2=(2<<3)|(2<<9)|(2<<12)|(3<<18);
        // JSQR is right aligned towards JSQ4. Sample each shunt twice.
        // Only ADC1 adds PA6 after the simultaneous current ranks.
        a->JSQR=i ? (1u<<20)|(ch<<10)|(ch<<15)
                  : (2u<<20)|(ch<<5)|(ch<<10)|(6u<<15);
        a->SR=0;
        a->CR2=ADC_CR2_ADON|ADC_CR2_JEXTSEL_0|ADC_CR2_JEXTEN_0;
    }
    delay_us(10);
    sync_active=1;
    return OK;
}
static int sync_pair(void)
{
    unsigned start=DWT->CYCCNT;
    while(!(ADC1->SR & ADC2->SR & ADC3->SR & ADC_SR_JEOC)){
        if(DWT->CYCCNT-start>6000 || abort_test || !(GPIOB->IDR&NF))break;
    }
    unsigned t=8400-TIM1->CNT,s1=ADC1->SR,s2=ADC2->SR,s3=ADC3->SR;
    if(!(s1&s2&s3&ADC_SR_JEOC) || ((s1|s2|s3)&ADC_SR_OVR) ||
       !(TIM1->CR1&TIM_CR1_DIR) || t<PI_TRIGGER_TICKS+PI_SCAN_TICKS ||
       t>6100 || abort_test || !(GPIOB->IDR&NF)){
        scan_stats.bad_flags=s2|(s3<<16);
        scan_stats.adc_sr=s1|(t<<16);
        return 0;
    }
    pair_raw[0][0]=ADC1->JDR1;pair_raw[0][1]=ADC1->JDR2;
    pair_raw[1][0]=ADC3->JDR1;pair_raw[1][1]=ADC3->JDR2;
    pair_raw[2][0]=ADC2->JDR1;pair_raw[2][1]=ADC2->JDR2;
    scan_stats.vbus=ADC1->JDR3;
    ADC1->SR=ADC2->SR=ADC3->SR=0;
    if(t<scan_stats.earliest)scan_stats.earliest=t;
    if(t>scan_stats.latest)scan_stats.latest=t;
    scan_stats.scans++;
    return 1;
}
