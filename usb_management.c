#include "usb_management.h"

#include "usb_hid.h"
_Static_assert(USB_HID_MESSAGE_SIZE == NK_REPORT_SIZE, "Protocol must fit one HID message");
static nk_settings_t *settings;
static usb_hid_message_t pending;
static bool has_pending, published, dfu_reply_queued, dfu_ready;
static uint8_t last_mode, last_switching;
static uint32_t session;
void usb_management_init(nk_settings_t *s)
{
    settings         = s;
    session          = UINT32_MAX;
    has_pending      = false;
    published        = false;
    dfu_reply_queued = dfu_ready = false;
}
void usb_management_poll(void)
{
    if (!settings) return;
    usb_hid_status_t status = usb_hid_get_status();
    if (status.session != session)
    {
        session          = status.session;
        has_pending      = false;
        published        = false;
        dfu_reply_queued = dfu_ready = false;
        nk_settings_new_session(settings);
    }
    settings->keyboard_mode      = status.keyboard_mode == USB_HID_KEYBOARD_NKRO ? 1 : 0;
    settings->keyboard_switching = status.keyboard_switching;
    if (status.state != USB_HID_CONFIGURED || status.suspended) return;
    if (dfu_reply_queued)
    {
        /* The TX queue includes the in-flight report until the host ACKs it. */
        if (settings->dfu_requested && !status.transport_fault && status.message_tx_pending == 0)
            dfu_ready = true;
        return;
    }
    if (!has_pending)
    {
        usb_hid_message_t request;
        if (usb_hid_receive_message(&request) == USB_HID_OK)
            has_pending = nk_settings_handle(settings, request.bytes, pending.bytes);
    }
    if (!has_pending && settings->status_subscribed &&
        (!published || last_mode != settings->keyboard_mode ||
         last_switching != settings->keyboard_switching))
    {
        nk_packet_t event = {0};
        event.command     = NK_CMD_GET_STATUS;
        event.type        = NK_EVENT;
        event.length      = 2;
        event.payload[0]  = settings->keyboard_mode;
        event.payload[1]  = settings->keyboard_switching;
        has_pending       = nk_packet_encode(pending.bytes, &event);
    }
    if (has_pending && usb_hid_send_message(&pending) == USB_HID_OK)
    {
        if (pending.bytes[3] == NK_CMD_GET_STATUS && pending.bytes[7] == NK_STATUS_OK)
        {
            last_mode      = pending.bytes[NK_HEADER_SIZE];
            last_switching = pending.bytes[NK_HEADER_SIZE + 1];
            published      = true;
        }
        if (settings->dfu_requested && pending.bytes[3] == NK_CMD_ENTER_DFU &&
            pending.bytes[7] == NK_STATUS_OK)
            dfu_reply_queued = true;
        has_pending = false;
    }
}
bool usb_management_take_dfu_request(void)
{
    const bool ready = dfu_ready;
    dfu_ready        = false;
    if (ready && settings) settings->dfu_requested = false;
    return ready;
}
