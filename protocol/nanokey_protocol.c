#include "nanokey_protocol.h"

#include <string.h>

uint16_t nk_read_u16(const uint8_t *p) { return (uint16_t)(p[0] | (uint16_t)p[1] << 8); }
uint32_t nk_read_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
void nk_write_u16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}
void nk_write_u32(uint8_t *p, uint32_t v)
{
    for (unsigned i = 0; i < 4; ++i) p[i] = (uint8_t)(v >> (8U * i));
}
bool nk_packet_encode(uint8_t out[NK_REPORT_SIZE], const nk_packet_t *p)
{
    if (!out || !p || p->length > NK_PAYLOAD_SIZE || p->type > NK_EVENT) return false;
    uint8_t frame[NK_REPORT_SIZE] = {'N', 'K', NK_PROTOCOL_VERSION, p->command};
    nk_write_u16(frame + 4, p->sequence);
    frame[6] = p->type;
    frame[7] = p->status;
    frame[8] = p->length;
    memcpy(frame + NK_HEADER_SIZE, p->payload, p->length);
    memcpy(out, frame, sizeof frame);
    return true;
}
bool nk_packet_decode(nk_packet_t *out, const uint8_t *b, size_t size)
{
    if (!out || !b || size != NK_REPORT_SIZE || b[0] != 'N' || b[1] != 'K' || b[2] != NK_PROTOCOL_VERSION ||
        b[6] > NK_EVENT || b[8] > NK_PAYLOAD_SIZE || b[9])
        return false;
    for (unsigned i = NK_HEADER_SIZE + b[8]; i < NK_REPORT_SIZE; ++i)
        if (b[i]) return false;
    nk_packet_t p = {0};
    p.command     = b[3];
    p.sequence    = nk_read_u16(b + 4);
    p.type        = b[6];
    p.status      = b[7];
    p.length      = b[8];
    memcpy(p.payload, b + NK_HEADER_SIZE, p.length);
    *out = p;
    return true;
}

static const uint32_t key_masks[NK_MATRIX_ROWS] = {0x1dfffU, 0x1ffffU, 0x1ffffU,
                                                   0x02fffU, 0x0affdU, 0x1fc47U};

bool nk_key_exists(unsigned index)
{
    return index < NK_KEY_COUNT &&
           (key_masks[index / NK_MATRIX_COLS] & (1UL << (index % NK_MATRIX_COLS))) != 0;
}
bool nk_color_valid(nk_color_t c)
{
    return !(c.flags & (uint8_t)~NK_BACKGROUND_FLAGS) &&
           (c.flags & NK_COLOR_SOURCE_MASK) != NK_COLOR_SOURCE_MASK &&
           ((c.flags & NK_EFFECT_MASK) >> NK_EFFECT_SHIFT) <= NK_EFFECT_SNIPER;
}
bool nk_color_layer_valid(nk_color_t c, unsigned layer)
{
    return nk_color_valid(c) && layer <= NK_ACCENT &&
           (layer != NK_ACCENT || !(c.flags & (uint8_t)~NK_ACCENT_FLAGS));
}
nk_color_t nk_color_normalize(nk_color_t c)
{
    if (c.flags & NK_COLOR_RANDOM) c.r = c.g = c.b = 0;
    return c;
}
bool nk_color_equal(nk_color_t a, nk_color_t b)
{
    a = nk_color_normalize(a);
    b = nk_color_normalize(b);
    return a.flags == b.flags && a.r == b.r && a.g == b.g && a.b == b.b;
}
void nk_color_encode(uint8_t out[4], nk_color_t c)
{
    c      = nk_color_normalize(c);
    out[0] = c.flags;
    out[1] = c.r;
    out[2] = c.g;
    out[3] = c.b;
}
bool nk_color_decode(nk_color_t *out, const uint8_t b[4])
{
    nk_color_t c = {b[0], b[1], b[2], b[3]};
    if (!nk_color_valid(c)) return false;
    *out = nk_color_normalize(c);
    return true;
}
bool nk_speeds_valid(const uint8_t speeds[NK_SPEED_COUNT])
{
    if (!speeds) return false;
    for (unsigned i = 0; i < NK_SPEED_COUNT; ++i)
        if (speeds[i] > NK_SPEED_MAX) return false;
    return true;
}
void nk_configuration_defaults(nk_configuration_t *c)
{
    memset(c, 0, sizeof *c);
    c->brightness             = 2;
    c->static_rainbow_minutes = NK_STATIC_INTERVAL_DEFAULT;
    memset(c->speeds, NK_SPEED_DEFAULT, sizeof c->speeds);
    for (unsigned i = 0; i < NK_KEY_COUNT; ++i)
    {
        c->keys[i].background = (nk_color_t){0, 255, 255, 255};
        c->keys[i].accent     = (nk_color_t){0, 255, 0, 0};
    }
}
bool nk_configuration_valid(const nk_configuration_t *c)
{
    if (!c || c->brightness < NK_BRIGHTNESS_MIN || c->brightness > NK_BRIGHTNESS_MAX) return false;
    for (unsigned i = 0; i < NK_KEY_COUNT; ++i)
        if (!nk_color_layer_valid(c->keys[i].background, NK_BACKGROUND) ||
            !nk_color_layer_valid(c->keys[i].accent, NK_ACCENT))
            return false;
    return nk_macros_valid(c->macros) && nk_speeds_valid(c->speeds) &&
           c->static_rainbow_minutes <= NK_STATIC_INTERVAL_MAX && c->wave_delay_seconds <= NK_WAVE_DELAY_MAX;
}
void nk_configuration_encode(uint8_t out[NK_CONFIGURATION_SIZE], const nk_configuration_t *c)
{
    out[0] = c->brightness;
    for (unsigned i = 0; i < NK_KEY_COUNT; ++i)
    {
        nk_color_encode(out + 1 + i * 8, c->keys[i].background);
        nk_color_encode(out + 5 + i * 8, c->keys[i].accent);
    }
    nk_macros_encode(out + NK_LIGHTING_CONFIGURATION_SIZE, c->macros);
    memcpy(out + NK_CONFIGURATION_MACROS_END, c->speeds, NK_SPEED_COUNT);
    out[NK_CONFIGURATION_MACROS_END + NK_SPEED_COUNT]     = c->static_rainbow_minutes;
    out[NK_CONFIGURATION_MACROS_END + NK_SPEED_COUNT + 1] = c->wave_delay_seconds;
}
bool nk_configuration_decode(nk_configuration_t *out, const uint8_t b[NK_CONFIGURATION_SIZE])
{
    /* Validate first, then decode directly: no full configuration on the stack. */
    if (b[0] < NK_BRIGHTNESS_MIN || b[0] > NK_BRIGHTNESS_MAX ||
        !nk_speeds_valid(b + NK_CONFIGURATION_MACROS_END) ||
        b[NK_CONFIGURATION_MACROS_END + NK_SPEED_COUNT] > NK_STATIC_INTERVAL_MAX ||
        b[NK_CONFIGURATION_MACROS_END + NK_SPEED_COUNT + 1] > NK_WAVE_DELAY_MAX)
        return false;
    for (unsigned i = 0; i < NK_KEY_COUNT; ++i)
    {
        nk_color_t bg, accent;
        if (!nk_color_decode(&bg, b + 1 + i * 8) || !nk_color_decode(&accent, b + 5 + i * 8) ||
            !nk_color_layer_valid(bg, NK_BACKGROUND) || !nk_color_layer_valid(accent, NK_ACCENT))
            return false;
    }
    if (!nk_macros_decode(NULL, b + NK_LIGHTING_CONFIGURATION_SIZE)) return false;
    if (!out) return true;
    memset(out, 0, sizeof *out);
    out->brightness = b[0];
    memcpy(out->speeds, b + NK_CONFIGURATION_MACROS_END, NK_SPEED_COUNT);
    out->static_rainbow_minutes = b[NK_CONFIGURATION_MACROS_END + NK_SPEED_COUNT];
    out->wave_delay_seconds     = b[NK_CONFIGURATION_MACROS_END + NK_SPEED_COUNT + 1];
    for (unsigned i = 0; i < NK_KEY_COUNT; ++i)
    {
        nk_color_decode(&out->keys[i].background, b + 1 + i * 8);
        nk_color_decode(&out->keys[i].accent, b + 5 + i * 8);
    }
    nk_macros_decode(out->macros, b + NK_LIGHTING_CONFIGURATION_SIZE);
    return true;
}
bool nk_macro_consumer_valid(unsigned usage)
{
    switch (usage)
    {
        case NK_MEDIA_NEXT_TRACK:
        case NK_MEDIA_PREVIOUS_TRACK:
        case NK_MEDIA_STOP:
        case NK_MEDIA_PLAY_PAUSE:
        case NK_MEDIA_MUTE:
        case NK_MEDIA_VOLUME_UP:
        case NK_MEDIA_VOLUME_DOWN:
            return true;
        default:
            return false;
    }
}

bool nk_macro_valid(const nk_macro_t *m, bool allow_disabled)
{
    if (!m) return false;
    if (!m->id)
    {
        if (m->trigger || m->mode || m->count) return false;
        for (unsigned i = 0; i < NK_MACRO_NAME_SIZE; ++i)
            if (m->name[i]) return false;
        return true;
    }
    if (m->trigger > NK_MACRO_SHIFT_M3 || (!allow_disabled && !m->trigger) || m->mode > NK_MACRO_CONTINUOUS ||
        !m->count || m->count > NK_MACRO_MAX_STEPS)
        return false;
    bool end = false;
    for (unsigned i = 0; i < NK_MACRO_NAME_SIZE; ++i)
    {
        const unsigned char c = (unsigned char)m->name[i];
        if (!c)
            end = true;
        else if (end || c < 32 || c > 126)
            return false;
    }
    for (unsigned i = 0; i < m->count; ++i)
    {
        const nk_macro_step_t *b = &m->steps[i];
        if (b->action == NK_MACRO_WAIT)
        {
            if (b->key || !b->time_ms) return false;
        }
        else if (b->action == NK_MACRO_CONSUMER_PRESS || b->action == NK_MACRO_CONSUMER_RELEASE)
        {
            if (!nk_macro_consumer_valid(b->key) || b->time_ms) return false;
        }
        else if (b->action > NK_MACRO_RELEASE || b->key < 4 || b->key > 0xe7 || b->time_ms)
            return false;
    }
    return true;
}
void nk_macro_encode(uint8_t out[NK_MACRO_SIZE], const nk_macro_t *m)
{
    memset(out, 0, NK_MACRO_SIZE);
    nk_write_u32(out, m->id);
    memcpy(out + 4, m->name, NK_MACRO_NAME_SIZE);
    out[20] = m->trigger;
    out[21] = m->mode;
    nk_write_u16(out + 22, m->count);
    for (unsigned i = 0; i < m->count && i < NK_MACRO_MAX_STEPS; ++i)
    {
        out[24 + i * 4] = m->steps[i].action;
        out[25 + i * 4] = m->steps[i].key;
        nk_write_u16(out + 26 + i * 4, m->steps[i].time_ms);
    }
}
bool nk_macro_decode(nk_macro_t *out, const uint8_t b[NK_MACRO_SIZE])
{
    nk_macro_t m = {0};
    m.id         = nk_read_u32(b);
    memcpy(m.name, b + 4, NK_MACRO_NAME_SIZE);
    m.trigger = b[20];
    m.mode    = b[21];
    m.count   = nk_read_u16(b + 22);
    if (m.count > NK_MACRO_MAX_STEPS) return false;
    for (unsigned i = 0; i < m.count; ++i)
    {
        m.steps[i].action  = b[24 + i * 4];
        m.steps[i].key     = b[25 + i * 4];
        m.steps[i].time_ms = nk_read_u16(b + 26 + i * 4);
    }
    for (unsigned i = 24 + m.count * 4; i < NK_MACRO_SIZE; ++i)
        if (b[i]) return false;
    if (!nk_macro_valid(&m, true)) return false;
    *out = m;
    return true;
}
bool nk_macros_valid(const nk_macro_t macros[NK_MACRO_SLOTS])
{
    for (unsigned i = 0; i < NK_MACRO_SLOTS; ++i)
    {
        if (!nk_macro_valid(&macros[i], false)) return false;
        if (!macros[i].id) continue;
        for (unsigned j = 0; j < i; ++j)
            if (macros[i].id == macros[j].id || macros[i].trigger == macros[j].trigger) return false;
    }
    return true;
}
void nk_macros_encode(uint8_t out[NK_MACROS_SIZE], const nk_macro_t macros[NK_MACRO_SLOTS])
{
    for (unsigned i = 0; i < NK_MACRO_SLOTS; ++i) nk_macro_encode(out + i * NK_MACRO_SIZE, &macros[i]);
}
bool nk_macros_decode(nk_macro_t out[NK_MACRO_SLOTS], const uint8_t bytes[NK_MACROS_SIZE])
{
    /* Validate one block at a time; the nine-slot set never lives on the stack. */
    for (unsigned i = 0; i < NK_MACRO_SLOTS; ++i)
    {
        nk_macro_t m;
        if (!nk_macro_decode(&m, bytes + i * NK_MACRO_SIZE) || !nk_macro_valid(&m, false)) return false;
        if (!m.id) continue;
        for (unsigned j = 0; j < i; ++j)
            if (m.id == nk_read_u32(bytes + j * NK_MACRO_SIZE) ||
                (nk_read_u32(bytes + j * NK_MACRO_SIZE) && m.trigger == bytes[j * NK_MACRO_SIZE + 20]))
                return false;
    }
    if (out)
        for (unsigned i = 0; i < NK_MACRO_SLOTS; ++i) nk_macro_decode(&out[i], bytes + i * NK_MACRO_SIZE);
    return true;
}
