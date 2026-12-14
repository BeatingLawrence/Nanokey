#ifndef USB_HID_DESCRIPTORS_H
#define USB_HID_DESCRIPTORS_H
#include <stdbool.h>
#include <stdint.h>

#define USB_HID_EP0_SIZE 64U
#define USB_HID_KEYBOARD_EP 0x81U
#define USB_HID_CONSUMER_EP 0x82U
#define USB_HID_NKRO_EP 0x83U
#define USB_HID_NKRO_INTERFACE 2U
#define USB_HID_MESSAGE_INTERFACE 3U
#define USB_HID_MESSAGE_IN_EP 0x84U
#define USB_HID_MESSAGE_OUT_EP 0x04U
#define USB_HID_INTERFACE_COUNT 4U
#define USB_HID_NKRO_SIZE 29U
/* Up to 63 ASCII characters, expanded into a UTF-16LE string descriptor. */
#define USB_HID_STRING_BUFFER_SIZE 128U

bool usb_hid_device_descriptor(uint16_t value, uint16_t language, uint8_t scratch[USB_HID_STRING_BUFFER_SIZE],
                               const uint8_t **data, uint16_t *length);
bool usb_hid_interface_descriptor(uint8_t interface, uint16_t value, const uint8_t **data, uint16_t *length);
#endif
