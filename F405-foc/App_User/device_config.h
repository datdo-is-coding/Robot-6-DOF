#ifndef DEVICE_CONFIG_H
#define DEVICE_CONFIG_H

/* 0 -> normal FOC driver mode, 1 -> USB-to-CAN bridge mode */
#define USB_TO_CAN                  (0)
#define USB_TO_CAN_DEVICE_ID        (0x00U)

/* SF-Motion protocol firmware version (0..255) */
#define SF_MOTION_MAJOR_VERSION     (0U)
#define SF_MOTION_MINOR_VERSION     (1U)
#define SF_MOTION_PATCH_VERSION     (1U)

/* ======================== foc_v2 Hardware Constants ========================
 * MCU:         STM32F405RGT6, HSE = 8 MHz -> SYSCLK = 168 MHz
 * Gate driver: DRV8323RSRGZR on SPI1 (PA5/PB4/PB5, CS=PC10, EN=PC9, CAL=PC4, nFAULT=PB11)
 * Encoder:     MA730 / MA732 on SPI3 (PB3/PC11/PC12, CS=PA15)
 * Shunts:      R47, R48, R49 = 15 mOhm (change to 0.005f if 5 mOhm populated)
 * Vbus sense:  R53 = 150 kOhm, R54 = 10 kOhm -> ratio = 16.0 (PA6 / ADC1_IN6)
 * LEDs:        D2 = PC13 (RED, active-low), D3 = PC14 (GREEN, active-low)
 */
#define FOC_V2_ADC_VREF             (3.3f)
#define FOC_V2_ADC_FULL_SCALE       (4095.0f)

#ifndef FOC_V2_SHUNT_OHM
#define FOC_V2_SHUNT_OHM            (0.015f)    /* R015 (15 mOhm) on foc_v2 test board */
#endif

#ifndef FOC_V2_CSA_GAIN
#define FOC_V2_CSA_GAIN             (40)        /* DRV8323RS CSA gain: 5, 10, 20, or 40 V/V */
#endif

#define FOC_V2_VBUS_R_HIGH_KOHM     (150.0f)    /* R53 */
#define FOC_V2_VBUS_R_LOW_KOHM      (10.0f)     /* R54 */

#define FOC_V2_CURRENT_SENSE_SCALE  ((FOC_V2_ADC_VREF / FOC_V2_ADC_FULL_SCALE) / \
                                     (FOC_V2_SHUNT_OHM * (float)FOC_V2_CSA_GAIN))

#define FOC_V2_VBUS_SENSE_SCALE     ((FOC_V2_ADC_VREF / FOC_V2_ADC_FULL_SCALE) * \
                                     ((FOC_V2_VBUS_R_HIGH_KOHM + FOC_V2_VBUS_R_LOW_KOHM) / \
                                      FOC_V2_VBUS_R_LOW_KOHM))

#define FOC_V2_ENCODER_CPR          (16384.0f)  /* MA730/MA732 14-bit angle */
#define FOC_V2_ENCODER_DEG_SCALE    (360.0f / FOC_V2_ENCODER_CPR)

#define FOC_V2_DEFAULT_POLE_PAIRS   (14U)       /* PM6010 14 pole-pairs */
#define FOC_V2_DEFAULT_MAX_CURRENT  (2.0f)      /* Safe within +-2.75A linear range @ R015, 40V/V */

#endif /* DEVICE_CONFIG_H */
