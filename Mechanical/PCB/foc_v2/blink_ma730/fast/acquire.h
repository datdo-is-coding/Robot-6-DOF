#pragma once
#include <stdint.h>
#define RING 32768u
#define BLOCK 500u
extern volatile uint16_t ring[RING];
extern volatile uint32_t samples, spi_errors;
extern uint8_t filter_fw, field, config_mismatch;
void acquire_init(void);
void acquire_poll(void);
void fast_poll(void);
