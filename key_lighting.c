#include "key_lighting.h"

#include <string.h>
void nk_lighting_init(nk_lighting_t *s, nk_random_fn random, void *user)
{
    memset(s, 0, sizeof *s);
    s->random   = random;
    s->user     = user;
    s->fallback = 0x9e3779b9U;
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
    unsigned hue = v % 1536U, sector = hue / 256U, t = hue % 256U;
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
nk_rgb_t nk_lighting_render(nk_lighting_t *s, unsigned index, const nk_key_colors_t *c, uint8_t a,
                            bool pressed, uint8_t brightness)
{
    if (index >= NK_KEY_COUNT) return (nk_rgb_t){0, 0, 0};
    if (!s->initialized[index] || !nk_color_equal(c->background, s->previous[index].background))
        s->background[index] = resolve(s, c->background);
    if (!s->initialized[index] || !nk_color_equal(c->accent, s->previous[index].accent) ||
        (pressed && !s->pressed[index] && (c->accent.flags & NK_COLOR_RANDOM)))
        s->accent[index] = resolve(s, c->accent);
    s->previous[index]    = *c;
    s->pressed[index]     = pressed;
    s->initialized[index] = true;
    nk_rgb_t b = s->background[index], f = s->accent[index], out;
    out.r = (uint8_t)((((uint32_t)b.r * (255U - a) + (uint32_t)f.r * a + 127U) / 255U * brightness + 127U) /
                      255U);
    out.g = (uint8_t)((((uint32_t)b.g * (255U - a) + (uint32_t)f.g * a + 127U) / 255U * brightness + 127U) /
                      255U);
    out.b = (uint8_t)((((uint32_t)b.b * (255U - a) + (uint32_t)f.b * a + 127U) / 255U * brightness + 127U) /
                      255U);
    return out;
}
