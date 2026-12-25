// RAM only. TIM1 PWM2 gives one B pulse at the end of an OPM period.
// A low side stays on for return, C stays high impedance. At update
// CNT=0, B returns low for shunt sampling even if software is late.
volatile int pulse_ma[10][5];
volatile unsigned pulse_seen, pulse_count;
volatile unsigned pre_pins[5];
static unsigned record_b(unsigned row)
{
    int raw[5];
    if (!(GPIOB->IDR&NF)) return DRIVER;
    if (abort_test) return STOP;
    if (!read_phases(raw)) return ADC_TIMEOUT;
    unsigned peak=0;
    for (unsigned i=0;i<5;i++) {
        int ma=current_ma(raw[i]-(int)zero[i]);
        pulse_ma[row][i]=ma;
        if ((unsigned)magnitude(ma)>peak) peak=magnitude(ma);
    }
    pulse_count=row+1;
    if (peak>report.peak_ma) report.peak_ma=peak;
    if (peak>=750) return CURRENT;
    // B sources, A sinks. C is disconnected.
    if (phase_fault(pulse_ma[row][1],pulse_ma[row][0],pulse_ma[row][2])
        || magnitude(pulse_ma[row][2])>100) return POLARITY;
    return OK;
}
static unsigned drive(void)
{
    if (abort_test || !(GPIOB->IDR&NF)) return STOP;
    if ((GPIOA->IDR&0x700) || (GPIOB->IDR&0xe000)) return DRIVER;
    report.state=DRIVING;
    TIM1->CR1=TIM_CR1_OPM;
    TIM1->PSC=TIM1->RCR=0;
    TIM1->ARR=1680+420-1;
    TIM1->CCR1=0;
    TIM1->CCR2=1680;
    TIM1->CCMR1=0x7868;
    // Enable the pair for complementary CH1N. PA8 stays GPIO low.
    TIM1->CCER=TIM_CCER_CC1E|TIM_CCER_CC1NE|TIM_CCER_CC2E|TIM_CCER_CC2NE;
    TIM1->BDTR=TIM_BDTR_OSSI|TIM_BDTR_OSSR|100u;
    TIM1->EGR=TIM_EGR_UG;
    TIM1->SR=0;
    pin(GPIOB,13,2,1);
    pin(GPIOB,14,2,1);
    pin(GPIOA,9,2,1);
    TIM1->BDTR|=TIM_BDTR_MOE;
    delay_us(8);
    unsigned rc=record_b(0);
    if (rc) return rc;
    pre_pins[0]=GPIOA->IDR; pre_pins[1]=GPIOB->IDR; pre_pins[2]=TIM1->CNT;
    pre_pins[3]=TIM1->CCER; pre_pins[4]=TIM1->BDTR;
    if (report.peak_ma>=60 || (GPIOA->IDR&0x700) ||
        (GPIOB->IDR&0xe000)!=0x6000 || !(GPIOB->IDR&NF)) return STOP;
    unsigned t=DWT->CYCCNT;
    TIM1->CR1=TIM_CR1_OPM|TIM_CR1_CEN;
    while (TIM1->CR1&TIM_CR1_CEN) {
        unsigned pins=GPIOA->IDR;
        if (pins&0x200) pulse_seen=1;
        if ((pins&0x500) || !(GPIOB->IDR&NF)) return DRIVER;
        if (DWT->CYCCNT-t>5000) return DEADLINE;
    }
    report.cycles=!!(TIM1->SR&TIM_SR_UIF);
    delay_us(2);
    if (!report.cycles || (GPIOA->IDR&0x700) ||
        (GPIOB->IDR&0xe000)!=0x6000) return DRIVER;
    for (unsigned i=1;i<10;i++) {
        rc=record_b(i);
        if (rc) return rc;
    }
    TIM1->BDTR &= ~TIM_BDTR_MOE;
    return pulse_seen ? OK : DRIVER;
}
