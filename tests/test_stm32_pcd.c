#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "stm32l4xx_hal.h"
#include "usb_hid_stm32_pcd.h"

USB_TypeDef test_usb;
uint16_t test_pma[512];
uint32_t SystemCoreClock = 80000000;
uint16_t model_registers[8];
#define registers model_registers
static PCD_HandleTypeDef pcd;
uint32_t model_now;
#define now model_now
static bool vbus;
#define CTR (USB_EP_CTR_RX | USB_EP_CTR_TX)
#define FIXED (USB_EP_T_FIELD | USB_EP_KIND | USB_EPADDR_FIELD)
#define TOGGLE (USB_EPRX_STAT | USB_EPTX_STAT | USB_EP_DTOG_RX | USB_EP_DTOG_TX)
static void update_istr(void)
{
    test_usb.ISTR &= (uint16_t)~(USB_ISTR_CTR | USB_ISTR_EP_ID | 0x10U);
    for (unsigned i = 0; i < 8; ++i)
    {
        if (registers[i] & CTR)
        {
            test_usb.ISTR |= USB_ISTR_CTR | i;
            if (registers[i] & USB_EP_CTR_RX) test_usb.ISTR |= 0x10;
            break;
        }
    }
}
uint16_t model_ep_read(uint8_t ep)
{
    assert(ep < 8);
    return registers[ep];
}
void model_ep_write(uint8_t ep, uint16_t value)
{
    assert(ep < 8);
    uint16_t old = registers[ep];
    registers[ep] =
        (uint16_t)((value & FIXED) | ((old ^ value) & TOGGLE) | (old & value & CTR) | (old & USB_EP_SETUP));
    if (!(registers[ep] & USB_EP_CTR_RX)) registers[ep] &= (uint16_t)~USB_EP_SETUP;
    update_istr();
}
void model_clear_interrupt(uint16_t flags)
{
    test_usb.ISTR &= (uint16_t)~flags;
    update_istr();
}
static void irq(void) { usb_hid_stm32_pcd_irq_handler(&pcd); }
static void packet_to_pma(uint16_t address, const uint8_t *bytes, uint16_t length)
{
    assert(address + length <= sizeof test_pma);
    for (uint16_t i = 0; i < length; ++i)
    {
        unsigned shift  = (i & 1U) * 8U;
        unsigned index  = (address + i) / 2U;
        test_pma[index] = (uint16_t)((test_pma[index] & ~(0xffU << shift)) | ((uint16_t)bytes[i] << shift));
    }
}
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
    packet_to_pma(test_pma[2], bytes, 8);
    test_pma[3] = 0x8408;
    registers[0] &= (uint16_t)~(USB_EPRX_STAT | USB_EPTX_STAT);
    registers[0] |=
        USB_EP_RX_NAK | USB_EP_TX_NAK | USB_EP_DTOG_RX | USB_EP_DTOG_TX | USB_EP_CTR_RX | USB_EP_SETUP;
    update_istr();
    irq();
}
static uint16_t ack_tx(uint8_t ep, uint8_t *bytes, bool run_irq)
{
    assert((registers[ep] & USB_EPTX_STAT) == USB_EP_TX_VALID);
    uint16_t length  = test_pma[ep * 4U + 1U];
    uint16_t address = test_pma[ep * 4U];
    if (bytes)
        for (uint16_t i = 0; i < length; ++i)
            bytes[i] = (uint8_t)(test_pma[(address + i) / 2U] >> ((i & 1U) * 8U));
    registers[ep] &= (uint16_t)~USB_EPTX_STAT;
    registers[ep] |= USB_EP_TX_NAK | USB_EP_CTR_TX;
    registers[ep] ^= USB_EP_DTOG_TX;
    update_istr();
    if (run_irq) irq();
    return length;
}
static void out_endpoint(uint8_t ep, const uint8_t *bytes, uint16_t length, bool run_irq)
{
    assert((registers[ep] & USB_EPRX_STAT) == USB_EP_RX_VALID);
    assert(!(registers[ep] & USB_EP_KIND) || length == 0);
    packet_to_pma(test_pma[ep * 4U + 2], bytes, length);
    test_pma[ep * 4U + 3] = (uint16_t)(0x8400 | length);
    registers[ep] &= (uint16_t)~USB_EPRX_STAT;
    registers[ep] |= USB_EP_RX_NAK | USB_EP_CTR_RX;
    registers[ep] ^= USB_EP_DTOG_RX;
    update_istr();
    if (run_irq) irq();
}
static void out(const uint8_t *bytes, uint16_t length) { out_endpoint(0, bytes, length, true); }
static void write_request(uint8_t type, uint8_t request, uint16_t value, uint16_t index)
{
    setup(type, request, value, index, 0);
    assert(registers[0] & USB_EP_DTOG_TX); /* Status uses DATA1. */
    assert(ack_tx(0, NULL, true) == 0);
}
static unsigned read_request(uint8_t type, uint8_t request, uint16_t value, uint16_t index, uint16_t length,
                             uint8_t *bytes)
{
    setup(type, request, value, index, length);
    unsigned total = 0, count = 0;
    bool data1 = true;
    while ((registers[0] & USB_EPTX_STAT) == USB_EP_TX_VALID)
    {
        assert(++count < 10);
        assert(!!(registers[0] & USB_EP_DTOG_TX) == data1);
        total += ack_tx(0, bytes ? bytes + total : NULL, true);
        data1 = !data1;
    }
    assert(registers[0] & USB_EP_KIND);
    out(NULL, 0);
    assert(!(registers[0] & USB_EP_KIND));
    return total;
}
static bool read_vbus(void *user)
{
    (void)user;
    return vbus;
}
static void init(void)
{
    memset(&test_usb, 0, sizeof test_usb);
    memset(test_pma, 0, sizeof test_pma);
    memset(registers, 0, sizeof registers);
    now                     = 0;
    vbus                    = true;
    usb_hid_config_t config = usb_hid_default_config();
    config.read_vbus        = read_vbus;
    memset(&pcd, 0, sizeof pcd);
    pcd.Instance           = USB;
    pcd.Init.dev_endpoints = 8;
    pcd.Init.speed         = PCD_SPEED_FULL;
    pcd.State              = HAL_PCD_STATE_READY;
    assert(usb_hid_stm32_pcd_init(&pcd, &config));
    assert(test_usb.BCDR & USB_BCDR_DPPU);
    test_usb.ISTR |= USB_ISTR_RESET;
    irq();
    assert(test_usb.DADDR == USB_DADDR_EF);
    assert(test_pma[0] == 0x80 && test_pma[2] == 0x40 && test_pma[3] == 0x8400);
    for (unsigned i = 1; i < 8; ++i)
        assert(!(registers[i] & (USB_EPTX_STAT | USB_EPRX_STAT | CTR | USB_EP_DTOG_TX | USB_EP_DTOG_RX)));
}
static void configure(void)
{
    write_request(0, 5, 11, 0);
    assert(test_usb.DADDR == (USB_DADDR_EF | 11));
    write_request(0, 9, 1, 0);
    assert(usb_hid_ready());
    assert(test_pma[4] == 0xc0 && test_pma[8] == 0xc8 && test_pma[12] == 0xca);
    assert(!(registers[1] & USB_EP_DTOG_TX) && !(registers[2] & USB_EP_DTOG_TX));
    assert(ack_tx(1, NULL, true) == 8);
}
static void test_real_backend_enumeration(void)
{
    init();
    uint8_t bytes[256];
    assert(read_request(0x80, 6, 0x0100, 0, 255, bytes) == 18 && bytes[0] == 18);
    assert(read_request(0x80, 6, 0x0200, 0, 255, bytes) == 116 && bytes[4] == 4);
    /* 128 bytes require two data packets plus a terminating ZLP. */
    assert(read_request(0x80, 6, 0x0302, 0x0409, 255, bytes) == 128);
    configure();
    assert(read_request(0x81, 6, 0x2200, 0, 255, bytes) == 63);
    setup(0x80, 6, 0x0600, 0, 10); /* Unsupported speed qualifier. */
    assert((registers[0] & USB_EPTX_STAT) == USB_EP_TX_STALL);
    assert(read_request(0x80, 8, 0, 0, 1, bytes) == 1 && bytes[0] == 1);
    setup(0x21, 9, 0x0200, 0, 1);
    const uint8_t leds[1] = {3};
    out(leds, 1);
    ack_tx(0, NULL, true);
    assert(usb_hid_get_status().leds == 3);
    /* An odd-length reply must not read beyond its buffer (ASan also checks). */
    assert(read_request(0xa1, 1, 0x0200, 0, 1, bytes) == 1 && bytes[0] == 3);
    write_request(0, 9, 0, 0);
    write_request(0, 5, 0, 0);
    assert(test_usb.DADDR == USB_DADDR_EF);
}
static void test_reports_halt_and_reset(void)
{
    init();
    configure();
    uint8_t bytes[8];
    usb_hid_keyboard_report_t report = {.keys = {4}};
    assert(usb_hid_send_keyboard(&report) == USB_HID_OK);
    report.keys[0] = 0;
    assert(usb_hid_send_keyboard(&report) == USB_HID_OK);
    assert(ack_tx(1, bytes, true) == 8 && bytes[2] == 4);
    assert(ack_tx(1, bytes, true) == 8 && bytes[2] == 0);
    /* Consumer Control presses and releases travel on EP2. */
    assert(usb_hid_send_consumer(USB_HID_CONSUMER_MUTE) == USB_HID_OK);
    assert(usb_hid_send_consumer(USB_HID_CONSUMER_RELEASE) == USB_HID_OK);
    assert(ack_tx(2, bytes, true) == 2 && bytes[0] == 0xe2 && bytes[1] == 0);
    assert(ack_tx(2, bytes, true) == 2 && bytes[0] == 0 && bytes[1] == 0);
    assert(usb_hid_get_status().consumer_pending == 0);
    assert(usb_hid_send_consumer(USB_HID_CONSUMER_VOLUME_UP) == USB_HID_OK);
    write_request(0x02, 3, 0, 0x82);
    assert((registers[2] & USB_EPTX_STAT) == USB_EP_TX_STALL);
    write_request(0x02, 1, 0, 0x82);
    assert(!(registers[2] & USB_EP_DTOG_TX));
    assert(ack_tx(2, bytes, true) == 2 && bytes[0] == 0xe9 && bytes[1] == 0);
    assert(usb_hid_send_consumer(USB_HID_CONSUMER_RELEASE) == USB_HID_OK);
    assert(ack_tx(2, bytes, true) == 2 && bytes[0] == 0 && bytes[1] == 0);
    report.keys[0] = 5;
    assert(usb_hid_send_keyboard(&report) == USB_HID_OK);
    test_usb.ISTR |= USB_ISTR_RESET;
    irq();
    assert(!usb_hid_ready() && !usb_hid_get_status().keyboard_pending);
    assert((registers[1] & USB_EPTX_STAT) == 0 && !(registers[1] & USB_EP_DTOG_TX));
}
static void test_superseded_status_and_suspend(void)
{
    init();
    write_request(0, 5, 11, 0);
    setup(0, 9, 1, 0, 0);
    ack_tx(0, NULL, false); /* Status ACK is pending in CTR_TX. */
    uint8_t bytes[8];
    assert(read_request(0x80, 8, 0, 0, 1, bytes) == 1 && bytes[0] == 1);
    assert(usb_hid_ready()); /* The already ACKed status must commit. */
    ack_tx(1, NULL, true);
    test_usb.ISTR |= USB_ISTR_SUSP;
    irq();
    now = 100000;
    usb_hid_poll(now);
    assert(!usb_hid_ready());
    test_usb.ISTR |= USB_ISTR_WKUP;
    irq();
    assert(usb_hid_ready());
    test_usb.ISTR |= USB_ISTR_ERR;
    irq();
    assert(usb_hid_get_status().bus_error_count == 1 && usb_hid_ready());
    vbus = false;
    usb_hid_poll(++now);
    assert(!(test_usb.BCDR & USB_BCDR_DPPU));
    assert(usb_hid_get_status().state == USB_HID_DISCONNECTED);
    vbus = true;
    usb_hid_poll(++now);
    assert(test_usb.BCDR & USB_BCDR_DPPU);
}
static void test_early_status_out_and_idle(void)
{
    init();
    configure();
    setup(0x80, 6, 0x0302, 0x0409, 255);
    uint8_t bytes[64];
    assert(ack_tx(0, bytes, true) == 64);
    assert((registers[0] & USB_EPTX_STAT) == USB_EP_TX_VALID);
    out(NULL, 0); /* Host ends the multi-packet transfer early. */
    assert((registers[0] & USB_EPTX_STAT) == USB_EP_TX_NAK);
    now = 2000;
    usb_hid_poll(now);
    assert(usb_hid_get_status().error == USB_HID_ERROR_NONE);
    assert(read_request(0x80, 8, 0, 0, 1, bytes) == 1 && bytes[0] == 1);
}
static void test_stale_ack_during_clear_halt(void)
{
    init();
    configure();
    usb_hid_keyboard_report_t report = {.keys = {4}};
    assert(usb_hid_send_keyboard(&report) == USB_HID_OK);
    report.keys[0] = 0;
    assert(usb_hid_send_keyboard(&report) == USB_HID_OK);
    setup(0x02, 1, 0, 0x81, 0);
    uint8_t bytes[8];
    assert(ack_tx(1, bytes, false) == 8 && bytes[2] == 4);
    assert(ack_tx(0, NULL, false) == 0);
    irq(); /* Control completion runs before the old report completion. */
    /* The press may be retransmitted after resetting DATA0; its release must
       never be consumed by the stale completion. */
    assert(ack_tx(1, bytes, true) == 8 && bytes[2] == 4);
    assert(ack_tx(1, bytes, true) == 8 && bytes[2] == 0);
    assert(!usb_hid_get_status().keyboard_pending);
}
static void test_configuration_clears_halt_metadata(void)
{
    init();
    configure();
    write_request(0x02, 3, 0, 0x81);
    assert(pcd.IN_ep[1].is_stall);
    write_request(0, 9, 1, 0);
    assert(!pcd.IN_ep[1].is_stall && !(registers[1] & USB_EP_DTOG_TX));
    assert(ack_tx(1, NULL, true) == 8);
}
static void test_pma_error_and_hal_start_failure(void)
{
    init();
    configure();
    test_usb.ISTR |= USB_ISTR_PMAOVR;
    irq();
    assert(!usb_hid_ready() && usb_hid_get_status().error == USB_HID_ERROR_IO);
    assert(!(test_usb.BCDR & USB_BCDR_DPPU));
    now = 1000;
    usb_hid_poll(now);
    now = 1020;
    usb_hid_poll(now);
    assert(test_usb.BCDR & USB_BCDR_DPPU);
    test_usb.ISTR |= USB_ISTR_RESET;
    irq();
    uint8_t bytes[32];
    assert(read_request(0x80, 6, 0x0100, 0, 18, bytes) == 18);
    usb_hid_config_t config = usb_hid_default_config();
    model_fail_start        = true;
    assert(!usb_hid_stm32_pcd_init(&pcd, &config));
    assert(!usb_hid_ready() && !(test_usb.BCDR & USB_BCDR_DPPU));
    model_fail_start = false;
    assert(usb_hid_stm32_pcd_init(&pcd, &config));
}
static void test_nkro_backend_and_ignored_boot(void)
{
    init();
    write_request(0, 5, 11, 0);
    write_request(0, 9, 1, 0);
    /* Simulate an OS that polls NKRO but never ACKs the boot endpoint. */
    assert((registers[1] & USB_EPTX_STAT) == USB_EP_TX_VALID);
    uint8_t bytes[128];
    assert(read_request(0x81, 6, 0x2200, 2, 255, bytes) > 0);
    assert(pcd.IN_ep[3].maxpacket == 29 && test_pma[12] == 0xca);
    assert(ack_tx(3, bytes, true) == 29);
    for (unsigned i = 0; i < 29; ++i) assert(!bytes[i]);
    assert(usb_hid_get_status().keyboard_mode == USB_HID_KEYBOARD_NKRO);
    assert((registers[1] & USB_EPTX_STAT) == USB_EP_TX_NAK);
    assert(ack_tx(3, bytes, true) == 29); /* Initial state. */
    usb_hid_nkro_report_t keys = {0}, released = {0};
    for (uint8_t usage = 4; usage < 16; ++usage) assert(usb_hid_key_set(&keys, usage, true));
    assert(usb_hid_key_set(&keys, 0xdf, true));
    assert(usb_hid_key_set(&keys, 0xe7, true));
    assert(usb_hid_send_keys(&keys) == USB_HID_OK);
    assert(usb_hid_send_keys(&released) == USB_HID_OK);
    assert(ack_tx(3, bytes, true) == 29 && !memcmp(bytes, &keys, 29));
    assert(ack_tx(3, bytes, true) == 29 && !memcmp(bytes, &released, 29));
    assert((registers[1] & USB_EPTX_STAT) == USB_EP_TX_NAK);
    assert(usb_hid_send_keys(&keys) == USB_HID_OK);
    write_request(0x02, 3, 0, 0x83);
    assert((registers[3] & USB_EPTX_STAT) == USB_EP_TX_STALL);
    write_request(0x02, 1, 0, 0x83);
    assert(!(registers[3] & USB_EP_DTOG_TX));
    assert(ack_tx(3, bytes, true) == 29 && !memcmp(bytes, &keys, 29));
    /* The old NKRO report is released before resending held state as boot. */
    write_request(0x21, 11, 0, 0);
    assert(usb_hid_get_status().keyboard_switching);
    assert((registers[1] & USB_EPTX_STAT) == USB_EP_TX_NAK);
    assert(ack_tx(3, bytes, true) == 29 && !memcmp(bytes, &released, 29));
    assert(usb_hid_get_status().keyboard_mode == USB_HID_KEYBOARD_BOOT);
    assert(ack_tx(1, bytes, true) == 8 && bytes[0] == 0x80);
    for (unsigned i = 2; i < 8; ++i) assert(bytes[i] == 1);
    assert((registers[3] & USB_EPTX_STAT) == USB_EP_TX_NAK);
}
static void test_message_bidirectional_pma_and_backpressure(void)
{
    init();
    configure();
    assert(test_pma[16] == 0xe8 && test_pma[18] == 0x128);
    assert(pcd.IN_ep[4].maxpacket == 64 && pcd.OUT_ep[4].maxpacket == 64);
    assert((registers[4] & USB_EPRX_STAT) == USB_EP_RX_VALID);
    assert((registers[4] & USB_EPTX_STAT) == USB_EP_TX_NAK);
    usb_hid_message_t tx, rx;
    for (unsigned i = 0; i < 64; ++i) tx.bytes[i] = (uint8_t)(i * 13);
    assert(usb_hid_send_message(&tx) == USB_HID_OK);
    out_endpoint(4, tx.bytes, 64, false);
    uint8_t bytes[128];
    assert(ack_tx(4, bytes, false) == 64 && !memcmp(bytes, &tx, 64));
    irq(); /* Both RX and TX completion on one physical endpoint. */
    assert(usb_hid_get_status().message_rx_pending == 1 && !usb_hid_get_status().message_tx_pending);
    for (unsigned i = 1; i < USB_HID_MESSAGE_RX_DEPTH; ++i) out_endpoint(4, tx.bytes, 64, true);
    assert((registers[4] & USB_EPRX_STAT) == USB_EP_RX_NAK);
    assert(usb_hid_send_message(&tx) == USB_HID_OK);
    assert(ack_tx(4, bytes, true) == 64); /* Full RX does not block IN. */
    assert(usb_hid_receive_message(&rx) == USB_HID_OK && !memcmp(&rx, &tx, 64));
    assert((registers[4] & USB_EPRX_STAT) == USB_EP_RX_VALID);
    for (unsigned i = 1; i < USB_HID_MESSAGE_RX_DEPTH; ++i)
        assert(usb_hid_receive_message(&rx) == USB_HID_OK);
    setup(0x21, 9, 0x0200, 3, 64);
    out(tx.bytes, 64);
    assert(!usb_hid_get_status().message_rx_pending);
    assert(ack_tx(0, NULL, true) == 0);
    assert(usb_hid_receive_message(&rx) == USB_HID_OK && !memcmp(&rx, &tx, 64));
    assert(read_request(0xa1, 1, 0x0200, 3, 255, bytes) == 64 && !memcmp(bytes, &tx, 64));
    out_endpoint(4, tx.bytes, 63, true);
    assert(usb_hid_get_status().message_rx_errors == 1 &&
           usb_hid_receive_message(&rx) == USB_HID_QUEUE_EMPTY);
}
static void test_message_halt_directions_and_stale_ack(void)
{
    init();
    configure();
    usb_hid_message_t tx = {{0x12, 0x34}}, rx;
    assert(usb_hid_send_message(&tx) == USB_HID_OK);
    write_request(0x02, 3, 0, 0x04);
    assert((registers[4] & USB_EPRX_STAT) == USB_EP_RX_STALL);
    assert(ack_tx(4, NULL, true) == 64); /* OUT halt must not cancel IN metadata. */
    assert(!usb_hid_get_status().message_tx_pending);
    write_request(0x02, 1, 0, 0x04);
    assert(!(registers[4] & USB_EP_DTOG_RX));
    assert(usb_hid_send_message(&tx) == USB_HID_OK);
    write_request(0x02, 3, 0, 0x84);
    out_endpoint(4, tx.bytes, 64, true); /* IN halt must not cancel OUT metadata. */
    assert(usb_hid_receive_message(&rx) == USB_HID_OK && !memcmp(&rx, &tx, 64));
    write_request(0x02, 1, 0, 0x84);
    usb_hid_message_t second = {{0xff, 0xaa}};
    assert(usb_hid_send_message(&second) == USB_HID_OK);
    setup(0x02, 1, 0, 0x84, 0);
    assert(ack_tx(4, NULL, false) == 64);
    assert(ack_tx(0, NULL, false) == 0);
    irq();
    uint8_t bytes[64];
    assert(ack_tx(4, bytes, true) == 64 && !memcmp(bytes, &tx, 64));
    assert(ack_tx(4, bytes, true) == 64 && !memcmp(bytes, &second, 64));
    assert(!usb_hid_get_status().message_tx_pending);
    /* A cancelled receive completion must not consume the new buffer slot. */
    setup(0x02, 1, 0, 0x04, 0);
    out_endpoint(4, tx.bytes, 64, false);
    assert(ack_tx(0, NULL, false) == 0);
    irq();
    assert(!usb_hid_get_status().message_rx_pending);
    out_endpoint(4, second.bytes, 64, true);
    assert(usb_hid_receive_message(&rx) == USB_HID_OK && !memcmp(&rx, &second, 64));
    test_usb.ISTR |= USB_ISTR_RESET;
    irq();
    assert((registers[4] & (USB_EPRX_STAT | USB_EPTX_STAT)) == 0);
    assert(!usb_hid_get_status().message_rx_pending && !usb_hid_get_status().message_tx_pending);
}
static void test_events_follow_real_hal_completions(void)
{
    init();
    usb_hid_event_t event;
    assert(usb_hid_get_event(&event) && event == USB_HID_EVENT_VBUS_PRESENT);
    write_request(0, 5, 11, 0);
    setup(0, 9, 1, 0, 0);
    event = USB_HID_EVENT_VBUS_ABSENT;
    assert(!usb_hid_get_event(&event) && event == USB_HID_EVENT_VBUS_ABSENT);
    assert(ack_tx(0, NULL, true) == 0);
    assert(usb_hid_get_event(&event) && event == USB_HID_EVENT_ENUMERATED);
    assert(ack_tx(1, NULL, true) == 8);
    uint8_t bytes[128];
    assert(read_request(0x81, 6, 0x2200, 2, 255, bytes) > 0);
    assert(!usb_hid_get_event(&event));
    assert(ack_tx(3, NULL, true) == 29);
    assert(usb_hid_get_event(&event) && event == USB_HID_EVENT_SWITCH_TO_NKRO);
    assert(ack_tx(3, NULL, true) == 29);
    test_usb.ISTR |= USB_ISTR_SUSP;
    irq();
    assert(!usb_hid_get_event(&event));
    test_usb.ISTR |= USB_ISTR_WKUP;
    irq();
    assert(!usb_hid_get_event(&event));
    test_usb.ISTR |= USB_ISTR_RESET;
    irq();
    assert(usb_hid_get_event(&event) && event == USB_HID_EVENT_DISCONNECTED);
    assert(usb_hid_get_event(&event) && event == USB_HID_EVENT_SWITCH_TO_BOOT_KEYBOARD);
    event = USB_HID_EVENT_ENUMERATED;
    assert(!usb_hid_get_event(&event) && event == USB_HID_EVENT_ENUMERATED);
}
int main(void)
{
    test_nkro_backend_and_ignored_boot();
    test_message_bidirectional_pma_and_backpressure();
    test_message_halt_directions_and_stale_ack();
    test_events_follow_real_hal_completions();
    test_real_backend_enumeration();
    test_reports_halt_and_reset();
    test_superseded_status_and_suspend();
    test_early_status_out_and_idle();
    test_stale_ack_during_clear_halt();
    test_configuration_clears_halt_metadata();
    test_pma_error_and_hal_start_failure();
    puts("HAL PCD adapter and real IRQ tests passed");
    return 0;
}
