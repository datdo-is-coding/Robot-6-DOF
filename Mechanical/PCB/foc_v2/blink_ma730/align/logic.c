// One PB13 logic pulse only. EN stays low for the entire session.
#include "stm32f4xx.h"
volatile unsigned trigger, trace[8];
void _init(void) {}
int main(void)
{
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOAEN|RCC_AHB1ENR_GPIOBEN|RCC_AHB1ENR_GPIOCEN;
    RCC->APB2ENR |= RCC_APB2ENR_TIM1EN;
    (void)RCC->APB2ENR;
    GPIOC->BSRR=1u<<25;
    GPIOC->MODER |= 1u<<18;
    GPIOA->BSRR=0x700u<<16;
    GPIOB->BSRR=0xe000u<<16;
    GPIOA->MODER |= 0x15u<<16;
    GPIOB->MODER |= 0x15u<<26;
    while(trigger!=0x4c4f4743) {}
    trigger=0;
    trace[0]=GPIOC->IDR;
    trace[1]=GPIOB->IDR;
    if ((trace[0]&512) || (trace[1]&0xe000) || (GPIOA->IDR&0x700)) {
        trace[7]=2;
        for (;;) {}
    }
    // HSI reset clock 16 MHz, 80 timer ticks high.
    TIM1->CR1=TIM_CR1_OPM;
    TIM1->ARR=159;
    TIM1->CCR1=80;
    TIM1->CCMR1=0x68;
    TIM1->CCER=TIM_CCER_CC1NE;
    TIM1->BDTR=TIM_BDTR_OSSI|TIM_BDTR_OSSR;
    TIM1->EGR=TIM_EGR_UG;
    TIM1->SR=0;
    GPIOB->AFR[1]=1u<<20;
    GPIOB->MODER=(GPIOB->MODER&~(3u<<26))|(2u<<26);
    TIM1->BDTR |= TIM_BDTR_MOE;
    TIM1->CR1=TIM_CR1_OPM|TIM_CR1_CEN;
    unsigned pins=0;
    for(unsigned i=0;i<200 && (TIM1->CR1&TIM_CR1_CEN);++i)
        pins |= GPIOB->IDR;
    trace[2]=pins;
    trace[3]=TIM1->SR;
    trace[4]=GPIOB->IDR;
    TIM1->BDTR=0;
    GPIOB->MODER=(GPIOB->MODER&~(3u<<26))|(1u<<26);
    trace[5]=GPIOC->IDR;
    trace[6]=TIM1->CR1;
    trace[7]=1;
    for (;;) {}
}
