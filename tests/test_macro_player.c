#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "macro_player.h"
static bool available = true;
static unsigned count;
static uint16_t consumers[100];
static usb_hid_nkro_report_t reports[100];
static bool send(void *user, const usb_hid_nkro_report_t *keys, uint16_t consumer)
{
    (void)user;
    if (!available) return false;
    assert(count < 100);
    consumers[count] = consumer;
    reports[count++] = *keys;
    return true;
}
static bool pressed(unsigned i, unsigned key)
{
    return key >= 0xe0 ? (reports[i].modifiers & (1U << (key % 8))) != 0
                       : (reports[i].keys[key / 8] & (1U << (key % 8))) != 0;
}
static nk_macro_t sample(unsigned trigger, unsigned mode)
{
    nk_macro_t m = {0};
    m.id         = trigger;
    memcpy(m.name, "Test", 4);
    m.trigger  = trigger;
    m.mode     = mode;
    m.count    = 4;
    m.steps[0] = (nk_macro_step_t){NK_MACRO_PRESS, 4, 0};
    m.steps[1] = (nk_macro_step_t){NK_MACRO_WAIT, 0, 500};
    m.steps[2] = (nk_macro_step_t){NK_MACRO_RELEASE, 4, 0};
    m.steps[3] = (nk_macro_step_t){NK_MACRO_PRESS, 5, 0};
    return m;
}
static void tick(nk_macro_player_t *p, nk_macro_t *m, unsigned t, uint32_t now, bool enabled, bool ready)
{
    nk_macro_player_tick(p, m, 1, t, now, enabled, ready, send, NULL);
}
static void once_timing_backpressure_and_cleanup(void)
{
    nk_macro_t macros[NK_MACRO_SLOTS] = {sample(1, NK_MACRO_ONCE)};
    nk_macro_player_t p;
    nk_macro_player_init(&p);
    count = 0;
    tick(&p, macros, 1, 100, true, true);
    assert(count == 0);
    available = false;
    tick(&p, macros, 0, 101, true, true);
    assert(!p.index && !count);
    available = true;
    tick(&p, macros, 0, 102, true, true);
    assert(count == 1 && pressed(0, 4));
    tick(&p, macros, 0, 200, true, false);
    assert(!p.waiting);
    tick(&p, macros, 0, 300, true, true);
    assert(p.waiting && p.deadline == 800);
    tick(&p, macros, 0, 799, true, true);
    assert(count == 1);
    tick(&p, macros, 0, 800, true, true);
    assert(count == 2 && !pressed(1, 4));
    tick(&p, macros, 0, 801, true, true);
    assert(count == 3 && pressed(2, 5));
    tick(&p, macros, 0, 802, true, true);
    tick(&p, macros, 0, 803, true, false);
    assert(count == 3);
    tick(&p, macros, 0, 804, true, true);
    assert(count == 4 && !pressed(3, 5) && p.active < 0);
}
static void modes_replacement_and_disconnect(void)
{
    nk_macro_t macros[NK_MACRO_SLOTS] = {sample(1, NK_MACRO_LOOP), sample(2, NK_MACRO_CONTINUOUS),
                                         sample(3, NK_MACRO_ONCE)};
    nk_macro_player_t p;
    nk_macro_player_init(&p);
    count = 0;
    tick(&p, macros, 1, 0, true, true);
    tick(&p, macros, 0, 1, true, true);
    assert(pressed(0, 4));
    tick(&p, macros, 1, 2, true, false);
    assert(p.boundary && p.requested < 0);
    tick(&p, macros, 0, 3, true, true);
    assert(count == 2 && !pressed(1, 4) && p.active < 0);
    tick(&p, macros, 2, 4, true, true);
    tick(&p, macros, 2, 5, true, true);
    assert(pressed(2, 4));
    tick(&p, macros, 0, 6, true, true);
    assert(count == 4 && !pressed(3, 4) && p.active < 0);
    tick(&p, macros, 1, 7, true, true);
    tick(&p, macros, 0, 8, true, true);
    tick(&p, macros, 4, 9, true, true);
    assert(!pressed(5, 4) && p.active == 2);
    tick(&p, macros, 0, 10, true, true);
    assert(pressed(6, 4));
    tick(&p, macros, 0, 11, false, true);
    assert(!pressed(7, 4) && p.active < 0);
    /* Revision changes stop active macros before new definitions are used. */
    tick(&p, macros, 1, 12, true, true);
    tick(&p, macros, 0, 13, true, true);
    nk_macro_player_tick(&p, macros, 2, 0, 14, true, true, send, NULL);
    assert(p.active < 0 && !pressed(9, 4));
}
static void wraparound_and_modifiers(void)
{
    nk_macro_t macros[NK_MACRO_SLOTS] = {sample(1, NK_MACRO_ONCE)};
    macros[0].steps[0].key            = 0xe1;
    nk_macro_player_t p;
    nk_macro_player_init(&p);
    count = 0;
    tick(&p, macros, 1, UINT32_MAX - 10, true, true);
    tick(&p, macros, 0, UINT32_MAX - 9, true, true);
    assert(pressed(0, 0xe1));
    tick(&p, macros, 0, UINT32_MAX - 8, true, true);
    tick(&p, macros, 0, 490, true, true);
    assert(count == 1);
    tick(&p, macros, 0, 491, true, true);
    assert(count == 2);
}
static void ctrl_a_chord_with_explicit_waits(void)
{
    nk_macro_t macros[NK_MACRO_SLOTS] = {0};
    nk_macro_t *m                     = &macros[0];
    m->id                             = 42;
    m->trigger                        = NK_MACRO_M1;
    m->mode                           = NK_MACRO_ONCE;
    m->count                          = 6;
    m->steps[0]                       = (nk_macro_step_t){NK_MACRO_PRESS, 0xe0, 0};
    m->steps[1]                       = (nk_macro_step_t){NK_MACRO_WAIT, 0, 100};
    m->steps[2]                       = (nk_macro_step_t){NK_MACRO_PRESS, 4, 0};
    m->steps[3]                       = (nk_macro_step_t){NK_MACRO_WAIT, 0, 100};
    m->steps[4]                       = (nk_macro_step_t){NK_MACRO_RELEASE, 4, 0};
    m->steps[5]                       = (nk_macro_step_t){NK_MACRO_RELEASE, 0xe0, 0};
    nk_macro_player_t p;
    nk_macro_player_init(&p);
    count = 0;
    tick(&p, macros, 1, 0, true, true);
    tick(&p, macros, 0, 1, true, true);
    assert(count == 1 && pressed(0, 0xe0) && !pressed(0, 4));
    tick(&p, macros, 0, 2, true, true);
    tick(&p, macros, 0, 101, true, true);
    assert(count == 1);
    tick(&p, macros, 0, 102, true, true);
    assert(count == 2 && pressed(1, 0xe0) && pressed(1, 4));
    tick(&p, macros, 0, 103, true, true);
    tick(&p, macros, 0, 202, true, true);
    assert(count == 2);
    tick(&p, macros, 0, 203, true, true);
    assert(count == 3 && pressed(2, 0xe0) && !pressed(2, 4));
    tick(&p, macros, 0, 204, true, true);
    assert(count == 4 && !pressed(3, 0xe0) && !pressed(3, 4));
}
static void extended_triggers_and_consumer_cleanup(void)
{
    nk_macro_triggers_t triggers = {0};
    for (unsigned group = 0; group < 3; ++group)
        for (unsigned key = 0; key < 3; ++key)
        {
            unsigned expected = 1U << (group * 3 + key);
            assert(nk_macro_triggers_update(&triggers, 1U << key, group == 1, group == 2) == expected);
            /* Modifier changes on a held M key do not trigger another binding. */
            assert(nk_macro_triggers_update(&triggers, 1U << key, group != 1, group != 2) == expected);
            assert(!nk_macro_triggers_update(&triggers, 0, true, true));
        }
    assert(nk_macro_triggers_update(&triggers, 7, true, true) == 0x38); /* Fn wins over Shift. */
    nk_macro_t macros[NK_MACRO_SLOTS] = {0};
    nk_macro_t *m                     = &macros[8];
    *m                                = sample(NK_MACRO_SHIFT_M3, NK_MACRO_ONCE);
    m->steps[1]                       = (nk_macro_step_t){NK_MACRO_CONSUMER_PRESS, NK_MEDIA_VOLUME_UP, 0};
    m->steps[2]                       = (nk_macro_step_t){NK_MACRO_WAIT, 0, 1000};
    m->count                          = 3;
    nk_macro_player_t p;
    nk_macro_player_init(&p);
    count     = 0;
    available = true;
    tick(&p, macros, 1U << 8, 0, true, true);
    tick(&p, macros, 1U << 8, 1, true, true);
    assert(count == 1 && pressed(0, 4) && !consumers[0]);
    available = false;
    tick(&p, macros, 1U << 8, 2, true, true);
    assert(count == 1 && p.index == 1 && !p.consumer);
    available = true;
    tick(&p, macros, 1U << 8, 3, true, true);
    assert(count == 2 && pressed(1, 4) && consumers[1] == NK_MEDIA_VOLUME_UP);
    tick(&p, macros, 1U << 8, 4, true, true);
    tick(&p, macros, 0, 5, false, false); /* Disconnect waits for transport readiness. */
    assert(p.consumer && count == 2);
    tick(&p, macros, 0, 6, false, true);
    assert(count == 3 && !pressed(2, 4) && consumers[2] == NK_MEDIA_VOLUME_UP && p.boundary);
    available = false;
    tick(&p, macros, 0, 7, false, true);
    assert(count == 3 && p.consumer == NK_MEDIA_VOLUME_UP);
    available = true;
    tick(&p, macros, 0, 8, false, true);
    assert(count == 4 && !consumers[3] && !p.consumer && p.active < 0);
    /* Explicit consumer release is distinct from Right Alt (keyboard usage E2). */
    m->count    = 3;
    m->steps[0] = (nk_macro_step_t){NK_MACRO_CONSUMER_PRESS, NK_MEDIA_MUTE, 0};
    m->steps[1] = (nk_macro_step_t){NK_MACRO_CONSUMER_RELEASE, NK_MEDIA_MUTE, 0};
    m->steps[2] = (nk_macro_step_t){NK_MACRO_PRESS, 0xe2, 0};
    assert(nk_macros_valid(macros));
    nk_macro_player_init(&p);
    count = 0;
    for (unsigned t = 0; t < 4; ++t) tick(&p, macros, 1U << 8, t, true, true);
    assert(count == 3 && consumers[0] == NK_MEDIA_MUTE && !consumers[1] && pressed(2, 0xe2));
    m->steps[0].key = 0xe3;
    assert(!nk_macros_valid(macros));
}
int main(void)
{
    once_timing_backpressure_and_cleanup();
    modes_replacement_and_disconnect();
    wraparound_and_modifiers();
    ctrl_a_chord_with_explicit_waits();
    extended_triggers_and_consumer_cleanup();
    puts("Macro timing, backpressure, modes, trigger replacement, modifiers and releases passed");
}
