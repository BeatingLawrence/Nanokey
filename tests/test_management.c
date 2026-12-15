#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "settings.h"
#include "usb_hid.h"
#include "usb_management.h"

static unsigned saves;
static bool storage_ok = true;
static uint8_t stored;
static bool persist(void *user, const nk_configuration_t *config)
{
    assert(user == &stored);
    ++saves;
    if (!storage_ok) return false;
    stored = config->brightness;
    return true;
}
static void init_settings(nk_settings_t *s, uint8_t brightness, const char *serial)
{
    nk_configuration_t initial;
    nk_configuration_defaults(&initial);
    initial.brightness = brightness;
    nk_settings_init(s, &initial, serial, persist, &stored);
}
static nk_packet_t request(uint8_t command, uint16_t sequence)
{
    nk_packet_t p = {0};
    p.command     = command;
    p.sequence    = sequence;
    return p;
}
static nk_packet_t exchange(nk_settings_t *s, nk_packet_t p)
{
    uint8_t in[64], out[64];
    nk_packet_t result;
    assert(nk_packet_encode(in, &p));
    assert(nk_settings_handle(s, in, out));
    assert(nk_packet_decode(&result, out, sizeof out));
    assert(result.type == NK_RESPONSE && result.sequence == p.sequence && result.command == p.command);
    return result;
}
static nk_packet_t set_request(uint16_t sequence, uint32_t value)
{
    nk_packet_t p = request(NK_CMD_SET_SETTING, sequence);
    p.length      = 6;
    nk_write_u16(p.payload, NK_SETTING_BRIGHTNESS);
    nk_write_u32(p.payload + 2, value);
    return p;
}
static void codec(void)
{
    nk_packet_t p = set_request(0x1234, 0x78563412), decoded;
    uint8_t frame[64];
    assert(nk_packet_encode(frame, &p));
    const uint8_t prefix[] = {'N', 'K', 1, 2, 0x34, 0x12, 0, 0, 6, 0, 1, 0, 0x12, 0x34, 0x56, 0x78};
    assert(!memcmp(frame, prefix, sizeof prefix));
    for (unsigned i = sizeof prefix; i < sizeof frame; ++i) assert(!frame[i]);
    assert(nk_packet_decode(&decoded, frame, 64));
    assert(nk_read_u32(decoded.payload + 2) == 0x78563412);
    decoded.command = 0xfe;
    assert(!nk_packet_decode(&decoded, frame, 63) && decoded.command == 0xfe);
    frame[9] = 1;
    assert(!nk_packet_decode(&decoded, frame, 64) && decoded.command == 0xfe);
    frame[9]  = 0;
    frame[63] = 1;
    assert(!nk_packet_decode(&decoded, frame, 64));
    p.length = 55;
    uint8_t previous[64];
    memcpy(previous, frame, 64);
    assert(!nk_packet_encode(frame, &p) && !memcmp(previous, frame, 64));
}
static void settings_protocol(void)
{
    nk_settings_t s;
    init_settings(&s, 2, "0123456789ABCDEF01234567");
    nk_packet_t p = exchange(&s, request(NK_CMD_HELLO, 1));
    assert(p.status == NK_STATUS_OK && p.length == NK_INFO_SIZE && p.payload[3] == 2);
    assert(!memcmp(p.payload + 28, "0123456789ABCDEF01234567", 24));
    assert(!saves);
    p = exchange(&s, set_request(2, 8));
    assert(p.status == NK_STATUS_OK && s.current.brightness == 8 && s.saved.brightness == 2 && !saves);
    assert(p.payload[0] == 8 && p.payload[1] == 2 && p.payload[2] == 1);
    p = exchange(&s, set_request(3, 0));
    assert(p.status == NK_STATUS_OUT_OF_RANGE && s.current.brightness == 8);
    p = exchange(&s, set_request(4, 11));
    assert(p.status == NK_STATUS_OUT_OF_RANGE && !saves);
    p = set_request(5, 5);
    nk_write_u16(p.payload, 999);
    assert(exchange(&s, p).status == NK_STATUS_UNKNOWN_SETTING && s.current.brightness == 8);
    p        = set_request(6, 5);
    p.length = 5;
    assert(exchange(&s, p).status == NK_STATUS_BAD_REQUEST);
    storage_ok = false;
    p          = exchange(&s, request(NK_CMD_SAVE_SETTINGS, 7));
    assert(p.status == NK_STATUS_STORAGE_ERROR && s.saved.brightness == 2 && p.payload[2]);
    storage_ok = true;
    p          = exchange(&s, request(NK_CMD_SAVE_SETTINGS, 8));
    assert(p.status == NK_STATUS_OK && stored == 8 && s.saved.brightness == 8 && !p.payload[2]);
    unsigned previous_saves = saves;
    p                       = exchange(&s, request(NK_CMD_SAVE_SETTINGS, 8));
    assert(p.status == NK_STATUS_OK && saves == previous_saves); /* Lost ACK retry must not rewrite. */
    p = exchange(&s, set_request(8, 3));
    assert(p.status == NK_STATUS_SEQUENCE_CONFLICT && s.current.brightness == 8);
    nk_settings_new_session(&s);
    assert(exchange(&s, set_request(8, 3)).status == NK_STATUS_OK && s.current.brightness == 3);
    assert(exchange(&s, request(0xff, 9)).status == NK_STATUS_UNKNOWN_COMMAND);
    assert(exchange(&s, request(NK_CMD_HELLO, 0)).status == NK_STATUS_BAD_REQUEST);
    /* Reopening the app without USB reset must produce a fresh HELLO snapshot. */
    p = exchange(&s, request(NK_CMD_HELLO, 1));
    assert(p.payload[3] == 3);
    assert(nk_settings_set_brightness(&s, 6));
    p = exchange(&s, request(NK_CMD_HELLO, 1));
    assert(p.payload[3] == 6);
    uint8_t in[64], out[64];
    p = request(NK_CMD_HELLO, 10);
    assert(nk_packet_encode(in, &p));
    in[2] = 2;
    assert(nk_settings_handle(&s, in, out) && nk_packet_decode(&p, out, 64));
    assert(p.status == NK_STATUS_UNSUPPORTED_VERSION && s.current.brightness == 6);
    in[0] = 'X';
    memset(out, 0xa5, sizeof out);
    assert(!nk_settings_handle(&s, in, out) && out[0] == 0xa5);
    init_settings(&s, stored, NULL);
    assert(s.current.brightness == 8); /* Restart recovers saved state, not the RAM-only preview. */
}

/* Test the actual foreground transport glue against backpressure and USB sessions. */
static usb_hid_status_t status = {.state = USB_HID_CONFIGURED, .session = 1};
static usb_hid_message_t rx, tx;
static bool rx_ready;
static unsigned receives, transmits;
static usb_hid_result_t tx_result = USB_HID_QUEUE_FULL;
usb_hid_status_t usb_hid_get_status(void) { return status; }
usb_hid_result_t usb_hid_receive_message(usb_hid_message_t *p)
{
    ++receives;
    if (!rx_ready) return USB_HID_QUEUE_EMPTY;
    *p       = rx;
    rx_ready = false;
    return USB_HID_OK;
}
usb_hid_result_t usb_hid_send_message(const usb_hid_message_t *p)
{
    ++transmits;
    tx = *p;
    return tx_result;
}
static void transport(void)
{
    nk_settings_t s;
    init_settings(&s, 2, "test");
    usb_management_init(&s);
    nk_packet_t p = set_request(1, 7);
    assert(nk_packet_encode(rx.bytes, &p));
    rx_ready = true;
    usb_management_poll();
    assert(s.current.brightness == 7 && receives == 1 && transmits == 1);
    usb_management_poll();
    assert(receives == 1 && transmits == 2); /* Keep response while TX FIFO is full. */
    status.suspended = true;
    usb_management_poll();
    assert(transmits == 2 && receives == 1);
    status.suspended = false;
    tx_result        = USB_HID_OK;
    usb_management_poll();
    assert(transmits == 3 && receives == 1);
    assert(nk_packet_decode(&p, tx.bytes, 64) && p.payload[0] == 7);
    p = set_request(2, 4);
    assert(nk_packet_encode(rx.bytes, &p));
    rx_ready  = true;
    tx_result = USB_HID_QUEUE_FULL;
    usb_management_poll();
    assert(s.current.brightness == 4);
    status.state = USB_HID_DISCONNECTED;
    ++status.session;
    unsigned previous = transmits;
    usb_management_poll();
    assert(previous == transmits);
    status.state = USB_HID_CONFIGURED;
    p            = request(NK_CMD_HELLO, 1);
    assert(nk_packet_encode(rx.bytes, &p));
    rx_ready  = true;
    tx_result = USB_HID_OK;
    usb_management_poll();
    assert(nk_packet_decode(&p, tx.bytes, 64) && p.command == NK_CMD_HELLO && p.payload[3] == 4);
}
static void key_colors_and_mode(void)
{
    nk_settings_t s;
    init_settings(&s, 6, "test");
    nk_packet_t p = request(NK_CMD_SET_KEY_COLOR, 100);
    p.length      = 8;
    p.payload[0]  = NK_BACKGROUND;
    p.payload[1]  = 0;
    p.payload[2]  = 12;
    p.payload[3]  = 34;
    p.payload[4]  = 56;
    p.payload[5]  = 2;
    p.payload[6]  = 0;
    p.payload[7]  = 1;
    assert(exchange(&s, p).status == NK_STATUS_OK && nk_settings_dirty(&s));
    assert(s.current.keys[0].background.r == 12 && s.saved.keys[0].background.r == 255);
    p.sequence   = 101;
    p.payload[2] = 99;
    p.payload[7] = 13;  // A ghost slot rejects the entire selection.
    assert(exchange(&s, p).status == NK_STATUS_OUT_OF_RANGE && s.current.keys[0].background.r == 12);
    p.sequence   = 102;
    p.payload[7] = 1;
    p.payload[1] = 0x80;
    assert(exchange(&s, p).status == NK_STATUS_OUT_OF_RANGE);
    p.sequence   = 103;
    p.payload[1] = NK_COLOR_RANDOM;
    assert(exchange(&s, p).status == NK_STATUS_OK && s.current.keys[0].background.flags == 1 &&
           !s.current.keys[0].background.r);
    nk_settings_set_brightness(&s, 8);
    assert(nk_settings_save_brightness(&s));
    assert(s.saved.brightness == 8 && s.saved.keys[0].background.flags == 0 && nk_settings_dirty(&s));
    p                 = request(NK_CMD_GET_KEY_COLORS, 104);
    p.length          = 3;
    p.payload[0]      = NK_COLORS_SAVED;
    p.payload[1]      = 0;
    p.payload[2]      = 6;
    nk_packet_t reply = exchange(&s, p);
    assert(reply.length == 52 && reply.payload[4] == 0 && reply.payload[5] == 255 && reply.payload[3] == 1);
    assert(exchange(&s, request(NK_CMD_SAVE_SETTINGS, 105)).status == NK_STATUS_OK && !nk_settings_dirty(&s));
    s.keyboard_mode      = 1;
    s.keyboard_switching = false;
    reply                = exchange(&s, request(NK_CMD_HELLO, 107));
    assert(reply.length == NK_INFO_SIZE && reply.payload[6] == 1 && reply.payload[7] == 0);
    reply = exchange(&s, request(NK_CMD_GET_STATUS, 106));
    assert(reply.length == 2 && reply.payload[0] == 1 && s.status_subscribed);
    nk_settings_new_session(&s);
    assert(!s.status_subscribed);
}
static void mode_transport_events(void)
{
    nk_settings_t s;
    init_settings(&s, 2, "test");
    status.state     = USB_HID_CONFIGURED;
    status.suspended = false;
    ++status.session;
    status.keyboard_mode      = USB_HID_KEYBOARD_BOOT;
    status.keyboard_switching = false;
    usb_management_init(&s);
    tx_result     = USB_HID_OK;
    nk_packet_t p = request(NK_CMD_GET_STATUS, 1);
    assert(nk_packet_encode(rx.bytes, &p));
    rx_ready = true;
    usb_management_poll();
    assert(nk_packet_decode(&p, tx.bytes, 64) && p.type == NK_RESPONSE && p.payload[0] == 0);
    unsigned previous = transmits;
    usb_management_poll();
    assert(previous == transmits);
    status.keyboard_mode = USB_HID_KEYBOARD_NKRO;
    usb_management_poll();
    assert(transmits == previous + 1 && nk_packet_decode(&p, tx.bytes, 64) && p.type == NK_EVENT &&
           !p.sequence && p.payload[0] == 1);
    previous = transmits;
    usb_management_poll();
    assert(transmits == previous);
    ++status.session;
    usb_management_poll();
    assert(transmits == previous);
}
static void dfu_command_and_ack(void)
{
    nk_settings_t s;
    init_settings(&s, 6, "test");
    unsigned previous_saves = saves;
    nk_packet_t bad         = request(NK_CMD_ENTER_DFU, 1);
    bad.length              = 1;
    assert(exchange(&s, bad).status == NK_STATUS_BAD_REQUEST && !s.dfu_requested);
    nk_packet_t reply = exchange(&s, request(NK_CMD_ENTER_DFU, 2));
    assert(reply.status == NK_STATUS_OK && !reply.length && s.dfu_requested);
    assert(exchange(&s, request(NK_CMD_ENTER_DFU, 2)).status == NK_STATUS_OK);
    assert(saves == previous_saves);
    nk_settings_new_session(&s);
    assert(!s.dfu_requested);

    status = (usb_hid_status_t){.state = USB_HID_CONFIGURED, .session = 100};
    usb_management_init(&s);
    tx_result     = USB_HID_QUEUE_FULL;
    nk_packet_t p = request(NK_CMD_ENTER_DFU, 3);
    assert(nk_packet_encode(rx.bytes, &p));
    rx_ready = true;
    usb_management_poll();
    assert(s.dfu_requested && !usb_management_take_dfu_request());
    tx_result = USB_HID_OK;
    usb_management_poll();
    assert(!usb_management_take_dfu_request());  // Enqueued does not mean transmitted.
    status.message_tx_pending = 1;
    unsigned before           = receives;
    usb_management_poll();
    assert(!usb_management_take_dfu_request() && receives == before);
    status.message_tx_pending = 0;
    status.suspended          = true;
    usb_management_poll();
    assert(!usb_management_take_dfu_request());
    status.suspended       = false;
    status.transport_fault = true;
    usb_management_poll();
    assert(!usb_management_take_dfu_request());
    status.transport_fault = false;
    usb_management_poll();
    assert(usb_management_take_dfu_request());
    usb_management_poll();
    assert(!usb_management_take_dfu_request());  // One-shot foreground action.
    assert(saves == previous_saves);

    ++status.session;
    usb_management_poll();
    p = request(NK_CMD_ENTER_DFU, 4);
    assert(nk_packet_encode(rx.bytes, &p));
    rx_ready = true;
    usb_management_poll();
    status.message_tx_pending = 1;
    ++status.session;
    status.state = USB_HID_DISCONNECTED;
    usb_management_poll();
    status.state              = USB_HID_CONFIGURED;
    status.message_tx_pending = 0;
    usb_management_poll();
    assert(!s.dfu_requested && !usb_management_take_dfu_request());
}
static void macro_protocol(void)
{
    nk_settings_t s;
    init_settings(&s, 6, "macro");
    unsigned old_saves                = saves;
    nk_macro_t macros[NK_MACRO_SLOTS] = {0};
    macros[0].id                      = 42;
    memcpy(macros[0].name, "ABC", 3);
    macros[0].trigger  = NK_MACRO_M1;
    macros[0].mode     = NK_MACRO_ONCE;
    macros[0].count    = 3;
    macros[0].steps[0] = (nk_macro_step_t){NK_MACRO_PRESS, 4, 0};
    macros[0].steps[1] = (nk_macro_step_t){NK_MACRO_WAIT, 0, 500};
    macros[0].steps[2] = (nk_macro_step_t){NK_MACRO_RELEASE, 4, 0};
    uint8_t bytes[NK_MACROS_SIZE];
    nk_macros_encode(bytes, macros);
    uint16_t seq  = 200;
    nk_packet_t p = request(NK_CMD_MACROS_COMMIT, seq++);
    assert(exchange(&s, p).status == NK_STATUS_OUT_OF_RANGE && !s.current.macros[0].id);
    p = request(NK_CMD_MACROS_BEGIN, seq++);
    assert(exchange(&s, p).status == NK_STATUS_OK);
    for (unsigned offset = 0; offset < NK_MACROS_SIZE;)
    {
        unsigned n = NK_MACROS_SIZE - offset;
        if (n > NK_MACRO_UPLOAD_MAX) n = NK_MACRO_UPLOAD_MAX;
        p        = request(NK_CMD_MACROS_WRITE, seq++);
        p.length = (uint8_t)(3 + n);
        nk_write_u16(p.payload, offset);
        p.payload[2] = n;
        memcpy(p.payload + 3, bytes + offset, n);
        assert(exchange(&s, p).status == NK_STATUS_OK);
        assert(exchange(&s, p).status == NK_STATUS_OK);
        assert(!s.current.macros[0].id);
        offset += n;
    }
    p = request(NK_CMD_MACROS_COMMIT, seq++);
    assert(exchange(&s, p).status == NK_STATUS_OK);
    assert(s.current.macros[0].id == 42 && !s.saved.macros[0].id && s.macro_revision == 1 &&
           saves == old_saves);
    assert(exchange(&s, p).status == NK_STATUS_OK && s.macro_revision == 1);
    p            = request(NK_CMD_GET_MACROS, seq++);
    p.length     = 4;
    p.payload[0] = NK_COLORS_CURRENT;
    nk_write_u16(p.payload + 1, 0);
    p.payload[3]      = 50;
    nk_packet_t reply = exchange(&s, p);
    assert(reply.length == 54 && !memcmp(reply.payload + 4, bytes, 50));
    assert(exchange(&s, request(NK_CMD_SAVE_SETTINGS, seq++)).status == NK_STATUS_OK &&
           s.saved.macros[0].id == 42);
    macros[1]    = macros[0];
    macros[1].id = 43;
    assert(!nk_macros_valid(macros));
    macros[1].trigger = 2;
    assert(nk_macros_valid(macros));
    macros[1].steps[1].time_ms = 0;
    assert(!nk_macros_valid(macros));
    assert(exchange(&s, request(NK_CMD_MACROS_BEGIN, seq++)).status == NK_STATUS_OK);
    nk_settings_new_session(&s);
    assert(!s.macro_upload);
    p            = request(NK_CMD_MACROS_WRITE, seq++);
    p.length     = 4;
    p.payload[2] = 1;
    assert(exchange(&s, p).status == NK_STATUS_OUT_OF_RANGE && s.current.macros[0].id == 42);
}

static void effect_protocol(void)
{
    nk_settings_t s;
    init_settings(&s, 4, "test");
    nk_packet_t hello = exchange(&s, request(NK_CMD_HELLO, 1));
    assert((hello.payload[5] & NK_CAP_EFFECTS) && hello.payload[53] == NK_COLOR_FORMAT);
    nk_packet_t p = request(NK_CMD_SET_KEY_COLOR, 2);
    p.length      = 8;
    p.payload[0]  = NK_BACKGROUND;
    p.payload[1] =
        NK_COLOR_RAINBOW | (NK_EFFECT_SNIPER << NK_EFFECT_SHIFT) | (NK_DIRECTION_LEFT << NK_DIRECTION_SHIFT);
    p.payload[2] = 12;
    p.payload[5] = 2;
    p.payload[6] = 0;
    p.payload[7] = 91;
    assert(exchange(&s, p).status == NK_STATUS_OK);
    assert(s.current.keys[0].background.flags == p.payload[1] && s.current.keys[0].background.r == 12);
    nk_color_t before = s.current.keys[0].accent;
    ++p.sequence;
    p.payload[0] = NK_ACCENT;
    assert(exchange(&s, p).status == NK_STATUS_OUT_OF_RANGE &&
           nk_color_equal(before, s.current.keys[0].accent));
    ++p.sequence;
    p.payload[1] = NK_COLOR_RANDOM | (NK_DIRECTION_UP << NK_DIRECTION_SHIFT);
    assert(exchange(&s, p).status == NK_STATUS_OK && s.current.keys[0].accent.flags == p.payload[1]);
    ++p.sequence;
    p.payload[0] = NK_BACKGROUND;
    p.payload[1] = 3 << NK_EFFECT_SHIFT;
    assert(exchange(&s, p).status == NK_STATUS_OUT_OF_RANGE);
    ++p.sequence;
    p.payload[1] = NK_COLOR_RANDOM | NK_COLOR_RAINBOW;
    assert(exchange(&s, p).status == NK_STATUS_OUT_OF_RANGE);
    assert(exchange(&s, request(NK_CMD_SAVE_SETTINGS, 8)).status == NK_STATUS_OK);
    assert(!nk_settings_dirty(&s) && s.saved.keys[0].background.flags == s.current.keys[0].background.flags);
}
static void speed_protocol(void)
{
    nk_settings_t s;
    init_settings(&s, 4, "test");
    nk_packet_t hello = exchange(&s, request(NK_CMD_HELLO, 1));
    assert(hello.payload[5] & NK_CAP_SPEEDS);
    nk_packet_t p = exchange(&s, request(NK_CMD_GET_SPEEDS, 2));
    assert(p.length == 4 && p.payload[0] == 3 && p.payload[1] == 3 && p.payload[2] == 3 && p.payload[3] == 3);
    p = set_request(3, 6);
    nk_write_u16(p.payload, NK_SETTING_GENERATOR_SPEED);
    assert(exchange(&s, p).status == NK_STATUS_OK && s.current.speeds[0] == 6 && s.saved.speeds[0] == 3 &&
           nk_settings_dirty(&s));
    p = set_request(4, 0);
    nk_write_u16(p.payload, NK_SETTING_SNIPER_SPEED);
    assert(exchange(&s, p).status == NK_STATUS_OK && s.current.speeds[1] == 0);
    p = set_request(5, 7);
    nk_write_u16(p.payload, NK_SETTING_GENERATOR_SPEED);
    assert(exchange(&s, p).status == NK_STATUS_OUT_OF_RANGE && s.current.speeds[0] == 6);
    p = set_request(6, UINT32_MAX);
    nk_write_u16(p.payload, NK_SETTING_SNIPER_SPEED);
    assert(exchange(&s, p).status == NK_STATUS_OUT_OF_RANGE && s.current.speeds[1] == 0);
    p        = request(NK_CMD_GET_SPEEDS, 7);
    p.length = 1;
    assert(exchange(&s, p).status == NK_STATUS_BAD_REQUEST);
    assert(nk_settings_set_brightness(&s, 8) && nk_settings_save_brightness(&s));
    assert(s.saved.speeds[0] == 3 && s.saved.speeds[1] == 3); /* Fn brightness never saves previews. */
    assert(exchange(&s, request(NK_CMD_SAVE_SETTINGS, 8)).status == NK_STATUS_OK && !nk_settings_dirty(&s));
    p = exchange(&s, request(NK_CMD_GET_SPEEDS, 9));
    assert(p.payload[0] == 6 && p.payload[1] == 0 && p.payload[2] == 6 && p.payload[3] == 0);
}
static void static_interval_protocol(void)
{
    nk_settings_t s;
    init_settings(&s, 4, "test");
    nk_packet_t p = exchange(&s, request(NK_CMD_GET_STATIC_INTERVAL, 1));
    assert(p.length == 2 && p.payload[0] == 1 && p.payload[1] == 1);
    p = set_request(2, 60);
    nk_write_u16(p.payload, NK_SETTING_STATIC_INTERVAL);
    assert(exchange(&s, p).status == NK_STATUS_OK && s.current.static_rainbow_minutes == 60 &&
           s.saved.static_rainbow_minutes == 1);
    p = set_request(3, 61);
    nk_write_u16(p.payload, NK_SETTING_STATIC_INTERVAL);
    assert(exchange(&s, p).status == NK_STATUS_OUT_OF_RANGE && s.current.static_rainbow_minutes == 60);
    assert(nk_settings_set_brightness(&s, 8) && nk_settings_save_brightness(&s));
    assert(s.saved.static_rainbow_minutes == 1 && nk_settings_dirty(&s));
    p        = request(NK_CMD_GET_STATIC_INTERVAL, 4);
    p.length = 1;
    assert(exchange(&s, p).status == NK_STATUS_BAD_REQUEST);
    p = set_request(5, 0);
    nk_write_u16(p.payload, NK_SETTING_STATIC_INTERVAL);
    assert(exchange(&s, p).status == NK_STATUS_OK && s.current.static_rainbow_minutes == 0);
    assert(exchange(&s, request(NK_CMD_SAVE_SETTINGS, 6)).status == NK_STATUS_OK && !nk_settings_dirty(&s));
    p = exchange(&s, request(NK_CMD_GET_STATIC_INTERVAL, 7));
    assert(!p.payload[0] && !p.payload[1]);
}
static void wave_delay_protocol(void)
{
    nk_settings_t s;
    init_settings(&s, 4, "test");
    nk_packet_t p = exchange(&s, request(NK_CMD_GET_WAVE_DELAY, 1));
    assert(p.length == 2 && !p.payload[0] && !p.payload[1]);
    p = set_request(2, 10);
    nk_write_u16(p.payload, NK_SETTING_WAVE_DELAY);
    assert(exchange(&s, p).status == NK_STATUS_OK && s.current.wave_delay_seconds == 10 &&
           !s.saved.wave_delay_seconds);
    p = set_request(3, 11);
    nk_write_u16(p.payload, NK_SETTING_WAVE_DELAY);
    assert(exchange(&s, p).status == NK_STATUS_OUT_OF_RANGE && s.current.wave_delay_seconds == 10);
    assert(nk_settings_set_brightness(&s, 8) && nk_settings_save_brightness(&s) &&
           !s.saved.wave_delay_seconds);
    p        = request(NK_CMD_GET_WAVE_DELAY, 4);
    p.length = 1;
    assert(exchange(&s, p).status == NK_STATUS_BAD_REQUEST);
    assert(exchange(&s, request(NK_CMD_SAVE_SETTINGS, 5)).status == NK_STATUS_OK && !nk_settings_dirty(&s));
    p = exchange(&s, request(NK_CMD_GET_WAVE_DELAY, 6));
    assert(p.payload[0] == 10 && p.payload[1] == 10);
}
int main(void)
{
    codec();
    settings_protocol();
    transport();
    key_colors_and_mode();
    mode_transport_events();
    dfu_command_and_ack();
    macro_protocol();
    effect_protocol();
    speed_protocol();
    static_interval_protocol();
    wave_delay_protocol();
    puts("Protocol framing, validation, RAM preview, persistence, duplicate retry and USB recovery passed");
    return 0;
}
