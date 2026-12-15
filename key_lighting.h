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
    uint32_t released[NK_KEY_COUNT];
    uint8_t release_level[NK_KEY_COUNT];
    struct
    {
        uint32_t start;
        nk_rgb_t color;
        uint8_t key;
        bool active;
    } pulses[16];
    uint8_t pulse_next;
    /* Continuous background/Nanokey and Sniper clocks, in 1/8 ms ticks. */
    uint32_t now, generator_ticks, sniper_ticks;
    uint8_t speeds[NK_SPEED_COUNT];
    nk_random_fn random;
    void *user;
    uint32_t fallback;
    uint32_t static_elapsed;
    uint8_t static_interval;
    bool static_refresh;
    /* Wave alone pauses: phase uses 1/64 virtual tick; wait uses 1/64 real ms. */
    uint32_t wave_phase, wave_wait;
    uint8_t wave_delay;
} nk_lighting_t;
void nk_lighting_init(nk_lighting_t *, nk_random_fn, void *);
bool nk_lighting_set_static_interval(nk_lighting_t *, uint8_t minutes);
bool nk_lighting_set_wave_delay(nk_lighting_t *, uint8_t seconds, uint32_t now);
/* Advance using the old rate, then change rates without resetting any phase/pulse. */
bool nk_lighting_set_speeds(nk_lighting_t *, const uint8_t speeds[NK_SPEED_COUNT], uint32_t now);
/* Shared directional field, inclusive coordinate 0..65535; mirrored directions
 * always cross opposite board edges together. Phase is in 1/8 millisecond ticks. */
uint8_t nk_lighting_signal(uint32_t ticks, uint16_t x, uint16_t y, unsigned direction);
nk_rgb_t nk_lighting_render(nk_lighting_t *, unsigned, const nk_key_colors_t *, uint8_t animation,
                            bool pressed, uint8_t brightness);
/* Observe every scan, before rendering: short presses must not disappear between frames.
 * Passing active=false clears reactive state (suspend, disconnect, DFU). */
void nk_lighting_update(nk_lighting_t *, const nk_key_colors_t keys[NK_KEY_COUNT],
                        const uint32_t rows[NK_MATRIX_ROWS], uint32_t now, bool active);
/* Independent continuous and Wave phases, fixed-point signals, bounded pulse work. */
void nk_lighting_frame(nk_lighting_t *, const nk_key_colors_t keys[NK_KEY_COUNT], uint8_t brightness,
                       nk_rgb_t out[NK_KEY_COUNT]);
#endif
