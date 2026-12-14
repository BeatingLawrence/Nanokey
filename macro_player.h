#ifndef NANOKEY_MACRO_PLAYER_H
#define NANOKEY_MACRO_PLAYER_H
#include "protocol/nanokey_protocol.h"
#include "usb_hid.h"
/* send() queues a complete macro-owned key state merged by the caller with
 * physical keys. can_step is true only after preceding reports have drained. */
typedef bool (*nk_macro_send_t)(void *, const usb_hid_nkro_report_t *);
typedef struct
{
    usb_hid_nkro_report_t keys;
    uint32_t revision, deadline;
    uint16_t index;
    int8_t active, requested;
    uint8_t previous_triggers;
    bool waiting, boundary, initialized;
} nk_macro_player_t;
void nk_macro_player_init(nk_macro_player_t *);
void nk_macro_player_tick(nk_macro_player_t *, const nk_macro_t macros[NK_MACRO_SLOTS], uint32_t revision,
                          uint8_t triggers, uint32_t now, bool enabled, bool can_step, nk_macro_send_t send,
                          void *user);
#endif
