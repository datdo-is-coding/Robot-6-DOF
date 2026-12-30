#include "stm32f4xx.h"
#include <stdbool.h>
#ifdef MA730_USB
#include "stream.h"
#endif

#ifdef FAST_CAPTURE
#include "acquire.h"
#endif
#define GREEN (1u << 14)
#define GATE  (1u << 9)
#define CS    (1u << 15)

volatile uint32_t ms, clock_fault, spi_errors, samples;
volatile uint16_t ma730_frame, ma730_raw14;
volatile float ma730_deg;

void _init(void) {}  // No board hooks for newlib startup.
void SysTick_Handler(void) { ++ms; }

static bool wait_bits(volatile uint32_t *reg, uint32_t mask, uint32_t expected,
                      uint32_t timeout)
{
    while ((*reg & mask) != expected)
        if (--timeout == 0) return false;
    return true;
}

static void clock_init(void)
{
    RCC->CR |= RCC_CR_HSEON;
    if (!wait_bits(&RCC->CR, RCC_CR_HSERDY, RCC_CR_HSERDY, 2000000)) {
        clock_fault = 1;
        return;
    }
    RCC->APB1ENR |= RCC_APB1ENR_PWREN;
    (void)RCC->APB1ENR;
    PWR->CR |= PWR_CR_VOS;
    FLASH->ACR = FLASH_ACR_LATENCY_5WS | FLASH_ACR_PRFTEN | FLASH_ACR_ICEN | FLASH_ACR_DCEN;
    RCC->CFGR = RCC_CFGR_PPRE1_DIV4 | RCC_CFGR_PPRE2_DIV2;
    // HSE 8 MHz / 4 * 168 / 2 = 168 MHz, PLLQ = 7.
    RCC->PLLCFGR = RCC_PLLCFGR_PLLSRC_HSE | 4u | (168u << 6) | (7u << 24);
    RCC->CR |= RCC_CR_PLLON;
    if (!wait_bits(&RCC->CR, RCC_CR_PLLRDY, RCC_CR_PLLRDY, 2000000)) {
        clock_fault = 2;
        return;
    }
    RCC->CFGR |= RCC_CFGR_SW_PLL;
    if (!wait_bits(&RCC->CFGR, RCC_CFGR_SWS, RCC_CFGR_SWS_PLL, 2000000))
        clock_fault = 3;
}

static void spi_init(void)
{
    RCC->APB1RSTR |= RCC_APB1RSTR_SPI3RST;
    RCC->APB1RSTR &= ~RCC_APB1RSTR_SPI3RST;
    // Mode 3, 16 bits, MSB first, PCLK1 / 8 = 5.25 MHz.
    SPI3->CR1 = SPI_CR1_MSTR | SPI_CR1_SSM | SPI_CR1_SSI | SPI_CR1_DFF |
                SPI_CR1_CPOL | SPI_CR1_CPHA | SPI_CR1_BR_1;
    SPI3->CR1 |= SPI_CR1_SPE;
}

static void spi_pin(GPIO_TypeDef *port, unsigned pin)
{
    unsigned shift = (pin % 8) * 4;
    port->AFR[pin / 8] = (port->AFR[pin / 8] & ~(15u << shift)) | (6u << shift);
    port->OSPEEDR |= 2u << (2 * pin);
    port->MODER = (port->MODER & ~(3u << (2 * pin))) | (2u << (2 * pin));
}

#ifndef FAST_CAPTURE
static void publish_angle(uint16_t frame)
{
    ma730_frame = frame;
    ma730_raw14 = frame >> 2;
#ifndef ROTOR_ALIGN
    ma730_deg = frame * (360.0f / 65536.0f);
#endif
    ++samples;
}

void sample_angle(void)
{
    GPIOA->BSRR = CS << 16;
    for (unsigned i = 0; i < 32; ++i) __NOP();
    SPI3->DR = 0;
    bool ok = wait_bits(&SPI3->SR, SPI_SR_RXNE, SPI_SR_RXNE, 10000) &&
              wait_bits(&SPI3->SR, SPI_SR_BSY, 0, 10000);
    uint16_t frame = SPI3->DR;
    for (unsigned i = 0; i < 32; ++i) __NOP();
    GPIOA->BSRR = CS;
    if (!ok) {
        ++spi_errors;
        spi_init();
        return;
    }
    publish_angle(frame);
}

#endif
#ifdef ROTOR_ALIGN
void align_init(void);
void align_poll(void);
#endif
int main(void)
{
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOAEN | RCC_AHB1ENR_GPIOBEN | RCC_AHB1ENR_GPIOCEN;
    (void)RCC->AHB1ENR;
    GPIOC->BSRR = (GATE << 16) | GREEN; // PC9 disabled, D3 active low
    GPIOC->MODER |= (1u << 18) | (1u << 28);
    GPIOA->BSRR = CS;
    GPIOA->MODER = (GPIOA->MODER & ~(3u << 30)) | (1u << 30);

#if defined(ROTOR_ALIGN) && !defined(SERVO_FLASH)
    SCB->VTOR = 0x20000000u;
#endif
    clock_init();
    SystemCoreClockUpdate();
    SysTick_Config(SystemCoreClock / 1000);
    if (!clock_fault) {
        RCC->APB1ENR |= RCC_APB1ENR_SPI3EN;
        (void)RCC->APB1ENR;
        spi_init();
        spi_pin(GPIOC, 11); // MISO
        spi_pin(GPIOC, 12); // MOSI
        spi_pin(GPIOB, 3);  // SCK, SWO unavailable
#ifdef ROTOR_ALIGN
        align_init();
#endif
#ifdef MA730_USB
        stream_init();
#endif
    }

#ifdef FAST_CAPTURE
    if (!clock_fault) acquire_init();
#else
    uint32_t last_sample = 0;
#endif
    for (;;) {
        uint32_t now = ms;
        GPIOC->BSRR = ((now / (clock_fault ? 75u : 500u)) & 1u) ? GREEN : GREEN << 16;
#ifdef FAST_CAPTURE
        if (!clock_fault) {
            acquire_poll();
            fast_poll();
        }
#else
        if (!clock_fault && now != last_sample) {
            last_sample = now;
            sample_angle();
#ifdef ROTOR_ALIGN
            align_poll();
#endif
#ifdef MA730_USB
            stream_poll(now, ma730_frame, samples, spi_errors);
#endif
        }
#ifndef ROTOR_ALIGN
        __WFI();
#endif
#endif
    }
}
