#ifndef NANOKEY_PROTOCOL_H
#define NANOKEY_PROTOCOL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* Shared application protocol; independent of STM32, Qt and the USB transport. */
#define NK_USB_VID 0x0483U
#define NK_USB_PID 0x572bU
#define NK_USB_USAGE_PAGE 0xff00U
#define NK_USB_USAGE 1U
#define NK_USB_INTERFACE 3
#define NK_PROTOCOL_VERSION 1U
#define NK_REPORT_SIZE 64U
#define NK_HEADER_SIZE 10U
#define NK_PAYLOAD_SIZE (NK_REPORT_SIZE - NK_HEADER_SIZE)
#define NK_MODEL_SIZE 20U
#define NK_SERIAL_SIZE 24U
#define NK_INFO_SIZE 54U
#define NK_SETTINGS_SIZE 3U
#define NK_BRIGHTNESS_MIN 1U
#define NK_BRIGHTNESS_MAX 10U
#define NK_MATRIX_ROWS 6U
#define NK_MATRIX_COLS 17U
#define NK_KEY_COUNT (NK_MATRIX_ROWS * NK_MATRIX_COLS)
#define NK_COLOR_FORMAT 5U
#define NK_COLOR_PAGE_MAX 6U
#define NK_COLOR_SET_MAX 48U
#define NK_LIGHTING_CONFIGURATION_SIZE (1U + NK_KEY_COUNT * 8U)
#define NK_MACRO_LEGACY_SLOTS 3U
#define NK_MACRO_SLOTS 9U
#define NK_MACRO_NAME_SIZE 16U
#define NK_MACRO_MAX_STEPS 128U
#define NK_MACRO_SIZE (24U + NK_MACRO_MAX_STEPS * 4U)
#define NK_MACROS_SIZE (NK_MACRO_SLOTS * NK_MACRO_SIZE)
#define NK_CONFIGURATION_V3_SIZE (NK_LIGHTING_CONFIGURATION_SIZE + NK_MACRO_LEGACY_SLOTS * NK_MACRO_SIZE)
#define NK_SPEED_COUNT 2U
#define NK_SPEED_MIN 0U
#define NK_SPEED_MAX 6U
#define NK_SPEED_DEFAULT 3U
#define NK_CONFIGURATION_V4_SIZE (NK_CONFIGURATION_V3_SIZE + NK_SPEED_COUNT)
#define NK_STATIC_INTERVAL_DEFAULT 1U
#define NK_STATIC_INTERVAL_MAX 60U
#define NK_CONFIGURATION_V5_SIZE (NK_CONFIGURATION_V4_SIZE + 1U)
#define NK_WAVE_DELAY_MAX 10U
#define NK_CONFIGURATION_V6_SIZE (NK_CONFIGURATION_V5_SIZE + 1U)
#define NK_CONFIGURATION_MACROS_END (NK_LIGHTING_CONFIGURATION_SIZE + NK_MACROS_SIZE)
#define NK_CONFIGURATION_SIZE (NK_CONFIGURATION_MACROS_END + NK_SPEED_COUNT + 2U)
#define NK_MACRO_PAGE_MAX 50U
#define NK_MACRO_UPLOAD_MAX 51U

    typedef enum
    {
        NK_REQUEST  = 0,
        NK_RESPONSE = 1,
        NK_EVENT    = 2
    } nk_message_type_t;
    typedef enum
    {
        NK_CMD_HELLO               = 1,
        NK_CMD_SET_SETTING         = 2,
        NK_CMD_SAVE_SETTINGS       = 3,
        NK_CMD_GET_KEY_COLORS      = 4,
        NK_CMD_SET_KEY_COLOR       = 5,
        NK_CMD_GET_STATUS          = 6,
        NK_CMD_ENTER_DFU           = 7,
        NK_CMD_GET_MACROS          = 8,
        NK_CMD_MACROS_BEGIN        = 9,
        NK_CMD_MACROS_WRITE        = 10,
        NK_CMD_MACROS_COMMIT       = 11,
        NK_CMD_GET_SPEEDS          = 12,
        NK_CMD_GET_STATIC_INTERVAL = 13,
        NK_CMD_GET_WAVE_DELAY      = 14
    } nk_command_t;
    typedef enum
    {
        NK_SETTING_BRIGHTNESS      = 1,
        NK_SETTING_GENERATOR_SPEED = 2,
        NK_SETTING_SNIPER_SPEED    = 3,
        NK_SETTING_STATIC_INTERVAL = 4,
        NK_SETTING_WAVE_DELAY      = 5
    } nk_setting_t;
    typedef enum
    {
        NK_STATUS_OK                  = 0,
        NK_STATUS_BAD_REQUEST         = 1,
        NK_STATUS_UNSUPPORTED_VERSION = 2,
        NK_STATUS_UNKNOWN_COMMAND     = 3,
        NK_STATUS_UNKNOWN_SETTING     = 4,
        NK_STATUS_OUT_OF_RANGE        = 5,
        NK_STATUS_STORAGE_ERROR       = 6,
        NK_STATUS_SEQUENCE_CONFLICT   = 7
    } nk_status_t;
    enum
    {
        NK_CAP_BRIGHTNESS = 1U,
        NK_CAP_SAVE       = 2U,
        NK_CAP_KEY_COLORS = 4U,
        NK_CAP_STATUS     = 8U,
        NK_CAP_DFU        = 16U,
        NK_CAP_MACROS     = 32U,
        NK_CAP_EFFECTS    = 64U,
        NK_CAP_SPEEDS     = 128U
    };

    enum
    {
        NK_COLOR_RANDOM      = 1U,
        NK_COLOR_RAINBOW     = 2U,
        NK_COLOR_SOURCE_MASK = 3U,
        NK_EFFECT_SHIFT      = 2U,
        NK_EFFECT_MASK       = 0x1cU,
        NK_DIRECTION_SHIFT   = 5U,
        NK_DIRECTION_MASK    = 0x60U
    };
    typedef enum
    {
        NK_EFFECT_NANOKEY = 0,
        NK_EFFECT_WAVE    = 1,
        NK_EFFECT_SNIPER  = 2
    } nk_effect_t;
    typedef enum
    {
        NK_DIRECTION_RIGHT = 0,
        NK_DIRECTION_LEFT  = 1,
        NK_DIRECTION_DOWN  = 2,
        NK_DIRECTION_UP    = 3
    } nk_direction_t;
    enum
    {
        NK_BACKGROUND_FLAGS = 0x7fU,
        NK_ACCENT_FLAGS     = NK_COLOR_RANDOM | NK_DIRECTION_MASK
    };
    enum
    {
        NK_BACKGROUND = 0U,
        NK_ACCENT     = 1U
    };
    enum
    {
        NK_COLORS_CURRENT = 0U,
        NK_COLORS_SAVED   = 1U
    };
    typedef struct
    {
        uint8_t flags, r, g, b;
    } nk_color_t;
    typedef struct
    {
        nk_color_t background, accent;
    } nk_key_colors_t;
    typedef enum
    {
        NK_MACRO_PRESS            = 0,
        NK_MACRO_RELEASE          = 1,
        NK_MACRO_WAIT             = 2,
        NK_MACRO_CONSUMER_PRESS   = 3,
        NK_MACRO_CONSUMER_RELEASE = 4
    } nk_macro_action_t;
    typedef enum
    {
        NK_MACRO_LOOP       = 0,
        NK_MACRO_ONCE       = 1,
        NK_MACRO_CONTINUOUS = 2
    } nk_macro_mode_t;
    typedef enum
    {
        NK_MACRO_DISABLED = 0,
        NK_MACRO_M1       = 1,
        NK_MACRO_M2       = 2,
        NK_MACRO_M3       = 3,
        NK_MACRO_FN_M1    = 4,
        NK_MACRO_FN_M2    = 5,
        NK_MACRO_FN_M3    = 6,
        NK_MACRO_SHIFT_M1 = 7,
        NK_MACRO_SHIFT_M2 = 8,
        NK_MACRO_SHIFT_M3 = 9
    } nk_macro_trigger_t;
    /* Consumer actions distinguish Usage Page 0x0c from Keyboard/Keypad Page 0x07.
     * Time belongs to WAIT only. The wire block remains four bytes. */
    enum
    {
        NK_MEDIA_NEXT_TRACK     = 0xb5,
        NK_MEDIA_PREVIOUS_TRACK = 0xb6,
        NK_MEDIA_STOP           = 0xb7,
        NK_MEDIA_PLAY_PAUSE     = 0xcd,
        NK_MEDIA_MUTE           = 0xe2,
        NK_MEDIA_VOLUME_UP      = 0xe9,
        NK_MEDIA_VOLUME_DOWN    = 0xea
    };
    bool nk_macro_consumer_valid(unsigned usage);
    typedef struct
    {
        uint8_t action, key;
        uint16_t time_ms;
    } nk_macro_step_t;
    typedef struct
    {
        uint32_t id;
        char name[NK_MACRO_NAME_SIZE];
        uint8_t trigger, mode;
        uint16_t count;
        nk_macro_step_t steps[NK_MACRO_MAX_STEPS];
    } nk_macro_t;
    bool nk_macro_valid(const nk_macro_t *macro, bool allow_disabled);
    bool nk_macros_valid(const nk_macro_t macros[NK_MACRO_SLOTS]);
    void nk_macro_encode(uint8_t out[NK_MACRO_SIZE], const nk_macro_t *macro);
    bool nk_macro_decode(nk_macro_t *out, const uint8_t bytes[NK_MACRO_SIZE]);
    void nk_macros_encode(uint8_t out[NK_MACROS_SIZE], const nk_macro_t macros[NK_MACRO_SLOTS]);
    /* NULL output validates without writing. Non-NULL output is unchanged on failure. */
    bool nk_macros_decode(nk_macro_t out[NK_MACRO_SLOTS], const uint8_t bytes[NK_MACROS_SIZE]);
    enum
    {
        NK_SPEED_GENERATORS = 0,
        NK_SPEED_SNIPER     = 1
    };
    bool nk_speeds_valid(const uint8_t speeds[NK_SPEED_COUNT]);
    typedef struct
    {
        uint8_t brightness;
        nk_key_colors_t keys[NK_KEY_COUNT];
        nk_macro_t macros[NK_MACRO_SLOTS];
        uint8_t speeds[NK_SPEED_COUNT];
        uint8_t static_rainbow_minutes;
        /* Wave-only pause; same byte/setting ID as the former cycle delay. */
        uint8_t wave_delay_seconds;
    } nk_configuration_t;

    bool nk_key_exists(unsigned index);
    bool nk_color_valid(nk_color_t color);
    bool nk_color_layer_valid(nk_color_t color, unsigned layer);
    bool nk_color_equal(nk_color_t a, nk_color_t b);
    nk_color_t nk_color_normalize(nk_color_t color);
    void nk_color_encode(uint8_t out[4], nk_color_t color);
    bool nk_color_decode(nk_color_t *out, const uint8_t bytes[4]);
    void nk_configuration_defaults(nk_configuration_t *config);
    bool nk_configuration_valid(const nk_configuration_t *config);
    void nk_configuration_encode(uint8_t out[NK_CONFIGURATION_SIZE], const nk_configuration_t *config);
    bool nk_configuration_decode(nk_configuration_t *out, const uint8_t bytes[NK_CONFIGURATION_SIZE]);

    /* In-memory representation only. Never copy this struct onto USB. */
    typedef struct
    {
        uint8_t command, type, status;
        uint16_t sequence;
        uint8_t length;
        uint8_t payload[NK_PAYLOAD_SIZE];
    } nk_packet_t;

    uint16_t nk_read_u16(const uint8_t *bytes);
    uint32_t nk_read_u32(const uint8_t *bytes);
    void nk_write_u16(uint8_t *bytes, uint16_t value);
    void nk_write_u32(uint8_t *bytes, uint32_t value);
    /* False leaves the destination unchanged. Encoding zero-fills unused bytes. */
    bool nk_packet_encode(uint8_t out[NK_REPORT_SIZE], const nk_packet_t *packet);
    bool nk_packet_decode(nk_packet_t *out, const uint8_t *bytes, size_t size);

#ifdef __cplusplus
}
#endif
#endif
