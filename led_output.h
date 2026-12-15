#ifndef NANOKEY_LED_OUTPUT_H
#define NANOKEY_LED_OUTPUT_H
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#define NK_LED_DRIVERS 2U
#define NK_LED_REGISTERS 192U
/* start() borrows bytes until complete(), and must not invoke complete synchronously.
 * begin() is called only from the main loop, complete() only from I2C callbacks.
 * busy becomes false only after the last callback; active/tx remain immutable in flight. */
typedef bool (*nk_led_start_fn)(void *, unsigned driver, const uint8_t *, unsigned);
typedef struct
{
    uint8_t active[2][192], sent[2][192], tx[17];
    bool valid[2][12];
    atomic_bool busy, failed;
    int step;
    uint32_t started;
    nk_led_start_fn start;
    void *user;
} nk_led_output_t;
void nk_led_output_init(nk_led_output_t *, nk_led_start_fn, void *);
bool nk_led_output_begin(nk_led_output_t *, const uint8_t frame[2][192], uint32_t now);
void nk_led_output_complete(nk_led_output_t *, bool success);
/* Call with I2C interrupts disabled and the peripheral stopped. */
void nk_led_output_invalidate(nk_led_output_t *);
#endif
