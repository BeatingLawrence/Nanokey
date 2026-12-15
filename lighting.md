# Lighting architecture

The key configuration remains eight bytes. The shared protocol defines color
sources, effect IDs and independent Rainbow/Wave directions in the two flag
bytes. The firmware and Qt app use the same definitions. No per-key timers,
allocations, floating-point calculations or independent animation tasks exist.

`key_lighting.c` observes the physical key matrix every scan, caches static and
Random colors, records release times and starts bounded Sniper pulses on rising
edges. Random hue sampling happens only on activation/color edits, and on each
new physical press for a Random accent. Changing effect/direction metadata does
not resample a Random color. All keys are observed before rendering, so a pulse
is visible to receivers regardless of their matrix traversal order. Short
presses between two LED frames are retained.

Two continuous virtual clocks count in eighths of a millisecond: one drives the
four directional background fields (including Rainbow) and Nanokey fades, and
one drives Sniper. Wave has a separate bounded phase and pause counter. Rates
0..6 are 1/8× through 8×, in powers of two;
rate 3 is the default 1×. A speed change first integrates elapsed real time at the
old rate, then switches rate without resetting phase, fades or active pulses.
The continuous clocks use unsigned subtraction and power-of-two wrapping.

Each phase completes one cycle every 4096 virtual ms, including Wave entry and
exit. Background fields run continuously; only the Wave clock pauses. Physical centers are normalized to 0..65535 separately on each axis.
Directional fields use x, 65535-x, y and 65535-y. Each clock feeds all four
mirrored directions; no separate per-direction counters can drift apart.
Rainbow wraps the hue field; Wave measures a signed distance to its finite band.
Opposite directions are exact spatial mirrors, so destination edges are reached
simultaneously; horizontal and vertical Wave bands leave the board together. Normalization
is generated with the geometry rather than divided at render time.

Rainbow converts the field to a saturated integer RGB hue; Wave derives a
triangular accent band. Nanokey uses a small lookup table matching the original
release curve, one step every 16 virtual ms. Sniper uses its independent clock:
12.5 key units/virtual second, half-key full-accent core, one-key half-width,
1600 virtual ms lifetime. At 1× each key reaches full accent for about 80 ms.
The renderer composites the base effect, then the winning pulse, then global
brightness. Work is bounded by 87 keys and 16 pulses. Tick subtraction handles
32-bit timer rollover. Pulse state is cleared on inactive USB links.

`app/layouts/k8-pro.json` is the geometry source. Run
`python3 tools/generate_key_geometry.py` after editing it; the test suite checks
that `key_geometry.inc` matches. Centers use eighth-key units, accounting for
stagger, key widths and the navigation-cluster gap. Ghost matrix slots never
emit, receive or transmit LED updates.

## Scheduling and I2C output

The USB loop continues to scan at a nominal 1 ms interval (Bluetooth retains its
existing 12 ms interval). LED rendering has a maximum rate of 100 Hz, independent
of key scanning and USB service. Animation math and LED callbacks are optimized
even in Debug builds (with debug symbols); the scan wait sleeps until interrupts
instead of spinning. Link loss bypasses the renderer's interval so a
black frame is queued immediately; all bootloader paths also disable MATRIX_ENA
and stop I2C before entering ROM. Visibility on the LEDs is limited by the bus
transfer already in flight plus the next black frame.

`setLed()` only changes the latest pending register image. `led_output.c` takes
an immutable snapshot and sends changed 16-register PWM chunks through HAL I2C
interrupt mode. I2C completion callbacks chain
the next chunk without waiting for another scan. USB IRQ priority is higher than
I2C. Unchanged chunks generate no traffic. If a render arrives during a transfer,
only the latest pending image is retained; there is no growing frame queue.
The active transfer buffer is never modified before completion. C11 atomic flags
publish completion between the IRQ and foreground contexts.

Two SNLED27351-compatible drivers each expose 192 PWM registers. Register
initialization remains board-specific in `ledmatrix.c`. Auto-increment burst
writes replace the old 261 synchronous per-channel transactions; each changed
chip receives a PWM page selection followed by up to twelve 16-byte chunks.
This transfer contract is documented by the upstream
[QMK SNLED27351 driver](https://github.com/qmk/qmk_firmware/blob/master/drivers/led/snled27351.c).
The old per-key green/red/blue order no longer determines transaction order;
register addresses in `ledconf` still determine the channel mapping. Hardware
validation is required when changing driver initialization or transfer format.

A transfer error invalidates the sent-image cache. A 50 ms frame timeout also
stops/reinitializes I2C. Retries wait 100 ms and resend the complete image. Errors
never spin in an IRQ or stall keyboard scanning. No effect assumes every
intermediate frame reached the hardware; positions derive from elapsed time.

## Persistence and tests

Schema 7 stores nine macro slots plus the lighting controls in a 5645-byte
payload and 5672-byte record, one record per 8 KiB logical bank. The existing
16 KiB alternating-bank journal remains. Schemas 1..6 migrate with their three
macro slots preserved and six new empty slots. Older schemas default missing
intervals to one minute and Wave delay to zero.
Old RGB/Random flags map directly to the Nanokey effect, preserving brightness,
colors and assigned macros, with both speeds initialized to 1×. A migration save targets the other bank and commits
only after the full record is written. Host tests inject interruption at every
doubleword and verify recovery to an old or completely new snapshot.

The lighting tests cover shared phases, all four directions, physical spacing,
reactive fade, short presses, Sniper emitters/receivers/overlap/capacity, timer
rollover, Random stability and transfer-buffer lifetime, dirty writes and error
recovery. Qt tests cover mixed selections, layer-specific validation, explicit
save ordering, reset behavior and compatibility with color-format-1 firmware.


## Static rainbow refresh

Background RANDOM flags are presented as Static rainbow. They cache one saturated
RGB per physical key between refreshes. A shared real-time counter advances with
the existing clock observation, independently of generator speed. Off disables
refresh; otherwise the period is 1..60 real minutes (default 1). Changing the
interval resets the counter. Timer rollover and long foreground gaps use unsigned
arithmetic with bounded reduction before addition.

At expiry a single hardware RNG sample seeds the integer per-key PRNG batch.
Only static backgrounds are resampled. Manual RGB, dynamic rainbow, accents,
effect bindings and directions keep their state. The cache is updated during
normal scanning; no task, queue or allocation is added. Inactive USB lighting
skips sampling. Periodic refresh never writes settings or sends USB events.


## Wave delay

Wave delay is 0..10 real seconds, default zero. Wave alone uses a bounded phase
in 1/64 virtual-tick units, with one full cycle per 4096 virtual ms at 1×. Its
finite band moves from one half-width before the entry edge to one half-width
beyond the exit edge, so both endpoints contain zero Wave accent on every key.
The cycle includes entry, traversal and complete exit; Effects speed scales its
active duration. During the pause only the background remains on Wave keys.
Dynamic rainbow keeps moving, including underneath a paused Wave; its four
directional fields use the continuous generator clock. Sniper overlays remain
independent. Wave's four mirrored directions share phase and pause state.

A speed change advances both clocks to the boundary at the old rate; it never
stretches the remaining Wave pause. Changing or disabling Wave delay cannot
reset or pause the continuous background phase. Wave's clock skips arbitrary
full cycles in constant work, with no sleeps, allocations or per-key clocks.
Nanokey, Sniper, Static rainbow refresh, scanning and USB continue during pauses.
Changing a pause preserves time already spent, with immediate restart if the
new duration is shorter than that time.

Tests cover all seven speeds and eleven delays, boundaries, long gaps, rate
edits, reactive effects and timer wrap. Wave tests check one pass per key,
complete exit before waiting, no accent wrapped to the opposite edge and
re-entry from the original side. A continuous reference renderer verifies all
four Rainbow directions through Wave pauses and edits, including mixed
Rainbow/Wave keys. Firmware 0.9.2 changes only semantics and naming; the saved
byte, setting ID, command ID, configuration size and journal schema are unchanged.
