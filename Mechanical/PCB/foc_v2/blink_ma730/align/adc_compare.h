// Compare one ADC and all three at each prescaler, with and without auto trim.
volatile uint16_t sweep[2][3][2][3][256];
static unsigned compare_adc(void) {
    RCC->APB2ENR|=RCC_APB2ENR_ADC2EN|RCC_APB2ENR_ADC3EN;
    (void)RCC->APB2ENR;
    ADC2->SMPR2=ADC3->SMPR2=ADC1->SMPR2;
    for(unsigned trim=0; trim<2; trim++) {
        if(trim) {
            GPIOC->BSRR=1u<<4;
            delay_us(200);
            GPIOC->BSRR=1u<<20;
            delay_us(500);
        }
        for (unsigned p=0;p<3;p++) {
            ADC1->CR2=ADC2->CR2=ADC3->CR2=0;
            ADC->CCR=(p+1)<<16;
            ADC1->CR2=ADC2->CR2=ADC3->CR2=ADC_CR2_ADON;
            delay_us(20);
            for (unsigned parallel=0;parallel<2;parallel++) {
                ADC2->SQR3=4;
                ADC3->SQR3=3;
                for(unsigned i=0;i<256;i++) {
                    IWDG->KR=0xaaaa;
                    if (abort_test || !(GPIOB->IDR&NF) || (GPIOA->IDR&0x700) ||
                        (GPIOB->IDR&0xe000) || (TIM1->BDTR&TIM_BDTR_MOE)) return STOP;
                    if (!parallel) {
                        for(unsigned j=0;j<3;j++) {
                            int a=adc(channel[j]);
                            if(a<0) return ADC_TIMEOUT;
                            sweep[trim][p][0][j][i]=a;
                        }
                    } else {
                        ADC1->SQR3=1;
                        ADC1->SR=ADC2->SR=ADC3->SR=0;
                        unsigned t=DWT->CYCCNT;
                        unsigned go=ADC_CR2_ADON|ADC_CR2_SWSTART;
                        ADC1->CR2=go;
                        ADC3->CR2=go;
                        ADC2->CR2=go;
                        while(!(ADC1->SR & ADC2->SR & ADC3->SR & ADC_SR_EOC))
                            if(DWT->CYCCNT-t>1680) return ADC_TIMEOUT;
                        sweep[trim][p][1][0][i]=ADC1->DR;
                        sweep[trim][p][1][1][i]=ADC3->DR;
                        sweep[trim][p][1][2][i]=ADC2->DR;
                    }
                    delay_us(20);
                }
            }
        }
    }
    ADC1->CR2=ADC2->CR2=ADC3->CR2=0;
    ADC->CCR=ADC_CCR_ADCPRE_0;
    ADC1->CR2=ADC_CR2_ADON;
    delay_us(10);
    return OK;
}
