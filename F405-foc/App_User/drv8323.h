#ifndef DRV8323_H
#define DRV8323_H

#include <stdint.h>
#include <stdbool.h>
#include "stm32f4xx_hal.h"

/* DRV8323RS SPI register addresses */
#define DRV8323_REG_FAULT_STAT1     (0x00U)
#define DRV8323_REG_VGS_STAT2       (0x01U)
#define DRV8323_REG_DRIVER_CTRL     (0x02U)
#define DRV8323_REG_GATE_DRV_HS     (0x03U)
#define DRV8323_REG_GATE_DRV_LS     (0x04U)
#define DRV8323_REG_OCP_CTRL        (0x05U)
#define DRV8323_REG_CSA_CTRL        (0x06U)

typedef struct {
    SPI_HandleTypeDef *hspi;
    GPIO_TypeDef *cs_port;
    uint16_t cs_pin;
    GPIO_TypeDef *en_port;
    uint16_t en_pin;
    GPIO_TypeDef *cal_port;
    uint16_t cal_pin;
    GPIO_TypeDef *nfault_port;
    uint16_t nfault_pin;
    uint16_t regs[7];
    uint8_t last_err;   /* 0=OK, 1=SPI readback mismatch, 2=nFAULT low */
    uint8_t sdo_idle;   /* PB4/MISO logic level while CS is high (expect 1) */
    bool initialized;
    bool fault;
} drv8323_t;

int drv8323_init(drv8323_t *drv, int csa_gain_vv);
uint16_t drv8323_read_reg(drv8323_t *drv, uint8_t reg);
void drv8323_write_reg(drv8323_t *drv, uint8_t reg, uint16_t val);
void drv8323_read_faults(drv8323_t *drv);
void drv8323_clear_faults(drv8323_t *drv);
void drv8323_calibrate_csa(drv8323_t *drv);
bool drv8323_has_fault(drv8323_t *drv);

#endif /* DRV8323_H */
