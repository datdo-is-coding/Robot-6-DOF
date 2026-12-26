#ifndef MA730_H
#define MA730_H

#include <stdint.h>
#include <stdbool.h>
#include "stm32f4xx_hal.h"
#include "pll_filter.h"

typedef enum {
    SENSOR_DIR_NORMAL = 0,
    SENSOR_DIR_REVERSE = 1
} sensor_dir_t;

typedef struct {
    SPI_TypeDef *spi;
    GPIO_TypeDef *cs_port;
    uint16_t cs_pin;
    sensor_dir_t dir;
    float count_to_deg_scale;
    uint16_t raw_frame16;
    uint16_t count_raw;         /* 14-bit [0..16383] */
    uint16_t last_count_raw;
    int32_t continuous_count;
    int32_t rev_count;
    int32_t sub_count;          /* Wrap-shifted [0..16383] input so float32 PLL never loses ULP */
    float rpm_filtered;
    uint32_t spi_errors;
    bool initialized;
    bool transfer_active;
    pll_filter_t count_filt;
} ma730_t;

void ma730_init(ma730_t *enc, SPI_HandleTypeDef *hspi,
                GPIO_TypeDef *cs_port, uint16_t cs_pin,
                sensor_dir_t dir, float count_to_deg_scale);
void ma730_set_direction(ma730_t *enc, sensor_dir_t dir);
void ma730_set_scale(ma730_t *enc, float scale);
void ma730_set_pll_filter(ma730_t *enc, float bw_hz, float damping_ratio, float Ts);

/* Pipelined 16-bit SPI3 transaction for 20 kHz FOC ISR:
 * call ma730_begin_sample() at ISR entry, then ma730_end_sample_and_update() before foc_update(). */
void ma730_begin_sample(ma730_t *enc);
void ma730_end_sample_and_update(ma730_t *enc);
void ma730_process_raw14(ma730_t *enc, uint16_t raw14);

float ma730_get_degree(ma730_t *enc);
float ma730_get_continuous_degree(ma730_t *enc);
float ma730_get_rpm(ma730_t *enc);

#endif /* MA730_H */
