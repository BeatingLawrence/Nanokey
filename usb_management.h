#ifndef NANOKEY_USB_MANAGEMENT_H
#define NANOKEY_USB_MANAGEMENT_H
#include "settings.h"

void usb_management_init(nk_settings_t *settings);
/* Foreground only; at most one received message per call, with TX backpressure. */
void usb_management_poll(void);
/* True once the dedicated DFU reply has been ACKed; call immediately after poll. */
bool usb_management_take_dfu_request(void);

#endif
