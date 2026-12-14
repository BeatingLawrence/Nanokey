#ifndef USB_HID_H
#define USB_HID_H

#include <stdbool.h>
#include <stdint.h>

#include "usb_hid_config.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef enum
    {
        USB_HID_DISCONNECTED,
        USB_HID_ATTACHED, /* Pull-up enabled, waiting for the host's reset. */
        USB_HID_DEFAULT,
        USB_HID_ADDRESSED,
        USB_HID_CONFIGURED
    } usb_hid_state_t;

    typedef enum
    {
        USB_HID_ERROR_NONE,
        USB_HID_ERROR_NO_HOST, /* VBUS/assumed power, but no USB reset observed. */
        USB_HID_ERROR_ENUMERATION_TIMEOUT,
        USB_HID_ERROR_CONTROL_TIMEOUT,
        USB_HID_ERROR_TRANSMIT_TIMEOUT,
        USB_HID_ERROR_IO
    } usb_hid_error_t;

    typedef enum
    {
        USB_HID_OK,
        USB_HID_NOT_READY,
        USB_HID_QUEUE_FULL,
        USB_HID_INVALID_ARGUMENT,
        USB_HID_QUEUE_EMPTY
    } usb_hid_result_t;

    typedef enum
    {
        USB_HID_EVENT_ENUMERATED,     /* SET_CONFIGURATION(1) status ACK received. */
        USB_HID_EVENT_DISCONNECTED,   /* A previously configured USB session was lost. */
        USB_HID_EVENT_VBUS_ABSENT,    /* Physical sensing callback reports VBUS low. */
        USB_HID_EVENT_VBUS_PRESENT,   /* Physical sensing callback reports VBUS high. */
        USB_HID_EVENT_SWITCH_TO_NKRO, /* Keyboard handover completed. */
        USB_HID_EVENT_SWITCH_TO_BOOT_KEYBOARD
    } usb_hid_event_t;

    typedef struct
    {
        uint8_t modifiers;
        uint8_t reserved; /* Must be zero. */
        uint8_t keys[6];  /* USB Keyboard/Keypad usage IDs; zero = released. */
    } usb_hid_keyboard_report_t;

    /* One bit per Keyboard/Keypad usage 0x00..0xdf; bits 0..3 must be zero.
       Modifiers 0xe0..0xe7 are stored separately. No Report ID on the wire. */
#define USB_HID_NKRO_BITMAP_SIZE 28U
    typedef struct
    {
        uint8_t modifiers;
        uint8_t keys[USB_HID_NKRO_BITMAP_SIZE];
    } usb_hid_nkro_report_t;

    typedef enum
    {
        USB_HID_KEYBOARD_BOOT,
        USB_HID_KEYBOARD_NKRO
    } usb_hid_keyboard_mode_t;

    /* Raw vendor HID: all 64 bytes belong to the caller. No application header,
       command, length field, fragmentation or application ACK is added. */
#define USB_HID_MESSAGE_SIZE 64U
#define USB_HID_MESSAGE_USAGE_PAGE 0xff00U
#define USB_HID_MESSAGE_USAGE 0x01U
    typedef struct
    {
        uint8_t bytes[USB_HID_MESSAGE_SIZE];
    } usb_hid_message_t;

    enum
    {
        USB_HID_CONSUMER_RELEASE        = 0,
        USB_HID_CONSUMER_NEXT_TRACK     = 0xb5,
        USB_HID_CONSUMER_PREVIOUS_TRACK = 0xb6,
        USB_HID_CONSUMER_STOP           = 0xb7,
        USB_HID_CONSUMER_PLAY_PAUSE     = 0xcd,
        USB_HID_CONSUMER_MUTE           = 0xe2,
        USB_HID_CONSUMER_VOLUME_UP      = 0xe9,
        USB_HID_CONSUMER_VOLUME_DOWN    = 0xea
    };

    typedef struct
    {
        uint32_t enumeration_timeout_ms; /* Default 5000; zero disables this timeout. */
        uint32_t control_timeout_ms;     /* Default 1000; zero disables. */
        uint32_t transmit_timeout_ms;    /* Default 0: a host may ignore an HID interface. */
        uint32_t retry_delay_ms;         /* Delay before a failed enumeration is retried. */
        uint8_t max_retries;             /* Automatic retries per physical connection. */
        /* Optional board callback, called only from init/poll in foreground.
           Return the actual USB connector VBUS level, not the MCU supply level.
           NULL assumes VBUS present; physical disconnect then cannot be distinguished
           from suspend. The callback and user storage must remain valid. */
        bool (*read_vbus)(void *user);
        void *user;
    } usb_hid_config_t;

    typedef struct
    {
        usb_hid_state_t state;
        usb_hid_error_t error; /* Last error; cleared by successful configuration. */
        bool suspended;
        bool transport_fault; /* Optional TX watchdog fired; reset/clear halt to recover. */
        bool vbus_sensing;
        bool vbus_present;
        uint8_t address;
        uint8_t leds; /* Num/Caps/Scroll/Compose/Kana in bits 0..4. */
        uint8_t retries;
        uint8_t keyboard_pending;
        uint8_t consumer_pending;
        uint8_t nkro_pending; /* Includes the neutral host-detection probe. */
        uint8_t message_tx_pending;
        uint8_t message_rx_pending;
        uint32_t message_rx_errors; /* Wrong-sized OUT reports; never delivered. */
        usb_hid_keyboard_mode_t keyboard_mode;
        bool keyboard_switching; /* Retry keyboard events while changing interface. */
        bool nkro_available;     /* Full descriptor read and neutral interrupt report ACKed. */
        uint32_t session;        /* Changes on reset, detach and configuration. */
        uint32_t error_count;
        uint32_t bus_error_count;
        uint8_t events_pending;
        uint32_t events_lost; /* Oldest unread events overwritten when the FIFO is full. */
    } usb_hid_status_t;

    usb_hid_config_t usb_hid_default_config(void);
    /* Init is normally called by the platform adapter. All time values are a
       monotonic uint32_t millisecond counter (wraparound is supported). */
    bool usb_hid_init(const usb_hid_config_t *config, uint32_t now_ms);
    /* Call regularly, ideally every millisecond. No blocking delays or allocation. */
    void usb_hid_poll(uint32_t now_ms);
    void usb_hid_shutdown(void);
    void usb_hid_reconnect(uint32_t now_ms);
    usb_hid_status_t usb_hid_get_status(void);
    /* Pop the oldest unread event. Return true and write *event only on success.
       Empty/uninitialized queues and NULL return false without modifying output
       or consuming an event. Events survive reset/shutdown/reconfiguration until
       read; a new init clears the FIFO. Full FIFO drops the oldest event.
       Physical VBUS events require read_vbus; init reports its initial level.
       Suspend is not disconnection. DISCONNECTED means loss of enumeration,
       including reset, deconfiguration, detach and local shutdown/recovery. */
    bool usb_hid_get_event(usb_hid_event_t *event);
    bool usb_hid_ready(void);
    /* Foreground APIs: accepted reports are copied to bounded FIFO queues.
       On QUEUE_FULL/NOT_READY, retain and retry the event, especially releases.
       send_keyboard accepts the legacy six-key format and routes it to the
       selected interface. Error usages 1..3 are valid only in boot mode.
       Consumer usage is a 16-bit usage on page 0x0c, range 0..0x03ff. Send zero
       separately to release it. All interfaces use reports without report IDs. */
    usb_hid_result_t usb_hid_send_keyboard(const usb_hid_keyboard_report_t *report);
    /* Complete keyboard state, automatically routed to the selected interface.
       In boot mode >6 keys become ErrorRollOver; in NKRO all bits are sent.
       During handover returns NOT_READY; accepted state is retained across it. */
    usb_hid_result_t usb_hid_send_keys(const usb_hid_nkro_report_t *report);
    /* Helper for building a full state. Accepts usages 0x04..0xe7, including
       modifiers. Zero-initialize the report first. Invalid arguments do nothing. */
    bool usb_hid_key_set(usb_hid_nkro_report_t *report, uint8_t usage, bool pressed);
    usb_hid_result_t usb_hid_send_consumer(uint16_t usage);
    /* Nonblocking foreground APIs, with copy semantics. Each successful call
       transfers exactly one 64-byte report. RX QUEUE_EMPTY leaves output intact.
       RX queue full NAKs interrupt OUT until a slot is freed. TX queue full
       returns QUEUE_FULL. Reset/deconfiguration/detach invalidate both queues.
       TX completion means USB ACK, not application processing on the host. */
    usb_hid_result_t usb_hid_send_message(const usb_hid_message_t *message);
    usb_hid_result_t usb_hid_receive_message(usb_hid_message_t *message);

#ifdef __cplusplus
}
#endif
#endif
