#ifndef NANOKEY_MACRO_PLAYER_H
#define NANOKEY_MACRO_PLAYER_H
#include "protocol/nanokey_protocol.h"
#include "usb_hid.h"
/* send() queues a complete macro-owned key state merged by the caller with
 * physical keys. can_step is true only after preceding reports have drained. */
typedef bool (*nk_macro_send_t)(void *, const usb_hid_nkro_report_t *, uint16_t consumer);
typedef struct
{
    usb_hid_nkro_report_t keys;
    uint32_t revision, deadline;
    uint16_t index;
    int8_t active, requested;
    uint16_t previous_triggers, consumer;
    bool waiting, boundary, initialized;
} nk_macro_player_t;
typedef struct
{
    uint8_t previous_buttons, binding[3];
} nk_macro_triggers_t;
/* Latch normal/Fn/Shift at M-key down until release. Fn takes precedence. */
uint16_t nk_macro_triggers_update(nk_macro_triggers_t *, uint8_t buttons, bool fn, bool shift);
void nk_macro_player_init(nk_macro_player_t *);
void nk_macro_player_tick(nk_macro_player_t *, const nk_macro_t macros[NK_MACRO_SLOTS], uint32_t revision,
                          uint16_t triggers, uint32_t now, bool enabled, bool can_step, nk_macro_send_t send,
                          void *user);
#endif
