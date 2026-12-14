#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "usb_hid.h"
#include "usb_hid_descriptors.h"
#include "usb_hid_port.h"

typedef struct
{
    uint8_t bytes[64];
    uint16_t length;
    bool pending, halted;
    unsigned sent;
} packet_t;
static struct
{
    packet_t tx[5];
    bool message_rx_armed, message_rx_halted;
    bool connected, configured, stalled, rx_status, rx_enabled, vbus;
    uint8_t address;
    unsigned connects;
    uint32_t now;
} mock;
uint32_t usb_hid_port_lock(void) { return 0; }
void usb_hid_port_unlock(uint32_t key) { (void)key; }
void usb_hid_port_connect(void)
{
    mock.connected = true;
    mock.connects++;
}
void usb_hid_port_disconnect(void)
{
    mock.connected = false;
    memset(mock.tx, 0, sizeof mock.tx);
}
void usb_hid_port_bus_reset(void)
{
    mock.address = 0;
    memset(mock.tx, 0, sizeof mock.tx);
}
void usb_hid_port_configure(bool configured)
{
    mock.configured       = configured;
    mock.message_rx_armed = mock.message_rx_halted = false;
    memset(&mock.tx[1], 0, sizeof(packet_t) * 4);
}
void usb_hid_port_set_address(uint8_t address) { mock.address = address; }
void usb_hid_port_control_reset(void)
{
    mock.tx[0].pending = false;
    mock.stalled = mock.rx_enabled = false;
}
void usb_hid_port_control_listen(void)
{
    mock.rx_enabled = true;
    mock.rx_status  = false;
}
void usb_hid_port_control_receive(bool status)
{
    mock.rx_enabled = true;
    mock.rx_status  = status;
}
void usb_hid_port_control_stall(void) { mock.stalled = true; }
void usb_hid_port_transmit(uint8_t endpoint, const uint8_t *bytes, uint16_t length)
{
    unsigned i = endpoint & 0x7fU;
    assert(i <= 4 && length <= 64 && (!length || bytes));
    assert(!mock.tx[i].pending && !mock.tx[i].halted);
    assert(i == 0 || mock.configured);
    mock.tx[i].length = length;
    if (length) memcpy(mock.tx[i].bytes, bytes, length);
    mock.tx[i].pending = true;
    mock.tx[i].sent++;
}
void usb_hid_port_set_halt(uint8_t endpoint, bool halted)
{
    if (endpoint == USB_HID_MESSAGE_OUT_EP)
    {
        mock.message_rx_halted = halted;
        mock.message_rx_armed  = false;
        return;
    }
    unsigned i = endpoint & 0x7fU;
    assert(i >= 1 && i <= 4);
    mock.tx[i].pending = false;
    mock.tx[i].halted  = halted;
}
void usb_hid_port_cancel(uint8_t endpoint) { mock.tx[endpoint & 0x7fU].pending = false; }
void usb_hid_port_message_receive(void)
{
    assert(mock.configured && !mock.message_rx_armed && !mock.message_rx_halted);
    mock.message_rx_armed = true;
}
static bool read_vbus(void *user)
{
    (void)user;
    return mock.vbus;
}
static void init_with(usb_hid_config_t config, uint32_t now)
{
    memset(&mock, 0, sizeof mock);
    mock.vbus        = true;
    mock.now         = now;
    config.read_vbus = read_vbus;
    assert(usb_hid_init(&config, now));
    assert(mock.connected);
}
static void init(void) { init_with(usb_hid_default_config(), 0); }
static void tick(uint32_t now)
{
    mock.now = now;
    usb_hid_poll(now);
}
static void reset(void) { usb_hid_on_reset(mock.now); }
static void setup(uint8_t type, uint8_t request, uint16_t value, uint16_t index, uint16_t length)
{
    uint8_t bytes[8] = {type,
                        request,
                        (uint8_t)value,
                        (uint8_t)(value >> 8),
                        (uint8_t)index,
                        (uint8_t)(index >> 8),
                        (uint8_t)length,
                        (uint8_t)(length >> 8)};
    usb_hid_on_setup(bytes, mock.now);
}
static void ack(uint8_t ep)
{
    assert(mock.tx[ep].pending);
    mock.tx[ep].pending = false;
    usb_hid_on_in_complete(ep, mock.now);
}
static void write_request(uint8_t type, uint8_t request, uint16_t value, uint16_t index)
{
    setup(type, request, value, index, 0);
    assert(!mock.stalled && mock.tx[0].pending && mock.tx[0].length == 0);
    ack(0);
}
static unsigned read_request(uint8_t type, uint8_t request, uint16_t value, uint16_t index, uint16_t length,
                             uint8_t *result)
{
    setup(type, request, value, index, length);
    assert(!mock.stalled);
    unsigned size = 0, packets = 0;
    while (mock.tx[0].pending)
    {
        assert(++packets < 10);
        if (result) memcpy(result + size, mock.tx[0].bytes, mock.tx[0].length);
        size += mock.tx[0].length;
        ack(0);
    }
    assert(mock.rx_enabled && mock.rx_status);
    usb_hid_on_control_out(NULL, 0, mock.now);
    assert(!mock.stalled && mock.rx_enabled && !mock.rx_status);
    return size;
}
static void addressed(void)
{
    init();
    reset();
    write_request(0, 5, 7, 0);
    assert(mock.address == 7 && usb_hid_get_status().state == USB_HID_ADDRESSED);
}
static void configure(void)
{
    setup(0, 9, 1, 0, 0);
    assert(!mock.stalled && usb_hid_get_status().state == USB_HID_ADDRESSED);
    assert(!mock.configured);
    ack(0);
    assert(usb_hid_ready() && mock.configured);
    ack(1); /* Initial released keyboard report; consumer is not polled by all hosts. */
}
static void configured(void)
{
    addressed();
    configure();
}

static void test_enumeration_and_descriptors(void)
{
    init();
    reset();
    uint8_t buf[512];
    assert(read_request(0x80, 6, 0x0100, 0, 8, buf) == 8);
    assert(buf[0] == 18 && buf[1] == 1 && buf[7] == 64);
    setup(0, 5, 7, 0, 0);
    assert(mock.address == 0 && usb_hid_get_status().state == USB_HID_DEFAULT);
    ack(0);
    assert(mock.address == 7);
    assert(read_request(0x80, 6, 0x0200, 0, 9, buf) == 9);
    assert(buf[2] == 116 && buf[4] == 4);
    assert(read_request(0x80, 6, 0x0200, 0, 255, buf) == 116);
    unsigned interfaces = 0, endpoints = 0;
    for (unsigned i = 0; i < 116; i += buf[i])
    {
        assert(buf[i] && i + buf[i] <= 116);
        interfaces += buf[i + 1] == 4;
        endpoints += buf[i + 1] == 5;
    }
    assert(interfaces == 4 && endpoints == 5);
    assert(read_request(0x80, 6, 0x0300, 0, 255, buf) == 4);
    assert(buf[2] == 9 && buf[3] == 4);
    assert(read_request(0x81, 6, 0x2200, 0, 255, buf) == 63);
    assert(buf[0] == 5 && buf[62] == 0xc0);
    unsigned size = read_request(0x81, 6, 0x2200, 1, 255, buf);
    assert(size == 23 && buf[1] == 0x0c);
    assert(read_request(0x81, 6, 0x2100, 1, 9, buf) == 9 && buf[7] == size);
    assert(read_request(0x80, 8, 0, 0, 1, buf) == 1 && buf[0] == 0);
    configure();
    assert(read_request(0x80, 8, 0, 0, 1, buf) == 1 && buf[0] == 1);
    assert(read_request(0x80, 0, 0, 0, 2, buf) == 2 && !buf[0] && !buf[1]);
    write_request(0, 9, 0, 0);
    assert(!usb_hid_ready() && !mock.configured);
    write_request(0, 9, 0, 0); /* Valid when already Addressed. */
    write_request(0, 5, 0, 0);
    assert(mock.address == 0 && usb_hid_get_status().state == USB_HID_DEFAULT);
}
/* Parse HID short items independently of the descriptor construction. In
   particular, LED logical maxima must fit their one-bit output fields. */
static void check_report_shape(const uint8_t *bytes, unsigned length, unsigned expected_input,
                               unsigned expected_output)
{
    uint32_t bits = 0, count = 0, logical_max = 0;
    unsigned input = 0, output = 0;
    for (unsigned i = 0; i < length;)
    {
        uint8_t prefix = bytes[i++];
        assert(prefix != 0xfe);
        unsigned size = prefix & 3U;
        if (size == 3) size = 4;
        assert(i + size <= length);
        uint32_t value = 0;
        for (unsigned j = 0; j < size; ++j) value |= (uint32_t)bytes[i++] << (8U * j);
        unsigned type = (prefix >> 2) & 3U, tag = prefix >> 4;
        if (type == 1)
        {
            if (tag == 2) logical_max = value;
            if (tag == 7) bits = value;
            if (tag == 9) count = value;
            assert(tag != 8); /* No Report IDs on these interfaces. */
        }
        else if (type == 0 && (tag == 8 || tag == 9))
        {
            assert(bits > 0 && bits <= 16 && count > 0);
            if (!(value & 1U)) assert(logical_max < (1UL << bits));
            if (tag == 8)
                input += bits * count;
            else
                output += bits * count;
        }
    }
    assert(input == expected_input && output == expected_output);
}
static void test_report_shapes(void)
{
    addressed();
    uint8_t bytes[128];
    unsigned length = read_request(0x81, 6, 0x2200, 0, 255, bytes);
    check_report_shape(bytes, length, 64, 8);
    length = read_request(0x81, 6, 0x2200, 1, 255, bytes);
    check_report_shape(bytes, length, 16, 0);
    length = read_request(0x81, 6, 0x2200, 2, 255, bytes);
    check_report_shape(bytes, length, 29 * 8, 8);
    length = read_request(0x81, 6, 0x2200, 3, 255, bytes);
    check_report_shape(bytes, length, 64 * 8, 64 * 8);
}
static void test_string_fragmentation(void)
{
    addressed();
    uint8_t buf[512];
    unsigned before   = mock.tx[0].sent;
    unsigned expected = 2 + 2 * strlen(USB_HID_PRODUCT);
    assert(read_request(0x80, 6, 0x0302, 0x0409, 255, buf) == expected);
    assert(buf[0] == expected && buf[1] == 3);
    for (unsigned i = 0; i < strlen(USB_HID_PRODUCT); ++i)
        assert(buf[2 + 2 * i] == USB_HID_PRODUCT[i] && buf[3 + 2 * i] == 0);
    unsigned packets = (expected + 63) / 64 + (expected % 64 == 0 ? 1 : 0);
    assert(mock.tx[0].sent - before == packets);
    before = mock.tx[0].sent;
    assert(read_request(0x80, 6, 0x0302, 0x0409, (uint16_t)expected, buf) == expected);
    assert(mock.tx[0].sent - before == (expected + 63) / 64);
}
static void test_hid_requests(void)
{
    configured();
    uint8_t buf[32];
    assert(read_request(0xa1, 3, 0, 0, 1, buf) == 1 && buf[0] == 1);
    write_request(0x21, 11, 0, 0);
    assert(read_request(0xa1, 3, 0, 0, 1, buf) == 1 && buf[0] == 0);
    write_request(0x21, 10, 0x0500, 0);
    assert(read_request(0xa1, 2, 0, 0, 1, buf) == 1 && buf[0] == 5);
    write_request(0x21, 10, 0, 1);
    assert(read_request(0xa1, 2, 0, 1, 1, buf) == 1 && buf[0] == 0);
    setup(0x21, 9, 0x0200, 0, 1);
    assert(mock.rx_enabled && !mock.rx_status && !mock.tx[0].pending);
    uint8_t leds = 0xff;
    usb_hid_on_control_out(&leds, 1, mock.now);
    assert(usb_hid_get_status().leds == 0);
    ack(0);
    assert(usb_hid_get_status().leds == 0x1f);
    assert(read_request(0xa1, 1, 0x0200, 0, 1, buf) == 1 && buf[0] == 0x1f);
    usb_hid_keyboard_report_t key = {.modifiers = 2, .keys = {4}};
    assert(usb_hid_send_keyboard(&key) == USB_HID_OK);
    assert(read_request(0xa1, 1, 0x0100, 0, 8, buf) == 8 && buf[0] == 2 && buf[2] == 4);
    ack(1);
    assert(usb_hid_send_consumer(USB_HID_CONSUMER_PLAY_PAUSE) == USB_HID_OK);
    assert(mock.tx[2].length == 2 && mock.tx[2].bytes[0] == 0xcd && mock.tx[2].bytes[1] == 0);
    ack(2);
    assert(usb_hid_send_consumer(0x29f) == USB_HID_OK);
    assert(mock.tx[2].bytes[0] == 0x9f && mock.tx[2].bytes[1] == 2);
    ack(2);
    assert(usb_hid_send_consumer(0) == USB_HID_OK);
    ack(2);
    assert(read_request(0xa1, 1, 0x0100, 1, 2, buf) == 2 && !buf[0] && !buf[1]);
    assert(read_request(0x81, 10, 0, 0, 1, buf) == 1 && !buf[0]);
    write_request(0x01, 11, 0, 0);
    reset();
    assert(!usb_hid_ready() && !mock.configured && !usb_hid_get_status().leds);
    write_request(0, 5, 7, 0);
    configure();
    assert(read_request(0xa1, 3, 0, 0, 1, buf) == 1 && buf[0] == 1);
    assert(read_request(0xa1, 2, 0, 0, 1, buf) == 1 && buf[0] == 125);
}
static void test_fifo_and_idle_overlap(void)
{
    configured();
    usb_hid_keyboard_report_t key = {0};
    for (unsigned i = 0; i < USB_HID_QUEUE_DEPTH; ++i)
    {
        key.keys[0] = i % 2 ? 0 : 4;
        assert(usb_hid_send_keyboard(&key) == USB_HID_OK);
    }
    assert(usb_hid_send_keyboard(&key) == USB_HID_QUEUE_FULL);
    for (unsigned i = 0; i < USB_HID_QUEUE_DEPTH; ++i)
    {
        assert(mock.tx[1].bytes[2] == (i % 2 ? 0 : 4));
        ack(1);
    }
    assert(usb_hid_get_status().keyboard_pending == 0);
    tick(500);
    assert(mock.tx[1].pending && mock.tx[1].bytes[2] == 0);
    key.keys[0] = 5;
    assert(usb_hid_send_keyboard(&key) == USB_HID_OK);
    ack(1); /* Completing idle must not consume the newly queued press. */
    assert(mock.tx[1].pending && mock.tx[1].bytes[2] == 5);
    assert(usb_hid_get_status().keyboard_pending == 1);
    ack(1);
    tick(1000);
    assert(mock.tx[1].pending && mock.tx[1].bytes[2] == 5);
    key.keys[0] = 0;
    assert(usb_hid_send_keyboard(&key) == USB_HID_OK);
    ack(1);
    assert(mock.tx[1].pending && mock.tx[1].bytes[2] == 0);
    ack(1);
    write_request(0x21, 10, 0, 0);
    tick(10000);
    assert(!mock.tx[1].pending);
    assert(usb_hid_send_keyboard(NULL) == USB_HID_INVALID_ARGUMENT);
    key.reserved = 1;
    assert(usb_hid_send_keyboard(&key) == USB_HID_INVALID_ARGUMENT);
    key.reserved = 0;
    key.keys[0]  = 0xe0;
    assert(usb_hid_send_keyboard(&key) == USB_HID_INVALID_ARGUMENT);
    assert(usb_hid_send_consumer(0x400) == USB_HID_INVALID_ARGUMENT);
}
static void test_halt_and_abort(void)
{
    configured();
    usb_hid_keyboard_report_t key = {.keys = {4}};
    uint8_t buf[8];
    assert(usb_hid_send_keyboard(&key) == USB_HID_OK);
    write_request(0x02, 3, 0, 0x81);
    assert(mock.tx[1].halted && !mock.tx[1].pending);
    assert(read_request(0x82, 0, 0, 0x81, 2, buf) == 2 && buf[0] == 1);
    write_request(0x02, 1, 0, 0x81);
    assert(!mock.tx[1].halted && mock.tx[1].pending && mock.tx[1].bytes[2] == 4);
    ack(1);
    setup(0x21, 9, 0x0200, 0, 1);
    uint8_t led = 2;
    usb_hid_on_control_out(&led, 1, mock.now);
    /* A new SETUP cancels the previous deferred LED change. */
    assert(read_request(0x80, 8, 0, 0, 1, buf) == 1);
    assert(!usb_hid_get_status().leds);
    write_request(0, 9, 0, 0);
    setup(0, 5, 9, 0, 0);
    assert(read_request(0x80, 8, 0, 0, 1, buf) == 1);
    assert(mock.address == 7);
    setup(0x80, 6, 0x0100, 0, 255);
    usb_hid_on_control_out(NULL, 0, mock.now); /* Premature end of data stage. */
    assert(!mock.tx[0].pending && !mock.stalled);
}
static void test_invalid_requests_and_stall_recovery(void)
{
    configured();
    const uint16_t cases[][5] = {
        {0x81, 6, 0x2200, 4, 63}, {0x81, 6, 0x2201, 0, 63}, {0x01, 11, 1, 0, 0},
        {0x21, 11, 2, 0, 0},      {0x21, 11, 0, 1, 0},      {0x21, 9, 0x0201, 0, 1},
        {0xa1, 1, 0x0300, 0, 8},  {0xa1, 1, 0x0101, 0, 8},  {0x21, 10, 1, 0, 0},
        {0x80, 6, 0x0600, 0, 10}, {0x80, 6, 0x0201, 0, 9},  {0x80, 6, 0x0302, 0x0410, 9},
        {0x82, 0, 0, 0x85, 2},    {0x02, 3, 0, 0, 0},       {0, 3, 1, 0, 0},
        {0, 1, 1, 0, 0},          {0, 9, 2, 0, 0},          {0, 5, 128, 0, 0},
        {0x40, 6, 0x0100, 0, 18}, {0xa1, 3, 0, 0x0100, 1},  {0x80, 8, 0, 0, 2},
        {0x80, 0, 0, 0, 1},       {0x83, 0, 0, 0, 2}};
    uint8_t buf[32];
    for (unsigned i = 0; i < sizeof cases / sizeof cases[0]; ++i)
    {
        setup((uint8_t)cases[i][0], (uint8_t)cases[i][1], cases[i][2], cases[i][3], cases[i][4]);
        assert(mock.stalled && !mock.tx[0].pending);
        assert(read_request(0x80, 6, 0x0100, 0, 18, buf) == 18);
    }
    setup(0x21, 9, 0x0200, 0, 1);
    usb_hid_on_control_out(buf, 2, mock.now);
    assert(mock.stalled);
}
static void test_suspend_disconnect_and_shutdown(void)
{
    configured();
    usb_hid_keyboard_report_t key = {.keys = {4}};
    assert(usb_hid_send_keyboard(&key) == USB_HID_OK);
    tick(10);
    usb_hid_on_suspend(10);
    tick(100000);
    assert(!usb_hid_ready() && mock.tx[1].pending);
    assert(usb_hid_get_status().error == USB_HID_ERROR_NONE);
    assert(usb_hid_send_keyboard(&key) == USB_HID_NOT_READY);
    usb_hid_on_resume(100000);
    assert(usb_hid_ready());
    ack(1);
    mock.vbus = false;
    tick(100001);
    assert(!mock.connected && usb_hid_get_status().state == USB_HID_DISCONNECTED);
    assert(!usb_hid_get_status().keyboard_pending);
    mock.vbus = true;
    tick(100002);
    assert(mock.connected && usb_hid_get_status().state == USB_HID_ATTACHED);
    reset();
    write_request(0, 5, 7, 0);
    configure();
    usb_hid_shutdown();
    assert(!mock.connected && !usb_hid_ready());
    tick(200000);
    assert(!mock.connected);
    usb_hid_reconnect(200000);
    tick(200019);
    assert(!mock.connected);
    tick(200020);
    assert(mock.connected);
}
static void test_timeouts_retries_and_wrap(void)
{
    usb_hid_config_t config       = usb_hid_default_config();
    config.enumeration_timeout_ms = 50;
    config.control_timeout_ms     = 10;
    config.transmit_timeout_ms    = 20;
    config.retry_delay_ms         = 10;
    config.max_retries            = 2;
    init_with(config, 0);
    tick(50);
    assert(usb_hid_get_status().error == USB_HID_ERROR_NO_HOST && !usb_hid_get_status().retries);
    usb_hid_on_suspend(51);
    tick(60);
    assert(mock.connected); /* Charger != suspend. */
    reset();
    tick(110);
    assert(usb_hid_get_status().error == USB_HID_ERROR_ENUMERATION_TIMEOUT);
    tick(120);
    assert(!mock.connected && usb_hid_get_status().retries == 1);
    tick(140);
    assert(mock.connected);
    reset();
    tick(190);
    tick(200);
    assert(!mock.connected && usb_hid_get_status().retries == 2);
    tick(220);
    reset();
    tick(270);
    tick(1000);
    assert(mock.connected && usb_hid_get_status().retries == 2); /* Bounded retries. */
    init_with(config, 0);
    reset();
    setup(0, 5, 7, 0, 0);
    tick(10);
    assert(mock.stalled && mock.address == 0);
    assert(usb_hid_get_status().error == USB_HID_ERROR_CONTROL_TIMEOUT);
    write_request(0, 5, 7, 0);
    configure();
    usb_hid_keyboard_report_t key = {.keys = {4}};
    assert(usb_hid_send_keyboard(&key) == USB_HID_OK);
    tick(30);
    assert(usb_hid_get_status().error == USB_HID_ERROR_TRANSMIT_TIMEOUT);
    assert(usb_hid_get_status().keyboard_pending == 1 && mock.tx[1].halted);
    tick(40);
    tick(60);
    assert(mock.connected && !usb_hid_ready());
    init_with(config, UINT32_MAX - 25U);
    reset();
    tick(24);
    assert(usb_hid_get_status().error == USB_HID_ERROR_ENUMERATION_TIMEOUT);
    tick(34);
    assert(!mock.connected);
    tick(54);
    assert(mock.connected);
    config.enumeration_timeout_ms = UINT32_MAX;
    assert(!usb_hid_init(&config, 0));
}
static void test_stale_foreground_clock_sample(void)
{
    usb_hid_config_t config       = usb_hid_default_config();
    config.enumeration_timeout_ms = 50;
    config.control_timeout_ms     = 10;
    config.transmit_timeout_ms    = 20;
    config.max_retries            = 0;
    init_with(config, 0);
    usb_hid_on_reset(101); /* IRQ preempted foreground after it sampled 100. */
    tick(100);
    assert(usb_hid_get_status().error == USB_HID_ERROR_NONE);
    write_request(0, 5, 7, 0);
    configure();
    usb_hid_keyboard_report_t key = {.keys = {4}};
    assert(usb_hid_send_keyboard(&key) == USB_HID_OK);
    setup(0x21, 11, 0, 0, 0); /* Status packet still pending. */
    tick(100);
    assert(!mock.stalled && usb_hid_get_status().error == USB_HID_ERROR_NONE);
    tick(110);
    assert(!mock.stalled); /* Nine ms, not ten. */
    tick(111);
    assert(mock.stalled && !usb_hid_get_status().transport_fault);
    tick(120);
    assert(!usb_hid_get_status().transport_fault);
    tick(121);
    assert(usb_hid_get_status().transport_fault);
}
static void test_optional_watchdog_halt_recovery(void)
{
    usb_hid_config_t config    = usb_hid_default_config();
    config.transmit_timeout_ms = 20;
    config.max_retries         = 0;
    init_with(config, 0);
    reset();
    write_request(0, 5, 7, 0);
    configure();
    usb_hid_keyboard_report_t key = {.keys = {4}};
    assert(usb_hid_send_keyboard(&key) == USB_HID_OK);
    tick(20);
    assert(!usb_hid_ready() && usb_hid_get_status().transport_fault);
    assert(usb_hid_send_keyboard(&key) == USB_HID_NOT_READY);
    write_request(0x02, 1, 0, 0x81);
    assert(usb_hid_ready() && !usb_hid_get_status().transport_fault);
    assert(mock.tx[1].pending && mock.tx[1].bytes[2] == 4);
    ack(1);
    tick(100);
    assert(usb_hid_get_status().error == USB_HID_ERROR_NONE);
}
static void test_boot_host_ignoring_consumer_interface(void)
{
    configured();
    assert(!mock.tx[2].pending);
    for (uint32_t time = 500; time <= 10000; time += 500)
    {
        tick(time);
        if (mock.tx[1].pending) ack(1);
        assert(usb_hid_ready() && !mock.tx[2].pending);
    }
    assert(usb_hid_send_consumer(USB_HID_CONSUMER_PLAY_PAUSE) == USB_HID_OK);
    assert(usb_hid_send_consumer(0) == USB_HID_OK);
    /* A host has no obligation to poll an unused interface. Leave the two
       reports queued while the keyboard continues to work independently. */
    tick(20000);
    usb_hid_keyboard_report_t key = {.keys = {4}};
    assert(usb_hid_send_keyboard(&key) == USB_HID_OK);
    if (mock.tx[1].pending) ack(1); /* Idle report may precede the new key. */
    if (mock.tx[1].pending) ack(1);
    assert(usb_hid_ready() && usb_hid_get_status().consumer_pending == 2);
    assert(usb_hid_get_status().error == USB_HID_ERROR_NONE);
}
static void test_bus_errors(void)
{
    configured();
    usb_hid_on_bus_error(false, 1);
    assert(usb_hid_ready() && usb_hid_get_status().bus_error_count == 1);
    usb_hid_on_bus_error(true, 2);
    assert(!usb_hid_ready() && !mock.connected && usb_hid_get_status().error == USB_HID_ERROR_IO);
    tick(1002);
    tick(1022);
    assert(mock.connected);
}
static void read_nkro_descriptor(void)
{
    uint8_t bytes[128];
    unsigned size = read_request(0x81, 6, 0x2200, 2, 255, bytes);
    check_report_shape(bytes, size, 29 * 8, 8);
}
static void nkro_configured(void)
{
    configured();
    read_nkro_descriptor();
    assert(mock.tx[3].pending && mock.tx[3].length == 29);
    for (unsigned i = 0; i < 29; ++i) assert(!mock.tx[3].bytes[i]);
    assert(usb_hid_get_status().keyboard_mode == USB_HID_KEYBOARD_BOOT);
    ack(3); /* Prove the host actually polls the NKRO endpoint. */
    /* Boot has only sent neutral states, so it needs no further release ACK. */
    assert(usb_hid_get_status().keyboard_mode == USB_HID_KEYBOARD_NKRO);
    assert(!usb_hid_get_status().keyboard_switching && !mock.tx[1].pending);
    ack(3); /* Initial NKRO state. */
}
static void test_full_state_boot_rollover(void)
{
    configured();
    usb_hid_nkro_report_t keys = {0};
    assert(!usb_hid_key_set(NULL, 4, true));
    assert(!usb_hid_key_set(&keys, 0, true));
    assert(!usb_hid_key_set(&keys, 0xe8, true));
    assert(usb_hid_key_set(&keys, 0xe0, true));
    assert(usb_hid_key_set(&keys, 0xe7, true));
    for (unsigned i = 4; i < 11; ++i) assert(usb_hid_key_set(&keys, (uint8_t)i, true));
    assert(usb_hid_send_keys(&keys) == USB_HID_OK);
    assert(mock.tx[1].bytes[0] == 0x81);
    for (unsigned i = 2; i < 8; ++i) assert(mock.tx[1].bytes[i] == 1);
    ack(1);
    assert(usb_hid_key_set(&keys, 10, false));
    assert(usb_hid_send_keys(&keys) == USB_HID_OK);
    for (unsigned i = 0; i < 6; ++i) assert(mock.tx[1].bytes[i + 2] == i + 4);
    ack(1);
    memset(&keys, 0, sizeof keys);
    assert(usb_hid_key_set(&keys, 0xdf, true));
    assert(usb_hid_send_keys(&keys) == USB_HID_OK && mock.tx[1].bytes[2] == 0xdf);
    ack(1);
    keys.keys[0] = 1;
    assert(usb_hid_send_keys(&keys) == USB_HID_INVALID_ARGUMENT);
    assert(usb_hid_send_keys(NULL) == USB_HID_INVALID_ARGUMENT);
}
static void test_nkro_detection_and_ignored_interface(void)
{
    configured();
    uint8_t bytes[128];
    assert(read_request(0x81, 6, 0x2100, 2, 9, bytes) == 9);
    assert(!mock.tx[3].pending); /* HID descriptor is not enough. */
    assert(read_request(0x81, 6, 0x2200, 2, 8, bytes) == 8);
    assert(!mock.tx[3].pending); /* Truncated report descriptor is not enough. */
    setup(0x81, 6, 0x2200, 2, 255);
    usb_hid_on_control_out(NULL, 0, mock.now); /* Aborted data stage. */
    assert(!mock.tx[3].pending);
    setup(0x81, 6, 0x2200, 2, 255);
    ack(0);
    assert(!mock.tx[3].pending);                 /* Wait for the control status OUT too. */
    (void)read_request(0x80, 8, 0, 0, 1, bytes); /* Supersede without status. */
    assert(!mock.tx[3].pending);
    read_nkro_descriptor();
    assert(mock.tx[3].pending && !usb_hid_get_status().nkro_available);
    for (unsigned i = 500; i < 5000; i += 500)
    {
        tick(i);
        if (mock.tx[1].pending) ack(1);
        assert(usb_hid_ready() && !usb_hid_get_status().keyboard_switching);
    }
    usb_hid_keyboard_report_t a = {.keys = {4}};
    assert(usb_hid_send_keyboard(&a) == USB_HID_OK && mock.tx[1].bytes[2] == 4);
    ack(1);
    /* A real boot request overrides a descriptor read and even a later probe ACK. */
    write_request(0x21, 11, 0, 0);
    ack(3);
    assert(usb_hid_get_status().keyboard_mode == USB_HID_KEYBOARD_BOOT);
    assert(!usb_hid_get_status().keyboard_switching && !mock.tx[3].pending);
    write_request(0x21, 11, 1, 0);
    assert(usb_hid_get_status().keyboard_switching);
    ack(1);
    assert(usb_hid_get_status().keyboard_mode == USB_HID_KEYBOARD_NKRO);
    assert(mock.tx[3].bytes[1] == 0x10); /* Retain the held A across handover. */
    ack(3);
    reset();
    write_request(0, 5, 7, 0);
    configure();
    assert(usb_hid_get_status().keyboard_mode == USB_HID_KEYBOARD_BOOT);
    assert(!mock.tx[3].pending && !usb_hid_get_status().nkro_available);

    /* Descriptor may be read before SET_CONFIGURATION. */
    addressed();
    read_nkro_descriptor();
    assert(!mock.tx[3].pending);
    configure();
    assert(mock.tx[3].pending);

    /* An ignored probe must be excluded from an optional global TX watchdog. */
    usb_hid_config_t config    = usb_hid_default_config();
    config.transmit_timeout_ms = 20;
    init_with(config, 0);
    reset();
    write_request(0, 5, 7, 0);
    configure();
    write_request(0x21, 10, 0, 0); /* Disable boot idle in this timeout test. */
    read_nkro_descriptor();
    tick(1000);
    assert(usb_hid_ready() && !usb_hid_get_status().transport_fault);
    assert(mock.tx[3].pending && usb_hid_get_status().keyboard_mode == USB_HID_KEYBOARD_BOOT);
}
static void test_nkro_handover_drains_fifo(void)
{
    configured();
    usb_hid_keyboard_report_t a = {.keys = {4}}, released = {0};
    for (unsigned i = 0; i < USB_HID_QUEUE_DEPTH; ++i)
        assert(usb_hid_send_keyboard(i % 2 ? &a : &released) == USB_HID_OK);
    read_nkro_descriptor();
    ack(3);
    assert(usb_hid_get_status().keyboard_switching);
    assert(usb_hid_send_keyboard(&a) == USB_HID_NOT_READY);
    for (unsigned i = 0; i < USB_HID_QUEUE_DEPTH; ++i)
    {
        assert(mock.tx[1].bytes[2] == (i % 2 ? 4 : 0));
        assert(!mock.tx[3].pending);
        ack(1);
    }
    assert(mock.tx[1].pending && !mock.tx[1].bytes[2]); /* Release fence. */
    assert(!mock.tx[3].pending);
    ack(1);
    assert(usb_hid_get_status().keyboard_mode == USB_HID_KEYBOARD_NKRO);
    assert(!mock.tx[1].pending);
    ack(3);
    assert(usb_hid_send_keyboard(&a) == USB_HID_OK);
    assert(mock.tx[3].bytes[1] == 0x10 && !mock.tx[1].pending);
    ack(3);
    write_request(0x21, 10, 0x0100, 0); /* Inactive boot idle must also stay silent. */
    tick(5000);
    assert(!mock.tx[1].pending);
}
static void test_nkro_keys_leds_and_return_to_boot(void)
{
    nkro_configured();
    usb_hid_nkro_report_t keys = {0};
    for (uint8_t usage = 4; usage < 16; ++usage) assert(usb_hid_key_set(&keys, usage, true));
    assert(usb_hid_key_set(&keys, 0xdf, true));
    assert(usb_hid_key_set(&keys, 0xe1, true));
    assert(usb_hid_send_keys(&keys) == USB_HID_OK);
    assert(mock.tx[3].length == 29 && !memcmp(mock.tx[3].bytes, &keys, 29));
    assert(!mock.tx[1].pending);
    uint8_t bytes[128];
    assert(read_request(0xa1, 1, 0x0100, 2, 29, bytes) == 29 && !memcmp(bytes, &keys, 29));
    assert(read_request(0xa1, 1, 0x0100, 0, 8, bytes) == 8);
    for (unsigned i = 0; i < 8; ++i) assert(!bytes[i]); /* Inactive GET_REPORT too. */
    ack(3);
    setup(0x21, 9, 0x0200, 2, 1);
    uint8_t leds = 2;
    usb_hid_on_control_out(&leds, 1, mock.now);
    ack(0);
    assert(usb_hid_get_status().leds == 2);
    assert(read_request(0xa1, 1, 0x0200, 2, 1, bytes) == 1 && bytes[0] == 2);
    assert(usb_hid_send_consumer(USB_HID_CONSUMER_VOLUME_UP) == USB_HID_OK);
    assert(mock.tx[2].pending && !mock.tx[1].pending);
    ack(2);
    setup(0x21, 11, 0, 0, 0);
    assert(!usb_hid_get_status().keyboard_switching); /* Deferred until control ACK. */
    ack(0);
    assert(usb_hid_get_status().keyboard_switching);
    assert(mock.tx[3].pending && !mock.tx[1].pending);
    for (unsigned i = 0; i < 29; ++i) assert(!mock.tx[3].bytes[i]);
    assert(usb_hid_send_keys(&keys) == USB_HID_NOT_READY);
    ack(3);
    assert(usb_hid_get_status().keyboard_mode == USB_HID_KEYBOARD_BOOT);
    assert(!mock.tx[3].pending && mock.tx[1].pending);
    assert(mock.tx[1].bytes[0] == 2);
    for (unsigned i = 2; i < 8; ++i) assert(mock.tx[1].bytes[i] == 1);
    ack(1);
    tick(500);
    assert(!mock.tx[3].pending);
    if (mock.tx[1].pending) ack(1);
    write_request(0x21, 11, 1, 0);
    ack(1);
    ack(3);
    assert(usb_hid_get_status().keyboard_mode == USB_HID_KEYBOARD_NKRO);
    usb_hid_on_suspend(501);
    assert(usb_hid_send_keys(&keys) == USB_HID_NOT_READY);
    usb_hid_on_resume(1000);
    for (unsigned i = 0; i < USB_HID_QUEUE_DEPTH; ++i) assert(usb_hid_send_keys(&keys) == USB_HID_OK);
    assert(usb_hid_send_keys(&keys) == USB_HID_QUEUE_FULL);
    for (unsigned i = 0; i < USB_HID_QUEUE_DEPTH; ++i) ack(3);
    usb_hid_keyboard_report_t released = {0};
    assert(usb_hid_send_keyboard(&released) == USB_HID_OK);
    ack(3);
    write_request(0, 9, 0, 0);
    assert(!usb_hid_ready() && !mock.tx[3].pending);
}
static usb_hid_message_t message_pattern(uint8_t seed)
{
    usb_hid_message_t message;
    for (unsigned i = 0; i < sizeof message.bytes; ++i) message.bytes[i] = (uint8_t)(seed + i * 17U);
    return message;
}
static void message_out(const uint8_t *bytes, uint16_t length)
{
    assert(mock.message_rx_armed && !mock.message_rx_halted);
    mock.message_rx_armed = false;
    usb_hid_on_message_out(bytes, length, mock.now);
}
static void test_message_fifos_and_backpressure(void)
{
    configured();
    usb_hid_message_t received = message_pattern(0xa5), original = received;
    assert(usb_hid_receive_message(&received) == USB_HID_QUEUE_EMPTY);
    assert(!memcmp(&received, &original, sizeof received));
    assert(usb_hid_receive_message(NULL) == USB_HID_INVALID_ARGUMENT);
    assert(usb_hid_send_message(NULL) == USB_HID_INVALID_ARGUMENT);
    for (unsigned i = 0; i < USB_HID_MESSAGE_RX_DEPTH; ++i)
    {
        usb_hid_message_t message = message_pattern((uint8_t)i);
        message_out(message.bytes, sizeof message.bytes);
    }
    assert(usb_hid_get_status().message_rx_pending == USB_HID_MESSAGE_RX_DEPTH);
    assert(!mock.message_rx_armed); /* USB OUT remains NAK, not overwrite/drop. */
    usb_hid_keyboard_report_t a = {.keys = {4}};
    assert(usb_hid_send_keyboard(&a) == USB_HID_OK);
    ack(1);
    assert(usb_hid_send_consumer(USB_HID_CONSUMER_VOLUME_UP) == USB_HID_OK);
    ack(2);
    assert(usb_hid_receive_message(&received) == USB_HID_OK);
    original = message_pattern(0);
    assert(!memcmp(&received, &original, sizeof received) && mock.message_rx_armed);
    original = message_pattern(0xff);
    message_out(original.bytes, sizeof original.bytes); /* Wrap the RX ring. */
    for (unsigned i = 1; i < USB_HID_MESSAGE_RX_DEPTH; ++i)
    {
        original = message_pattern((uint8_t)i);
        assert(usb_hid_receive_message(&received) == USB_HID_OK);
        assert(!memcmp(&received, &original, sizeof received));
    }
    original = message_pattern(0xff);
    assert(usb_hid_receive_message(&received) == USB_HID_OK);
    assert(!memcmp(&received, &original, sizeof received));
    assert(usb_hid_receive_message(&received) == USB_HID_QUEUE_EMPTY);
    for (unsigned i = 0; i < USB_HID_QUEUE_DEPTH; ++i)
    {
        original = message_pattern((uint8_t)i);
        assert(usb_hid_send_message(&original) == USB_HID_OK);
        memset(&original, 0, sizeof original); /* TX must retain its own copy. */
    }
    assert(usb_hid_send_message(&original) == USB_HID_QUEUE_FULL);
    assert(usb_hid_get_status().message_tx_pending == USB_HID_QUEUE_DEPTH);
    for (unsigned i = 0; i < USB_HID_QUEUE_DEPTH; ++i)
    {
        original = message_pattern((uint8_t)i);
        assert(mock.tx[4].length == 64 && !memcmp(mock.tx[4].bytes, &original, 64));
        ack(4);
    }
    unsigned sent = mock.tx[4].sent;
    tick(5000);
    assert(!mock.tx[4].pending && mock.tx[4].sent == sent); /* No unsolicited/idle messages. */
}
static void test_message_control_reports_and_reservations(void)
{
    configured();
    usb_hid_message_t interrupt = message_pattern(1), control = message_pattern(2), received;
    setup(0x21, 9, 0x0200, 3, 64);
    assert(!mock.stalled && mock.rx_enabled && !mock.rx_status);
    usb_hid_on_control_out(control.bytes, 64, mock.now);
    assert(!usb_hid_get_status().message_rx_pending); /* Commit after status ACK. */
    for (unsigned i = 0; i < USB_HID_MESSAGE_RX_DEPTH - 1; ++i) message_out(interrupt.bytes, 64);
    assert(!mock.message_rx_armed); /* The pending control report reserves the last slot. */
    ack(0);
    assert(usb_hid_get_status().message_rx_pending == USB_HID_MESSAGE_RX_DEPTH);
    setup(0x21, 9, 0x0200, 3, 64);
    assert(mock.stalled && !mock.tx[0].pending); /* EP0 overload is explicit STALL. */
    for (unsigned i = 0; i < USB_HID_MESSAGE_RX_DEPTH - 1; ++i)
    {
        assert(usb_hid_receive_message(&received) == USB_HID_OK);
        assert(!memcmp(&received, &interrupt, 64));
    }
    assert(usb_hid_receive_message(&received) == USB_HID_OK && !memcmp(&received, &control, 64));
    uint8_t bytes[128];
    assert(read_request(0xa1, 1, 0x0200, 3, 255, bytes) == 64 && !memcmp(bytes, &control, 64));
    setup(0x21, 9, 0x0200, 3, 64);
    usb_hid_on_control_out(interrupt.bytes, 64, mock.now);
    (void)read_request(0x80, 8, 0, 0, 1, bytes); /* Cancel before status ACK. */
    assert(usb_hid_receive_message(&received) == USB_HID_QUEUE_EMPTY);
    assert(read_request(0xa1, 1, 0x0200, 3, 64, bytes) == 64 && !memcmp(bytes, &control, 64));
    assert(usb_hid_send_message(&interrupt) == USB_HID_OK);
    assert(read_request(0xa1, 1, 0x0100, 3, 255, bytes) == 64 && !memcmp(bytes, &interrupt, 64));
    assert(usb_hid_get_status().message_tx_pending == 1); /* GET_REPORT does not pop TX. */
    ack(4);
    write_request(0x21, 10, 0, 3);
    assert(read_request(0xa1, 2, 0, 3, 1, bytes) == 1 && !bytes[0]);
    const uint16_t invalid[][5] = {{0x21, 10, 0x0100, 3, 0},
                                   {0x21, 11, 0, 3, 0},
                                   {0x21, 9, 0x0200, 3, 1},
                                   {0x21, 9, 0x0200, 3, 63},
                                   {0xa1, 1, 0x0300, 3, 64}};
    for (unsigned i = 0; i < sizeof invalid / sizeof invalid[0]; ++i)
    {
        setup((uint8_t)invalid[i][0], (uint8_t)invalid[i][1], invalid[i][2], invalid[i][3], invalid[i][4]);
        assert(mock.stalled);
    }
    message_out(interrupt.bytes, 63);
    message_out(NULL, 0);
    assert(usb_hid_get_status().message_rx_errors == 2);
    assert(usb_hid_receive_message(&received) == USB_HID_QUEUE_EMPTY && mock.message_rx_armed);
}
static void test_message_halt_suspend_and_reset(void)
{
    configured();
    usb_hid_message_t message = message_pattern(0xaa), received;
    message_out(message.bytes, 64);
    write_request(0x02, 3, 0, USB_HID_MESSAGE_OUT_EP);
    assert(mock.message_rx_halted && !mock.message_rx_armed);
    uint8_t bytes[8];
    assert(read_request(0x82, 0, 0, USB_HID_MESSAGE_OUT_EP, 2, bytes) == 2 && bytes[0] == 1);
    assert(usb_hid_receive_message(&received) == USB_HID_OK && !memcmp(&received, &message, 64));
    assert(!mock.message_rx_armed);
    write_request(0x02, 1, 0, USB_HID_MESSAGE_OUT_EP);
    assert(!mock.message_rx_halted && mock.message_rx_armed);
    assert(usb_hid_send_message(&message) == USB_HID_OK);
    write_request(0x02, 3, 0, USB_HID_MESSAGE_IN_EP);
    assert(mock.tx[4].halted && !mock.tx[4].pending);
    write_request(0x02, 1, 0, USB_HID_MESSAGE_IN_EP);
    assert(mock.tx[4].pending && !memcmp(mock.tx[4].bytes, &message, 64));
    message_out(message.bytes, 64);
    usb_hid_on_suspend(10);
    assert(usb_hid_receive_message(&received) == USB_HID_NOT_READY);
    assert(usb_hid_send_message(&message) == USB_HID_NOT_READY);
    usb_hid_on_resume(1000);
    assert(usb_hid_receive_message(&received) == USB_HID_OK);
    ack(4);
    assert(usb_hid_send_message(&message) == USB_HID_OK);
    message_out(message.bytes, 64);
    reset();
    assert(!usb_hid_get_status().message_tx_pending && !usb_hid_get_status().message_rx_pending);
    assert(usb_hid_receive_message(&received) == USB_HID_NOT_READY);
    write_request(0, 5, 7, 0);
    configure();
    assert(usb_hid_receive_message(&received) == USB_HID_QUEUE_EMPTY);
    assert(mock.message_rx_armed && !mock.tx[4].pending);
    setup(0x21, 9, 0x0200, 3, 64);
    tick(2000); /* Control timeout must release reserved capacity. */
    assert(mock.stalled);
    for (unsigned i = 0; i < USB_HID_MESSAGE_RX_DEPTH; ++i) message_out(message.bytes, 64);
    assert(!mock.message_rx_armed && usb_hid_get_status().message_rx_pending == USB_HID_MESSAGE_RX_DEPTH);
    write_request(0, 9, 0, 0);
    assert(!mock.message_rx_armed && !usb_hid_get_status().message_rx_pending);
}
static void expect_event(usb_hid_event_t expected)
{
    usb_hid_event_t event = (usb_hid_event_t)0x7f;
    assert(usb_hid_get_event(&event) && event == expected);
}
static void expect_no_event(void)
{
    usb_hid_event_t event = (usb_hid_event_t)0x7f;
    assert(!usb_hid_get_event(&event) && event == (usb_hid_event_t)0x7f);
}
static void discard_events(void)
{
    usb_hid_event_t event;
    while (usb_hid_get_event(&event))
    {
    }
}
static void test_event_enumeration_and_session_loss(void)
{
    init();
    assert(usb_hid_get_status().events_pending == 1);
    assert(!usb_hid_get_event(NULL) && usb_hid_get_status().events_pending == 1);
    expect_event(USB_HID_EVENT_VBUS_PRESENT);
    expect_no_event();
    reset(); /* A reset before enumeration does not disconnect a host session. */
    write_request(0, 5, 7, 0);
    setup(0, 9, 1, 0, 0);
    expect_no_event(); /* Configuration has not been ACKed. */
    uint8_t bytes[8];
    (void)read_request(0x80, 8, 0, 0, 1, bytes); /* Cancel configuration. */
    expect_no_event();
    configure();
    expect_event(USB_HID_EVENT_ENUMERATED);
    expect_no_event();
    write_request(0, 9, 1, 0); /* Reconfiguring an existing session is not a new host. */
    ack(1);
    expect_no_event();
    usb_hid_on_suspend(10);
    tick(5000);
    usb_hid_on_resume(5000);
    expect_no_event(); /* Suspend/resume is not unplug/replug. */
    reset();
    expect_event(USB_HID_EVENT_DISCONNECTED);
    expect_no_event();
    write_request(0, 5, 7, 0);
    configure();
    expect_event(USB_HID_EVENT_ENUMERATED);
    write_request(0, 9, 0, 0);
    expect_event(USB_HID_EVENT_DISCONNECTED);
    write_request(0, 9, 0, 0);
    expect_no_event();
    configure();
    expect_event(USB_HID_EVENT_ENUMERATED);
    usb_hid_shutdown();
    assert(!usb_hid_ready());
    expect_event(USB_HID_EVENT_DISCONNECTED); /* Events remain readable after shutdown. */
    usb_hid_shutdown();
    expect_no_event();
}
static void test_event_vbus_and_unenumerated_power(void)
{
    memset(&mock, 0, sizeof mock);
    usb_hid_config_t config = usb_hid_default_config();
    config.read_vbus        = read_vbus;
    assert(usb_hid_init(&config, 0));
    expect_event(USB_HID_EVENT_VBUS_ABSENT);
    expect_no_event();
    tick(1);
    expect_no_event();
    mock.vbus = true;
    tick(2);
    expect_event(USB_HID_EVENT_VBUS_PRESENT);
    tick(6000); /* Powered cable/charger, no reset or enumeration. */
    expect_no_event();
    mock.vbus = false;
    tick(6001);
    expect_event(USB_HID_EVENT_VBUS_ABSENT);
    expect_no_event(); /* No configured host existed to disconnect. */
    config.read_vbus = NULL;
    assert(usb_hid_init(&config, 0));
    expect_no_event(); /* Assumed VBUS is not a physical observation. */
    reset();
    write_request(0, 5, 7, 0);
    configure();
    expect_event(USB_HID_EVENT_ENUMERATED);
    usb_hid_shutdown();
    expect_event(USB_HID_EVENT_DISCONNECTED);
    expect_no_event();
}
static void test_event_keyboard_handover_and_unplug(void)
{
    configured();
    discard_events();
    read_nkro_descriptor();
    expect_no_event(); /* A descriptor read is not a completed mode change. */
    ack(3);
    expect_event(USB_HID_EVENT_SWITCH_TO_NKRO);
    ack(3);
    expect_no_event();
    usb_hid_keyboard_report_t a = {.keys = {4}};
    assert(usb_hid_send_keyboard(&a) == USB_HID_OK);
    ack(3);
    setup(0x21, 11, 0, 0, 0);
    expect_no_event();
    ack(0);
    expect_no_event(); /* Still waiting for the old interface's release ACK. */
    ack(3);
    expect_event(USB_HID_EVENT_SWITCH_TO_BOOT_KEYBOARD);
    ack(1);
    write_request(0x21, 11, 0, 0);
    expect_no_event(); /* No duplicate event for the already active mode. */
    write_request(0x21, 11, 1, 0);
    expect_no_event();
    ack(1);
    expect_event(USB_HID_EVENT_SWITCH_TO_NKRO);
    ack(3);
    mock.vbus = false;
    tick(100);
    expect_event(USB_HID_EVENT_VBUS_ABSENT);
    expect_event(USB_HID_EVENT_DISCONNECTED);
    expect_event(USB_HID_EVENT_SWITCH_TO_BOOT_KEYBOARD);
    expect_no_event();
    tick(101);
    expect_no_event();
    mock.vbus = true;
    tick(102);
    expect_event(USB_HID_EVENT_VBUS_PRESENT);
    reset();
    write_request(0, 5, 7, 0);
    configure();
    expect_event(USB_HID_EVENT_ENUMERATED);
    expect_no_event();
    usb_hid_on_bus_error(true, 103);
    expect_event(USB_HID_EVENT_DISCONNECTED);
    expect_no_event(); /* Local detach does not imply physical VBUS loss. */
    usb_hid_poll(1103);
    usb_hid_poll(1123);
    expect_no_event();
    reset();
    write_request(0, 5, 7, 0);
    configure();
    expect_event(USB_HID_EVENT_ENUMERATED);
    expect_no_event();
}
static void test_event_fifo_capacity_and_overflow(void)
{
    init();
    expect_event(USB_HID_EVENT_VBUS_PRESENT);
    for (unsigned i = 0; i < USB_HID_EVENT_QUEUE_DEPTH + 5; ++i)
    {
        mock.vbus = !mock.vbus;
        tick(i + 1);
        if (i + 1 == USB_HID_EVENT_QUEUE_DEPTH)
        {
            assert(usb_hid_get_status().events_pending == USB_HID_EVENT_QUEUE_DEPTH);
            assert(!usb_hid_get_status().events_lost);
        }
    }
    assert(usb_hid_get_status().events_pending == USB_HID_EVENT_QUEUE_DEPTH);
    assert(usb_hid_get_status().events_lost == 5);
    assert(!usb_hid_get_event(NULL));
    for (unsigned i = 5; i < USB_HID_EVENT_QUEUE_DEPTH + 5; ++i)
        expect_event(i & 1U ? USB_HID_EVENT_VBUS_PRESENT : USB_HID_EVENT_VBUS_ABSENT);
    expect_no_event();
    assert(!usb_hid_get_status().events_pending && usb_hid_get_status().events_lost == 5);
    init();
    assert(!usb_hid_get_status().events_lost);
    expect_event(USB_HID_EVENT_VBUS_PRESENT);
    expect_no_event();
}
int main(void)
{
    expect_no_event(); /* Getter is safe before initialization. */
    test_enumeration_and_descriptors();
    test_report_shapes();
    test_string_fragmentation();
    test_hid_requests();
    test_fifo_and_idle_overlap();
    test_halt_and_abort();
    test_invalid_requests_and_stall_recovery();
    test_suspend_disconnect_and_shutdown();
    test_timeouts_retries_and_wrap();
    test_stale_foreground_clock_sample();
    test_optional_watchdog_halt_recovery();
    test_boot_host_ignoring_consumer_interface();
    test_bus_errors();
    test_full_state_boot_rollover();
    test_nkro_detection_and_ignored_interface();
    test_nkro_handover_drains_fifo();
    test_nkro_keys_leds_and_return_to_boot();
    test_message_fifos_and_backpressure();
    test_message_control_reports_and_reservations();
    test_message_halt_suspend_and_reset();
    test_event_enumeration_and_session_loss();
    test_event_vbus_and_unenumerated_power();
    test_event_keyboard_handover_and_unplug();
    test_event_fifo_capacity_and_overflow();
    puts("USB HID protocol tests passed");
    return 0;
}
