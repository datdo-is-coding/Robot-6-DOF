// Regular ADCs sample continuously into independent DMA buffers.
// Injected protection samples preempt regular conversions during a burst.
enum { WAVE_N=1024 };
volatile struct {
    uint16_t raw[3][WAVE_N];
    uint32_t mark[10], count[3], flags, cal, vref, factory;
} wave;
static ADC_TypeDef *const units[]={ADC1,ADC3,ADC2};
static DMA_Stream_TypeDef *const streams[]={DMA2_Stream0,DMA2_Stream1,DMA2_Stream2};
static unsigned scope_start(void)
{
    RCC->AHB1ENR|=RCC_AHB1ENR_DMA2EN;
    (void)RCC->AHB1ENR;
    DMA2->LIFCR=0x003d0f7d;
    for (unsigned i=0;i<3;i++) {
        DMA_Stream_TypeDef *s=streams[i];
        if (s->CR&DMA_SxCR_EN) return ADC_TIMEOUT;
        s->PAR=(uint32_t)&units[i]->DR;
        s->M0AR=(uint32_t)wave.raw[i];
        s->NDTR=WAVE_N;
        unsigned ch=i==0?0:(i==1?2:1);
        s->CR=(ch<<25)|DMA_SxCR_MSIZE_0|DMA_SxCR_PSIZE_0|DMA_SxCR_MINC|DMA_SxCR_PL_1|DMA_SxCR_EN;
        units[i]->SQR3=channel[i];
        units[i]->SR=0;
        units[i]->CR2|=ADC_CR2_DMA|ADC_CR2_CONT|ADC_CR2_DDS;
    }
    ADC1->CR2|=ADC_CR2_SWSTART;
    ADC3->CR2|=ADC_CR2_SWSTART;
    ADC2->CR2|=ADC_CR2_SWSTART;
    delay_us(60);
    for (unsigned i=0;i<3;i++) if (streams[i]->NDTR>WAVE_N-20) return ADC_TIMEOUT;
    return OK;
}
static unsigned scope_end(void)
{
    unsigned err=0;
    for (unsigned i=0;i<3;i++) {
        if (units[i]->SR&ADC_SR_OVR) err=ADC_TIMEOUT;
        units[i]->CR2=0;
        streams[i]->CR=0;
    }
    delay_us(5);
    for (unsigned i=0;i<3;i++) {
        wave.count[i]=WAVE_N-streams[i]->NDTR;
        if (wave.count[i]<20 || wave.count[i]>=WAVE_N) err=ADC_TIMEOUT;
        units[i]->CR2=ADC_CR2_ADON;
    }
    wave.flags=DMA2->LISR;
    delay_us(10);
    return err;
}
static unsigned scope_cal(void)
{
    if ((GPIOA->IDR&0x700) || (GPIOB->IDR&0xe000) || (TIM1->BDTR&TIM_BDTR_MOE)) return DRIVER;
    ADC->CCR|=ADC_CCR_TSVREFE;
    ADC1->SMPR1=7u<<21;
    delay_us(20);
    unsigned sum=0;
    for (unsigned i=0;i<32;i++) {
        ADC1->SQR3=17;
        ADC1->SR=0;
        ADC1->CR2|=ADC_CR2_SWSTART;
        unsigned t=DWT->CYCCNT;
        while (!(ADC1->SR&ADC_SR_EOC)) if (DWT->CYCCNT-t>168*45) return ADC_TIMEOUT;
        sum+=ADC1->DR;
    }
    wave.vref=(sum+16)/32;
    wave.factory=*(volatile uint16_t*)0x1fff7a2a;
    ADC->CCR&=~ADC_CCR_TSVREFE;
    IWDG->KR=0xaaaa;
    unsigned rc=scope_start();
    if (rc) { scope_end(); return rc; }
    delay_us(200);
    wave.mark[8]=WAVE_N-DMA2_Stream0->NDTR;
    GPIOC->BSRR=1u<<4;
    delay_us(200);
    wave.cal=!!(GPIOC->IDR&(1u<<4));
    GPIOC->BSRR=1u<<20;
    wave.mark[9]=WAVE_N-DMA2_Stream0->NDTR;
    delay_us(450);
    rc=scope_end();
    if (!wave.cal || !(GPIOB->IDR&NF)) return DRIVER;
    IWDG->KR=0xaaaa;
    return rc;
}
