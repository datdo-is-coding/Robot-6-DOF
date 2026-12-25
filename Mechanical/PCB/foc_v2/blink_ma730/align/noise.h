// Static diagnostic. No timer outputs. Software-triggered injected groups
// map A,B,C to ADC1,3,2 as in the burst test. Also compare PA3 on ADC1.
static unsigned static_noise(void)
{
    RCC->APB2ENR|=RCC_APB2ENR_ADC2EN|RCC_APB2ENR_ADC3EN;
    (void)RCC->APB2ENR;
    ADC2->CR2=ADC3->CR2=ADC_CR2_ADON;
    delay_us(1000);
    unsigned saved=ADC1->SMPR2;
    for (unsigned pass=0;pass<2;pass++) {
#ifdef REVERSE_NOISE
        unsigned m=1-pass;
#else
        unsigned m=pass;
#endif
        unsigned sm=m?6:2; // 144 or 28 clocks
        ADC1->SMPR2=ADC2->SMPR2=ADC3->SMPR2=(sm<<3)|(sm<<9)|(sm<<12)|(3<<18);
        ADC2->JSQR=4u<<15;
        ADC3->JSQR=3u<<15;
        for (unsigned i=0;i<5;i++) {
            report.stats[m][i][0]=4095;
            for(unsigned j=1;j<4;j++) report.stats[m][i][j]=0;
        }
        for (unsigned n=0;n<1024;n++) {
            if (abort_test || !(GPIOB->IDR&NF) || (GPIOA->IDR&0x700) ||
                (GPIOB->IDR&0xe000) || (TIM1->BDTR&TIM_BDTR_MOE)) return STOP;
            IWDG->KR=0xaaaa;
            unsigned start=DWT->CYCCNT;
            int raw[5];
            for (unsigned b=0;b<2;b++) {
                ADC1->JSQR=(b?3u:1u)<<15;
                ADC1->SR=ADC2->SR=ADC3->SR=0;
                unsigned go=ADC_CR2_ADON|ADC_CR2_JSWSTART;
                ADC1->CR2=go;
                ADC3->CR2=go;
                ADC2->CR2=go;
                while (!(ADC1->SR & ADC2->SR & ADC3->SR & ADC_SR_JEOC))
                    if (DWT->CYCCNT-start>168*32) return ADC_TIMEOUT;
                raw[b?3:0]=ADC1->JDR1;
                raw[b?4:1]=ADC3->JDR1;
                int c=ADC2->JDR1;
                if (!b) raw[2]=c;
            }
            for (unsigned i=0;i<5;i++) {
                volatile uint32_t *s=report.stats[m][i];
                unsigned v=raw[i];
                if (v<s[0]) s[0]=v;
                if (v>s[1]) s[1]=v;
                s[2]+=v;
                int delta=raw[i]-2000;
                s[3]+=delta*delta;
            }
            while (DWT->CYCCNT-start<8400) {}
        }
    }
    ADC1->SMPR2=saved;
    return OK;
}
