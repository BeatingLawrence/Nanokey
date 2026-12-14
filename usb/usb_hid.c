#include "usb_hid.h"

#include <limits.h>
#include <stddef.h>
#include <string.h>

#include "usb_hid_descriptors.h"
#include "usb_hid_port.h"

_Static_assert(sizeof(usb_hid_keyboard_report_t) == 8, "Boot report must be 8 bytes");
_Static_assert(sizeof(usb_hid_nkro_report_t) == USB_HID_NKRO_SIZE, "NKRO report size mismatch");
_Static_assert(USB_HID_QUEUE_DEPTH > 0 && USB_HID_QUEUE_DEPTH <= 255, "Invalid queue depth");
_Static_assert(USB_HID_MESSAGE_RX_DEPTH > 0 && USB_HID_MESSAGE_RX_DEPTH <= 255, "Invalid message RX depth");
_Static_assert(USB_HID_EVENT_QUEUE_DEPTH > 0 && USB_HID_EVENT_QUEUE_DEPTH <= 64,
               "Event queue depth must be 1..64");

typedef enum
{
    CTRL_IDLE,
    CTRL_IN,
    CTRL_OUT,
    CTRL_STATUS_IN,
    CTRL_STATUS_OUT,
    CTRL_STALLED
} control_phase_t;
typedef enum
{
    ACTION_NONE,
    ACTION_ADDRESS,
    ACTION_CONFIGURATION,
    ACTION_LEDS,
    ACTION_IDLE,
    ACTION_PROTOCOL,
    ACTION_HALT,
    ACTION_INTERFACE,
    ACTION_MESSAGE,
    ACTION_MESSAGE_OUT_HALT
} action_t;
typedef struct
{
    uint8_t bytes[USB_HID_QUEUE_DEPTH][USB_HID_MESSAGE_SIZE];
    uint8_t current[USB_HID_MESSAGE_SIZE], last[USB_HID_MESSAGE_SIZE];
    uint8_t head, count, size, idle;
    bool busy, halted, from_queue;
    uint32_t started, last_sent;
} pipe_t;
static struct
{
    usb_hid_config_t config;
    usb_hid_status_t status;
    bool initialized, enabled, bus_seen, enumeration_expired, transport_fault;
    bool retry_pending, reconnect_pending;
    bool host_connected;
    usb_hid_event_t events[USB_HID_EVENT_QUEUE_DEPTH];
    uint8_t event_head, event_count;
    uint32_t now, attached_at, suspended_at, deadline;
    pipe_t pipes[USB_HID_INTERFACE_COUNT];
    uint8_t protocol;
    bool nkro_descriptor_seen, nkro_probe, nkro_acked, releasing_keyboard;
    usb_hid_nkro_report_t keys;
    struct
    {
        usb_hid_message_t queue[USB_HID_MESSAGE_RX_DEPTH];
        uint8_t last[USB_HID_MESSAGE_SIZE];
        uint8_t head, count;
        bool armed, halted;
    } message_rx;
    struct
    {
        control_phase_t phase;
        action_t action;
        uint16_t value, requested, length, offset;
        uint8_t interface;
        bool zlp;
        bool nkro_descriptor;
        bool message_reserved;
        uint32_t started;
        const uint8_t *data;
        uint8_t buffer[USB_HID_STRING_BUFFER_SIZE];
    } control;
} dev;

/* All producers run with the USB IRQ excluded, as do the other core updates. */
static void push_event(usb_hid_event_t event)
{
    if (dev.event_count == USB_HID_EVENT_QUEUE_DEPTH)
    {
        dev.event_head = (uint8_t)((dev.event_head + 1U) % USB_HID_EVENT_QUEUE_DEPTH);
        dev.event_count--;
        dev.status.events_lost++;
    }
    uint8_t tail     = (uint8_t)((dev.event_head + dev.event_count) % USB_HID_EVENT_QUEUE_DEPTH);
    dev.events[tail] = event;
    dev.event_count++;
}
static void set_host_connected(bool connected)
{
    if (dev.host_connected == connected) return;
    dev.host_connected = connected;
    push_event(connected ? USB_HID_EVENT_ENUMERATED : USB_HID_EVENT_DISCONNECTED);
}
static void set_keyboard_mode(usb_hid_keyboard_mode_t mode)
{
    if (dev.status.keyboard_mode == mode) return;
    dev.status.keyboard_mode = mode;
    push_event(mode == USB_HID_KEYBOARD_NKRO ? USB_HID_EVENT_SWITCH_TO_NKRO
                                             : USB_HID_EVENT_SWITCH_TO_BOOT_KEYBOARD);
}

/* Foreground can sample the millisecond clock just before a USB interrupt
   advances it. Clamp that stale sample rather than treating a one-tick
   regression as a full uint32_t wrap and expiring every timeout. */
static uint32_t update_time(uint32_t now_ms)
{
    if ((int32_t)(now_ms - dev.now) >= 0) dev.now = now_ms;
    return dev.now;
}
static bool elapsed(uint32_t now, uint32_t since, uint32_t duration)
{
    return duration && (uint32_t)(now - since) >= duration;
}
static bool due(uint32_t now, uint32_t deadline) { return (int32_t)(now - deadline) >= 0; }
static void record_error(usb_hid_error_t error)
{
    dev.status.error = error;
    dev.status.error_count++;
}
static void schedule_retry(void)
{
    if (!dev.retry_pending && dev.status.retries < dev.config.max_retries)
    {
        dev.retry_pending = true;
        dev.deadline      = dev.now + dev.config.retry_delay_ms;
    }
}
static void reset_pipes(void)
{
    memset(dev.pipes, 0, sizeof dev.pipes);
    dev.pipes[0].size = 8;
    dev.pipes[0].idle = 125; /* Default keyboard idle = 500 ms. */
    dev.pipes[1].size = 2;
    dev.pipes[2].size = USB_HID_NKRO_SIZE;
    dev.pipes[3].size = USB_HID_MESSAGE_SIZE;
    memset(&dev.message_rx, 0, sizeof dev.message_rx);
    dev.control.message_reserved = false;
    for (uint8_t i = 0; i < USB_HID_INTERFACE_COUNT; ++i) dev.pipes[i].last_sent = dev.now;
    memset(&dev.keys, 0, sizeof dev.keys);
    dev.nkro_probe = dev.nkro_acked = dev.releasing_keyboard = false;
    set_keyboard_mode(USB_HID_KEYBOARD_BOOT);
    dev.status.keyboard_switching = false;
    dev.protocol                  = 1; /* Report protocol after reset/configuration. */
    dev.status.leds               = 0;
    dev.transport_fault           = false;
}
static void clear_protocol(void)
{
    set_host_connected(false);
    usb_hid_port_configure(false);
    reset_pipes();
    dev.control.phase    = CTRL_IDLE;
    dev.control.action   = ACTION_NONE;
    dev.status.address   = 0;
    dev.status.suspended = false;
    dev.status.session++;
    dev.nkro_descriptor_seen = false;
}
static void attach(void)
{
    clear_protocol();
    usb_hid_port_bus_reset();
    usb_hid_port_connect();
    dev.status.state = USB_HID_ATTACHED;
    dev.attached_at  = dev.now;
    dev.bus_seen = dev.enumeration_expired = false;
}
static void detach(void)
{
    usb_hid_port_disconnect();
    clear_protocol();
    dev.status.state = USB_HID_DISCONNECTED;
}
static bool ready(void)
{
    return dev.enabled && dev.status.state == USB_HID_CONFIGURED && !dev.status.suspended &&
           !dev.transport_fault;
}
static void arm_message_out(void)
{
    if (!ready() || dev.message_rx.armed || dev.message_rx.halted ||
        dev.message_rx.count + (unsigned)dev.control.message_reserved >= USB_HID_MESSAGE_RX_DEPTH)
        return;
    /* Reserve capacity before arming: an ACKed packet always has a slot,
       including while an EP0 Output report is awaiting its status ACK. */
    dev.message_rx.armed = true;
    usb_hid_port_message_receive();
}
static void message_received(const uint8_t *bytes)
{
    if (dev.message_rx.count >= USB_HID_MESSAGE_RX_DEPTH)
    {
        dev.status.message_rx_errors++;
        return;
    }
    uint8_t tail = (uint8_t)((dev.message_rx.head + dev.message_rx.count) % USB_HID_MESSAGE_RX_DEPTH);
    memcpy(dev.message_rx.queue[tail].bytes, bytes, USB_HID_MESSAGE_SIZE);
    memcpy(dev.message_rx.last, bytes, USB_HID_MESSAGE_SIZE);
    dev.message_rx.count++;
}
static void pump(uint8_t interface)
{
    pipe_t *p = &dev.pipes[interface];
    if (!ready() || p->busy || p->halted) return;
    uint8_t active = dev.status.keyboard_mode == USB_HID_KEYBOARD_NKRO ? 2 : 0;
    if ((interface == 0 || interface == 2) && interface != active && !(interface == 2 && dev.nkro_probe))
        return;
    const uint8_t *data;
    if (p->count)
        data = p->bytes[p->head];
    else if (interface != USB_HID_MESSAGE_INTERFACE && p->idle &&
             elapsed(dev.now, p->last_sent, (uint32_t)p->idle * 4U))
        data = p->last;
    else
        return;
    p->from_queue = p->count != 0;
    p->busy       = true;
    p->started    = dev.now;
    usb_hid_port_transmit((uint8_t)(USB_HID_KEYBOARD_EP + interface), data, p->size);
}

static void boot_report(const usb_hid_nkro_report_t *keys, usb_hid_keyboard_report_t *report)
{
    memset(report, 0, sizeof *report);
    report->modifiers = keys->modifiers;
    uint8_t count     = 0;
    for (unsigned usage = 4; usage < 0xe0; ++usage)
    {
        if (!(keys->keys[usage / 8] & (1U << (usage % 8)))) continue;
        if (count == 6)
        {
            memset(report->keys, 1, sizeof report->keys);
            return;
        }
        report->keys[count++] = (uint8_t)usage;
    }
}
/* Internal reports are inserted only into an empty pipe, with the IRQ excluded. */
static void keyboard_snapshot(uint8_t interface, bool released)
{
    pipe_t *p = &dev.pipes[interface];
    memset(p->current, 0, sizeof p->current);
    if (!released)
    {
        if (interface == 2)
            memcpy(p->current, &dev.keys, sizeof dev.keys);
        else
        {
            usb_hid_keyboard_report_t report;
            boot_report(&dev.keys, &report);
            memcpy(p->current, &report, sizeof report);
        }
    }
    p->head  = 0;
    p->count = 1;
    memcpy(p->bytes[0], p->current, p->size);
    pump(interface);
}
static void keyboard_service(void)
{
    if (!ready()) return;
    /* A descriptor request alone does not prove that the host polls this HID
       interface. Send no key data until it ACKs an all-released report. */
    if (dev.nkro_descriptor_seen && dev.protocol && !dev.nkro_probe && !dev.nkro_acked)
    {
        dev.nkro_probe = true;
        keyboard_snapshot(2, true);
    }
    uint8_t active = dev.status.keyboard_mode == USB_HID_KEYBOARD_NKRO ? 2 : 0;
    uint8_t target = dev.nkro_acked && dev.protocol ? 2 : 0;
    if (!dev.status.keyboard_switching && target == active) return;
    dev.status.keyboard_switching = true;
    pipe_t *old                   = &dev.pipes[active];
    if (old->halted) return;
    /* A host can service only NKRO and ignore boot completely. If the last
       ACKed state and all queued states are neutral, no release ACK is needed.
       Cancelling those packets is safe even if their ACK is already pending. */
    bool neutral = true;
    for (uint8_t i = 0; i < old->size; ++i) neutral &= old->last[i] == 0;
    for (uint8_t n = 0; n < old->count; ++n)
        for (uint8_t i = 0; i < old->size; ++i)
            neutral &= old->bytes[(old->head + n) % USB_HID_QUEUE_DEPTH][i] == 0;
    if (neutral)
    {
        if (old->busy) usb_hid_port_cancel((uint8_t)(USB_HID_KEYBOARD_EP + active));
        old->busy  = false;
        old->count = 0;
    }
    if (old->busy || old->count) return;
    if (!dev.releasing_keyboard && !neutral)
    {
        dev.releasing_keyboard = true;
        keyboard_snapshot(active, true);
        return;
    }
    /* Release ACK received on the old interface. It can now stay silent,
       including idle reports, and the new interface receives the latest state. */
    dev.releasing_keyboard = false;
    set_keyboard_mode(target == 2 ? USB_HID_KEYBOARD_NKRO : USB_HID_KEYBOARD_BOOT);
    dev.status.keyboard_switching = false;
    keyboard_snapshot(target, false);
}
static void stall(void)
{
    dev.control.phase            = CTRL_STALLED;
    dev.control.action           = ACTION_NONE;
    dev.control.message_reserved = false;
    usb_hid_port_control_stall();
    arm_message_out();
}
static void status_in(action_t action, uint16_t value, uint8_t interface)
{
    dev.control.phase     = CTRL_STATUS_IN;
    dev.control.action    = action;
    dev.control.value     = value;
    dev.control.interface = interface;
    usb_hid_port_control_listen();
    usb_hid_port_transmit(0x80, NULL, 0);
}
static void next_control_packet(void)
{
    uint16_t count = (uint16_t)(dev.control.length - dev.control.offset);
    if (count > USB_HID_EP0_SIZE) count = USB_HID_EP0_SIZE;
    const uint8_t *data = count ? dev.control.data + dev.control.offset : NULL;
    dev.control.offset += count;
    usb_hid_port_transmit(0x80, data, count);
}
static void reply(const uint8_t *data, uint16_t length)
{
    if (!dev.control.requested)
    {
        status_in(ACTION_NONE, 0, 0);
        return;
    }
    dev.control.length = length < dev.control.requested ? length : dev.control.requested;
    dev.control.offset = 0;
    dev.control.data   = data;
    dev.control.zlp    = dev.control.length && dev.control.length < dev.control.requested &&
                         dev.control.length % USB_HID_EP0_SIZE == 0;
    dev.control.phase  = CTRL_IN;
    /* Also accept an early status OUT if the host ends the data stage. */
    usb_hid_port_control_receive(true);
    next_control_packet();
}
static void reply_byte(uint8_t value)
{
    dev.control.buffer[0] = value;
    reply(dev.control.buffer, 1);
}
static void reply_status(uint8_t low)
{
    dev.control.buffer[0] = low;
    dev.control.buffer[1] = 0;
    reply(dev.control.buffer, 2);
}

static void device_request(uint8_t type, uint8_t request, uint16_t value, uint16_t index, uint16_t length)
{
    bool addressed = dev.status.state == USB_HID_ADDRESSED || dev.status.state == USB_HID_CONFIGURED;
    const uint8_t *data;
    uint16_t size;
    switch (request)
    {
        case 0: /* GET_STATUS: bus-powered, remote wakeup not supported. */
            if (type == 0x80 && !value && !index && length == 2 && addressed)
                reply_status(0);
            else
                stall();
            break;
        case 5: /* SET_ADDRESS, applied only after the status packet is ACKed. */
            if (type == 0 && !index && !length && value <= 127 &&
                (dev.status.state == USB_HID_DEFAULT || dev.status.state == USB_HID_ADDRESSED))
                status_in(ACTION_ADDRESS, value, 0);
            else
                stall();
            break;
        case 6: /* GET_DESCRIPTOR */
            if (type == 0x80 && usb_hid_device_descriptor(value, index, dev.control.buffer, &data, &size))
                reply(data, size);
            else
                stall();
            break;
        case 8: /* GET_CONFIGURATION */
            if (type == 0x80 && !value && !index && length == 1 && addressed)
                reply_byte(dev.status.state == USB_HID_CONFIGURED ? 1 : 0);
            else
                stall();
            break;
        case 9: /* SET_CONFIGURATION: zero is also valid in Addressed state. */
            if (type == 0 && !index && !length && value <= 1 && addressed)
                status_in(ACTION_CONFIGURATION, value, 0);
            else
                stall();
            break;
        default:
            stall(); /* Includes unsupported device features and vendor requests. */
            break;
    }
}

static void interface_request(uint8_t type, uint8_t request, uint16_t value, uint16_t index, uint16_t length)
{
    if (index >= USB_HID_INTERFACE_COUNT)
    {
        stall();
        return;
    }
    uint8_t interface = (uint8_t)index;
    const uint8_t *data;
    uint16_t size;
    if (type == 0x81 && request == 6)
    {
        if (usb_hid_interface_descriptor(interface, value, &data, &size))
        {
            dev.control.nkro_descriptor =
                interface == USB_HID_NKRO_INTERFACE && value == 0x2200 && length >= size;
            reply(data, size);
        }
        else
            stall();
        return;
    }
    if (dev.status.state != USB_HID_CONFIGURED)
    {
        stall();
        return;
    }
    if (type == 0x81 && request == 0 && !value && length == 2)
        reply_status(0);
    else if (type == 0x81 && request == 10 && !value && length == 1)
        reply_byte(0);
    else if (type == 0x01 && request == 11 && !value && !length)
        status_in(ACTION_INTERFACE, 0, interface);
    else if (type == 0xa1 && request == 1 && !(value & 0xffU) && length)
    {
        /* GET_REPORT snapshots do not consume either transport FIFO. */
        if ((value >> 8) == 1)
            reply(dev.pipes[interface].current, dev.pipes[interface].size);
        else if (interface == USB_HID_MESSAGE_INTERFACE && (value >> 8) == 2)
            reply(dev.message_rx.last, USB_HID_MESSAGE_SIZE);
        else if ((interface == 0 || interface == 2) && (value >> 8) == 2)
            reply_byte(dev.status.leds);
        else
            stall();
    }
    else if (type == 0x21 && request == 9 && (interface == 0 || interface == 2) && value == 0x0200 &&
             length == 1)
    {
        dev.control.phase     = CTRL_OUT;
        dev.control.interface = interface;
        usb_hid_port_control_receive(false);
    }
    else if (type == 0x21 && request == 9 && interface == USB_HID_MESSAGE_INTERFACE && value == 0x0200 &&
             length == USB_HID_MESSAGE_SIZE)
    {
        if (dev.message_rx.count + (unsigned)dev.message_rx.armed >= USB_HID_MESSAGE_RX_DEPTH)
            stall();
        else
        {
            dev.control.message_reserved = true;
            dev.control.interface        = interface;
            dev.control.phase            = CTRL_OUT;
            usb_hid_port_control_receive(false);
        }
    }
    else if (type == 0xa1 && request == 2 && !value && length == 1)
        reply_byte(dev.pipes[interface].idle);
    else if (type == 0x21 && request == 10 && !(value & 0xffU) && !length &&
             (interface != USB_HID_MESSAGE_INTERFACE || !value))
        status_in(ACTION_IDLE, (uint16_t)(value >> 8), interface);
    else if (type == 0xa1 && request == 3 && !interface && !value && length == 1)
        reply_byte(dev.protocol);
    else if (type == 0x21 && request == 11 && !interface && value <= 1 && !length)
        status_in(ACTION_PROTOCOL, value, 0);
    else
        stall();
}

static void endpoint_request(uint8_t type, uint8_t request, uint16_t value, uint16_t index, uint16_t length)
{
    bool ep0         = index == 0 || index == 0x80;
    bool configured  = dev.status.state == USB_HID_CONFIGURED;
    bool message_out = index == USB_HID_MESSAGE_OUT_EP;
    bool valid =
        (ep0 && (configured || dev.status.state == USB_HID_ADDRESSED)) ||
        (configured && ((index >= USB_HID_KEYBOARD_EP && index <= USB_HID_MESSAGE_IN_EP) || message_out));
    if (!valid)
    {
        stall();
        return;
    }
    uint8_t interface =
        ep0 ? 0 : (message_out ? USB_HID_MESSAGE_INTERFACE : (uint8_t)(index - USB_HID_KEYBOARD_EP));
    if (type == 0x82 && request == 0 && !value && length == 2)
        reply_status(message_out ? dev.message_rx.halted : (!ep0 && dev.pipes[interface].halted ? 1 : 0));
    else if (type == 0x02 && (request == 1 || request == 3) && !value && !length && !ep0)
        status_in(message_out ? ACTION_MESSAGE_OUT_HALT : ACTION_HALT, request == 3 ? 1 : 0, interface);
    else
        stall();
}

static void recover_halt(void)
{
    bool halted = false;
    for (uint8_t i = 0; i < USB_HID_INTERFACE_COUNT; ++i) halted |= dev.pipes[i].halted;
    if (dev.transport_fault && !halted)
    {
        dev.transport_fault = false;
        dev.retry_pending   = false;
        if (dev.status.error == USB_HID_ERROR_TRANSMIT_TIMEOUT) dev.status.error = USB_HID_ERROR_NONE;
    }
}
static void apply_action(void)
{
    uint8_t interface = dev.control.interface;
    uint8_t value     = (uint8_t)dev.control.value;
    pipe_t *p         = &dev.pipes[interface];
    switch (dev.control.action)
    {
        case ACTION_ADDRESS:
            usb_hid_port_set_address(value);
            dev.status.address = value;
            dev.status.state   = value ? USB_HID_ADDRESSED : USB_HID_DEFAULT;
            break;
        case ACTION_CONFIGURATION:
            if (!value) set_host_connected(false);
            usb_hid_port_configure(false);
            reset_pipes();
            usb_hid_port_configure(value != 0);
            dev.status.state = value ? USB_HID_CONFIGURED : USB_HID_ADDRESSED;
            dev.status.session++;
            if (value)
            {
                set_host_connected(true);
                dev.status.error   = USB_HID_ERROR_NONE;
                dev.retry_pending  = false;
                /* BIOS/UEFI may poll only the boot keyboard. Do not schedule an
                   unsolicited transfer on the optional consumer interface. */
                dev.pipes[0].count = 1;
                pump(0);
                keyboard_service();
                arm_message_out();
            }
            else
            {
                dev.attached_at         = dev.now;
                dev.enumeration_expired = false;
            }
            break;
        case ACTION_LEDS:
            dev.status.leds = value & 0x1fU;
            break;
        case ACTION_MESSAGE:
            message_received(dev.control.buffer);
            dev.control.message_reserved = false;
            arm_message_out();
            break;
        case ACTION_MESSAGE_OUT_HALT:
            dev.message_rx.halted = value != 0;
            dev.message_rx.armed  = false;
            usb_hid_port_set_halt(USB_HID_MESSAGE_OUT_EP, value != 0);
            arm_message_out();
            break;
        case ACTION_IDLE:
            p->idle      = value;
            p->last_sent = dev.now;
            break;
        case ACTION_PROTOCOL:
            dev.protocol = value;
            keyboard_service();
            break;
        case ACTION_HALT:
            p->halted = value != 0;
            p->busy   = false; /* A queued report remains at the FIFO head. */
            usb_hid_port_set_halt((uint8_t)(USB_HID_KEYBOARD_EP + interface), p->halted);
            recover_halt();
            pump(0);
            pump(1);
            pump(2);
            pump(3);
            keyboard_service();
            break;
        case ACTION_INTERFACE:
            p->halted = p->busy = false;
            usb_hid_port_set_halt((uint8_t)(USB_HID_KEYBOARD_EP + interface), false);
            recover_halt();
            pump(0);
            pump(1);
            pump(2);
            pump(3);
            if (interface == USB_HID_MESSAGE_INTERFACE)
            {
                dev.message_rx.halted = dev.message_rx.armed = false;
                usb_hid_port_set_halt(USB_HID_MESSAGE_OUT_EP, false);
                arm_message_out();
            }
            keyboard_service();
            break;
        case ACTION_NONE:
            break;
    }
    dev.control.action = ACTION_NONE;
}

usb_hid_config_t usb_hid_default_config(void)
{
    usb_hid_config_t config = {5000, 1000, 0, 1000, 2, NULL, NULL};
    return config;
}
bool usb_hid_init(const usb_hid_config_t *config, uint32_t now_ms)
{
    usb_hid_config_t selected = config ? *config : usb_hid_default_config();
    if (selected.enumeration_timeout_ms > INT32_MAX || selected.control_timeout_ms > INT32_MAX ||
        selected.transmit_timeout_ms > INT32_MAX || selected.retry_delay_ms > INT32_MAX)
        return false;
    bool present = !selected.read_vbus || selected.read_vbus(selected.user);
    uint32_t key = usb_hid_port_lock();
    if (dev.initialized) usb_hid_port_disconnect();
    memset(&dev, 0, sizeof dev);
    dev.config      = selected;
    dev.now         = now_ms;
    dev.initialized = dev.enabled = true;
    dev.status.vbus_sensing       = selected.read_vbus != NULL;
    dev.status.vbus_present       = present;
    reset_pipes();
    if (selected.read_vbus) push_event(present ? USB_HID_EVENT_VBUS_PRESENT : USB_HID_EVENT_VBUS_ABSENT);
    if (present) attach();
    usb_hid_port_unlock(key);
    return true;
}
void usb_hid_poll(uint32_t now_ms)
{
    if (!dev.initialized) return;
    bool present = !dev.config.read_vbus || dev.config.read_vbus(dev.config.user);
    uint32_t key = usb_hid_port_lock();
    now_ms       = update_time(now_ms);
    if (present != dev.status.vbus_present)
    {
        dev.status.vbus_present = present;
        push_event(present ? USB_HID_EVENT_VBUS_PRESENT : USB_HID_EVENT_VBUS_ABSENT);
        dev.retry_pending = dev.reconnect_pending = false;
        dev.status.retries                        = 0;
        if (!present)
        {
            detach();
            dev.status.error = USB_HID_ERROR_NONE;
        }
        else if (dev.enabled)
            attach();
    }
    if (!dev.enabled || !present)
    {
        usb_hid_port_unlock(key);
        return;
    }
    if (dev.retry_pending && !dev.status.suspended && due(now_ms, dev.deadline))
    {
        dev.retry_pending = false;
        dev.status.retries++;
        detach();
        dev.reconnect_pending = true;
        dev.deadline          = now_ms + 20U;
    }
    else if (dev.reconnect_pending && due(now_ms, dev.deadline))
    {
        dev.reconnect_pending = false;
        attach();
    }
    if (dev.status.state != USB_HID_DISCONNECTED && !dev.status.suspended)
    {
        if (dev.status.state != USB_HID_CONFIGURED && !dev.enumeration_expired &&
            elapsed(now_ms, dev.attached_at, dev.config.enumeration_timeout_ms))
        {
            dev.enumeration_expired = true;
            record_error(dev.bus_seen ? USB_HID_ERROR_ENUMERATION_TIMEOUT : USB_HID_ERROR_NO_HOST);
            if (dev.bus_seen) schedule_retry();
        }
        if (dev.control.phase != CTRL_IDLE && dev.control.phase != CTRL_STALLED &&
            elapsed(now_ms, dev.control.started, dev.config.control_timeout_ms))
        {
            stall();
            record_error(USB_HID_ERROR_CONTROL_TIMEOUT);
        }
        for (uint8_t i = 0; i < USB_HID_INTERFACE_COUNT; ++i)
        {
            pipe_t *p = &dev.pipes[i];
            /* An unacknowledged optional NKRO probe must never break boot. */
            if (p->busy && !(i == 2 && dev.nkro_probe) &&
                elapsed(now_ms, p->started, dev.config.transmit_timeout_ms))
            {
                /* Freeze the endpoint; never silently discard a release. */
                p->halted           = true;
                p->busy             = false;
                dev.transport_fault = true;
                usb_hid_port_set_halt((uint8_t)(USB_HID_KEYBOARD_EP + i), true);
                record_error(USB_HID_ERROR_TRANSMIT_TIMEOUT);
                schedule_retry();
            }
            pump(i);
        }
        keyboard_service();
        arm_message_out();
    }
    usb_hid_port_unlock(key);
}
void usb_hid_shutdown(void)
{
    uint32_t key = usb_hid_port_lock();
    if (dev.initialized)
    {
        dev.enabled       = false;
        dev.retry_pending = dev.reconnect_pending = false;
        detach();
    }
    usb_hid_port_unlock(key);
}
void usb_hid_reconnect(uint32_t now_ms)
{
    uint32_t key = usb_hid_port_lock();
    if (dev.initialized)
    {
        now_ms             = update_time(now_ms);
        dev.enabled        = true;
        dev.retry_pending  = false;
        dev.status.retries = 0;
        detach();
        dev.reconnect_pending = true;
        dev.deadline          = now_ms + 20U;
    }
    usb_hid_port_unlock(key);
}
usb_hid_status_t usb_hid_get_status(void)
{
    uint32_t key            = usb_hid_port_lock();
    usb_hid_status_t status = dev.status;
    status.transport_fault  = dev.transport_fault;
    status.keyboard_pending =
        dev.status.keyboard_mode == USB_HID_KEYBOARD_NKRO ? dev.pipes[2].count : dev.pipes[0].count;
    status.consumer_pending   = dev.pipes[1].count;
    status.nkro_pending       = dev.pipes[2].count;
    status.message_tx_pending = dev.pipes[3].count;
    status.message_rx_pending = dev.message_rx.count;
    status.nkro_available     = dev.nkro_acked;
    status.events_pending     = dev.event_count;
    usb_hid_port_unlock(key);
    return status;
}
bool usb_hid_get_event(usb_hid_event_t *event)
{
    if (!event) return false;
    uint32_t key = usb_hid_port_lock();
    bool present = dev.initialized && dev.event_count != 0;
    if (present)
    {
        *event         = dev.events[dev.event_head];
        dev.event_head = (uint8_t)((dev.event_head + 1U) % USB_HID_EVENT_QUEUE_DEPTH);
        dev.event_count--;
    }
    usb_hid_port_unlock(key);
    return present;
}
bool usb_hid_ready(void)
{
    uint32_t key = usb_hid_port_lock();
    bool result  = ready();
    usb_hid_port_unlock(key);
    return result;
}
static usb_hid_result_t enqueue(uint8_t interface, const uint8_t *bytes)
{
    uint32_t key = usb_hid_port_lock();
    pipe_t *p    = &dev.pipes[interface];
    usb_hid_result_t result;
    if (!ready())
        result = USB_HID_NOT_READY;
    else if (p->count == USB_HID_QUEUE_DEPTH)
        result = USB_HID_QUEUE_FULL;
    else
    {
        uint8_t tail = (uint8_t)((p->head + p->count) % USB_HID_QUEUE_DEPTH);
        memcpy(p->bytes[tail], bytes, p->size);
        memcpy(p->current, bytes, p->size);
        p->count++;
        result = USB_HID_OK;
        pump(interface);
    }
    usb_hid_port_unlock(key);
    return result;
}
usb_hid_result_t usb_hid_send_keyboard(const usb_hid_keyboard_report_t *report)
{
    if (!report || report->reserved) return USB_HID_INVALID_ARGUMENT;
    for (uint8_t i = 0; i < 6; ++i)
        if (report->keys[i] > 0xdf) return USB_HID_INVALID_ARGUMENT;
    usb_hid_nkro_report_t keys = {.modifiers = report->modifiers};
    bool error_usage           = false;
    for (uint8_t i = 0; i < 6; ++i)
    {
        uint8_t usage = report->keys[i];
        if (usage && usage < 4)
            error_usage = true;
        else if (usage)
            (void)usb_hid_key_set(&keys, usage, true);
    }
    uint32_t key = usb_hid_port_lock();
    usb_hid_result_t result;
    if (dev.status.keyboard_switching)
        result = USB_HID_NOT_READY;
    else if (dev.status.keyboard_mode == USB_HID_KEYBOARD_NKRO)
        result = error_usage ? USB_HID_INVALID_ARGUMENT : enqueue(2, (const uint8_t *)&keys);
    else
        result = enqueue(0, (const uint8_t *)report);
    if (result == USB_HID_OK) dev.keys = keys;
    usb_hid_port_unlock(key);
    return result;
}
bool usb_hid_key_set(usb_hid_nkro_report_t *report, uint8_t usage, bool pressed)
{
    if (!report || usage < 4 || usage > 0xe7) return false;
    uint8_t *byte = usage >= 0xe0 ? &report->modifiers : &report->keys[usage / 8];
    uint8_t mask  = (uint8_t)(1U << (usage % 8));
    if (pressed)
        *byte |= mask;
    else
        *byte &= (uint8_t)~mask;
    return true;
}
usb_hid_result_t usb_hid_send_keys(const usb_hid_nkro_report_t *report)
{
    if (!report || (report->keys[0] & 0x0fU)) return USB_HID_INVALID_ARGUMENT;
    uint32_t key = usb_hid_port_lock();
    usb_hid_result_t result;
    if (dev.status.keyboard_switching)
        result = USB_HID_NOT_READY;
    else if (dev.status.keyboard_mode == USB_HID_KEYBOARD_NKRO)
        result = enqueue(2, (const uint8_t *)report);
    else
    {
        usb_hid_keyboard_report_t boot;
        boot_report(report, &boot);
        result = enqueue(0, (const uint8_t *)&boot);
    }
    if (result == USB_HID_OK) dev.keys = *report;
    usb_hid_port_unlock(key);
    return result;
}
usb_hid_result_t usb_hid_send_consumer(uint16_t usage)
{
    if (usage > 0x03ff) return USB_HID_INVALID_ARGUMENT;
    uint8_t bytes[2] = {(uint8_t)usage, (uint8_t)(usage >> 8)};
    return enqueue(1, bytes);
}
usb_hid_result_t usb_hid_send_message(const usb_hid_message_t *message)
{
    if (!message) return USB_HID_INVALID_ARGUMENT;
    return enqueue(USB_HID_MESSAGE_INTERFACE, message->bytes);
}
usb_hid_result_t usb_hid_receive_message(usb_hid_message_t *message)
{
    if (!message) return USB_HID_INVALID_ARGUMENT;
    uint32_t key = usb_hid_port_lock();
    usb_hid_result_t result;
    if (!ready())
        result = USB_HID_NOT_READY;
    else if (!dev.message_rx.count)
        result = USB_HID_QUEUE_EMPTY;
    else
    {
        *message            = dev.message_rx.queue[dev.message_rx.head];
        dev.message_rx.head = (uint8_t)((dev.message_rx.head + 1U) % USB_HID_MESSAGE_RX_DEPTH);
        dev.message_rx.count--;
        arm_message_out();
        result = USB_HID_OK;
    }
    usb_hid_port_unlock(key);
    return result;
}

void usb_hid_on_reset(uint32_t now_ms)
{
    if (!dev.enabled || dev.status.state == USB_HID_DISCONNECTED) return;
    bool restart = !dev.bus_seen || dev.status.state == USB_HID_CONFIGURED;
    now_ms       = update_time(now_ms);
    clear_protocol();
    usb_hid_port_bus_reset();
    dev.status.state = USB_HID_DEFAULT;
    dev.bus_seen     = true;
    if (restart)
    {
        dev.attached_at         = now_ms;
        dev.enumeration_expired = false;
    }
}
void usb_hid_on_setup(const uint8_t setup[8], uint32_t now_ms)
{
    if (!dev.enabled || dev.status.state < USB_HID_DEFAULT) return;
    now_ms = update_time(now_ms);
    if (dev.status.suspended) usb_hid_on_resume(now_ms);
    usb_hid_port_control_reset();
    dev.control.phase            = CTRL_IDLE;
    dev.control.action           = ACTION_NONE;
    dev.control.nkro_descriptor  = false;
    dev.control.message_reserved = false;
    dev.control.started          = now_ms;
    uint16_t value               = (uint16_t)(setup[2] | ((uint16_t)setup[3] << 8));
    uint16_t index               = (uint16_t)(setup[4] | ((uint16_t)setup[5] << 8));
    uint16_t length              = (uint16_t)(setup[6] | ((uint16_t)setup[7] << 8));
    dev.control.requested        = length;
    switch (setup[0] & 0x1fU)
    {
        case 0:
            device_request(setup[0], setup[1], value, index, length);
            break;
        case 1:
            interface_request(setup[0], setup[1], value, index, length);
            break;
        case 2:
            endpoint_request(setup[0], setup[1], value, index, length);
            break;
        default:
            stall();
            break;
    }
    arm_message_out();
}
void usb_hid_on_in_complete(uint8_t endpoint, uint32_t now_ms)
{
    now_ms = update_time(now_ms);
    endpoint &= 0x7fU;
    if (!endpoint)
    {
        if (dev.control.phase == CTRL_IN)
        {
            if (dev.control.offset < dev.control.length)
                next_control_packet();
            else if (dev.control.zlp)
            {
                dev.control.zlp = false;
                usb_hid_port_transmit(0x80, NULL, 0);
            }
            else
            {
                dev.control.phase = CTRL_STATUS_OUT;
                usb_hid_port_control_receive(true);
            }
        }
        else if (dev.control.phase == CTRL_STATUS_IN)
        {
            apply_action();
            dev.control.phase = CTRL_IDLE;
            usb_hid_port_control_listen();
        }
        return;
    }
    if (endpoint > USB_HID_INTERFACE_COUNT) return;
    pipe_t *p = &dev.pipes[endpoint - 1];
    if (!p->busy) return;
    if (p->from_queue && p->count)
    {
        memcpy(p->last, p->bytes[p->head], p->size);
        p->head = (uint8_t)((p->head + 1U) % USB_HID_QUEUE_DEPTH);
        p->count--;
    }
    p->busy      = false;
    p->last_sent = now_ms;
    if (endpoint == 3 && dev.nkro_probe)
    {
        dev.nkro_probe = false;
        dev.nkro_acked = true;
    }
    keyboard_service();
    pump((uint8_t)(endpoint - 1));
}
void usb_hid_on_control_out(const uint8_t *data, uint16_t length, uint32_t now_ms)
{
    now_ms = update_time(now_ms);
    if ((dev.control.phase == CTRL_STATUS_OUT || dev.control.phase == CTRL_IN) && !length)
    {
        /* Commit detection only after a complete descriptor data stage and its
           status OUT. Aborted, partial and superseded requests do not qualify. */
        bool nkro = dev.control.nkro_descriptor && dev.control.phase == CTRL_STATUS_OUT;
        usb_hid_port_control_reset();
        dev.control.phase  = CTRL_IDLE;
        dev.control.action = ACTION_NONE;
        usb_hid_port_control_listen();
        if (nkro)
        {
            dev.nkro_descriptor_seen = true;
            keyboard_service();
        }
    }
    else if (dev.control.phase == CTRL_OUT && dev.control.message_reserved && data &&
             length == USB_HID_MESSAGE_SIZE)
    {
        memcpy(dev.control.buffer, data, USB_HID_MESSAGE_SIZE);
        status_in(ACTION_MESSAGE, 0, USB_HID_MESSAGE_INTERFACE);
    }
    else if (dev.control.phase == CTRL_OUT && !dev.control.message_reserved && length == 1 && data)
    {
        status_in(ACTION_LEDS, data[0], dev.control.interface);
    }
    else
        stall();
}
void usb_hid_on_message_out(const uint8_t *data, uint16_t length, uint32_t now_ms)
{
    update_time(now_ms);
    if (!dev.message_rx.armed || dev.status.state != USB_HID_CONFIGURED) return;
    dev.message_rx.armed = false;
    if (!data || length != USB_HID_MESSAGE_SIZE)
        dev.status.message_rx_errors++;
    else
        message_received(data);
    arm_message_out();
}
void usb_hid_on_suspend(uint32_t now_ms)
{
    now_ms = update_time(now_ms);
    /* No traffic before the first reset can also mean a charger, not suspend. */
    if (dev.status.state >= USB_HID_DEFAULT && !dev.status.suspended)
    {
        dev.status.suspended = true;
        dev.suspended_at     = now_ms;
    }
}
void usb_hid_on_resume(uint32_t now_ms)
{
    if (!dev.status.suspended) return;
    now_ms            = update_time(now_ms);
    uint32_t duration = now_ms - dev.suspended_at;
    dev.attached_at += duration;
    dev.control.started += duration;
    if (dev.retry_pending) dev.deadline += duration;
    for (uint8_t i = 0; i < USB_HID_INTERFACE_COUNT; ++i)
    {
        dev.pipes[i].started += duration;
        dev.pipes[i].last_sent += duration;
    }
    dev.status.suspended = false;
}
void usb_hid_on_bus_error(bool fatal, uint32_t now_ms)
{
    (void)update_time(now_ms);
    dev.status.bus_error_count++;
    if (fatal)
    {
        record_error(USB_HID_ERROR_IO);
        /* Stop using potentially corrupted PMA state until recovery. */
        detach();
        schedule_retry();
    }
}
