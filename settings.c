#include "settings.h"

#include <string.h>

#include "firmware_version.h"
_Static_assert(sizeof NANOKEY_MODEL - 1 <= NK_MODEL_SIZE, "Model name exceeds HELLO field");
_Static_assert(sizeof(nk_color_t) == 4 && sizeof(nk_key_colors_t) == 8,
               "Color structures must be byte sized");

void nk_settings_init(nk_settings_t *s, const nk_configuration_t *initial, const char *serial,
                      nk_persist_config_t persist, void *user)
{
    memset(s, 0, sizeof *s);
    nk_configuration_defaults(&s->current);
    if (nk_configuration_valid(initial)) s->current = *initial;
    for (unsigned i = 0; i < NK_KEY_COUNT; ++i)
    {
        s->current.keys[i].background = nk_color_normalize(s->current.keys[i].background);
        s->current.keys[i].accent     = nk_color_normalize(s->current.keys[i].accent);
    }
    s->saved   = s->current;
    s->serial  = serial;
    s->persist = persist;
    s->user    = user;
}
bool nk_settings_set_brightness(nk_settings_t *s, uint32_t v)
{
    if (v < NK_BRIGHTNESS_MIN || v > NK_BRIGHTNESS_MAX) return false;
    s->current.brightness = (uint8_t)v;
    return true;
}
bool nk_settings_dirty(const nk_settings_t *s)
{
    if (s->current.wave_delay_seconds != s->saved.wave_delay_seconds ||
        s->current.static_rainbow_minutes != s->saved.static_rainbow_minutes ||
        s->current.brightness != s->saved.brightness ||
        memcmp(s->current.speeds, s->saved.speeds, NK_SPEED_COUNT))
        return true;
    for (unsigned i = 0; i < NK_KEY_COUNT; ++i)
        if (!nk_color_equal(s->current.keys[i].background, s->saved.keys[i].background) ||
            !nk_color_equal(s->current.keys[i].accent, s->saved.keys[i].accent))
            return true;
    uint8_t a[NK_MACRO_SIZE], b[NK_MACRO_SIZE];
    for (unsigned i = 0; i < NK_MACRO_SLOTS; ++i)
    {
        nk_macro_encode(a, &s->current.macros[i]);
        nk_macro_encode(b, &s->saved.macros[i]);
        if (memcmp(a, b, sizeof a)) return true;
    }
    return false;
}
bool nk_settings_save(nk_settings_t *s)
{
    if (!s->persist || !s->persist(s->user, &s->current)) return false;
    s->saved = s->current;
    return true;
}
bool nk_settings_save_brightness(nk_settings_t *s)
{
    nk_configuration_t persisted = s->saved;
    persisted.brightness         = s->current.brightness;
    if (!s->persist || !s->persist(s->user, &persisted)) return false;
    s->saved.brightness = persisted.brightness;
    return true;
}
void nk_settings_new_session(nk_settings_t *s)
{
    s->cached            = false;
    s->status_subscribed = false;
    s->dfu_requested     = false;
    s->macro_upload      = false;
    s->macro_upload_size = 0;
}
static void snapshot(const nk_settings_t *s, nk_packet_t *p)
{
    p->length     = NK_SETTINGS_SIZE;
    p->payload[0] = s->current.brightness;
    p->payload[1] = s->saved.brightness;
    p->payload[2] = nk_settings_dirty(s);
}
bool nk_settings_handle(nk_settings_t *s, const uint8_t request[NK_REPORT_SIZE],
                        uint8_t response[NK_REPORT_SIZE])
{
    if (request[0] != 'N' || request[1] != 'K' || request[6] != NK_REQUEST) return false;
    nk_packet_t out = {0}, in;
    out.type        = NK_RESPONSE;
    out.command     = request[3];
    out.sequence    = nk_read_u16(request + 4);
    if (request[2] != NK_PROTOCOL_VERSION)
        out.status = NK_STATUS_UNSUPPORTED_VERSION;
    else if (!nk_packet_decode(&in, request, NK_REPORT_SIZE) || !in.sequence || in.status)
        out.status = NK_STATUS_BAD_REQUEST;
    else if (in.command != NK_CMD_HELLO && s->cached && in.sequence == nk_read_u16(s->last_request + 4))
    {
        if (!memcmp(request, s->last_request, NK_REPORT_SIZE))
        {
            memcpy(response, s->last_response, NK_REPORT_SIZE);
            return true;
        }
        out.status = NK_STATUS_SEQUENCE_CONFLICT;
    }
    else
    {
        switch (in.command)
        {
            case NK_CMD_HELLO:
                if (in.length)
                {
                    out.status = NK_STATUS_BAD_REQUEST;
                    break;
                }
                out.length     = NK_INFO_SIZE;
                out.payload[0] = NANOKEY_VERSION_MAJOR;
                out.payload[1] = NANOKEY_VERSION_MINOR;
                out.payload[2] = NANOKEY_VERSION_PATCH;
                out.payload[3] = s->current.brightness;
                out.payload[4] = s->saved.brightness;
                out.payload[5] = NK_CAP_BRIGHTNESS | NK_CAP_SAVE | NK_CAP_KEY_COLORS | NK_CAP_STATUS |
                                 NK_CAP_DFU | NK_CAP_MACROS | NK_CAP_EFFECTS | NK_CAP_SPEEDS;
                out.payload[6] = s->keyboard_mode;
                out.payload[7] = s->keyboard_switching;
                memcpy(out.payload + 8, NANOKEY_MODEL, sizeof NANOKEY_MODEL - 1);
                if (s->serial)
                    for (unsigned i = 0; i < NK_SERIAL_SIZE && s->serial[i]; ++i)
                        out.payload[28 + i] = (uint8_t)s->serial[i];
                out.payload[52] = nk_settings_dirty(s);
                out.payload[53] = NK_COLOR_FORMAT;
                break;
            case NK_CMD_SET_SETTING:
                if (in.length != 6)
                {
                    out.status = NK_STATUS_BAD_REQUEST;
                    break;
                }
                if (nk_read_u16(in.payload) == NK_SETTING_BRIGHTNESS)
                {
                    if (!nk_settings_set_brightness(s, nk_read_u32(in.payload + 2)))
                        out.status = NK_STATUS_OUT_OF_RANGE;
                }
                else if (nk_read_u16(in.payload) == NK_SETTING_GENERATOR_SPEED ||
                         nk_read_u16(in.payload) == NK_SETTING_SNIPER_SPEED)
                {
                    uint32_t speed = nk_read_u32(in.payload + 2);
                    if (speed > NK_SPEED_MAX)
                        out.status = NK_STATUS_OUT_OF_RANGE;
                    else
                        s->current.speeds[nk_read_u16(in.payload) - NK_SETTING_GENERATOR_SPEED] =
                            (uint8_t)speed;
                }
                else if (nk_read_u16(in.payload) == NK_SETTING_STATIC_INTERVAL)
                {
                    uint32_t minutes = nk_read_u32(in.payload + 2);
                    if (minutes > NK_STATIC_INTERVAL_MAX)
                        out.status = NK_STATUS_OUT_OF_RANGE;
                    else
                        s->current.static_rainbow_minutes = (uint8_t)minutes;
                }
                else if (nk_read_u16(in.payload) == NK_SETTING_WAVE_DELAY)
                {
                    uint32_t seconds = nk_read_u32(in.payload + 2);
                    if (seconds > NK_WAVE_DELAY_MAX)
                        out.status = NK_STATUS_OUT_OF_RANGE;
                    else
                        s->current.wave_delay_seconds = (uint8_t)seconds;
                }
                else
                    out.status = NK_STATUS_UNKNOWN_SETTING;
                snapshot(s, &out);
                break;
            case NK_CMD_GET_WAVE_DELAY:
                if (in.length)
                {
                    out.status = NK_STATUS_BAD_REQUEST;
                    break;
                }
                out.length     = 2;
                out.payload[0] = s->current.wave_delay_seconds;
                out.payload[1] = s->saved.wave_delay_seconds;
                break;
            case NK_CMD_GET_STATIC_INTERVAL:
                if (in.length)
                {
                    out.status = NK_STATUS_BAD_REQUEST;
                    break;
                }
                out.length     = 2;
                out.payload[0] = s->current.static_rainbow_minutes;
                out.payload[1] = s->saved.static_rainbow_minutes;
                break;
            case NK_CMD_GET_SPEEDS:
                if (in.length)
                {
                    out.status = NK_STATUS_BAD_REQUEST;
                    break;
                }
                out.length = NK_SPEED_COUNT * 2;
                memcpy(out.payload, s->current.speeds, NK_SPEED_COUNT);
                memcpy(out.payload + NK_SPEED_COUNT, s->saved.speeds, NK_SPEED_COUNT);
                break;
            case NK_CMD_GET_KEY_COLORS:
            {
                if (in.length != 3)
                {
                    out.status = NK_STATUS_BAD_REQUEST;
                    break;
                }
                const unsigned kind = in.payload[0], start = in.payload[1], count = in.payload[2];
                if (kind > NK_COLORS_SAVED || !count || count > NK_COLOR_PAGE_MAX ||
                    start + count > NK_KEY_COUNT)
                {
                    out.status = NK_STATUS_OUT_OF_RANGE;
                    break;
                }
                const nk_configuration_t *c = kind == NK_COLORS_CURRENT ? &s->current : &s->saved;
                out.length                  = (uint8_t)(4 + 8 * count);
                out.payload[0]              = (uint8_t)kind;
                out.payload[1]              = (uint8_t)start;
                out.payload[2]              = (uint8_t)count;
                out.payload[3]              = nk_settings_dirty(s);
                for (unsigned i = 0; i < count; ++i)
                {
                    nk_color_encode(out.payload + 4 + i * 8, c->keys[start + i].background);
                    nk_color_encode(out.payload + 8 + i * 8, c->keys[start + i].accent);
                }
                break;
            }
            case NK_CMD_SET_KEY_COLOR:
            {
                if (in.length < 7 || in.payload[5] == 0 || in.payload[5] > NK_COLOR_SET_MAX ||
                    in.length != 6 + in.payload[5])
                {
                    out.status = NK_STATUS_BAD_REQUEST;
                    break;
                }
                nk_color_t color;
                if (in.payload[0] > NK_ACCENT || !nk_color_decode(&color, in.payload + 1) ||
                    !nk_color_layer_valid(color, in.payload[0]))
                {
                    out.status = NK_STATUS_OUT_OF_RANGE;
                    break;
                }
                for (unsigned i = 0; i < in.payload[5]; ++i)
                    if (!nk_key_exists(in.payload[6 + i])) out.status = NK_STATUS_OUT_OF_RANGE;
                if (out.status == NK_STATUS_OK)
                    for (unsigned i = 0; i < in.payload[5]; ++i)
                    {
                        nk_key_colors_t *key = &s->current.keys[in.payload[6 + i]];
                        if (in.payload[0] == NK_BACKGROUND)
                            key->background = color;
                        else
                            key->accent = color;
                    }
                snapshot(s, &out);
                break;
            }
            case NK_CMD_GET_STATUS:
                if (in.length)
                {
                    out.status = NK_STATUS_BAD_REQUEST;
                    break;
                }
                s->status_subscribed = true;
                out.length           = 2;
                out.payload[0]       = s->keyboard_mode;
                out.payload[1]       = s->keyboard_switching;
                break;
            case NK_CMD_GET_MACROS:
            {
                if (in.length != 4)
                {
                    out.status = NK_STATUS_BAD_REQUEST;
                    break;
                }
                unsigned source = in.payload[0], offset = nk_read_u16(in.payload + 1), n = in.payload[3];
                if (source > NK_COLORS_SAVED || !n || n > NK_MACRO_PAGE_MAX || offset + n > NK_MACROS_SIZE)
                {
                    out.status = NK_STATUS_OUT_OF_RANGE;
                    break;
                }
                uint8_t bytes[NK_MACROS_SIZE];
                nk_macros_encode(bytes, source == NK_COLORS_CURRENT ? s->current.macros : s->saved.macros);
                memcpy(out.payload, in.payload, 4);
                memcpy(out.payload + 4, bytes + offset, n);
                out.length = (uint8_t)(4 + n);
                break;
            }
            case NK_CMD_MACROS_BEGIN:
                if (in.length)
                {
                    out.status = NK_STATUS_BAD_REQUEST;
                    break;
                }
                s->macro_upload      = true;
                s->macro_upload_size = 0;
                break;
            case NK_CMD_MACROS_WRITE:
            {
                if (in.length < 4 || !in.payload[2] || in.length != 3 + in.payload[2])
                {
                    out.status = NK_STATUS_BAD_REQUEST;
                    break;
                }
                unsigned offset = nk_read_u16(in.payload), n = in.payload[2];
                if (!s->macro_upload || offset != s->macro_upload_size || offset + n > NK_MACROS_SIZE)
                {
                    out.status = NK_STATUS_OUT_OF_RANGE;
                    break;
                }
                memcpy(s->macro_staging + offset, in.payload + 3, n);
                s->macro_upload_size = (uint16_t)(offset + n);
                break;
            }
            case NK_CMD_MACROS_COMMIT:
            {
                if (in.length)
                {
                    out.status = NK_STATUS_BAD_REQUEST;
                    break;
                }
                if (!s->macro_upload || s->macro_upload_size != NK_MACROS_SIZE ||
                    !nk_macros_decode(NULL, s->macro_staging))
                {
                    out.status = NK_STATUS_OUT_OF_RANGE;
                    break;
                }
                nk_macros_decode(s->current.macros, s->macro_staging);
                ++s->macro_revision;
                s->macro_upload = false;
                snapshot(s, &out);
                break;
            }
            case NK_CMD_ENTER_DFU:
                if (in.length)
                {
                    out.status = NK_STATUS_BAD_REQUEST;
                    break;
                }
                s->dfu_requested = true;
                break;
            case NK_CMD_SAVE_SETTINGS:
                if (in.length)
                {
                    out.status = NK_STATUS_BAD_REQUEST;
                    break;
                }
                if (!nk_settings_save(s)) out.status = NK_STATUS_STORAGE_ERROR;
                snapshot(s, &out);
                break;
            default:
                out.status = NK_STATUS_UNKNOWN_COMMAND;
                break;
        }
        nk_packet_encode(response, &out);
        memcpy(s->last_request, request, NK_REPORT_SIZE);
        memcpy(s->last_response, response, NK_REPORT_SIZE);
        s->cached = true;
        return true;
    }
    return nk_packet_encode(response, &out);
}
