#pragma once
#include <stdint.h>
void stream_init(void);
void stream_poll(uint32_t now, uint16_t frame, uint32_t count, uint32_t errors);
