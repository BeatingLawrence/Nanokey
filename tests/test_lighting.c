#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "key_lighting.h"
#include "led_output.h"
static nk_configuration_t config;
static nk_lighting_t light;
static nk_rgb_t frame[NK_KEY_COUNT];
static uint32_t rows[NK_MATRIX_ROWS];
static unsigned random_calls;
static uint32_t random_value(void *u)
{
    (void)u;
    return ++random_calls * 127;
}
static void reset(void)
{
    nk_configuration_defaults(&config);
    nk_lighting_init(&light, random_value, NULL);
    memset(rows, 0, sizeof rows);
    random_calls = 0;
}
static void tick(uint32_t now)
{
    assert(nk_lighting_set_speeds(&light, config.speeds, now));
    assert(nk_lighting_set_static_interval(&light, config.static_rainbow_minutes));
    assert(nk_lighting_set_wave_delay(&light, config.wave_delay_seconds, now));
    nk_lighting_update(&light, config.keys, rows, now, true);
    nk_lighting_frame(&light, config.keys, 255, frame);
}
static bool rgb(nk_rgb_t c, unsigned r, unsigned g, unsigned b) { return c.r == r && c.g == g && c.b == b; }
static bool same(nk_rgb_t a, nk_rgb_t b) { return rgb(a, b.r, b.g, b.b); }
static unsigned pulses(void)
{
    unsigned n = 0;
    for (unsigned i = 0; i < 16; ++i) n += light.pulses[i].active;
    return n;
}
static void synchronized_generators(void)
{
    /* Mirroring is spatial, never an offset or a reversed time source. Verify
     * simultaneous start/end on both axes at every phase, including wrap. */
    for (uint32_t t = 0; t <= 65536; t += 13)
    {
        uint8_t end = nk_lighting_signal(t, 65535, 0, NK_DIRECTION_RIGHT);
        assert(end == nk_lighting_signal(t, 0, 0, NK_DIRECTION_LEFT));
        assert(end == nk_lighting_signal(t, 0, 65535, NK_DIRECTION_DOWN));
        assert(end == nk_lighting_signal(t, 0, 0, NK_DIRECTION_UP));
        for (unsigned coordinate = 0; coordinate <= 65535; coordinate += 4095)
        {
            assert(nk_lighting_signal(t, coordinate, 0, NK_DIRECTION_RIGHT) ==
                   nk_lighting_signal(t, 65535 - coordinate, 0, NK_DIRECTION_LEFT));
            assert(nk_lighting_signal(t, 0, coordinate, NK_DIRECTION_DOWN) ==
                   nk_lighting_signal(t, 0, 65535 - coordinate, NK_DIRECTION_UP));
        }
    }
    reset();
    for (unsigned i = 0; i < NK_KEY_COUNT; ++i)
        config.keys[i].background =
            (nk_color_t){NK_COLOR_RAINBOW | (NK_EFFECT_SNIPER << NK_EFFECT_SHIFT), 0, 0, 0};
    tick(123);
    assert(same(frame[0], frame[17]));
    /* Esc and M3 are the physical x extrema; the bottom row is the y maximum. */
    config.keys[16].background.flags |= NK_DIRECTION_LEFT << NK_DIRECTION_SHIFT;
    config.keys[85].background.flags |= NK_DIRECTION_UP << NK_DIRECTION_SHIFT;
    config.keys[1].background.flags |= NK_DIRECTION_DOWN << NK_DIRECTION_SHIFT;
    for (unsigned t = 124; t < 4200; t += 17)
    {
        tick(t);
        assert(same(frame[0], frame[16]) && same(frame[0], frame[85]) && same(frame[0], frame[1]));
    }
    /* Verify every power-of-two rate completes exactly one common board cycle. */
    for (unsigned speed = NK_SPEED_MIN; speed <= NK_SPEED_MAX; ++speed)
    {
        reset();
        config.speeds[NK_SPEED_GENERATORS] = (uint8_t)speed;
        config.keys[0].background          = (nk_color_t){NK_COLOR_RAINBOW, 12, 34, 56};
        tick(0);
        nk_rgb_t initial = frame[0];
        tick(32768U >> speed);
        assert(same(initial, frame[0]));
    }
    reset();
    tick(100);
    uint32_t phase = light.generator_ticks, pulseTime = light.sniper_ticks;
    config.speeds[NK_SPEED_GENERATORS] = 4;
    assert(nk_lighting_set_speeds(&light, config.speeds, 100));
    assert(light.generator_ticks == phase && light.sniper_ticks == pulseTime);
    tick(200);
    assert(light.generator_ticks == phase + 1600 && light.sniper_ticks == pulseTime + 800);
    config.speeds[NK_SPEED_SNIPER] = 2;
    tick(300); /* The old rate advances to the exact change boundary. */
    assert(light.sniper_ticks == pulseTime + 1600);
    tick(400);
    assert(light.sniper_ticks == pulseTime + 2000);
    const uint8_t invalid[2] = {7, 3};
    phase                    = light.generator_ticks;
    assert(!nk_lighting_set_speeds(&light, invalid, 500) && light.generator_ticks == phase &&
           light.now == 400);
    /* Sniper and reactive Nanokey use their assigned virtual time sources. */
    reset();
    config.speeds[NK_SPEED_GENERATORS] = 6;
    config.speeds[NK_SPEED_SNIPER]     = 0;
    config.keys[18].background.flags   = NK_EFFECT_SNIPER << NK_EFFECT_SHIFT;
    config.keys[18].accent             = (nk_color_t){0, 0, 255, 0};
    rows[1]                            = 2;
    tick(0);
    rows[1] = 0;
    tick(1);
    tick(640);
    assert(rgb(frame[17], 0, 255, 0) && pulses() == 1);
    reset();
    config.speeds[NK_SPEED_GENERATORS] = 6;
    rows[1]                            = 2;
    tick(0);
    rows[1] = 0;
    tick(1);
    tick(120);
    assert(rgb(frame[18], 255, 255, 255) && !light.release_level[18]);
}
static void sniper_and_edges(void)
{
    reset();
    config.keys[18].background.flags = NK_COLOR_RAINBOW | (NK_EFFECT_SNIPER << NK_EFFECT_SHIFT);
    config.keys[18].accent           = (nk_color_t){0, 0, 255, 0};
    tick(0);
    rows[1] = 1U << 1;
    tick(1);
    assert(pulses() == 1 && rgb(frame[18], 0, 255, 0));
    rows[1] = 0;
    tick(2); /* Short press is captured even before the next 10 ms render. */
    tick(81);
    assert(rgb(frame[17], 0, 255, 0) && rgb(frame[19], 0, 255, 0));
    tick(101); /* Full-accent core remains visible beyond the exact front center. */
    assert(rgb(frame[17], 0, 255, 0) && rgb(frame[19], 0, 255, 0));
    assert(rgb(frame[35], 255, 255, 255)); /* Never cross rows. */
    tick(1601);
    assert(!pulses() && !rgb(frame[18], 0, 255, 0));
    rows[1] = 1U << 2;
    tick(1610);
    assert(!pulses()); /* Receiver is not an emitter. */
    rows[1] = 1U << 1;
    tick(UINT32_MAX - 63);
    rows[1] = 0;
    tick(16);
    assert(rgb(frame[17], 0, 255, 0)); /* Pulse age is safe across timer rollover. */
    nk_lighting_update(&light, config.keys, rows, 17, false);
    assert(!pulses());
    for (unsigned n = 0; n < 40; ++n)
    {
        rows[1] = 0;
        tick(1000 + n * 2);
        rows[1] = 2;
        tick(1001 + n * 2);
        assert(pulses() <= 16);
    }
    assert(pulses() == 16);
    tick(2800);
    assert(!pulses());
    reset();
    config.keys[18].background.flags = config.keys[20].background.flags = NK_EFFECT_SNIPER << NK_EFFECT_SHIFT;
    config.keys[18].accent                                              = (nk_color_t){0, 0, 255, 0};
    config.keys[20].accent                                              = (nk_color_t){0, 0, 0, 255};
    rows[1]                                                             = (1U << 1) | (1U << 3);
    tick(0);
    rows[1] = 0;
    tick(80);
    assert(rgb(frame[19], 0, 0, 255)); /* Equal-strength, same-tick pulses: latest insertion wins. */
}
static void reactive_random_and_flags(void)
{
    reset();
    rows[1] = 2;
    tick(0);
    assert(rgb(frame[18], 255, 0, 0));
    rows[1] = 0;
    tick(1);
    tick(101);
    assert(frame[18].g > 0 && frame[18].g < 255);
    tick(1001);
    assert(rgb(frame[18], 255, 255, 255) && !light.release_level[18]);
    tick(2); /* Simulate a full tick cycle after that fade has already expired. */
    assert(rgb(frame[18], 255, 255, 255));
    config.keys[18].background.flags = NK_COLOR_RANDOM;
    config.keys[18].accent.flags     = NK_COLOR_RANDOM;
    tick(400);
    assert(random_calls == 2);
    config.keys[18].background.flags |= NK_EFFECT_WAVE << NK_EFFECT_SHIFT;
    config.keys[18].accent.flags |= NK_DIRECTION_DOWN << NK_DIRECTION_SHIFT;
    tick(401);
    assert(random_calls == 2); /* Metadata must not resample random colors. */
    for (unsigned i = 0; i < 100; ++i) tick(402 + i);
    assert(random_calls == 2);
    rows[1] = 2;
    tick(510);
    assert(random_calls == 3);
    tick(520);
    assert(random_calls == 3);
    assert(nk_configuration_valid(&config));
    config.keys[18].accent.flags |= NK_COLOR_RAINBOW;
    assert(!nk_configuration_valid(&config));
    assert(!nk_color_valid((nk_color_t){NK_COLOR_RANDOM | NK_COLOR_RAINBOW, 0, 0, 0}));
    assert(!nk_color_valid((nk_color_t){3 << NK_EFFECT_SHIFT, 0, 0, 0}));
    assert(!nk_color_valid((nk_color_t){0x80, 0, 0, 0}));
}
/* Model the asynchronous bus, including the borrowed buffer's lifetime. */
static uint8_t expected[2][192], hardware[2][192], copy[17];
static const uint8_t *borrowed;
static unsigned driver, count, starts;
static bool fail_start;
static bool start(void *u, unsigned d, const uint8_t *bytes, unsigned n)
{
    (void)u;
    assert(!borrowed);
    assert(n == 2 || n == 17);
    ++starts;
    if (fail_start) return false;
    borrowed = bytes;
    driver   = d;
    count    = n;
    memcpy(copy, bytes, n);
    return true;
}
static void complete(nk_led_output_t *s, bool success)
{
    assert(borrowed && !memcmp(borrowed, copy, count));
    if (success && count == 17) memcpy(hardware[driver] + copy[0], copy + 1, 16);
    borrowed = NULL;
    nk_led_output_complete(s, success);
}
static void drain(nk_led_output_t *s)
{
    unsigned budget = 30;
    while (s->busy)
    {
        assert(budget--);
        complete(s, true);
    }
}
static void asynchronous_frames(void)
{
    nk_led_output_t s;
    nk_led_output_init(&s, start, NULL);
    memset(expected, 0, sizeof expected);
    memset(hardware, 0xcc, sizeof hardware);
    assert(nk_led_output_begin(&s, (const uint8_t (*)[192])expected, 0));
    expected[0][31] = 123; /* Updating pending colors cannot mutate the in-flight frame. */
    assert(!nk_led_output_begin(&s, (const uint8_t (*)[192])expected, 1));
    drain(&s);
    assert(starts == 26 && hardware[0][31] == 0);
    starts = 0;
    assert(nk_led_output_begin(&s, (const uint8_t (*)[192])expected, 2));
    drain(&s);
    assert(starts == 2 && !memcmp(expected, hardware, sizeof expected));
    starts = 0;
    assert(nk_led_output_begin(&s, (const uint8_t (*)[192])expected, 3));
    assert(!s.busy && !borrowed && starts == 0);
    expected[1][100] = 254;
    assert(nk_led_output_begin(&s, (const uint8_t (*)[192])expected, 4));
    complete(&s, false);
    assert(s.failed && !s.busy);
    assert(!nk_led_output_begin(&s, (const uint8_t (*)[192])expected, 5));
    nk_led_output_invalidate(&s);
    starts = 0;
    assert(nk_led_output_begin(&s, (const uint8_t (*)[192])expected, 6));
    drain(&s);
    assert(starts == 26 && !memcmp(expected, hardware, sizeof expected));
    fail_start     = true;
    expected[0][3] = 33;
    assert(nk_led_output_begin(&s, (const uint8_t (*)[192])expected, 7));
    assert(s.failed && !s.busy && !borrowed);
    fail_start = false;
    nk_led_output_invalidate(&s);
    assert(nk_led_output_begin(&s, (const uint8_t (*)[192])expected, 8));
    /* Timeout/shutdown: stop the peripheral before releasing its borrowed buffer. */
    borrowed = NULL;
    nk_led_output_invalidate(&s);
    nk_led_output_complete(&s, true);
    assert(!s.busy);
    assert(nk_led_output_begin(&s, (const uint8_t (*)[192])expected, 9));
    drain(&s);
    assert(!memcmp(expected, hardware, sizeof expected));
}
static void static_rainbow_intervals(void)
{
    reset();
    config.keys[18].background = (nk_color_t){NK_COLOR_RANDOM, 0, 0, 0};
    config.keys[19].background = config.keys[18].background;
    config.keys[18].accent     = config.keys[18].background;
    tick(0);
    assert(random_calls == 3);
    nk_rgb_t first = frame[18], accent = light.accent[18];
    tick(59999);
    assert(random_calls == 3 && same(first, frame[18]));
    tick(60000);
    assert(random_calls == 4 && !same(first, frame[18]) && same(accent, light.accent[18]));
    first = frame[18];
    tick(60001);
    assert(random_calls == 4 && same(first, frame[18]));
    config.speeds[0] = 6;
    tick(60002);
    tick(120000);
    assert(random_calls == 5); /* Refresh uses real minutes, independently of generator speed. */
    config.static_rainbow_minutes = 0;
    tick(120001);
    first = frame[18];
    tick(3600000);
    assert(random_calls == 5 && same(first, frame[18]));
    config.static_rainbow_minutes = 60;
    tick(3600001);
    tick(7200000);
    assert(random_calls == 5);
    tick(7200001);
    assert(random_calls == 6);
    assert(!nk_lighting_set_static_interval(&light, 61));
    reset();
    light.now                  = UINT32_MAX - 29999;
    config.keys[18].background = (nk_color_t){NK_COLOR_RANDOM, 0, 0, 0};
    tick(light.now);
    first = frame[18];
    tick(30000);
    assert(random_calls == 2 && !same(first, frame[18]));
    reset();
    for (unsigned i = 0; i < NK_KEY_COUNT; ++i)
        if (nk_key_exists(i)) config.keys[i].background = (nk_color_t){NK_COLOR_RANDOM, 0, 0, 0};
    tick(0);
    assert(random_calls == 87);
    tick(60000);
    assert(random_calls == 88); /* One hardware seed per batch. */
}
static void wave_delays(void)
{
    const uint32_t end = 32768U * 64U;
    for (unsigned speed = 0; speed <= NK_SPEED_MAX; ++speed)
        for (unsigned delay = 0; delay <= NK_WAVE_DELAY_MAX; ++delay)
        {
            reset();
            config.speeds[0]          = (uint8_t)speed;
            config.wave_delay_seconds = (uint8_t)delay;
            config.keys[0].background = (nk_color_t){NK_COLOR_RAINBOW, 0, 0, 0};
            config.keys[16].background =
                (nk_color_t){NK_COLOR_RAINBOW | (NK_DIRECTION_LEFT << NK_DIRECTION_SHIFT), 0, 0, 0};
            tick(0);
            uint32_t active = 32768U >> speed;
            tick(active - 1);
            assert(!light.wave_wait);
            tick(active);
            if (!delay)
            {
                assert(light.wave_phase == 0 && !light.wave_wait);
                continue;
            }
            assert(light.wave_phase == end - 1 && light.wave_wait == delay * 64000U);
            assert(same(frame[0], frame[16]));
            tick(active + delay * 1000 - 1);
            assert(light.wave_phase == end - 1 && same(frame[0], frame[16]));
            tick(active + delay * 1000);
            assert(light.wave_phase == 0 && !light.wave_wait);
            tick((active + delay * 1000) * 1000U + 123);
            nk_lighting_t jumped = light;
            reset();
            config.speeds[0]          = (uint8_t)speed;
            config.wave_delay_seconds = (uint8_t)delay;
            tick(0);
            uint32_t last = (active + delay * 1000) * 1000U + 123;
            for (uint32_t c = 0; c < 1000; ++c)
            {
                assert(nk_lighting_set_speeds(&light, config.speeds, c * (active + delay * 1000) + active));
                assert(nk_lighting_set_speeds(&light, config.speeds, (c + 1) * (active + delay * 1000)));
            }
            assert(nk_lighting_set_speeds(&light, config.speeds, last));
            assert(light.wave_phase == jumped.wave_phase && light.wave_wait == jumped.wave_wait);
        }
    reset();
    config.wave_delay_seconds = 10;
    tick(0);
    tick(4096);
    uint32_t waiting = light.wave_wait;
    config.speeds[0] = 6;
    tick(4196);
    assert(light.wave_wait == waiting - 100 * 64U);
    tick(4296);
    assert(light.wave_wait == waiting - 200 * 64U); /* Pause uses real seconds. */
    config.wave_delay_seconds = 1;
    tick(4396);
    assert(light.wave_wait == 700 * 64U);
    config.wave_delay_seconds = 0;
    tick(4496);
    assert(!light.wave_wait && !light.wave_phase);
    tick(4497);
    assert(light.wave_phase > 0);
    assert(!nk_lighting_set_wave_delay(&light, 11, 4600) && light.now == 4497);
    reset();
    config.wave_delay_seconds = 10;
    tick(0);
    tick(4096);
    /* Only Wave pauses; background fields, physical observations, release fades,
     * Sniper and the real-time static-rainbow timer keep advancing. */
    config.keys[18].background.flags = NK_EFFECT_SNIPER << NK_EFFECT_SHIFT;
    rows[1]                          = 2;
    tick(4097);
    rows[1] = 0;
    tick(4098);
    tick(4177);
    assert(rgb(frame[17], 255, 0, 0) && light.wave_wait && light.wave_phase == end - 1);
    rows[1] = 4;
    tick(4200);
    rows[1] = 0;
    tick(4201);
    tick(5200);
    assert(!light.release_level[19] && light.wave_wait);
    reset();
    config.wave_delay_seconds = 2;
    light.now                 = UINT32_MAX - 1000;
    tick(light.now);
    tick(3095);
    assert(light.wave_wait == 128000U);
    tick(5095);
    assert(!light.wave_wait && !light.wave_phase);
}
/* A wave must leave the entire viewport before waiting, with no second band
 * wrapped onto the entry edge. Exercise the real clock and renderer together. */
static void finite_wave_cycles(void)
{
    static const unsigned entry[4] = {0, 16, 0, 85};
    static const unsigned exit[4]  = {16, 0, 85, 0};
    for (unsigned speed = 0; speed <= NK_SPEED_MAX; ++speed)
        for (unsigned direction = 0; direction < 4; ++direction)
            for (unsigned delay = 0; delay <= NK_WAVE_DELAY_MAX; ++delay)
            {
                reset();
                config.speeds[0]          = (uint8_t)speed;
                config.wave_delay_seconds = (uint8_t)delay;
                for (unsigned i = 0; i < NK_KEY_COUNT; ++i)
                {
                    config.keys[i].background = (nk_color_t){NK_EFFECT_WAVE << NK_EFFECT_SHIFT, 20, 40, 60};
                    config.keys[i].accent     = (nk_color_t){direction << NK_DIRECTION_SHIFT, 220, 100, 80};
                }
                const uint32_t active = 32768U >> speed;
                tick(0);
                for (unsigned i = 0; i < NK_KEY_COUNT; ++i)
                    if (nk_key_exists(i)) assert(rgb(frame[i], 20, 40, 60));
                unsigned peaks[NK_KEY_COUNT] = {0};
                bool falling[NK_KEY_COUNT]   = {0};
                for (unsigned step = 1; step <= 128; ++step)
                {
                    tick(active * step / 128);
                    /* Entry and exit are farther apart than the band width. */
                    assert(frame[entry[direction]].r == 20 || frame[exit[direction]].r == 20);
                    for (unsigned i = 0; i < NK_KEY_COUNT; ++i)
                    {
                        if (!nk_key_exists(i)) continue;
                        unsigned red = frame[i].r;
                        if (red < peaks[i]) falling[i] = true;
                        if (falling[i]) assert(red <= peaks[i]);
                        peaks[i] = red;
                    }
                }
                for (unsigned i = 0; i < NK_KEY_COUNT; ++i)
                    if (nk_key_exists(i)) assert(rgb(frame[i], 20, 40, 60) && falling[i]);
                if (delay)
                {
                    tick(active + delay * 1000 / 2);
                    for (unsigned i = 0; i < NK_KEY_COUNT; ++i)
                        if (nk_key_exists(i)) assert(rgb(frame[i], 20, 40, 60));
                }
                tick(active + delay * 1000);
                for (unsigned i = 0; i < NK_KEY_COUNT; ++i)
                    if (nk_key_exists(i)) assert(rgb(frame[i], 20, 40, 60));
                /* A new pass enters from the original edge, not the exit. */
                tick(active + delay * 1000 + active / 10);
                assert(frame[entry[direction]].r > 210);
                assert(rgb(frame[exit[direction]], 20, 40, 60));
            }
    /* A Wave over Dynamic rainbow removes only its accent during the pause. */
    reset();
    config.wave_delay_seconds        = 3;
    config.keys[18].background.flags = NK_COLOR_RAINBOW | (NK_EFFECT_WAVE << NK_EFFECT_SHIFT);
    tick(4096);
    nk_rgb_t wave_background         = frame[18];
    config.keys[18].background.flags = NK_COLOR_RAINBOW | (NK_EFFECT_SNIPER << NK_EFFECT_SHIFT);
    tick(4096);
    assert(same(wave_background, frame[18]));
}
/* Compare every directional background against a continuous reference clock,
 * including a Dynamic rainbow background underneath a paused Wave accent. */
static void rainbow_ignores_wave_delay(void)
{
    nk_key_colors_t background_keys[NK_KEY_COUNT];
    nk_rgb_t background_frame[NK_KEY_COUNT];
    for (unsigned speed = 0; speed <= NK_SPEED_MAX; ++speed)
        for (unsigned delay = 1; delay <= NK_WAVE_DELAY_MAX; ++delay)
        {
            reset();
            config.speeds[0]          = (uint8_t)speed;
            config.wave_delay_seconds = (uint8_t)delay;
            for (unsigned i = 0; i < NK_KEY_COUNT; ++i)
            {
                config.keys[i].background.flags = NK_COLOR_RAINBOW | (NK_EFFECT_SNIPER << NK_EFFECT_SHIFT) |
                                                  ((i % 4) << NK_DIRECTION_SHIFT);
            }
            memcpy(background_keys, config.keys, sizeof background_keys);
            config.keys[18].background.flags =
                (config.keys[18].background.flags & ~NK_EFFECT_MASK) | (NK_EFFECT_WAVE << NK_EFFECT_SHIFT);
            tick(0);
            nk_lighting_t continuous;
            nk_lighting_init(&continuous, NULL, NULL);
            assert(nk_lighting_set_speeds(&continuous, config.speeds, 0));
            const uint32_t active  = 32768U >> speed;
            uint32_t delta         = active / 4 < delay * 500U ? active / 4 : delay * 500U;
            const uint32_t times[] = {active, active + delta, active + delay * 1000U - 1,
                                      active + delay * 1000U, active + delay * 1000U + active / 4};
            nk_rgb_t first         = {0};
            for (unsigned step = 0; step < sizeof times / sizeof times[0]; ++step)
            {
                tick(times[step]);
                nk_lighting_update(&continuous, background_keys, rows, times[step], true);
                nk_lighting_frame(&continuous, background_keys, 255, background_frame);
                assert(light.generator_ticks == continuous.generator_ticks);
                for (unsigned i = 0; i < NK_KEY_COUNT; ++i)
                {
                    if (!nk_key_exists(i)) continue;
                    if (i != 18 || step < 4) assert(same(frame[i], background_frame[i]));
                }
                if (!step) first = frame[0];
                if (step == 1) assert(light.wave_wait && !same(first, frame[0]));
            }
            /* Editing or disabling Wave delay cannot reset the background phase. */
            uint32_t now              = times[4];
            config.wave_delay_seconds = 0;
            tick(now);
            assert(light.generator_ticks == continuous.generator_ticks);
            for (unsigned i = 0; i < NK_KEY_COUNT; ++i)
                if (nk_key_exists(i) && i != 18) assert(same(frame[i], background_frame[i]));
        }
}
int main(void)
{
    synchronized_generators();
    sniper_and_edges();
    reactive_random_and_flags();
    asynchronous_frames();
    static_rainbow_intervals();
    wave_delays();
    finite_wave_cycles();
    rainbow_ignores_wave_delay();
    puts(
        "Shared lighting, physical propagation, random stability, rollover and asynchronous LED output "
        "passed");
}
