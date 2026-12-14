#include "macro_player.h"

#include <string.h>
void nk_macro_player_init(nk_macro_player_t *p)
{
    memset(p, 0, sizeof *p);
    p->active = p->requested = -1;
}
static bool neutral(const usb_hid_nkro_report_t *keys)
{
    if (keys->modifiers) return false;
    for (unsigned i = 0; i < sizeof keys->keys; ++i)
        if (keys->keys[i]) return false;
    return true;
}
void nk_macro_player_tick(nk_macro_player_t *p, const nk_macro_t macros[NK_MACRO_SLOTS], uint32_t revision,
                          uint8_t triggers, uint32_t now, bool enabled, bool can_step, nk_macro_send_t send,
                          void *user)
{
    uint8_t rising       = triggers & (uint8_t)~p->previous_triggers;
    p->previous_triggers = triggers;
    bool changed         = p->initialized && p->revision != revision;
    p->initialized       = true;
    p->revision          = revision;
    if (!enabled || changed)
    {
        p->requested = -1;
        p->boundary  = true;
    }
    else
    {
        for (unsigned i = 0; i < NK_MACRO_SLOTS; ++i)
        {
            const nk_macro_t *m = &macros[i];
            if (!m->id || !m->trigger) continue;
            if (rising & (1U << (m->trigger - 1)))
            {
                p->requested =
                    ((p->boundary ? p->requested : p->active) == (int)i && m->mode == NK_MACRO_LOOP)
                        ? -1
                        : (int8_t)i;
                p->boundary = true;
            }
        }
        int target = p->boundary ? p->requested : p->active;
        if (target >= 0 && macros[target].mode == NK_MACRO_CONTINUOUS &&
            !(triggers & (1U << (macros[target].trigger - 1))))
        {
            p->requested = -1;
            p->boundary  = true;
        }
    }
    if (!can_step || !send) return;
    if (p->boundary)
    {
        usb_hid_nkro_report_t released = {0};
        if (!neutral(&p->keys) && !send(user, &released)) return;
        p->keys     = released;
        p->active   = p->requested;
        p->index    = 0;
        p->waiting  = false;
        p->boundary = false;
        /* A boundary release must be observed before a new macro presses keys. */
        return;
    }
    if (p->active < 0) return;
    const nk_macro_t *m = &macros[p->active];
    if (p->waiting)
    {
        if ((int32_t)(now - p->deadline) < 0) return;
        p->waiting = false;
        ++p->index;
    }
    if (p->index >= m->count)
    {
        p->requested = m->mode == NK_MACRO_ONCE ? -1 : p->active;
        p->boundary  = true;
        return;
    }
    const nk_macro_step_t *b = &m->steps[p->index];
    if (b->action == NK_MACRO_WAIT)
    {
        p->deadline = now + b->time_ms;
        p->waiting  = true;
        return;
    }
    usb_hid_nkro_report_t next = p->keys;
    uint8_t *byte              = b->key >= 0xe0 ? &next.modifiers : &next.keys[b->key / 8];
    uint8_t bit                = (uint8_t)(1U << (b->key % 8));
    if (b->action == NK_MACRO_PRESS)
        *byte |= bit;
    else
        *byte &= (uint8_t)~bit;
    if (!send(user, &next)) return;
    p->keys = next;
    ++p->index;
}
