#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "keyboard_reports.h"
#include "usb_keyboard.h"

static usb_hid_status_t status = {.state = USB_HID_CONFIGURED, .session = 1};
static usb_hid_result_t result = USB_HID_OK;
static usb_hid_nkro_report_t sent;
static unsigned calls;
static uint16_t consumer;
static unsigned consumer_calls;
usb_hid_result_t usb_hid_send_consumer(uint16_t usage)
{
    ++consumer_calls;
    consumer = usage;
    return result;
}
usb_hid_status_t usb_hid_get_status(void) { return status; }
usb_hid_result_t usb_hid_send_keys(const usb_hid_nkro_report_t *keys)
{
    calls++;
    sent = *keys;
    return result;
}
static void test_matrix_reports(void)
{
    uint32_t rows[6]           = {0};
    uint16_t mapping[6][17][2] = {0};
    for (unsigned i = 0; i < 9; ++i)
    {
        rows[0] |= 1U << i;
        mapping[0][i][0] = (uint16_t)(4 + i);
        mapping[0][i][1] = (uint16_t)(0x14 + i);
    }
    rows[5]           = (1U << 15) | (1U << 16);
    mapping[5][15][0] = 0xe3;
    mapping[5][16][0] = 0xe5;
    rows[4]           = 1U << 7;
    mapping[4][7][0]  = 0xff01; /* Custom key must not be truncated to ErrorRollOver. */
    usb_hid_nkro_report_t usb;
    usb_hid_keyboard_report_t bt;
    const uint16_t (*table)[17][2] = (const uint16_t (*)[17][2])mapping;
    keyboard_build_reports(rows, table, 0, &usb, &bt);
    assert(usb.modifiers == 0x28 && bt.modifiers == 0x28);
    for (unsigned i = 0; i < 6; ++i) assert(bt.keys[i] == 4 + i);
    for (unsigned usage = 4; usage < 13; ++usage) assert(usb.keys[usage / 8] & (1U << (usage % 8)));
    assert(!(usb.keys[0] & 15U));
    keyboard_build_reports(rows, table, 1, &usb, &bt);
    assert(bt.keys[0] == 0x14 && !usb.modifiers);
    memset(rows, 0, sizeof rows);
    rows[0]          = 3;
    mapping[0][1][0] = 4; /* Duplicate logical mapping uses one HID slot. */
    keyboard_build_reports(rows, table, 0, &usb, &bt);
    assert(bt.keys[0] == 4 && !bt.keys[1] && usb.keys[0] == 0x10);
    memset(rows, 0, sizeof rows);
    keyboard_build_reports(rows, table, 0, &usb, &bt);
    usb_hid_nkro_report_t zero = {0};
    assert(!memcmp(&usb, &zero, sizeof usb) && !bt.modifiers && !bt.keys[0]);
}
static void test_caller_retry_suppression_and_session(void)
{
    usb_hid_nkro_report_t keys = {.keys = {0x10}}, released = {0};
    usb_keyboard_update(&keys, true);
    assert(calls == 1 && !memcmp(&sent, &keys, sizeof keys));
    usb_keyboard_update(&keys, true);
    assert(calls == 1); /* No duplicate reports each millisecond. */
    result = USB_HID_QUEUE_FULL;
    usb_keyboard_update(&keys, false);
    assert(calls == 2 && !memcmp(&sent, &released, sizeof released));
    result = USB_HID_NOT_READY;
    usb_keyboard_update(&keys, false);
    assert(calls == 3);
    result = USB_HID_OK;
    usb_keyboard_update(&keys, false);
    assert(calls == 4 && !memcmp(&sent, &released, sizeof released));
    usb_keyboard_update(&keys, false);
    assert(calls == 4);
    /* A rejected intermediate press is superseded by the latest physical state.
     */
    result = USB_HID_NOT_READY;
    usb_keyboard_update(&keys, true);
    result = USB_HID_OK;
    usb_keyboard_update(&released, true);
    assert(calls == 5); /* Host already has released state, so no stale press is replayed. */
    status.session++;
    usb_keyboard_update(&released, true);
    assert(calls == 6);
    usb_keyboard_update(&keys, true);
    assert(calls == 7);
    status.session++;
    usb_keyboard_update(&keys, true);
    assert(calls == 8 && !memcmp(&sent, &keys, sizeof keys));
}
static void active_link_policy(void)
{
    usb_hid_status_t s = {.state = USB_HID_CONFIGURED};
    assert(usb_keyboard_link_active(&s));
    s.suspended = true;
    assert(!usb_keyboard_link_active(&s));
    s.suspended    = false;
    s.vbus_sensing = true;
    assert(!usb_keyboard_link_active(&s));
    s.vbus_present = true;
    assert(usb_keyboard_link_active(&s));
    s.transport_fault = true;
    assert(!usb_keyboard_link_active(&s));
    s.transport_fault = false;
    s.state           = USB_HID_DISCONNECTED;
    assert(!usb_keyboard_link_active(&s));
    assert(!usb_keyboard_link_active(NULL));
}
static void consumer_retry_and_session_release(void)
{
    result          = USB_HID_OK;
    unsigned before = consumer_calls;
    assert(usb_consumer_try_update(0, true) && consumer_calls == before);
    result = USB_HID_QUEUE_FULL;
    assert(!usb_consumer_try_update(USB_HID_CONSUMER_VOLUME_UP, true));
    result = USB_HID_OK;
    assert(usb_consumer_try_update(USB_HID_CONSUMER_VOLUME_UP, true));
    assert(consumer == USB_HID_CONSUMER_VOLUME_UP);
    before = consumer_calls;
    assert(usb_consumer_try_update(USB_HID_CONSUMER_VOLUME_UP, true) && consumer_calls == before);
    assert(usb_consumer_try_update(0, true) && !consumer);
    before = consumer_calls;
    ++status.session;
    assert(usb_consumer_try_update(0, true) && consumer_calls == before);
}
int main(void)
{
    consumer_retry_and_session_release();
    active_link_policy();
    test_matrix_reports();
    test_caller_retry_suppression_and_session();
    puts(
        "Nanokey: full matrix, BT compatibility, caller retry and session tests "
        "passed");
    return 0;
}
