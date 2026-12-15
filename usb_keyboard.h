#ifndef NANOKEY_USB_KEYBOARD_H
#define NANOKEY_USB_KEYBOARD_H
#include "usb_hid.h"

/* Foreground caller policy: keep the current physical state, retry it on the
   next scan after NOT_READY/QUEUE_FULL, and discard intermediate rejected
   states. Suppression (Fn/Bluetooth mode) sends a released state instead of
   leaving keys held. */
/* Returns false under backpressure. Macro callers wait for pending reports
 * to drain before advancing to the next action. */
bool usb_keyboard_try_update(const usb_hid_nkro_report_t *keys, bool enabled);
/* Board policy: a configured but suspended/failed/unpowered link is inactive. */
bool usb_consumer_try_update(uint16_t usage, bool enabled);
void usb_consumer_update(uint16_t usage, bool enabled);
bool usb_keyboard_link_active(const usb_hid_status_t *status);
void usb_keyboard_update(const usb_hid_nkro_report_t *keys, bool enabled);
#endif
