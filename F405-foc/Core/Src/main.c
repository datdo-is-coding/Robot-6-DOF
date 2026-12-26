/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body (SF-Motion rewritten for foc_v2)
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"
#include "adc.h"
#include "can.h"
#include "dma.h"
#include "spi.h"
#include "tim.h"
#include "usb_device.h"
#include "gpio.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include <math.h>
#include <string.h>
#include "usbd_cdc_if.h"
#include "device_config.h"
#include "stm32f405_link.h"
#include "drv8323.h"
#include "ma730.h"
#include "motor.h"
#include "FOC_utils.h"
#include "self_commissioning.h"
#include "storage.h"
#include "sf_motion_usb_com.h"
#include "sf_motion_com.h"
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */
typedef struct {
  /* 1. Hardware status (packed into 2 words; fault1/fault2 occupy alignment holes) */
  uint8_t drv_ok;
  uint8_t drv_fault;
  uint8_t enc_cal;
  uint8_t cal_busy;
  uint16_t enc_raw;
  uint16_t fault1;       /* DRV8323 reg 0x00 (FAULT_STAT1) */
  uint32_t spi_err;
  float vbus;

  /* 2. Motion & FOC feedback */
  float angle_deg;
  float rpm;
  float e_rad;
  float id;
  float iq;
  float vd;
  float vq;
  float Rs;
  float Ld;
  float Lq;

  /* 3. Live Expressions control:
   * - mode:   6=DISABLE, 0=TORQUE, 1=SPEED, 2=POSITION, 5=VOLTAGE, 7=IMPEDANCE
   * - cmd:    1=Rs, 2=Ld, 3=Lq, 4=Cal Enc, 5=Save Flash, 6=Clear Fault, 7=Reset ISR max
   * - target: Setpoint theo mode (A / RPM / deg / Vq) */
  motor_mode_t mode;
  uint8_t cmd;
  uint16_t fault2;       /* DRV8323 reg 0x01 (VGS_STAT2) */
  float target;

  /* 4. Real-board FOC & ISR telemetry (keeps sizeof(dbg) = 96B < 256B = 1 SWD read) */
  float iq_ref;
  float ia;
  float ib;
  float ic;
  uint32_t isr_seq;        /* 20 kHz ADC ISR sequence counter */
  uint32_t isr_cycles;     /* Last ISR duration in CPU cycles (budget: 8400 @ 168 MHz) */
  uint32_t isr_cycles_max; /* Peak ISR duration since boot / cmd=7 */
  uint8_t drv_err;         /* 0=OK, 1=SPI readback mismatch, 2=nFAULT low */
  uint8_t sdo_idle;        /* PB4 level when CS=1 (1=OK, 0=open/short to GND) */
  uint16_t reserved;
} foc_debug_t;
/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/

/* USER CODE BEGIN PV */
enum { OFFSET_CAL_SAMPLES = 256U };

drv8323_t hdrv1;
ma730_t hencd1;
uint32_t adc_buff[4];
foc_t hfoc1;
self_commissioning_t hsc1;
storage_t hstorage1;

sfm_usb_com_t hsfm_usb_com;
sfm_com_t husb_com;
sfm_com_t hcan_com;
volatile foc_debug_t dbg;

static volatile uint32_t offset_cal_count = 0U;
static uint32_t offset_sum_a = 0U;
static uint32_t offset_sum_b = 0U;
static uint32_t offset_sum_c = 0U;
static volatile uint8_t offset_cal_done = 0U;
static volatile uint8_t release_pwm_after_cal = 0U;
static motor_mode_t pending_mode_after_cal = MOTOR_MODE_DISABLE;
static float pending_target_after_cal = 0.0f;
/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
/* USER CODE BEGIN PFP */

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */

static void motor1_inverter_enable(void) {
  if (drv8323_has_fault(&hdrv1)) {
    drv8323_clear_faults(&hdrv1);
  }
  (void)link_enable_pwm(&htim1);
}

static void motor1_inverter_disable(void) {
  /* Stop CH1..3 & CH1N..3N so all 6 MOSFETs coast Hi-Z; keep DRV8323 EN_GATE
   * high (preserving SPI registers) and TIM1_CH4 + ADC1 active for telemetry. */
  (void)link_disable_pwm(&htim1);
}

static uint32_t motor1_get_pwm_res(void) {
  return link_get_max_pwm(&htim1);
}

static float motor1_ma730_get_mech_deg(void) {
  return ma730_get_continuous_degree(&hencd1);
}

static float motor1_ma730_get_single_deg(void) {
  return ma730_get_degree(&hencd1);
}

static float motor1_ma730_get_rpm(void) {
  return ma730_get_rpm(&hencd1);
}

static void motor1_flip_encoder_dir(void) {
  hstorage1.memory.encoder_config.is_dir_reverse = !hstorage1.memory.encoder_config.is_dir_reverse;
  ma730_set_direction(&hencd1,
                      hstorage1.memory.encoder_config.is_dir_reverse ? SENSOR_DIR_REVERSE : SENSOR_DIR_NORMAL);
}

static uint8_t is_encoder_lut_calibrated(void) {
  const float *lut = hstorage1.memory.encoder_config.error_comp_deg;
  return (lut[256] > 0.5f || lut[512] > 0.5f || lut[768] > 0.5f) ? 1U : 0U;
}

static uint8_t mode_needs_encoder_lut(motor_mode_t m) {
  return (hfoc1.foc_mode == FOC_MODE_SENSORED || hfoc1.foc_mode == FOC_MODE_HYBRID) &&
         (m == MOTOR_MODE_TORQUE_CONTROL ||
          m == MOTOR_MODE_SPEED_CONTROL ||
          m == MOTOR_MODE_POSITION_CONTROL ||
          m == MOTOR_MODE_IMPEDANCE_CONTROL);
}

static int write_flash(void *data, uint32_t len) {
  return link_write_flash(data, len);
}

static int read_flash(void *data, uint32_t len) {
  memcpy(data, (const void *)FLASH_SECTOR_ADDR, len);
  return 0;
}

static int usb_send_data(uint8_t *data, uint16_t len) {
  return (CDC_Transmit_FS(data, len) == USBD_OK) ? 0 : -1;
}

static int sfm_com_usb_send_data(uint8_t *data, uint16_t len) {
  return (sfm_usb_com_start_send_data(&hsfm_usb_com, data, len) == 0) ? 0 : -1;
}

static int sfm_com_usb_recv_data(uint8_t *data, uint16_t len) {
  (void)data;
  (void)len;
  return 0;
}

static int can_recv_data(uint8_t *data, uint16_t len) {
  (void)data;
  (void)len;
  return 0;
}

static int can_send_data(uint8_t *data, uint16_t len) {
  if (len < 2U) return -1;
  uint32_t can_std_id = ((uint32_t)data[0] << 8) | data[1];
  return link_can_send_data(can_std_id, data + 2, (uint32_t)(len - 2U));
}

static void init_drv8323(void) {
  hdrv1.hspi        = &hspi1;
  hdrv1.cs_port     = SPI_CS_GPIO_Port;
  hdrv1.cs_pin      = SPI_CS_Pin;
  hdrv1.en_port     = EN_GATE1_GPIO_Port;
  hdrv1.en_pin      = EN_GATE1_Pin;
  hdrv1.cal_port    = CSA_CAL1_GPIO_Port;
  hdrv1.cal_pin     = CSA_CAL1_Pin;
  hdrv1.nfault_port = NFAULT1_GPIO_Port;
  hdrv1.nfault_pin  = NFAULT1_Pin;
  (void)drv8323_init(&hdrv1, FOC_V2_CSA_GAIN);
}

static void init_motor(void) {
  motor_init_pwm(&hfoc1.motor, &TIM1->CCR1, &TIM1->CCR2, &TIM1->CCR3);
  motor_init_adc_current_sense(&hfoc1.motor, &adc_buff[0], &adc_buff[1], &adc_buff[2]);
  motor_init_adc_power_voltage_sense(&hfoc1.motor, &adc_buff[3]);
  motor_init_lpf_power_voltage_sense(&hfoc1.motor,
                                     hstorage1.memory.voltage_sens.filter_fc,
                                     (float)BLDC_PWM_FREQ);
}

static void init_encoder(void) {
  ma730_init(&hencd1,
             &hspi3,
             HALL_CS_GPIO_Port,
             HALL_CS_Pin,
             hstorage1.memory.encoder_config.is_dir_reverse ? SENSOR_DIR_REVERSE : SENSOR_DIR_NORMAL,
             hstorage1.memory.encoder_config.scale);
  ma730_set_pll_filter(&hencd1,
                       hstorage1.memory.encoder_config.pll_filt_bandwidth,
                       hstorage1.memory.encoder_config.pll_filt_damping_ratio,
                       FOC_TS);
}

static void init_foc(void) {
  /* Enable DWT cycle counter to profile 20 kHz ISR execution on real hardware */
  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
  DWT->CYCCNT = 0U;
  DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;

  /* D2 (LED_R, PC13) and D3 (LED_G, PC14) on foc_v2 are active-low: start OFF */
  HAL_GPIO_WritePin(GPIOC, LED_R_Pin | LED_G_Pin, GPIO_PIN_SET);
  init_drv8323();

#if USB_TO_CAN
  link_can_init(USB_TO_CAN_DEVICE_ID);
  sfm_usb_com_init(&hsfm_usb_com, usb_send_data);
  sfm_com_init(&husb_com, sfm_com_usb_recv_data, sfm_com_usb_send_data,
               HAL_GetTick, link_system_reset, &hfoc1, &hstorage1, &hsc1);
  sfm_com_init(&hcan_com, can_recv_data, can_send_data,
               HAL_GetTick, link_system_reset, &hfoc1, &hstorage1, &hsc1);
#else
  storage_init(&hstorage1, write_flash, read_flash);
  storage_read_config(&hstorage1);
  storage_copy_to_local(&hstorage1, &hfoc1);

  init_trig_lut();
  link_set_pwm_freq(&htim1, BLDC_PWM_FREQ);
  init_motor();
  init_encoder();
  sc_init(&hsc1, &hfoc1);
  sc_set_encoder_dir_flip_cb(&hsc1, motor1_flip_encoder_dir);

  foc_inverter_init(&hfoc1, motor1_inverter_enable, motor1_inverter_disable, motor1_get_pwm_res);
  foc_feedback_sensor_init(&hfoc1,
                           motor1_ma730_get_mech_deg,
                           motor1_ma730_get_rpm,
                           hstorage1.memory.encoder_config.error_comp_deg);
  hfoc1.encoder_get_single_turn_deg = motor1_ma730_get_single_deg;

  (void)link_can_init(hfoc1.motor.device_id);
  sfm_usb_com_init(&hsfm_usb_com, usb_send_data);
  sfm_com_init(&husb_com,
               sfm_com_usb_recv_data,
               sfm_com_usb_send_data,
               HAL_GetTick,
               link_system_reset,
               &hfoc1, &hstorage1, &hsc1);
  sfm_com_init(&hcan_com,
               can_recv_data,
               can_send_data,
               HAL_GetTick,
               link_system_reset,
               &hfoc1, &hstorage1, &hsc1);

  pid_reset(&hfoc1.id_ctrl);
  pid_set_ts(&hfoc1.id_ctrl, FOC_TS);

  pid_reset(&hfoc1.iq_ctrl);
  pid_set_ts(&hfoc1.iq_ctrl, FOC_TS);

  pid_reset(&hfoc1.speed_ctrl);
  pid_set_ts(&hfoc1.speed_ctrl, SPEED_TS);

  pid_reset(&hfoc1.pos_ctrl);
  pid_set_ts(&hfoc1.pos_ctrl, POSITION_TS);
  pid_set_max_d(&hfoc1.pos_ctrl, 100.0f);

  pid_reset(&hfoc1.fw_ctrl);
  pid_set_ts(&hfoc1.fw_ctrl, FOC_TS);

  foc_sensorless_init(&hfoc1, (float)BLDC_PWM_FREQ);

  HAL_Delay(20U);

  /* Start TIM1 (CCR1=CCR2=CCR3=0, low-sides ON at trigger) + ADC1 injected IRQ
   * to measure 256 zero-current baseline samples before releasing the bridge. */
  offset_cal_count = 0U;
  offset_sum_a = offset_sum_b = offset_sum_c = 0U;
  offset_cal_done = 0U;
  release_pwm_after_cal = 0U;

  (void)link_enable_pwm(&htim1);
  (void)link_enable_adc(&hadc1);

  dbg.mode = hfoc1.motor_mode;
  dbg.cmd = 0U;
  dbg.target = 0.0f;
#endif
}

static float get_active_target(const foc_t *f) {
  switch (f->motor_mode) {
    case MOTOR_MODE_TORQUE_CONTROL:    return f->Is_ref;
    case MOTOR_MODE_SPEED_CONTROL:     return f->rpm_ref;
    case MOTOR_MODE_POSITION_CONTROL:
    case MOTOR_MODE_IMPEDANCE_CONTROL: return f->pos_ref;
    case MOTOR_MODE_VOLTAGE_CONTROL:   return f->vq;
    default:                           return 0.0f;
  }
}

static void apply_active_target(foc_t *f, float val) {
  switch (f->motor_mode) {
    case MOTOR_MODE_TORQUE_CONTROL:    foc_set_current_set_point(f, val); break;
    case MOTOR_MODE_SPEED_CONTROL:     foc_set_speed_set_point(f, val); break;
    case MOTOR_MODE_POSITION_CONTROL:  foc_set_position_set_point(f, val); break;
    case MOTOR_MODE_IMPEDANCE_CONTROL: f->pos_ref = val; break;
    case MOTOR_MODE_VOLTAGE_CONTROL:   f->vq = val; break;
    default: break;
  }
}

static void debug_update(void) {
  static motor_mode_t last_dbg_mode = MOTOR_MODE_DISABLE;
  static motor_mode_t last_foc_mode = MOTOR_MODE_DISABLE;
  static float last_dbg_target = 0.0f;
  static uint8_t sync_init = 0U;

  if (!sync_init) {
    last_dbg_mode = dbg.mode;
    last_foc_mode = hfoc1.motor_mode;
    last_dbg_target = dbg.target;
    sync_init = 1U;
  }

  /* One-shot calibration / flash / fault commands from Live Expressions */
  uint8_t cmd = dbg.cmd;
  if (cmd != 0U) {
    dbg.cmd = 0U;
    switch (cmd) {
      case 1U: (void)sc_start_measure_motor_resistance(&hsc1); break;
      case 2U: (void)sc_start_measure_motor_Ld(&hsc1); break;
      case 3U: (void)sc_start_measure_motor_Lq(&hsc1); break;
      case 4U: (void)sc_start_calibrate_abs_encoder(&hsc1); break;
      case 5U:
        foc_disable(&hfoc1);
        storage_copy_from_local(&hstorage1, &hfoc1);
        (void)storage_save_config(&hstorage1);
        break;
      case 6U: drv8323_clear_faults(&hdrv1); break;
      case 7U: dbg.isr_cycles_max = 0U; break;
      default: break;
    }
  }

  /* Bidirectional sync between Live Expressions (dbg.mode / dbg.target) and USB/CAN GUI */
  if (hfoc1.motor_mode != last_foc_mode) {
    dbg.mode = hfoc1.motor_mode;
    last_dbg_mode = dbg.mode;
    last_foc_mode = hfoc1.motor_mode;
    dbg.target = get_active_target(&hfoc1);
    last_dbg_target = dbg.target;
  } else if (dbg.mode != last_dbg_mode) {
    if (mode_needs_encoder_lut(dbg.mode) && !is_encoder_lut_calibrated()) {
      /* Auto-calibrate encoder LUT first, then enter the requested mode & target */
      pending_mode_after_cal = dbg.mode;
      pending_target_after_cal = dbg.target;
      (void)sc_start_calibrate_abs_encoder(&hsc1);
      last_foc_mode = hfoc1.motor_mode;
      dbg.mode = hfoc1.motor_mode;
      last_dbg_mode = dbg.mode;
    } else {
      pending_mode_after_cal = MOTOR_MODE_DISABLE;
      foc_set_motor_mode(&hfoc1, dbg.mode);
      last_foc_mode = hfoc1.motor_mode;
      dbg.mode = hfoc1.motor_mode;
      last_dbg_mode = dbg.mode;
      if (dbg.target != 0.0f) {
        apply_active_target(&hfoc1, dbg.target);
        last_dbg_target = dbg.target;
      } else {
        dbg.target = get_active_target(&hfoc1);
        last_dbg_target = dbg.target;
      }
    }
  }

  if (hsc1.signal_flag) {
    if (pending_mode_after_cal != MOTOR_MODE_DISABLE && dbg.target != last_dbg_target) {
      pending_target_after_cal = dbg.target;
      last_dbg_target = dbg.target;
    }
  } else {
    if (dbg.target != last_dbg_target) {
      apply_active_target(&hfoc1, dbg.target);
      last_dbg_target = dbg.target;
    } else {
      float cur_target = get_active_target(&hfoc1);
      dbg.target = cur_target;
      last_dbg_target = cur_target;
    }
  }

  /* Snapshot live telemetry */
  dbg.drv_ok    = hdrv1.initialized ? 1U : 0U;
  dbg.drv_fault = hdrv1.fault ? 1U : 0U;
  dbg.drv_err   = hdrv1.last_err;
  dbg.sdo_idle  = hdrv1.sdo_idle;
  dbg.fault1    = hdrv1.regs[DRV8323_REG_FAULT_STAT1];
  dbg.fault2    = hdrv1.regs[DRV8323_REG_VGS_STAT2];
  dbg.enc_cal   = is_encoder_lut_calibrated();
  dbg.cal_busy  = hsc1.signal_flag ? 1U : 0U;
  dbg.enc_raw   = hencd1.count_raw;
  dbg.spi_err   = hencd1.spi_errors;
  dbg.vbus      = hfoc1.v_bus;

  dbg.angle_deg = hfoc1.actual_angle;
  dbg.rpm       = hfoc1.actual_rpm;
  dbg.e_rad     = hfoc1.e_rad;
  dbg.id        = hfoc1.id;
  dbg.iq        = hfoc1.iq;
  dbg.iq_ref    = hfoc1.iq_ref;
  dbg.ia        = hfoc1.ia;
  dbg.ib        = hfoc1.ib;
  dbg.ic        = hfoc1.ic;
  dbg.vd        = hfoc1.vd;
  dbg.vq        = hfoc1.vq;
  dbg.Rs        = hfoc1.Rs;
  dbg.Ld        = hfoc1.Ld;
  dbg.Lq        = hfoc1.Lq;
}

static void indicator_update(void) {
  static uint32_t heartbeat_tick = 0U;
  static uint32_t drv_retry_tick = 0U;
  static uint8_t fault_latched = 0U;

  /* Auto-initialize DRV8323RS if 24V VM was switched on after MCU boot */
  if (!hdrv1.initialized && hfoc1.motor_mode == MOTOR_MODE_DISABLE &&
      hfoc1.v_bus > 8.0f && (HAL_GetTick() - drv_retry_tick >= 1000U)) {
    drv_retry_tick = HAL_GetTick();
    if (drv8323_init(&hdrv1, FOC_V2_CSA_GAIN) == 0) {
      offset_sum_a = offset_sum_b = offset_sum_c = 0U;
      offset_cal_count = 0U;
      offset_cal_done = 0U;
      (void)link_enable_pwm(&htim1);
    }
  }

  if (HAL_GetTick() - heartbeat_tick >= 500U) {
    heartbeat_tick = HAL_GetTick();
    HAL_GPIO_TogglePin(LED_G_GPIO_Port, LED_G_Pin);
  }

  /* foc_v2 LED_R (PC13) is active-low: LOW = fault LED ON, HIGH = OFF.
   * Latch DRV8323 FAULT_STAT1 / VGS_STAT2 over SPI1 in foreground on fault edge. */
  if (!drv8323_has_fault(&hdrv1)) {
    fault_latched = 0U;
    LED_R_GPIO_Port->BSRR = LED_R_Pin;
  } else {
    if (hdrv1.initialized && !fault_latched) {
      fault_latched = 1U;
      drv8323_read_faults(&hdrv1);
    }
    LED_R_GPIO_Port->BSRR = (uint32_t)LED_R_Pin << 16;
  }
}

static void self_commissioning_update(void) {
  if (release_pwm_after_cal) {
    release_pwm_after_cal = 0U;
    if (hfoc1.motor_mode == MOTOR_MODE_DISABLE) {
      motor1_inverter_disable();
    }
  }

  if (sc_is_measure_done(&hsc1)) {
    switch (sc_get_seq(&hsc1)) {
      case SC_SEQUENCE_START_MEASURE_RS:
        foc_set_motor_Rs(&hfoc1, sc_get_Rs(&hsc1));
        foc_disable(&hfoc1);
        break;
      case SC_SEQUENCE_START_MEASURE_LD:
        foc_set_motor_Ld(&hfoc1, sc_get_Ld(&hsc1));
        foc_disable(&hfoc1);
        break;
      case SC_SEQUENCE_START_MEASURE_LQ:
        foc_set_motor_Lq(&hfoc1, sc_get_Lq(&hsc1));
        foc_disable(&hfoc1);
        break;
      case SC_SEQUENCE_START_CALIBRATE_ABS_ENCODER:
        sc_finalize_abs_encoder_lut(&hsc1);
        if (pending_mode_after_cal != MOTOR_MODE_DISABLE) {
          motor_mode_t next_mode = pending_mode_after_cal;
          float next_target = pending_target_after_cal;
          pending_mode_after_cal = MOTOR_MODE_DISABLE;
          foc_set_motor_mode(&hfoc1, next_mode);
          switch (next_mode) {
            case MOTOR_MODE_TORQUE_CONTROL:    foc_set_current_set_point(&hfoc1, next_target); break;
            case MOTOR_MODE_SPEED_CONTROL:     foc_set_speed_set_point(&hfoc1, next_target); break;
            case MOTOR_MODE_POSITION_CONTROL:  foc_set_position_set_point(&hfoc1, next_target); break;
            case MOTOR_MODE_IMPEDANCE_CONTROL: hfoc1.pos_ref = next_target; break;
            default: break;
          }
        } else {
          foc_disable(&hfoc1);
        }
        break;
      default:
        break;
    }
  }
}

#if USB_TO_CAN
static void usb_to_can_update(void) {
  if (husb_com.incomming_data_flag) {
    husb_com.incomming_data_flag = 0;
    hcan_com.send_data(husb_com.data_rx, (uint16_t)husb_com.data_rx_len);
  }
  if (hcan_com.incomming_data_flag) {
    hcan_com.incomming_data_flag = 0;
    husb_com.send_data(hcan_com.data_rx, (uint16_t)hcan_com.data_rx_len);
  }
}
#endif

__attribute__((optimize("O2")))
void HAL_ADCEx_InjectedConvCpltCallback(ADC_HandleTypeDef *hadc) {
  if (hadc->Instance != ADC1) return;
  uint32_t t0 = DWT->CYCCNT;

  /* Start 16-bit SPI3 MA730 clock immediately so transfer overlaps ADC/LPF math */
  ma730_begin_sample(&hencd1);

  adc_buff[0] = ADC1->JDR1; /* Phase A current (PA1 / ADC1_IN1) */
  adc_buff[1] = ADC1->JDR2; /* Phase B current (PA3 / ADC1_IN3) */
  adc_buff[2] = ADC1->JDR3; /* Phase C current (PA4 / ADC1_IN4) */
  adc_buff[3] = ADC1->JDR4; /* Bus voltage     (PA6 / ADC1_IN6) */

  motor_calculate_power_voltage(&hfoc1.motor);
  motor_get_power_voltage(&hfoc1.motor, &hfoc1.v_bus);

  if (!offset_cal_done) {
    offset_sum_a += adc_buff[0];
    offset_sum_b += adc_buff[1];
    offset_sum_c += adc_buff[2];
    offset_cal_count++;
    ma730_end_sample_and_update(&hencd1);

    if (offset_cal_count >= OFFSET_CAL_SAMPLES) {
      float inv_n = 1.0f / (float)OFFSET_CAL_SAMPLES;
      float avg_a = (float)offset_sum_a * inv_n;
      float avg_b = (float)offset_sum_b * inv_n;
      float avg_c = (float)offset_sum_c * inv_n;
      float gain  = hfoc1.motor.current_sense_gain;

      if (fabsf(avg_a - 2048.0f) < 200.0f &&
          fabsf(avg_b - 2048.0f) < 200.0f &&
          fabsf(avg_c - 2048.0f) < 200.0f) {
        motor_set_current_sense_offset(&hfoc1.motor,
                                       (avg_a - 2048.0f) * gain,
                                       (avg_b - 2048.0f) * gain,
                                       (avg_c - 2048.0f) * gain);
      }
      offset_cal_done = 1U;
      release_pwm_after_cal = 1U;
    }
  } else {
    /* Trip bridge immediately if DRV8323 asserts nFAULT low during active drive */
    if (hfoc1.motor_mode != MOTOR_MODE_DISABLE &&
        (NFAULT1_GPIO_Port->IDR & NFAULT1_Pin) == 0U) {
      hdrv1.fault = true;
      foc_disable(&hfoc1);
    }

    ma730_end_sample_and_update(&hencd1);
    sc_update(&hsc1, FOC_TS);
    foc_update(&hfoc1, FOC_TS);
  }

  uint32_t cycles = DWT->CYCCNT - t0;
  dbg.isr_seq++;
  dbg.isr_cycles = cycles;
  if (cycles > dbg.isr_cycles_max) {
    dbg.isr_cycles_max = cycles;
  }
}

void HAL_CAN_RxFifo0MsgPendingCallback(CAN_HandleTypeDef *hcan) {
  (void)hcan;
  uint32_t id = 0U;
  if (link_can_recv_data(&id, hcan_com.data_rx, &hcan_com.data_rx_len) == 0) {
    hcan_com.incomming_data_flag = 1;
  }
}

/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */

  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_DMA_Init();
  MX_USB_DEVICE_Init();
  MX_TIM1_Init();
  MX_ADC1_Init();
  MX_SPI1_Init();
  MX_CAN1_Init();
  MX_SPI3_Init();
  MX_SPI2_Init();
  /* USER CODE BEGIN 2 */
  init_foc();
  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    indicator_update();
#if USB_TO_CAN
    usb_to_can_update();
#else
    sfm_com_update(&husb_com);
    sfm_com_update(&hcan_com);
    self_commissioning_update();
    debug_update();
#endif
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
  }
  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /** Configure the main internal regulator output voltage
  */
  __HAL_RCC_PWR_CLK_ENABLE();
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSE;
  RCC_OscInitStruct.HSEState = RCC_HSE_ON;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
  RCC_OscInitStruct.PLL.PLLM = 4;
  RCC_OscInitStruct.PLL.PLLN = 168;
  RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV2;
  RCC_OscInitStruct.PLL.PLLQ = 7;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV4;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV2;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_5) != HAL_OK)
  {
    Error_Handler();
  }
}

/* USER CODE BEGIN 4 */

/* USER CODE END 4 */

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  __disable_irq();
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}
#ifdef USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  (void)file;
  (void)line;
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
