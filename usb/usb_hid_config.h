#ifndef USB_HID_CONFIG_H
#define USB_HID_CONFIG_H

#include "../protocol/nanokey_protocol.h"

/* Override these at build time or edit this file when integrating the module. */
#ifndef USB_HID_VENDOR_ID
#define USB_HID_VENDOR_ID NK_USB_VID
#endif
#ifndef USB_HID_PRODUCT_ID
#define USB_HID_PRODUCT_ID NK_USB_PID
#endif
#ifndef USB_HID_MANUFACTURER
#define USB_HID_MANUFACTURER "MonolithElectronics"
#endif
#ifndef USB_HID_PRODUCT
#define USB_HID_PRODUCT "Nanokey K8 Pro"
#endif
#ifndef USB_HID_SERIAL
extern char nanokey_usb_serial[25];
#define USB_HID_SERIAL nanokey_usb_serial
#endif
#ifndef USB_HID_MAX_POWER_MA
#define USB_HID_MAX_POWER_MA 100U
#endif
#ifndef USB_HID_QUEUE_DEPTH
#define USB_HID_QUEUE_DEPTH 8U
#endif
#ifndef USB_HID_EVENT_QUEUE_DEPTH
#define USB_HID_EVENT_QUEUE_DEPTH 64U
#endif
#ifndef USB_HID_MESSAGE_RX_DEPTH
#define USB_HID_MESSAGE_RX_DEPTH 4U
#endif

#endif
