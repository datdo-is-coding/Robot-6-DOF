#pragma once
#include "stm32f4xx_hal.h"
#include <string.h>
#define USBD_MAX_NUM_INTERFACES 2
#define USBD_MAX_NUM_CONFIGURATION 1
#define USBD_MAX_STR_DESC_SIZ 256
#define USBD_SELF_POWERED 1
#define USBD_DEBUG_LEVEL 0
void *cdc_alloc(size_t size);
#define USBD_malloc cdc_alloc
#define USBD_free(ptr) ((void)(ptr))
#define USBD_memset memset
#define USBD_memcpy memcpy
#define USBD_Delay HAL_Delay
#define USBD_UsrLog(...)
#define USBD_ErrLog(...)
#define USBD_DbgLog(...)
