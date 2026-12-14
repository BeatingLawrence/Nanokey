#include "usb_hid_descriptors.h"

#include <stddef.h>

#include "usb_hid.h"
#include "usb_hid_config.h"

#define LO(v) ((uint8_t)((v) & 0xffU))
#define HI(v) ((uint8_t)(((v) >> 8) & 0xffU))

/* Keep descriptor fields grouped by their usb/HID meaning. */
// clang-format off
static const uint8_t keyboard_report[] = {
    0x05,0x01, 0x09,0x06, 0xa1,0x01, /* Generic Desktop / Keyboard */
    0x05,0x07, 0x19,0xe0, 0x29,0xe7, /* Eight modifiers */
    0x15,0x00, 0x25,0x01, 0x75,0x01, 0x95,0x08, 0x81,0x02,
    0x95,0x01, 0x75,0x08, 0x81,0x03, /* Reserved input byte */
    /* Output LEDs retain logical range 0..1 from the modifiers. Define them
       before changing that range for the keyboard usage array below. */
    0x95,0x05, 0x75,0x01, 0x05,0x08, 0x19,0x01, 0x29,0x05, 0x91,0x02,
    0x95,0x01, 0x75,0x03, 0x91,0x03, /* Output padding */
    0x95,0x06, 0x75,0x08, 0x15,0x00, 0x25,0xdf,
    0x05,0x07, 0x19,0x00, 0x29,0xdf, 0x81,0x00, /* Six ordinary keys */
    0xc0
};
static const uint8_t consumer_report[] = {
    0x05,0x0c, 0x09,0x01, 0xa1,0x01, /* Consumer Control application */
    0x15,0x00, 0x26,0xff,0x03,       /* Logical range 0..1023 */
    0x19,0x00, 0x2a,0xff,0x03,       /* Usage range 0..1023 */
    0x75,0x10, 0x95,0x01, 0x81,0x00, 0xc0
};
static const uint8_t nkro_report[] = {
    0x05,0x01, 0x09,0x06, 0xa1,0x01, /* Generic Desktop / Keyboard */
    0x05,0x07, 0x19,0xe0, 0x29,0xe7,
    0x15,0x00, 0x25,0x01, 0x75,0x01, 0x95,0x08, 0x81,0x02, /* Modifiers */
    0x75,0x01, 0x95,0x04, 0x81,0x03, /* Usages 0..3: constant padding */
    0x19,0x04, 0x29,0xdf, 0x95,0xdc, 0x81,0x02, /* 220 ordinary key bits */
    0x05,0x08, 0x19,0x01, 0x29,0x05, 0x95,0x05, 0x91,0x02, /* LEDs */
    0x95,0x03, 0x91,0x03, /* Output padding */
    0xc0
};
static const uint8_t message_report[] = {
    0x06,LO(USB_HID_MESSAGE_USAGE_PAGE),HI(USB_HID_MESSAGE_USAGE_PAGE),
    0x09,USB_HID_MESSAGE_USAGE, 0xa1,0x01, /* Vendor application collection */
    0x15,0x00, 0x26,0xff,0x00, 0x75,0x08, 0x95,USB_HID_MESSAGE_SIZE,
    0x09,0x02, 0x81,0x02, /* 64 raw input bytes */
    0x09,0x03, 0x91,0x02, /* 64 raw output bytes */
    0xc0
};
#define HID_DESCRIPTOR(size) 9,0x21,0x11,0x01,0,1,0x22,LO(size),HI(size)
static const uint8_t keyboard_hid[] = { HID_DESCRIPTOR(sizeof keyboard_report) };
static const uint8_t consumer_hid[] = { HID_DESCRIPTOR(sizeof consumer_report) };
static const uint8_t nkro_hid[] = { HID_DESCRIPTOR(sizeof nkro_report) };
static const uint8_t message_hid[] = { HID_DESCRIPTOR(sizeof message_report) };
static const uint8_t device[] = {
    18,1, 0,2, 0,0,0,USB_HID_EP0_SIZE,
    LO(USB_HID_VENDOR_ID),HI(USB_HID_VENDOR_ID),
    LO(USB_HID_PRODUCT_ID),HI(USB_HID_PRODUCT_ID),
    2,1, 1,2,3,1 /* bcdDevice 1.02: vendor message transport. */
};
static const uint8_t configuration[] = {
    9,2,116,0,USB_HID_INTERFACE_COUNT,1,0,0x80,(USB_HID_MAX_POWER_MA + 1U)/2U,
    9,4,0,0,1,3,1,1,0, /* Interface 0: boot keyboard */
    HID_DESCRIPTOR(sizeof keyboard_report),
    7,5,USB_HID_KEYBOARD_EP,3,8,0,1,
    9,4,1,0,1,3,0,0,0, /* Interface 1: consumer control */
    HID_DESCRIPTOR(sizeof consumer_report),
    7,5,USB_HID_CONSUMER_EP,3,2,0,1,
    9,4,USB_HID_NKRO_INTERFACE,0,1,3,0,0,0, /* Report-only NKRO keyboard */
    HID_DESCRIPTOR(sizeof nkro_report),
    7,5,USB_HID_NKRO_EP,3,USB_HID_NKRO_SIZE,0,1,
    9,4,USB_HID_MESSAGE_INTERFACE,0,2,3,0,0,0,
    HID_DESCRIPTOR(sizeof message_report),
    7,5,USB_HID_MESSAGE_IN_EP,3,USB_HID_MESSAGE_SIZE,0,1,
    7,5,USB_HID_MESSAGE_OUT_EP,3,USB_HID_MESSAGE_SIZE,0,1
};
// clang-format on
static const uint8_t languages[]   = {4, 3, 0x09, 0x04};
static const char *const strings[] = {USB_HID_MANUFACTURER, USB_HID_PRODUCT, USB_HID_SERIAL};
_Static_assert(USB_HID_VENDOR_ID <= 0xffffU && USB_HID_PRODUCT_ID <= 0xffffU,
               "USB VID/PID must fit in 16 bits");
_Static_assert(sizeof configuration == 116, "Configuration length mismatch");
_Static_assert(sizeof keyboard_report == 63, "Keyboard report descriptor changed");
_Static_assert(USB_HID_MAX_POWER_MA > 0 && USB_HID_MAX_POWER_MA <= 500,
               "USB 2.0 bus power must be in range 1..500 mA");
_Static_assert(sizeof USB_HID_MANUFACTURER <= 64 && sizeof USB_HID_PRODUCT <= 64 &&
                   sizeof USB_HID_SERIAL <= 64,
               "USB strings must be <=63 ASCII characters");

bool usb_hid_device_descriptor(uint16_t value, uint16_t language, uint8_t scratch[USB_HID_STRING_BUFFER_SIZE],
                               const uint8_t **data, uint16_t *length)
{
    uint8_t index = (uint8_t)value;
    switch (value >> 8)
    {
        case 1:
            if (index || language) return false;
            *data   = device;
            *length = sizeof device;
            return true;
        case 2:
            if (index || language) return false;
            *data   = configuration;
            *length = sizeof configuration;
            return true;
        case 3:
            if (!index)
            {
                if (language) return false;
                *data   = languages;
                *length = sizeof languages;
                return true;
            }
            if (index > 3 || language != 0x0409) return false;
            scratch[1]               = 3;
            uint16_t size            = 2;
            const unsigned char *str = (const unsigned char *)strings[index - 1];
            while (*str && size < USB_HID_STRING_BUFFER_SIZE)
            {
                /* These build-time strings deliberately use the ASCII subset. */
                scratch[size++] = *str++;
                scratch[size++] = 0;
            }
            scratch[0] = (uint8_t)size;
            *data      = scratch;
            *length    = size;
            return true;
        default:
            /* Includes Device Qualifier/Other Speed: this device supports FS only. */
            return false;
    }
}

bool usb_hid_interface_descriptor(uint8_t interface, uint16_t value, const uint8_t **data, uint16_t *length)
{
    if (interface >= USB_HID_INTERFACE_COUNT || (value & 0xffU)) return false;
    if ((value >> 8) == 0x21)
    {
        *data   = interface == USB_HID_MESSAGE_INTERFACE
                      ? message_hid
                      : (interface == USB_HID_NKRO_INTERFACE ? nkro_hid
                                                             : (interface ? consumer_hid : keyboard_hid));
        *length = sizeof keyboard_hid;
    }
    else if ((value >> 8) == 0x22)
    {
        *data = interface == USB_HID_MESSAGE_INTERFACE
                    ? message_report
                    : (interface == USB_HID_NKRO_INTERFACE ? nkro_report
                                                           : (interface ? consumer_report : keyboard_report));
        *length = interface == USB_HID_MESSAGE_INTERFACE
                      ? sizeof message_report
                      : (interface == USB_HID_NKRO_INTERFACE
                             ? sizeof nkro_report
                             : (interface ? sizeof consumer_report : sizeof keyboard_report));
    }
    else
        return false;
    return true;
}
