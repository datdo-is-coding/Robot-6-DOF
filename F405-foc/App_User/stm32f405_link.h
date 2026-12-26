#ifndef STM32F405_LINK_H
#define STM32F405_LINK_H

#include "stm32f4xx_hal.h"
#include "device_config.h"

/* Last 128 KB sector of STM32F405RG 1 MB Flash */
#define FLASH_SECTOR_ADDR       ((uint32_t)0x080E0000U)
#define FLASH_SECTOR_NUM        FLASH_SECTOR_11

/* With 28-cycle ADC sampling @ 21 MHz (320 TIM1 ticks/ch), 3 phase shunts span
 * 864 TIM1 ticks. Triggering 432 ticks before ARR centers IA/IB/IC symmetrically
 * across the center-aligned peak (all low-side MOSFETs conducting). */
#define FOC_V2_ADC_TRIG_LEAD    (432U)

void link_system_reset(void);
void link_set_pwm_freq(TIM_HandleTypeDef *htim, uint32_t freq);
uint32_t link_get_max_pwm(TIM_HandleTypeDef *htim);
int link_enable_pwm(TIM_HandleTypeDef *htim);
int link_disable_pwm(TIM_HandleTypeDef *htim);
int link_enable_adc(ADC_HandleTypeDef *hadc);
int link_disable_adc(ADC_HandleTypeDef *hadc);
int link_write_flash(void *data, uint32_t len);

int link_can_init(uint32_t id);
int link_can_send_data(uint32_t id, uint8_t *data, uint32_t len);
int link_can_recv_data(uint32_t *id, uint8_t *data, uint32_t *len);
_Bool link_can_is_mailboxes_free(void);

#endif /* STM32F405_LINK_H */
