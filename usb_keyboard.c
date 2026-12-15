#include "usb_keyboard.h"

#include <string.h>

bool usb_keyboard_try_update(const usb_hid_nkro_report_t *keys, bool enabled)
{
    static usb_hid_nkro_report_t accepted;
    static bool valid;
    static uint32_t session = UINT32_MAX;
    usb_hid_status_t status = usb_hid_get_status();
    if (session != status.session)
    {
        session = status.session;
        valid   = false;
    }
    usb_hid_nkro_report_t released       = {0};
    const usb_hid_nkro_report_t *desired = enabled ? keys : &released;
    if (!valid || memcmp(desired, &accepted, sizeof accepted))
    {
        if (usb_hid_send_keys(desired) != USB_HID_OK) return false;
        accepted = *desired;
        valid    = true;
    }
    return true;
}
void usb_keyboard_update(const usb_hid_nkro_report_t *keys, bool enabled)
{
    (void)usb_keyboard_try_update(keys, enabled);
}

bool usb_keyboard_link_active(const usb_hid_status_t *status)
{
    return status && status->state == USB_HID_CONFIGURED && !status->suspended && !status->transport_fault &&
           (!status->vbus_sensing || status->vbus_present);
}

/* Same caller-owned latest-state retry policy for Consumer Control (EP 0x82). */
bool usb_consumer_try_update(uint16_t usage, bool enabled)
{
    static uint16_t accepted;
    static bool valid;
    static uint32_t session = UINT32_MAX;
    usb_hid_status_t status = usb_hid_get_status();
    if (session != status.session)
    {
        session  = status.session;
        /* A new USB session has no consumer key held. Do not enqueue an
         * unsolicited neutral report on an interface the host may ignore. */
        accepted = 0;
        valid    = true;
    }
    uint16_t desired = enabled ? usage : 0;
    if (!valid || accepted != desired)
    {
        if (usb_hid_send_consumer(desired) != USB_HID_OK) return false;
        accepted = desired;
        valid    = true;
    }
    return true;
}
void usb_consumer_update(uint16_t usage, bool enabled) { (void)usb_consumer_try_update(usage, enabled); }
