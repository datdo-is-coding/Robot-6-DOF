#include "sf_motion_usb_com.h"
#include <string.h>

void sfm_usb_com_init(sfm_usb_com_t *usb, int (*send_data)(uint8_t *, uint16_t)) {
    usb->send_data = send_data;
}

int8_t sfm_usb_com_start_send_data(sfm_usb_com_t *usb, uint8_t *data, uint16_t len) {
    if (usb == NULL || usb->send_data == NULL || len > SFM_USB_COM_PAYLOAD_MAX) return -1;

    const uint16_t frame_header = SFM_USB_COM_FRAME_HEADER;
    uint16_t offset = 0U;
    memcpy(usb->data_tx, &frame_header, sizeof(frame_header));
    offset += (uint16_t)sizeof(frame_header);
    uint8_t data_len = (uint8_t)len;
    usb->data_tx[offset++] = data_len;
    memcpy(usb->data_tx + offset, data, data_len);
    offset += data_len;
    usb->data_tx_len = offset;

    return (usb->send_data(usb->data_tx, offset) == 0) ? 0 : -1;
}

int8_t sfm_usb_com_receive_data(sfm_usb_com_t *usb, uint8_t *data_out, uint16_t *data_out_len) {
    if (usb == NULL || usb->data_rx == NULL || usb->data_rx_len < 3U) return -1;

    uint16_t frame_header = 0U;
    memcpy(&frame_header, usb->data_rx, sizeof(frame_header));
    if (frame_header != SFM_USB_COM_FRAME_HEADER) return -1;

    uint8_t len = usb->data_rx[2];
    if (len == 0U || len > SFM_USB_COM_PAYLOAD_MAX || (uint16_t)(3U + len) > usb->data_rx_len) {
        return -1;
    }

    memcpy(data_out, usb->data_rx + 3, len);
    *data_out_len = (uint16_t)len;
    return 0;
}
