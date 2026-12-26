#include "drv8323.h"

static void drv8323_delay_us(uint32_t us) {
    volatile uint32_t count = us * 42U;
    while (count--) {
        __NOP();
    }
}

static void drv8323_spi_setup(SPI_HandleTypeDef *hspi) {
    if (hspi == NULL || hspi->Instance == NULL) return;
    if (hspi->Instance == SPI1) {
        HAL_NVIC_DisableIRQ(SPI1_IRQn);
        /* Internal pull-up (~40 kOhm) in parallel with R51 (4.7 kOhm) is safe for
         * open-drain SDO and distinguishes an open pull-up from a short to GND. */
        GPIOB->PUPDR = (GPIOB->PUPDR & ~(3U << 8)) | (1U << 8);
    }
    /* DRV8323RS SDO is open-drain with 4.7k pull-up (R51 on foc_v2, t_rise ~260ns).
     * Use 16-bit Mode 1 (CPOL=0, CPHA=1) at PCLK2/256 = 328 kHz, matching blink_ma730. */
    SPI_TypeDef *spi = hspi->Instance;
    spi->CR1 = 0U;
    spi->CR2 = 0U;
    spi->CR1 = SPI_CR1_MSTR | SPI_CR1_SSM | SPI_CR1_SSI | SPI_CR1_DFF |
               SPI_CR1_CPHA | SPI_CR1_BR | SPI_CR1_SPE;
}

static uint16_t drv8323_xfer(drv8323_t *drv, uint16_t word, bool *ok) {
    SPI_TypeDef *spi = drv->hspi->Instance;

    drv->cs_port->BSRR = (uint32_t)drv->cs_pin << 16;
    drv8323_delay_us(2U);

    if ((spi->SR & SPI_SR_RXNE) != 0U) {
        (void)spi->DR;
    }
    spi->DR = word;

    uint32_t timeout = 25000U;
    while (((spi->SR & (SPI_SR_BSY | SPI_SR_RXNE)) != SPI_SR_RXNE) && (--timeout > 0U)) {}
    uint16_t rx = (uint16_t)spi->DR;

    drv8323_delay_us(2U);
    drv->cs_port->BSRR = drv->cs_pin;
    drv8323_delay_us(4U);

    if (timeout == 0U && ok != NULL) {
        *ok = false;
    }
    return (uint16_t)(rx & 0x07FFU);
}

uint16_t drv8323_read_reg(drv8323_t *drv, uint8_t reg) {
    bool ok = true;
    uint16_t cmd = (uint16_t)(0x8000U | (((uint16_t)reg & 0x0FU) << 11));
    uint16_t val = drv8323_xfer(drv, cmd, &ok);
    if (!ok) return 0xFFFFU;
    if (reg < 7U) {
        drv->regs[reg] = val;
    }
    return val;
}

void drv8323_write_reg(drv8323_t *drv, uint8_t reg, uint16_t val) {
    uint16_t cmd = (uint16_t)((((uint16_t)reg & 0x0FU) << 11) | (val & 0x07FFU));
    (void)drv8323_xfer(drv, cmd, NULL);
}

static uint16_t drv8323_csa_gain_bits(int csa_gain_vv) {
    switch (csa_gain_vv) {
        case 5:  return (0U << 6);
        case 10: return (1U << 6);
        case 20: return (2U << 6);
        default: return (3U << 6); /* 40 V/V */
    }
}

void drv8323_read_faults(drv8323_t *drv) {
    (void)drv8323_read_reg(drv, DRV8323_REG_FAULT_STAT1);
    (void)drv8323_read_reg(drv, DRV8323_REG_VGS_STAT2);
}

void drv8323_clear_faults(drv8323_t *drv) {
    drv8323_write_reg(drv, DRV8323_REG_DRIVER_CTRL, 0x081U);
    drv8323_delay_us(50U);
    drv8323_read_faults(drv);
}

void drv8323_calibrate_csa(drv8323_t *drv) {
    if (drv->cal_port == NULL) return;
    drv->cal_port->BSRR = drv->cal_pin;
    drv8323_delay_us(200U);
    drv->cal_port->BSRR = (uint32_t)drv->cal_pin << 16;
    drv8323_delay_us(500U);
}

bool drv8323_has_fault(drv8323_t *drv) {
    bool pin_fault = ((drv->nfault_port->IDR & drv->nfault_pin) == 0U);
    drv->fault = pin_fault || !drv->initialized;
    return drv->fault;
}

int drv8323_init(drv8323_t *drv, int csa_gain_vv) {
    drv->initialized = false;

    drv->cs_port->BSRR = drv->cs_pin;
    if (drv->cal_port != NULL) {
        drv->cal_port->BSRR = (uint32_t)drv->cal_pin << 16;
    }
    drv8323_spi_setup(drv->hspi);

    bool was_enabled = ((drv->en_port->ODR & drv->en_pin) != 0U);
    drv->en_port->BSRR = drv->en_pin;
    if (!was_enabled) {
        HAL_Delay(5U);
    }

    /* Sample idle SDO (PB4) with CS high: open-drain pulled up must read 1 */
    drv8323_delay_us(20U);
    drv->sdo_idle = ((GPIOB->IDR & GPIO_PIN_4) != 0U) ? 1U : 0U;

    const uint16_t cfg[7] = {
        0x000U,
        0x000U,
        0x080U,
        0x344U,
        0x644U,
        0x215U,
        (uint16_t)(0x200U | drv8323_csa_gain_bits(csa_gain_vv))
    };

    for (uint8_t r = 2U; r <= 6U; r++) {
        drv8323_write_reg(drv, r, cfg[r]);
    }
    for (uint8_t r = 0U; r <= 6U; r++) {
        (void)drv8323_read_reg(drv, r);
    }
    for (uint8_t r = 2U; r <= 6U; r++) {
        if (drv->regs[r] != cfg[r]) {
            drv->last_err = 1U;
            drv->fault = true;
            return -1;
        }
    }

    drv8323_clear_faults(drv);
    drv8323_calibrate_csa(drv);

    drv->initialized = true;
    drv->fault = ((drv->nfault_port->IDR & drv->nfault_pin) == 0U);
    drv->last_err = drv->fault ? 2U : 0U;
    return drv->fault ? -2 : 0;
}
