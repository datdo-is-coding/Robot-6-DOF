// RAM-only passive PA6 probe. HSI after reset, no pins driven, no flash writes.
#include "stm32f4xx.h"
#include "limits.h"
volatile struct {
    uint32_t mean, min, max, mv_nominal, vrefint, blocks, timeout;
} sense;

void _init(void) {}

static unsigned adc(unsigned channel)
{
    ADC1->SQR3 = channel;
    ADC1->SR = 0;
    ADC1->CR2 |= ADC_CR2_SWSTART;
    unsigned timeout = 100000;
    while (!(ADC1->SR & ADC_SR_EOC))
        if (!--timeout) {
            sense.timeout++;
            return 0;
        }
    return ADC1->DR;
}

int main(void)
{
    SCB->VTOR = 0x20000000u;
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOAEN;
    RCC->APB2ENR |= RCC_APB2ENR_ADC1EN;
    (void)RCC->APB2ENR;
    GPIOA->MODER |= 3u << 12;
    ADC->CCR = ADC_CCR_TSVREFE;
    ADC1->SMPR2 = 7u << 18;
    ADC1->SMPR1 = 7u << 21;
    ADC1->CR2 = ADC_CR2_ADON;
    for (unsigned i=0; i<20000; ++i) __NOP();
    for (;;) {
        unsigned lo=4095, hi=0, sum=0, ref=0;
        for (unsigned i=0; i<256; i++) {
            unsigned v=adc(6);
            if (v<lo) lo=v;
            if (v>hi) hi=v;
            sum+=v;
            ref+=adc(17);
        }
        sense.mean=(sum+128)/256;
        sense.min=lo;
        sense.max=hi;
        sense.mv_nominal=bus_mv(sense.mean);
        sense.vrefint=(ref+128)/256;
        sense.blocks++;
    }
}
