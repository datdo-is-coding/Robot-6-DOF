#include "stream.h"
#include "servo_wire.h"
#include "usbd_core.h"
#include "usbd_cdc.h"
#include "usbd_desc.h"

extern volatile uint32_t ms;
extern PCD_HandleTypeDef hpcd;
static USBD_HandleTypeDef dev;
static USBD_CDC_HandleTypeDef storage;
#ifdef FAST_CAPTURE
#include "acquire.h"
#define TX_SIZE 1020
#else
#define TX_SIZE 64
#endif
static uint8_t rx[64], tx[TX_SIZE] __attribute__((aligned(4)));
static uint8_t coding[7] = {0x00, 0xc2, 0x01, 0, 0, 0, 8};
static volatile uint8_t opened;
#ifdef SERVO_USB
static struct control_frame rx_frame;
static unsigned rx_used;
#endif
volatile uint32_t usb_fault, usb_sent;

void *cdc_alloc(size_t size) { return size <= sizeof storage ? &storage : NULL; }
void OTG_FS_IRQHandler(void) { HAL_PCD_IRQHandler(&hpcd); }
uint32_t HAL_RCC_GetHCLKFreq(void) { return SystemCoreClock; }
void HAL_Delay(uint32_t delay)
{
    uint32_t start = ms;
    while (ms - start <= delay) {
#ifdef SERVO_USB
        if(!(GPIOC->ODR & (1u<<9)))IWDG->KR=0xaaaa;
#endif
        __NOP();
    }
}

static int8_t start(void)
{
    opened = 0;
#ifdef SERVO_USB
    rx_used = 0;
#endif
    USBD_CDC_SetTxBuffer(&dev, tx, 0);
    return USBD_CDC_SetRxBuffer(&dev, rx);
}
static int8_t stop(void) {
    opened=0;
#ifdef SERVO_USB
    rx_used=0;
    control_lost();
#endif
    return USBD_OK;
}
static int8_t control(uint8_t cmd, uint8_t *data, uint16_t len)
{
    if (cmd == CDC_GET_LINE_CODING && len == 7) memcpy(data, coding, 7);
    if (cmd == CDC_SET_LINE_CODING && len == 7) memcpy(coding, data, 7);
    if (cmd == CDC_SET_CONTROL_LINE_STATE && !len) {
        opened = ((USBD_SetupReqTypedef *)data)->wValue & 1u;
#ifdef SERVO_USB
        if (!opened) {
            rx_used = 0;
            control_lost();
        }
#endif
    }
    return USBD_OK;
}
static int8_t receive(uint8_t *data, uint32_t *len)
{
#ifdef SERVO_USB
    for(unsigned i=0;i<*len;i++){
        uint8_t b=data[i];
        if(rx_used<4 && b!=(uint8_t)"S24C"[rx_used])rx_used=0;
        if(!rx_used && b!='S')continue;
        ((uint8_t*)&rx_frame)[rx_used++]=b;
        if(rx_used==sizeof rx_frame){
            rx_used=0;
            if(opened)control_receive(&rx_frame);
        }
    }
#else
    (void)data;
    (void)len;
#endif
    return USBD_CDC_ReceivePacket(&dev);
}
static USBD_CDC_ItfTypeDef callbacks = {
    .Init = start, .DeInit = stop, .Control = control, .Receive = receive
};

void stream_init(void)
{
    if (USBD_Init(&dev, &VCP_Desc, 0) != USBD_OK ||
        USBD_RegisterClass(&dev, &USBD_CDC) != USBD_OK ||
        USBD_CDC_RegisterInterface(&dev, &callbacks) != USBD_OK)
        usb_fault = 1;
}

static int bus_ready(void)
{
    static int attached;
    // Q7 pulls PA0 low when J7 has VBUS. PA9 belongs to the motor circuitry.
    int present = !(GPIOA->IDR & 1u);
    if (present != attached) {
        if (present) {
            if (USBD_Start(&dev) != USBD_OK) usb_fault = 2;
        } else {
            USBD_Stop(&dev);
            opened = 0;
        }
        attached = present;
    }
    return attached && opened;
}

#ifdef SERVO_USB
static void publish_status(void)
{
    if(!opened || dev.dev_state!=USBD_STATE_CONFIGURED || !dev.pClassData || storage.TxState)return;
    uint32_t words[15];
    control_status(words);
    memcpy(tx,words,sizeof words);
    USBD_CDC_SetTxBuffer(&dev,tx,sizeof words);
    if(USBD_CDC_TransmitPacket(&dev)==USBD_OK)usb_sent++;
}
void control_service(void)
{
    if((GPIOA->IDR&1u) || !opened){control_lost();return;}
    if(USB_OTG_FS->GINTSTS & USB_OTG_FS->GINTMSK)HAL_PCD_IRQHandler(&hpcd);
}
void control_tick(unsigned cycle)
{
    control_service();
    if(cycle%200==10)publish_status();
}
void stream_poll(uint32_t now,uint16_t frame,uint32_t count,uint32_t errors)
{
    (void)frame;(void)count;(void)errors;
    static uint32_t last;
    if(usb_fault || now-last<20)return;
    last=now;
    if(!bus_ready()){control_lost();return;}
    NVIC_DisableIRQ(OTG_FS_IRQn);
    publish_status();
    NVIC_EnableIRQ(OTG_FS_IRQn);
}
#elif !defined(FAST_CAPTURE)
static uint8_t *decimal(uint8_t *p, uint32_t value)
{
    if (value >= 10) p = decimal(p, value / 10);
    *p++ = '0' + value % 10;
    return p;
}

void stream_poll(uint32_t now, uint16_t frame, uint32_t count, uint32_t errors)
{
    static uint32_t last;
    if (usb_fault || now - last < 10) return;
    last = now;

    if (!bus_ready()) return;
    // One persistent packet. Drop a frame when the host is busy.
    NVIC_DisableIRQ(OTG_FS_IRQn);
    if (dev.dev_state == USBD_STATE_CONFIGURED && dev.pClassData && !storage.TxState) {
        memcpy(tx, "MA730,", 6);
        uint8_t *p = decimal(tx + 6, now);
        *p++ = ',';
        p = decimal(p, frame);
        *p++ = ',';
        p = decimal(p, count);
        *p++ = ',';
        p = decimal(p, errors);
        *p++ = '\n';
        USBD_CDC_SetTxBuffer(&dev, tx, p - tx);
        if (USBD_CDC_TransmitPacket(&dev) == USBD_OK) ++usb_sent;
    }
    NVIC_EnableIRQ(OTG_FS_IRQn);
}
#else
extern volatile uint16_t period_ticks;
volatile uint32_t lost;
void fast_poll(void)
{
    static uint32_t tail;
    if (usb_fault || !bus_ready()) {
        tail = samples;
        return;
    }
    uint32_t pending = samples - tail;
    // A delta packet holds 999 exact 16-bit angles in 1000 bytes.
    const uint32_t batch = 999;
    if (pending < batch || storage.TxState) return;
    if (pending >= RING - batch) {
        lost += pending - batch;
        tail = samples - batch;
    }
    NVIC_DisableIRQ(OTG_FS_IRQn);
    if (opened && dev.dev_state == USBD_STATE_CONFIGURED && dev.pClassData && !storage.TxState) {
        memcpy(tx, "M732", 4);
        memcpy(tx+4, &tail, 4);
        uint32_t drops = lost;
        memcpy(tx+8, &drops, 4);
        uint16_t ticks = period_ticks;
        memcpy(tx+12, &ticks, 2);
        tx[14] = filter_fw;
        tx[15] = field;
        tx[16] = config_mismatch;
        tx[17] = spi_errors;
        tx[18] = 0x5a;
        tx[19] = 0xa5;
        uint32_t offset = tail & (RING-1);
        uint16_t prev = ring[offset];
        memcpy(tx+20, &prev, 2);
        uint32_t used = batch;
        for (uint32_t i=1; i<batch; ++i) {
            uint16_t current = ring[(offset+i) & (RING-1)];
            int16_t delta = (int16_t)(current - prev);
            if (delta < -128 || delta > 127) {
                used = BLOCK;
                break;
            }
            tx[21+i] = (uint8_t)delta;
            prev = current;
        }
        if (used == batch) {
            tx[18] = 0x5b;
        } else {
            for (uint32_t i=0; i<BLOCK; ++i) {
                uint16_t value = ring[(offset+i) & (RING-1)];
                memcpy(tx+20+2*i, &value, 2);
            }
        }
        USBD_CDC_SetTxBuffer(&dev, tx, sizeof tx);
        if (USBD_CDC_TransmitPacket(&dev) == USBD_OK) {
            tail += used;
            ++usb_sent;
        }
    }
    NVIC_EnableIRQ(OTG_FS_IRQn);
}
#endif
