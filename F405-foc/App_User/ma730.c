#include "ma730.h"
#include <math.h>

#pragma GCC optimize ("O2")

void ma730_init(ma730_t *enc, SPI_HandleTypeDef *hspi,
                GPIO_TypeDef *cs_port, uint16_t cs_pin,
                sensor_dir_t dir, float count_to_deg_scale) {
    enc->spi = (hspi != NULL) ? hspi->Instance : NULL;
    enc->cs_port = cs_port;
    enc->cs_pin = cs_pin;
    enc->dir = dir;
    enc->count_to_deg_scale = count_to_deg_scale;
    enc->raw_frame16 = 0U;
    enc->count_raw = 0U;
    enc->last_count_raw = 0U;
    enc->continuous_count = 0;
    enc->rev_count = 0;
    enc->sub_count = 0;
    enc->rpm_filtered = 0.0f;
    enc->spi_errors = 0U;
    enc->initialized = false;
    enc->transfer_active = false;

    if (cs_port != NULL) {
        cs_port->BSRR = cs_pin;
    }
    if (hspi != NULL) {
        __HAL_SPI_ENABLE(hspi);
    }
}

void ma730_set_direction(ma730_t *enc, sensor_dir_t dir) {
    if (enc->dir != dir) {
        enc->dir = dir;
        enc->initialized = false;
    }
}

void ma730_set_scale(ma730_t *enc, float scale) {
    if (scale > 0.0f) {
        enc->count_to_deg_scale = scale;
    }
}

void ma730_set_pll_filter(ma730_t *enc, float bw_hz, float damping_ratio, float Ts) {
    pll_filter_init(&enc->count_filt, Ts, bw_hz, damping_ratio);
}

void ma730_begin_sample(ma730_t *enc) {
    if (enc->spi == NULL || enc->cs_port == NULL) return;

    enc->cs_port->BSRR = (uint32_t)enc->cs_pin << 16;
    /* MA730/MA732 requires t_csL >= 80 ns; 20 NOPs at 168 MHz is ~120 ns */
    for (uint32_t i = 0U; i < 20U; ++i) {
        __NOP();
    }
    if ((enc->spi->SR & SPI_SR_RXNE) != 0U) {
        (void)enc->spi->DR;
    }
    enc->spi->DR = 0x0000U;
    enc->transfer_active = true;
}

void ma730_process_raw14(ma730_t *enc, uint16_t raw14) {
    uint16_t pos = raw14 & 0x3FFFU;
    enc->count_raw = (enc->dir == SENSOR_DIR_NORMAL)
                     ? pos
                     : (uint16_t)((0x4000U - pos) & 0x3FFFU);

    if (!enc->initialized) {
        enc->last_count_raw = enc->count_raw;
        enc->continuous_count = (int32_t)enc->count_raw;
        enc->rev_count = 0;
        enc->sub_count = (int32_t)enc->count_raw;
        enc->count_filt.estimate_position = (float)enc->sub_count;
        enc->count_filt.estimate_velocity = 0.0f;
        enc->rpm_filtered = 0.0f;
        enc->initialized = true;
    } else {
        int32_t delta = (int32_t)enc->count_raw - (int32_t)enc->last_count_raw;
        if (delta > 8192) {
            delta -= 16384;
        } else if (delta < -8192) {
            delta += 16384;
        }
        enc->continuous_count += delta;
        enc->sub_count += delta;
        if (enc->sub_count >= 16384) {
            enc->sub_count -= 16384;
            enc->rev_count++;
            enc->count_filt.estimate_position -= 16384.0f;
        } else if (enc->sub_count < 0) {
            enc->sub_count += 16384;
            enc->rev_count--;
            enc->count_filt.estimate_position += 16384.0f;
        }
        enc->last_count_raw = enc->count_raw;
    }

    pll_filter_update(&enc->count_filt, (float)enc->sub_count);
    enc->rpm_filtered = (enc->count_filt.estimate_velocity * enc->count_to_deg_scale) * (1.0f / 6.0f);
}

void ma730_end_sample_and_update(ma730_t *enc) {
    if (!enc->transfer_active || enc->spi == NULL || enc->cs_port == NULL) return;
    enc->transfer_active = false;

    uint32_t timeout = 600U;
    while (((enc->spi->SR & SPI_SR_RXNE) == 0U) && (--timeout > 0U)) {}
    uint16_t frame = (uint16_t)enc->spi->DR;
    uint32_t bsy_timeout = 300U;
    while (((enc->spi->SR & SPI_SR_BSY) != 0U) && (--bsy_timeout > 0U)) {}

    for (uint32_t i = 0U; i < 6U; ++i) {
        __NOP();
    }
    enc->cs_port->BSRR = enc->cs_pin;

    if (timeout == 0U) {
        enc->spi_errors++;
        /* Still advance PLL on last valid count so velocity decays smoothly */
        if (enc->initialized) {
            pll_filter_update(&enc->count_filt, (float)enc->sub_count);
            enc->rpm_filtered = (enc->count_filt.estimate_velocity * enc->count_to_deg_scale) * (1.0f / 6.0f);
        }
        return;
    }

    enc->raw_frame16 = frame;
    ma730_process_raw14(enc, (uint16_t)(frame >> 2));
}

float ma730_get_degree(ma730_t *enc) {
    float deg = fmodf(enc->count_filt.estimate_position * enc->count_to_deg_scale, 360.0f);
    if (deg < 0.0f) {
        deg += 360.0f;
    }
    return deg;
}

float ma730_get_continuous_degree(ma730_t *enc) {
    return ((float)enc->rev_count * 360.0f) + (enc->count_filt.estimate_position * enc->count_to_deg_scale);
}

float ma730_get_rpm(ma730_t *enc) {
    return enc->rpm_filtered;
}
