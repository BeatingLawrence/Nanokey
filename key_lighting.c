#include "key_lighting.h"

#include <string.h>
void nk_lighting_init(nk_lighting_t *s, nk_random_fn random, void *user)
{
    memset(s, 0, sizeof *s);
    s->random          = random;
    s->user            = user;
    s->fallback        = 0x9e3779b9U;
    s->static_interval = NK_STATIC_INTERVAL_DEFAULT;
    memset(s->speeds, NK_SPEED_DEFAULT, sizeof s->speeds);
}
bool nk_lighting_set_static_interval(nk_lighting_t *s, uint8_t minutes)
{
    if (minutes > NK_STATIC_INTERVAL_MAX) return false;
    if (s->static_interval != minutes)
    {
        s->static_interval = minutes;
        s->static_elapsed  = 0;
        s->static_refresh  = false;
    }
    return true;
}
#define WAVE_PHASE_UNITS (32768U * 64U)
#define REAL_SECOND_UNITS 64000U
static void advance_wave(nk_lighting_t *s, uint32_t elapsed)
{
    uint64_t time        = (uint64_t)elapsed * 64U;
    const uint32_t rate  = 1U << s->speeds[NK_SPEED_GENERATORS];
    const uint32_t pause = (uint32_t)s->wave_delay * REAL_SECOND_UNITS;
    if (s->wave_wait)
    {
        if (time < s->wave_wait)
        {
            s->wave_wait -= (uint32_t)time;
            return;
        }
        time -= s->wave_wait;
        s->wave_wait  = 0;
        s->wave_phase = 0;
    }
    uint32_t until_end = (WAVE_PHASE_UNITS - s->wave_phase + rate - 1U) / rate;
    if (time < until_end)
    {
        s->wave_phase += (uint32_t)time * rate;
        return;
    }
    time -= until_end;
    if (time < pause)
    {
        s->wave_phase = WAVE_PHASE_UNITS - 1U;
        s->wave_wait  = pause - (uint32_t)time;
        return;
    }
    time -= pause;
    /* Skip any number of complete cycles in constant work, even after long gaps. */
    uint32_t active = WAVE_PHASE_UNITS / rate;
    uint32_t full   = active + pause;
    time %= full;
    if (time < active)
        s->wave_phase = (uint32_t)time * rate;
    else
    {
        s->wave_phase = WAVE_PHASE_UNITS - 1U;
        s->wave_wait  = full - (uint32_t)time;
    }
}
static void advance(nk_lighting_t *s, uint32_t now)
{
    uint32_t elapsed = now - s->now;
    advance_wave(s, elapsed);
    s->generator_ticks += elapsed << s->speeds[NK_SPEED_GENERATORS];
    s->sniper_ticks += elapsed << s->speeds[NK_SPEED_SNIPER];
    s->now = now;
    if (s->static_interval)
    {
        uint32_t period = (uint32_t)s->static_interval * 60000U;
        /* Reduce long gaps before adding: no overflow, no per-scan division. */
        if (elapsed >= period)
        {
            elapsed %= period;
            s->static_refresh = true;
        }
        s->static_elapsed += elapsed;
        if (s->static_elapsed >= period)
        {
            s->static_elapsed -= period;
            s->static_refresh = true;
        }
    }
}
bool nk_lighting_set_wave_delay(nk_lighting_t *s, uint8_t seconds, uint32_t now)
{
    if (seconds > NK_WAVE_DELAY_MAX) return false;
    advance(s, now);
    if (s->wave_delay != seconds && s->wave_wait)
    {
        uint32_t spent = (uint32_t)s->wave_delay * REAL_SECOND_UNITS - s->wave_wait;
        uint32_t total = (uint32_t)seconds * REAL_SECOND_UNITS;
        if (spent >= total)
        {
            s->wave_wait  = 0;
            s->wave_phase = 0;
        }
        else
            s->wave_wait = total - spent;
    }
    s->wave_delay = seconds;
    return true;
}
bool nk_lighting_set_speeds(nk_lighting_t *s, const uint8_t speeds[NK_SPEED_COUNT], uint32_t now)
{
    if (!nk_speeds_valid(speeds)) return false;
    advance(s, now);
    memcpy(s->speeds, speeds, NK_SPEED_COUNT);
    return true;
}
static uint16_t directional_coordinate(uint16_t x, uint16_t y, unsigned direction)
{
    uint16_t coordinate;
    switch (direction)
    {
        case NK_DIRECTION_LEFT:
            coordinate = (uint16_t)(UINT16_MAX - x);
            break;
        case NK_DIRECTION_DOWN:
            coordinate = y;
            break;
        case NK_DIRECTION_UP:
            coordinate = (uint16_t)(UINT16_MAX - y);
            break;
        default:
            coordinate = x;
            break;
    }
    return coordinate;
}
uint8_t nk_lighting_signal(uint32_t ticks, uint16_t x, uint16_t y, unsigned direction)
{
    uint16_t coordinate = directional_coordinate(x, y, direction);
    uint16_t phase      = (uint16_t)(ticks << 1U);
    return (uint8_t)((uint16_t)(coordinate - phase) >> 8U);
}
/* A finite band, not a circular field: one half-width outside each edge.
 * The common cycle includes entry and exit, retaining the 4096 ms period at 1x.
 * phase * 5 / 128 maps the full cycle to 81920 coordinate units. At both
 * endpoints every physical key has zero accent, including during wave_wait. */
static uint8_t wave_strength(uint32_t phase, uint16_t x, uint16_t y, unsigned direction)
{
    const int32_t half_width = 8192;
    int32_t center           = (int32_t)(phase * 5U / 128U) - half_width;
    int32_t distance         = (int32_t)directional_coordinate(x, y, direction) - center;
    if (distance < 0) distance = -distance;
    return distance < half_width ? (uint8_t)((half_width - distance) * 255 / half_width) : 0;
}
static nk_rgb_t hue_rgb(unsigned hue)
{
    unsigned sector = hue / 256U, t = hue % 256U;
    switch (sector)
    {
        case 0:
            return (nk_rgb_t){255, (uint8_t)t, 0};
        case 1:
            return (nk_rgb_t){(uint8_t)(255 - t), 255, 0};
        case 2:
            return (nk_rgb_t){0, 255, (uint8_t)t};
        case 3:
            return (nk_rgb_t){0, (uint8_t)(255 - t), 255};
        case 4:
            return (nk_rgb_t){(uint8_t)t, 0, 255};
        default:
            return (nk_rgb_t){255, 0, (uint8_t)(255 - t)};
    }
}
static uint32_t next_random(nk_lighting_t *s)
{
    s->fallback ^= s->fallback << 13;
    s->fallback ^= s->fallback >> 17;
    s->fallback ^= s->fallback << 5;
    return s->fallback;
}
static nk_rgb_t resolve(nk_lighting_t *s, nk_color_t c)
{
    if (!(c.flags & NK_COLOR_RANDOM)) return (nk_rgb_t){c.r, c.g, c.b};
    uint32_t v;
    if (s->random)
        v = s->random(s->user);
    else
    {
        s->fallback ^= s->fallback << 13;
        s->fallback ^= s->fallback >> 17;
        s->fallback ^= s->fallback << 5;
        v = s->fallback;
    }
    /* A saturated hue avoids random colors that are nearly black or white. */
    return hue_rgb(v % 1536U);
}
static bool source_equal(nk_color_t a, nk_color_t b)
{
    unsigned source = a.flags & NK_COLOR_SOURCE_MASK;
    if (source != (b.flags & NK_COLOR_SOURCE_MASK)) return false;
    return source || (a.r == b.r && a.g == b.g && a.b == b.b);
}
static void cache(nk_lighting_t *s, unsigned index, const nk_key_colors_t *c, bool pressed)
{
    if (!s->initialized[index] || !source_equal(c->background, s->previous[index].background))
        s->background[index] = resolve(s, c->background);
    if (!s->initialized[index] || !source_equal(c->accent, s->previous[index].accent) ||
        (pressed && !s->pressed[index] && (c->accent.flags & NK_COLOR_RANDOM)))
        s->accent[index] = resolve(s, c->accent);
    s->previous[index]    = *c;
    s->pressed[index]     = pressed;
    s->initialized[index] = true;
}
nk_rgb_t nk_lighting_render(nk_lighting_t *s, unsigned index, const nk_key_colors_t *c, uint8_t a,
                            bool pressed, uint8_t brightness)
{
    if (index >= NK_KEY_COUNT) return (nk_rgb_t){0, 0, 0};
    cache(s, index, c, pressed);
    nk_rgb_t b = s->background[index], f = s->accent[index], out;
    out.r = (uint8_t)((((uint32_t)b.r * (255U - a) + (uint32_t)f.r * a + 127U) / 255U * brightness + 127U) /
                      255U);
    out.g = (uint8_t)((((uint32_t)b.g * (255U - a) + (uint32_t)f.g * a + 127U) / 255U * brightness + 127U) /
                      255U);
    out.b = (uint8_t)((((uint32_t)b.b * (255U - a) + (uint32_t)f.b * a + 127U) / 255U * brightness + 127U) /
                      255U);
    return out;
}

#include "key_geometry.inc"
/* Each step is 16 ms. Fixed time replaces scan-rate-dependent floating-point decay. */
static const uint8_t fade[] = {255, 254, 253, 252, 251, 250, 249, 248, 247, 246, 245, 244, 243, 242,
                               241, 240, 238, 236, 234, 232, 230, 228, 226, 224, 221, 218, 215, 212,
                               209, 205, 201, 197, 193, 188, 183, 178, 172, 166, 160, 153, 146, 138,
                               130, 121, 112, 102, 91,  80,  68,  55,  41,  26,  10,  0};
static uint8_t fade_at(uint32_t elapsed)
{
    unsigned step = elapsed / (16U * 8U);
    return step < sizeof fade ? fade[step] : 0;
}
void nk_lighting_update(nk_lighting_t *s, const nk_key_colors_t keys[NK_KEY_COUNT],
                        const uint32_t rows[NK_MATRIX_ROWS], uint32_t now, bool active)
{
    advance(s, now);
    if (!active)
    {
        memset(s->pulses, 0, sizeof s->pulses);
        memset(s->release_level, 0, sizeof s->release_level);
    }
    bool refresh      = active && s->static_refresh;
    bool seeded       = false;
    s->static_refresh = false;
    for (unsigned i = 0; i < NK_KEY_COUNT; ++i)
    {
        if (!nk_key_exists(i)) continue;
        bool pressed = active && (rows[i / NK_MATRIX_COLS] & (1UL << (i % NK_MATRIX_COLS)));
        bool was     = s->pressed[i];
        cache(s, i, &keys[i], pressed);
        if (refresh && (keys[i].background.flags & NK_COLOR_RANDOM))
        {
            if (!seeded)
            {
                if (s->random)
                {
                    uint32_t seed = s->random(s->user);
                    s->fallback   = seed ? seed : 0x9e3779b9U;
                }
                seeded = true;
            }
            s->background[i] = hue_rgb(next_random(s) % 1536U);
        }
        if (!pressed && was)
        {
            s->released[i]      = s->generator_ticks;
            s->release_level[i] = active ? 255 : 0;
        }
        /* Expire completed fades, so they cannot reappear after a full tick wrap. */
        if (!pressed && (uint32_t)(s->generator_ticks - s->released[i]) >= sizeof fade * 16U * 8U)
            s->release_level[i] = 0;
        if (pressed && !was &&
            ((keys[i].background.flags & NK_EFFECT_MASK) >> NK_EFFECT_SHIFT) == NK_EFFECT_SNIPER)
        {
            unsigned slot          = s->pulse_next;
            s->pulses[slot].start  = s->sniper_ticks;
            s->pulses[slot].key    = (uint8_t)i;
            s->pulses[slot].color  = s->accent[i];
            s->pulses[slot].active = true;
            s->pulse_next          = (uint8_t)((slot + 1) % 16);
        }
    }
    for (unsigned p = 0; p < 16; ++p)
        if (s->pulses[p].active && (uint32_t)(s->sniper_ticks - s->pulses[p].start) >= 1600U * 8U)
            s->pulses[p].active = false;
}
static nk_rgb_t blend(nk_rgb_t bg, nk_rgb_t fg, uint8_t amount)
{
    return (nk_rgb_t){(uint8_t)(((uint32_t)bg.r * (255 - amount) + (uint32_t)fg.r * amount + 127) / 255),
                      (uint8_t)(((uint32_t)bg.g * (255 - amount) + (uint32_t)fg.g * amount + 127) / 255),
                      (uint8_t)(((uint32_t)bg.b * (255 - amount) + (uint32_t)fg.b * amount + 127) / 255)};
}
void nk_lighting_frame(nk_lighting_t *s, const nk_key_colors_t keys[NK_KEY_COUNT], uint8_t brightness,
                       nk_rgb_t out[NK_KEY_COUNT])
{
    /* Four mirrored directions per clock: continuous background fields and pausing Wave. */
    for (unsigned i = 0; i < NK_KEY_COUNT; ++i)
    {
        out[i] = (nk_rgb_t){0};
        if (!nk_key_exists(i)) continue;
        const nk_key_colors_t *c = &keys[i];
        nk_rgb_t bg              = s->background[i];
        if (c->background.flags & NK_COLOR_RAINBOW)
            bg = hue_rgb((unsigned)nk_lighting_signal(
                             s->generator_ticks, key_positions[i][0], key_positions[i][1],
                             (c->background.flags & NK_DIRECTION_MASK) >> NK_DIRECTION_SHIFT) *
                         6U);
        unsigned effect = (c->background.flags & NK_EFFECT_MASK) >> NK_EFFECT_SHIFT;
        uint8_t a       = 0;
        if (effect == NK_EFFECT_NANOKEY)
            a = s->pressed[i] ? 255 : s->release_level[i] ? fade_at(s->generator_ticks - s->released[i]) : 0;
        else if (effect == NK_EFFECT_WAVE)
        {
            a = wave_strength(s->wave_phase, key_positions[i][0], key_positions[i][1],
                              (c->accent.flags & NK_DIRECTION_MASK) >> NK_DIRECTION_SHIFT);
        }
        nk_rgb_t color       = blend(bg, s->accent[i], a);
        unsigned strongest   = 0;
        uint32_t newest_age  = UINT32_MAX;
        nk_rgb_t pulse_color = {0};
        for (unsigned p = 0; p < 16; ++p)
        {
            unsigned slot = (s->pulse_next + p) % 16U;
            if (!s->pulses[slot].active || s->pulses[slot].key / NK_MATRIX_COLS != i / NK_MATRIX_COLS)
                continue;
            uint32_t age = s->sniper_ticks - s->pulses[slot].start;
            int distance = (int)key_centers[i][0] - key_centers[s->pulses[slot].key][0];
            if (distance < 0) distance = -distance;
            int edge = distance - (int)(age / (10U * 8U));
            if (edge < 0) edge = -edge;
            unsigned strength = edge <= 4 ? 255U : edge < 8 ? (unsigned)(8 - edge) * 255U / 4U : 0;
            if (strength > strongest || (strength && strength == strongest && age <= newest_age))
            {
                strongest   = strength;
                newest_age  = age;
                pulse_color = s->pulses[slot].color;
            }
        }
        color  = blend(color, pulse_color, (uint8_t)strongest);
        out[i] = (nk_rgb_t){(uint8_t)(((unsigned)color.r * brightness + 127) / 255),
                            (uint8_t)(((unsigned)color.g * brightness + 127) / 255),
                            (uint8_t)(((unsigned)color.b * brightness + 127) / 255)};
    }
}
