#ifndef NANOKEY_KEY_LIGHTING_H
#define NANOKEY_KEY_LIGHTING_H
#include "protocol/nanokey_protocol.h"
typedef struct
{
    uint8_t r, g, b;
} nk_rgb_t;
typedef uint32_t (*nk_random_fn)(void *);
typedef struct
{
    nk_key_colors_t previous[NK_KEY_COUNT];
    nk_rgb_t background[NK_KEY_COUNT], accent[NK_KEY_COUNT];
    bool initialized[NK_KEY_COUNT], pressed[NK_KEY_COUNT];
    nk_random_fn random;
    void *user;
    uint32_t fallback;
} nk_lighting_t;
void nk_lighting_init(nk_lighting_t *, nk_random_fn, void *);
nk_rgb_t nk_lighting_render(nk_lighting_t *, unsigned, const nk_key_colors_t *, uint8_t animation,
                            bool pressed, uint8_t brightness);
#endif
