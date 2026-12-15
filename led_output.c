#include "led_output.h"

#include <string.h>
void nk_led_output_init(nk_led_output_t *s, nk_led_start_fn start, void *user)
{
    memset(s, 0, sizeof *s);
    atomic_init(&s->busy, false);
    atomic_init(&s->failed, false);
    s->start = start;
    s->user  = user;
}
void nk_led_output_invalidate(nk_led_output_t *s)
{
    s->busy   = false;
    s->failed = false;
    memset(s->valid, 0, sizeof s->valid);
}
static bool dirty(const nk_led_output_t *s, unsigned driver, unsigned chunk)
{
    return !s->valid[driver][chunk] ||
           memcmp(s->active[driver] + chunk * 16, s->sent[driver] + chunk * 16, 16);
}
static void next(nk_led_output_t *s)
{
    /* 13 steps per chip: select PWM page, then twelve 16-byte bursts.
     * Same register auto-increment contract as the SNLED27351 driver in QMK.
     * No I2C work is done for an unchanged chunk (or a completely unchanged chip). */
    while (++s->step < 26)
    {
        unsigned driver = (unsigned)s->step / 13, part = (unsigned)s->step % 13;
        if (!part)
        {
            bool changed = false;
            for (unsigned c = 0; c < 12; ++c) changed |= dirty(s, driver, c);
            if (!changed)
            {
                s->step += 12;
                continue;
            }
            s->tx[0] = 0xfd;
            s->tx[1] = 1;
        }
        else
        {
            unsigned chunk = part - 1;
            if (!dirty(s, driver, chunk)) continue;
            s->tx[0] = (uint8_t)(chunk * 16);
            memcpy(s->tx + 1, s->active[driver] + chunk * 16, 16);
        }
        if (!s->start(s->user, driver, s->tx, part ? 17 : 2))
        {
            memset(s->valid, 0, sizeof s->valid);
            s->failed = true;
            s->busy   = false;
        }
        return;
    }
    s->busy = false;
}
bool nk_led_output_begin(nk_led_output_t *s, const uint8_t frame[2][192], uint32_t now)
{
    if (s->busy || s->failed) return false;
    memcpy(s->active, frame, sizeof s->active);
    s->started = now;
    s->step    = -1;
    s->busy    = true;
    next(s);
    return true;
}
void nk_led_output_complete(nk_led_output_t *s, bool success)
{
    if (!s->busy) return;
    if (!success)
    {
        memset(s->valid, 0, sizeof s->valid);
        s->failed = true;
        s->busy   = false;
        return;
    }
    unsigned driver = (unsigned)s->step / 13, part = (unsigned)s->step % 13;
    if (part)
    {
        unsigned chunk = part - 1;
        memcpy(s->sent[driver] + chunk * 16, s->tx + 1, 16);
        s->valid[driver][chunk] = true;
    }
    next(s);
}
