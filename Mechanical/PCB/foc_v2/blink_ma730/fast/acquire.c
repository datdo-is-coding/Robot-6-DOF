#include "stm32f4xx.h"
#include "acquire.h"

volatile uint16_t ring[RING] __attribute__((aligned(4)));
static uint16_t zero;
uint8_t filter_fw, field, config_mismatch;
volatile uint8_t threshold_reg, weak_reads, strong_reads, raw_low_reads;
volatile uint16_t period_ticks = PERIOD_TICKS;
extern volatile uint32_t ms;

// Use only READ (010) and angle (000) commands. Leave NVM unchanged.
static uint16_t transfer(uint16_t command)
{
    GPIOA->BSRR = 1u << 31;
    for (unsigned i=0; i<24; i++) __NOP();
    SPI3->DR = command;
    uint32_t budget = 20000;
    while ((SPI3->SR & (SPI_SR_BSY | SPI_SR_RXNE)) != SPI_SR_RXNE)
        if (!--budget) { ++spi_errors; break; }
    uint16_t value = SPI3->DR;
    for (unsigned i=0; i<16; i++) __NOP();
    GPIOA->BSRR = 1u << 15;
    for (unsigned i=0; i<200; i++) __NOP();
    return value;
}

static uint8_t read_reg(unsigned addr)
{
    transfer(0x4000u | (addr << 8));
    return transfer(0) >> 8;
}

void acquire_init(void)
{
    while (ms < 300) __WFI();
    filter_fw = read_reg(14);
    threshold_reg = read_reg(6);
    // MA732 datasheet p.22: ignore false MGL pulses via MG1L/MG2L.
    for (int i=0; i<64; ++i) {
        field = read_reg(27);
        raw_low_reads += !!(field & 0x40);
        weak_reads += !(field & 0x0c);
        strong_reads += !!(field & 0x80);
    }
    field = (field & 0xbf) | (weak_reads >= 32 ? 0x40 : 0);
    uint8_t ppt = read_reg(5);
    SPI3->CR1 &= ~SPI_CR1_SPE;
    SPI3->CR1 &= ~SPI_CR1_BR;
    SPI3->CR1 |= SPI_CR1_SPE;
    for (int i=0; i<64; i++) {
        if (read_reg(14) != filter_fw || read_reg(5) != ppt) config_mismatch++;
    }

    RCC->AHB1ENR |= RCC_AHB1ENR_DMA1EN;
    RCC->APB1ENR |= RCC_APB1ENR_TIM2EN;
    (void)RCC->APB1ENR;
    // TIM2 CH1 drives PA15 low at rollover. CH2 starts the 16-bit
    // transfer after 10 timer ticks. 64 ticks of SCK plus bus margin.
    TIM2->CR1 = TIM_CR1_ARPE;
    TIM2->ARR = period_ticks - 1;
    TIM2->CCR1 = 96;
    TIM2->CCR2 = 10;
    TIM2->CCMR1 = TIM_CCMR1_OC1M_1 | TIM_CCMR1_OC1M_2;
    TIM2->CCER = TIM_CCER_CC1E | TIM_CCER_CC1P;
    TIM2->EGR = TIM_EGR_UG;
    TIM2->CNT = 97;
    TIM2->SR = 0;
    GPIOA->AFR[1] = (GPIOA->AFR[1] & ~(15u<<28)) | (1u<<28);
    GPIOA->OSPEEDR |= 3u << 30;
    GPIOA->MODER = (GPIOA->MODER & ~(3u<<30)) | (2u<<30);

    uint32_t common = DMA_SxCR_MSIZE_0 | DMA_SxCR_PSIZE_0 | DMA_SxCR_CIRC;
    DMA1_Stream0->PAR = (uint32_t)&SPI3->DR;
    DMA1_Stream0->M0AR = (uint32_t)ring;
    DMA1_Stream0->NDTR = RING;
    DMA1_Stream0->CR = common | DMA_SxCR_MINC | DMA_SxCR_PL_1 | DMA_SxCR_EN;
    // DMA1 stream 6 channel 3 is TIM2_CH2. The destination is SPI3_DR.
    DMA1_Stream6->PAR = (uint32_t)&SPI3->DR;
    DMA1_Stream6->M0AR = (uint32_t)&zero;
    DMA1_Stream6->NDTR = 1;
    DMA1_Stream6->CR = common | DMA_SxCR_DIR_0 | (3u<<25) | DMA_SxCR_PL | DMA_SxCR_EN;
    SPI3->CR2 = SPI_CR2_RXDMAEN;
    TIM2->DIER = TIM_DIER_CC2DE;
    TIM2->CR1 |= TIM_CR1_CEN;
}

void acquire_poll(void)
{
    static uint32_t prev;
    uint32_t pos = RING - DMA1_Stream0->NDTR;
    samples += (pos - prev) & (RING - 1);
    prev = pos;
    if (period_ticks >= 112 && period_ticks <= 8400 && period_ticks != TIM2->ARR + 1)
        TIM2->ARR = period_ticks - 1;
    if ((SPI3->SR & (SPI_SR_OVR | SPI_SR_MODF)) ||
        (DMA1->LISR & (DMA_LISR_TEIF0 | DMA_LISR_DMEIF0)) ||
        (DMA1->HISR & (DMA_HISR_TEIF6 | DMA_HISR_DMEIF6))) {
        TIM2->CR1 &= ~TIM_CR1_CEN;
        GPIOA->BSRR = 1u<<15;
        GPIOA->MODER = (GPIOA->MODER & ~(3u<<30)) | (1u<<30);
        spi_errors = 1;
    }
}
