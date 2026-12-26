#include "stm32f405_link.h"
#include <string.h>

extern CAN_HandleTypeDef hcan1;
static uint32_t can_tx_mailbox;

void link_system_reset(void) {
    NVIC_SystemReset();
}

static uint32_t get_timer_clock(TIM_HandleTypeDef *htim) {
    if (htim->Instance == TIM1 || htim->Instance == TIM8 ||
        htim->Instance == TIM9 || htim->Instance == TIM10 ||
        htim->Instance == TIM11) {
        uint32_t pclk = HAL_RCC_GetPCLK2Freq();
        return ((RCC->CFGR & RCC_CFGR_PPRE2) != RCC_CFGR_PPRE2_DIV1) ? (pclk * 2U) : pclk;
    } else {
        uint32_t pclk = HAL_RCC_GetPCLK1Freq();
        return ((RCC->CFGR & RCC_CFGR_PPRE1) != RCC_CFGR_PPRE1_DIV1) ? (pclk * 2U) : pclk;
    }
}

void link_set_pwm_freq(TIM_HandleTypeDef *htim, uint32_t freq) {
    if (freq == 0U) return;
    const uint32_t timer_clock = get_timer_clock(htim);

    uint32_t prescaler = 0U;
    uint32_t period = (timer_clock / (2U * freq)) - 1U;
    if (period > 0xFFFFU) {
        prescaler = period / 0xFFFFU;
        period = (timer_clock / (2U * freq * (prescaler + 1U))) - 1U;
    }

    htim->Instance->PSC = prescaler;
    htim->Instance->ARR = period;
    htim->Instance->CCR4 = (period > (FOC_V2_ADC_TRIG_LEAD + 64U))
                           ? (period - FOC_V2_ADC_TRIG_LEAD)
                           : (period - 1U);
    if (htim->Instance == TIM1) {
        /* 202 ns deadtime (34 ticks @ 168 MHz) matches DRV8323RS 200 ns hardware deadtime */
        htim->Instance->BDTR = (htim->Instance->BDTR & ~TIM_BDTR_DTG_Msk) | 34U;
    }
}

uint32_t link_get_max_pwm(TIM_HandleTypeDef *htim) {
    return htim->Instance->ARR;
}

static int start_pwm_ch(TIM_HandleTypeDef *htim, uint32_t ch) {
    HAL_StatusTypeDef st = HAL_TIM_PWM_Start(htim, ch);
    return (st == HAL_OK || st == HAL_BUSY) ? 0 : -1;
}

static int start_pwmn_ch(TIM_HandleTypeDef *htim, uint32_t ch) {
    HAL_StatusTypeDef st = HAL_TIMEx_PWMN_Start(htim, ch);
    return (st == HAL_OK || st == HAL_BUSY) ? 0 : -1;
}

int link_enable_pwm(TIM_HandleTypeDef *htim) {
    uint32_t arr = htim->Instance->ARR;
    htim->Instance->CCR1 = 0U;
    htim->Instance->CCR2 = 0U;
    htim->Instance->CCR3 = 0U;
    htim->Instance->CCR4 = (arr > (FOC_V2_ADC_TRIG_LEAD + 64U))
                           ? (arr - FOC_V2_ADC_TRIG_LEAD)
                           : (arr - 1U);

    if (start_pwm_ch(htim, TIM_CHANNEL_1) != 0) return -1;
    if (start_pwm_ch(htim, TIM_CHANNEL_2) != 0) return -1;
    if (start_pwm_ch(htim, TIM_CHANNEL_3) != 0) return -1;
    if (start_pwmn_ch(htim, TIM_CHANNEL_1) != 0) return -1;
    if (start_pwmn_ch(htim, TIM_CHANNEL_2) != 0) return -1;
    if (start_pwmn_ch(htim, TIM_CHANNEL_3) != 0) return -1;
    if (start_pwm_ch(htim, TIM_CHANNEL_4) != 0) return -1;
    return 0;
}

int link_disable_pwm(TIM_HandleTypeDef *htim) {
    htim->Instance->CCR1 = 0U;
    htim->Instance->CCR2 = 0U;
    htim->Instance->CCR3 = 0U;
    if (HAL_TIM_PWM_Stop(htim, TIM_CHANNEL_1) != HAL_OK) return -1;
    if (HAL_TIM_PWM_Stop(htim, TIM_CHANNEL_2) != HAL_OK) return -1;
    if (HAL_TIM_PWM_Stop(htim, TIM_CHANNEL_3) != HAL_OK) return -1;
    if (HAL_TIMEx_PWMN_Stop(htim, TIM_CHANNEL_1) != HAL_OK) return -1;
    if (HAL_TIMEx_PWMN_Stop(htim, TIM_CHANNEL_2) != HAL_OK) return -1;
    if (HAL_TIMEx_PWMN_Stop(htim, TIM_CHANNEL_3) != HAL_OK) return -1;
    return 0;
}

int link_enable_adc(ADC_HandleTypeDef *hadc) {
    return (HAL_ADCEx_InjectedStart_IT(hadc) == HAL_OK) ? 0 : -1;
}

int link_disable_adc(ADC_HandleTypeDef *hadc) {
    return (HAL_ADCEx_InjectedStop_IT(hadc) == HAL_OK) ? 0 : -1;
}

int link_write_flash(void *data, uint32_t len) {
    FLASH_EraseInitTypeDef erase = {0};
    uint32_t sector_error = 0U;

    HAL_FLASH_Unlock();
    __HAL_FLASH_CLEAR_FLAG(FLASH_FLAG_EOP | FLASH_FLAG_OPERR | FLASH_FLAG_WRPERR |
                           FLASH_FLAG_PGAERR | FLASH_FLAG_PGPERR | FLASH_FLAG_PGSERR);

    erase.TypeErase    = FLASH_TYPEERASE_SECTORS;
    erase.VoltageRange = FLASH_VOLTAGE_RANGE_3;
    erase.Sector       = FLASH_SECTOR_NUM;
    erase.NbSectors    = 1U;

    if (HAL_FLASHEx_Erase(&erase, &sector_error) != HAL_OK) {
        HAL_FLASH_Lock();
        return -1;
    }

    const uint8_t *src = (const uint8_t *)data;
    for (uint32_t i = 0U; i < len; i += 4U) {
        uint32_t word = 0xFFFFFFFFU;
        uint32_t chunk = ((len - i) >= 4U) ? 4U : (len - i);
        memcpy(&word, src + i, chunk);
        if (HAL_FLASH_Program(FLASH_TYPEPROGRAM_WORD, FLASH_SECTOR_ADDR + i, word) != HAL_OK) {
            HAL_FLASH_Lock();
            return -1;
        }
    }

    HAL_FLASH_Lock();
    return (memcmp((const void *)FLASH_SECTOR_ADDR, data, len) == 0) ? 0 : -1;
}

static void link_can_filter_config(CAN_HandleTypeDef *hcan, uint32_t id) {
    CAN_FilterTypeDef filter = {0};

    filter.FilterActivation     = CAN_FILTER_ENABLE;
    filter.FilterBank           = 0U;
    filter.FilterFIFOAssignment = CAN_FILTER_FIFO0;
    /* SF-Motion packs StdId = (com_type[2:0] << 8) | device_id[7:0].
     * Match all 8 bits of device_id in StdId[7:0] (bits [12:5] of FilterIdHigh)
     * while accepting every com_type in StdId[10:8]. */
    filter.FilterIdHigh         = (uint16_t)(((id & 0xFFU) << 5) & 0xFFFFU);
    filter.FilterIdLow          = 0x0000U;
#if USB_TO_CAN
    filter.FilterMaskIdHigh     = 0x0000U;
    filter.FilterMaskIdLow      = 0x0000U;
#else
    filter.FilterMaskIdHigh     = (uint16_t)(0xFFU << 5);
    filter.FilterMaskIdLow      = 0x0000U;
#endif
    filter.FilterMode           = CAN_FILTERMODE_IDMASK;
    filter.FilterScale          = CAN_FILTERSCALE_32BIT;
    filter.SlaveStartFilterBank = 14U;

    (void)HAL_CAN_ConfigFilter(hcan, &filter);
}

int link_can_init(uint32_t id) {
    link_can_filter_config(&hcan1, id);
    if (HAL_CAN_Start(&hcan1) != HAL_OK) return -1;
    if (HAL_CAN_ActivateNotification(&hcan1, CAN_IT_RX_FIFO0_MSG_PENDING) != HAL_OK) return -1;
    return 0;
}

int link_can_send_data(uint32_t id, uint8_t *data, uint32_t len) {
    if (len > 8U) return -1;
    CAN_TxHeaderTypeDef tx_header = {0};
    tx_header.DLC   = len;
    tx_header.StdId = id & 0x7FFU;
    tx_header.IDE   = CAN_ID_STD;
    tx_header.RTR   = CAN_RTR_DATA;

    return (HAL_CAN_AddTxMessage(&hcan1, &tx_header, data, &can_tx_mailbox) == HAL_OK) ? 0 : -1;
}

int link_can_recv_data(uint32_t *id, uint8_t *data, uint32_t *len) {
    CAN_RxHeaderTypeDef rx_header = {0};
    uint8_t payload[8];

    if (HAL_CAN_GetRxMessage(&hcan1, CAN_RX_FIFO0, &rx_header, payload) == HAL_OK) {
        *id = rx_header.StdId;
        data[0] = (uint8_t)((rx_header.StdId >> 8) & 0x07U);
        data[1] = (uint8_t)(rx_header.StdId & 0xFFU);
        memcpy(data + 2, payload, rx_header.DLC);
        *len = rx_header.DLC + 2U;
        return 0;
    }
    return -1;
}

_Bool link_can_is_mailboxes_free(void) {
    return (HAL_CAN_GetTxMailboxesFreeLevel(&hcan1) > 0U) ? 1 : 0;
}
