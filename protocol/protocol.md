# NanoKey management protocol v1

The authoritative constants, enums and codec are
[`nanokey_protocol.h`](nanokey_protocol.h) and
[`nanokey_protocol.c`](nanokey_protocol.c). Both firmware and the desktop app
compile these same files. No generated or manually copied protocol header is
needed. C structs are in-memory objects, not a wire ABI: use the codec to avoid
padding, alignment and byte-order differences between ARM and desktop targets.

## Transport

- USB VID/PID: `0483:572b`, centralized in the shared header and used by the
  board's `usb/usb_hid_config.h` and the app.
- Vendor HID collection: usage page `0xff00`, usage `1`, interface `3`.
- Interrupt OUT `0x04`: host requests. Interrupt IN `0x84`: firmware responses.
- One message is exactly **64 bytes**. There are no HID Report IDs.
- HIDAPI `hid_write()` needs a leading zero Report-ID byte, making its buffer
  65 bytes; that extra byte is not part of this protocol. Unnumbered input
  reports arrive as the 64-byte frame.

The app opens only the vendor collection, using normal shared HID access. It
does not claim the boot keyboard, NKRO or Consumer Control interfaces. The USB
transport remains reusable; command interpretation lives in `settings.c` and
`usb_management.c`, outside `usb/`.

## Frame

All multibyte integers are unsigned and little-endian. Unused payload bytes and
reserved bytes must be zero. USB already provides packet CRC/retry; this version
does not add an application checksum or fragmentation.

| Offset | Bytes | Meaning |
| --- | --- | --- |
| 0 | 2 | Magic: ASCII `NK` (`4e 4b`) |
| 2 | 1 | Protocol version: `1` |
| 3 | 1 | Command |
| 4 | 2 | Nonzero request sequence, echoed in the response |
| 6 | 1 | Message type: `0` request, `1` response, `2` event |
| 7 | 1 | Status: zero in requests; result in responses |
| 8 | 1 | Payload length, `0..54` |
| 9 | 1 | Reserved, zero |
| 10 | 54 | Payload, zero-padded |

The host uses one outstanding transaction at a time and matches both command
and sequence before accepting a response. It retries the identical frame after
one second, up to three total transmissions. A timeout ends the session and
disables editing until reconnection; queued edits are discarded.

Firmware retains the last valid request/response. Retrying that same command and
sequence returns the cached response without reapplying a setting or writing
flash. Reusing the last sequence with different data returns SEQUENCE_CONFLICT.
HELLO is a read-only exception: it always returns a fresh snapshot, allowing an
app to reopen without a physical USB reset. A new USB session clears the cache
and any pending transport response, while preserving current RAM settings.

Foreign magic and response frames received as OUT are ignored. Recognizable
requests with bad framing receive BAD_REQUEST; an unsupported protocol version
receives UNSUPPORTED_VERSION using the v1 response format. Failed validation
never changes settings.

## Commands

### `1`: HELLO

Request payload: empty. Response payload: 54 bytes.

| Payload offset | Bytes | Meaning |
| --- | --- | --- |
| 0 | 3 | Firmware major, minor, patch; defined in `firmware_version.h` |
| 3 | 1 | Current RAM brightness level |
| 4 | 1 | Last saved brightness level |
| 5 | 1 | Capabilities: bit 0 brightness, bit 1 explicit save, bit 2 per-key colors, bit 3 live status, bit 4 DFU entry, bit 5 macros, bit 6 lighting effects, bit 7 generator speeds |
| 6 | 1 | Active keyboard mode: `0` boot keyboard, `1` NKRO |
| 7 | 1 | Keyboard interface switch in progress: `0` or `1` |
| 8 | 20 | ASCII model name, zero-padded |
| 28 | 24 | ASCII MCU UID serial, fixed-width, no terminator required |
| 52 | 1 | Any unsaved configuration changes: `0` or `1` |
| 53 | 1 | Color/feature format: `5` (firmware 0.10.0); formerly `1`..`4` |

The desktop app sends HELLO after automatic discovery. It validates protocol,
payload length, capabilities, color format and brightness range before enabling controls. It then reads current and saved key colors and subscribes to status changes.
Per-key colors and mode in HELLO require firmware **0.3.0**. Brightness levels remain 1..10, defined in the shared header. Earlier
firmware has no management handler and cannot answer HELLO.

After recognition the app sends no heartbeat or periodic status requests.
OS-side device discovery and reads of already received HID reports continue to
detect removal. Normal USB/HID bus polling is independent of application traffic.

### `2`: SET_SETTING

Request payload: exactly 6 bytes.

| Payload offset | Bytes | Meaning |
| --- | --- | --- |
| 0 | 2 | Setting ID |
| 2 | 4 | New value |

Setting `1`, BRIGHTNESS, accepts levels **1..10** and keeps Nanokey's existing
level-to-PWM mapping. A valid change updates RAM and the next lighting refresh.
It does not write nonvolatile storage. Invalid IDs/values leave state unchanged.

The response contains the 3-byte settings snapshot below, including for an
unknown setting or out-of-range value. Invalid payload lengths return an empty
BAD_REQUEST response.

### `3`: SAVE_SETTINGS

Request payload: empty. This persists brightness and all background/accent color records as one complete configuration snapshot and returns a settings snapshot. Saved state changes
only after storage succeeds; a failure returns STORAGE_ERROR and retains the
previous saved configuration. The journal avoids rewriting an identical configuration and verifies the committed flash record before reporting success.

Closing the app or disconnecting USB does not implicitly save. Unsaved RAM values
remain until an MCU restart; restarting reloads the last saved configuration.
The existing Fn brightness shortcuts save only brightness alongside previously saved colors; they never implicitly save color previews.

### Settings snapshot

| Payload offset | Bytes | Meaning |
| --- | --- | --- |
| 0 | 1 | Current brightness |
| 1 | 1 | Last saved brightness |
| 2 | 1 | Dirty flag: `1` if brightness or any color differs from saved, otherwise `0` |

## Response statuses

| Value | Name | Meaning |
| --- | --- | --- |
| 0 | OK | Request completed |
| 1 | BAD_REQUEST | Bad frame, sequence zero, nonzero request status or wrong payload size |
| 2 | UNSUPPORTED_VERSION | Protocol version differs |
| 3 | UNKNOWN_COMMAND | Command not implemented |
| 4 | UNKNOWN_SETTING | Setting ID not implemented |
| 5 | OUT_OF_RANGE | Value outside its allowed range |
| 6 | STORAGE_ERROR | Nonvolatile write failed |
| 7 | SEQUENCE_CONFLICT | Last sequence reused with different request data |

The app displays errors and never reports a failed save as successful. A new
explicit save uses a new sequence; retries of one transaction reuse its sequence.

## Extension rules

Add setting IDs and capabilities to the shared header first. Keep payload parsing
strict, define validation and persistence behavior, and add firmware/client tests.
An incompatible frame layout requires a new protocol version. Boot/NKRO selection,
keyboard events and LED lock reports remain independent of this channel.

## Per-key colors (firmware 0.3.0)

A color is exactly four bytes: **flags, R, G, B**. Color formats 2 and 3 use the
following flags (format 1 supported Random only):

| Bits | Background | Accent |
| --- | --- | --- |
| 0 | Static rainbow (random RGB per key) | Random color |
| 1 | Dynamic rainbow background | Reserved, rejected |
| 2..4 | Effect: 0 Nanokey, 1 Wave, 2 Sniper; other values rejected | Reserved, rejected |
| 5..6 | Rainbow direction | Wave direction |
| 7 | Reserved, rejected | Reserved, rejected |

Directions are 0 left-to-right, 1 right-to-left, 2 top-to-bottom, 3 bottom-to-top.
Random and Rainbow cannot both be set. Random RGB bytes are ignored and
canonicalized to zero. Rainbow retains the underlying RGB; it is displayed again
when the flag is cleared. Effect and direction flags are retained independently
of the color source. A key has two such records:
background followed by accent. No compiler struct padding is placed on USB.

Indices are `row * 17 + column` in the existing 6x17 electrical matrix. There
are 102 slots and 87 physical keys. The shared `nk_key_exists()` mask rejects
writes to ghost positions; the photo-based app layout uses the same addresses.
Background is the idle color. Accent is used by the selected Nanokey, Wave or Sniper effect.
Global brightness scales both colors. Defaults are white background and red accent.
Static rainbow background is resolved on activation/edit or boot and refreshed
at the configured real-time interval (format 3). Random accent is resolved on
each new press and remains stable through the release fade.
The flash stores the random flag, not a sampled RGB result.

### `4`: GET_KEY_COLORS

Request: `[source, start_index, count]`, where source 0 reads current RAM and 1
reads saved state. Count is 1..6 and the requested range must fit 102 slots.
Response: `[source, start_index, count, global_dirty]` followed by `count` records
of 8 bytes each (background then accent). The app downloads both tables once
at recognition, then remains silent until an edit or a firmware event.

### `5`: SET_KEY_COLOR

Request: `[layer, flags, R, G, B, count, index0, ...]`, where layer 0 is background
and 1 is accent. Count is 1..48; payload length must be exactly `6+count`.
Every index and the color encoding are validated before any key in that packet
is changed. A larger selection is sent in multiple packets. The reply is the
3-byte settings snapshot. These commands change RAM immediately and never write
flash. SAVE_SETTINGS is queued only after every requested edit is acknowledged.

### `6`: GET_STATUS and mode events

Empty request. Response: `[keyboard_mode, switching]`, with mode 0 boot keyboard
or 1 NKRO. It also subscribes the active USB session to mode notifications.
HELLO already contains these same two fields for initial recognition.

A subsequent mode/switching change emits command 6 as message type 2 (event),
sequence 0, status 0 and the same two-byte payload. Notifications are coalesced
to current state under TX backpressure and do not consume the public USB event
FIFO. They are emitted only after subscription, not periodically. A USB session
reset clears subscription. The active mode changes only when the USB stack
completes its keyboard-interface handover.

## Persistent configuration

`settings_store.c` owns the existing 16 KiB region at `0x08030000`. It writes
versioned full snapshots with a generation counter, CRC32 and a final 8-byte
commit marker. Records alternate between two logical 8 KiB banks on the MCU's
single hardware flash bank; erase/write of the next bank leaves the previous
committed configuration intact. Identical configurations do not create a record.

The first load migrates brightness from the previous append-only store (whose
on-flash doublewords contain data before marker/invalid/id) and
initializes key colors to white/red. Initial migration writes to the opposite
logical bank from the newest legacy brightness record. New settings must use
this journal, not `nvWrite()`; the legacy format API remains for the existing
factory erase of the same region. Host tests inject failure at every doubleword
write during migration, append and rollover, and verify recovery on reload.

## DFU entry (firmware 0.4.0)

### `7`: ENTER_DFU

Request payload: empty. Response: OK with an empty payload. Any payload is
BAD_REQUEST and cannot arm DFU. HELLO capability bit 4 advertises support.
The foreground firmware stops consuming management requests after queuing the
response and enters the existing STM32 ROM bootloader only after all vendor IN
reports, including that response, are ACKed by the host. TX backpressure, suspend
or a transport fault postpone entry; a new USB session cancels the request.
An identical retry before entry is idempotent. No settings are saved implicitly;
RAM-only edits disappear on restart. The bootloader enumerates as `0483:df11`.
The desktop client waits for any outstanding transaction before sending this
command, disables editing during entry and waits for normal rediscovery after
the bootloader exits. The button is disabled on firmware without the capability.

Reset colors is a desktop action using SET_KEY_COLOR batches, not a flash erase:
it restores Nanokey on every physical key, RGB white background and RGB red
accent. Both flag bytes are cleared, removing Random/Rainbow and all effect and
direction overrides. Brightness and macros remain unchanged. It requires explicit
SAVE_SETTINGS for persistence.

## Macros (firmware 0.10.0 / format 5)

The computer owns the complete macro library. Only the definitions assigned to
M1/M2/M3 or their Fn/Shift combinations are transferred by Save settings.
Disabled/unassigned definitions remain on the computer. The keyboard contains
nine slots, at most one definition per
trigger. IDs must be unique and nonzero; an unused slot is entirely zero.

Each definition is encoded in 536 bytes, with no C ABI padding:

| Offset | Bytes | Meaning |
| --- | --- | --- |
| 0 | 4 | Persistent macro ID, little-endian |
| 4 | 16 | Printable ASCII name, zero-padded; all 16 bytes may be used |
| 20 | 1 | Trigger: 1..3 M1/M2/M3, 4..6 Fn+M1/M2/M3, 7..9 Shift+M1/M2/M3; 0 unused |
| 21 | 1 | Mode: 0 loop, 1 once, 2 continuous |
| 22 | 2 | Block count, 1..128 |
| 24 | 512 | Up to 128 four-byte blocks; unused blocks zero |

Each block contains action (byte), HID usage (byte), time in milliseconds
(little-endian uint16). Actions: **0 keyboard press, 1 keyboard release, 2 wait,
3 Consumer Control press, 4 Consumer Control release**. Keyboard actions use
Usage Page 0x07, usages 0x04..0xe7, including modifiers 0xe0..0xe7. Consumer actions
use Page 0x0c and accept Next track 0xb5, Previous track 0xb6, Stop 0xb7,
Play/Pause 0xcd, Mute 0xe2, Volume up 0xe9 and Volume down 0xea. Every press/release
has time zero. Wait has key zero and 1..65535 ms. System controls, Fn, macro
trigger keys and recursive macro calls are not actions.

The complete assigned set is nine encoded definitions (4824 bytes). Format 5
in HELLO advertises this layout. Previous formats used three definitions (1608
bytes); the current app leaves macro upload disabled on that older firmware,
while preserving its lighting controls and the local library.

- **8 GET_MACROS**: request `[source, offsetLE16, count]`, source 0 RAM / 1 saved,
  count 1..50. Response repeats the four request bytes followed by the data.
- **9 MACROS_BEGIN**: empty request/response. Starts/replaces a temporary upload.
- **10 MACROS_WRITE**: `[offsetLE16, count, bytes...]`, count 1..51. Offsets must
  be contiguous from zero; response empty. Normal identical-sequence retries are
  idempotent and do not append twice.
- **11 MACROS_COMMIT**: empty request. Requires all 4824 bytes and validates the
  entire set, including unique IDs/triggers, before replacing RAM definitions.
  Response is the three-byte settings snapshot. Playback is stopped on the next
  foreground iteration. Failed validation leaves existing definitions intact.

Commit does not write flash. The app sends Save settings only after successful
commit and all other pending previews. A new USB session discards partial upload.
The app reads current and saved sets once during recognition and remains silent
while idle. HELLO capability bit 5 advertises these commands.

A rising trigger runs Once once; Loop toggles with successive presses; Continuous
repeats while held and stops on release. One macro runs at a time; a new trigger
replaces the previous macro. Stops and iteration boundaries release macro-owned
keys; physically held keys are merged independently. USB playback waits for the
previous report to drain before proceeding, retries backpressure, and starts wait
blocks after preceding reports are acknowledged. Timing is a minimum delay plus
scan/transport latency. Session loss/suspend, transport switches and definition
replacement cancel playback. All macro-owned keyboard and Consumer states are
released on stop, cancellation, replacement and iteration boundaries. Boundary
releases use one endpoint at a time and wait through backpressure. A Consumer
press replaces the currently held Consumer usage; a release clears it only when
it matches. Both USB queues must drain before the next action or wait starts.
Bluetooth uses its existing keyboard and Consumer commands; physical validation
of this change is performed on USB.

A trigger is selected when the physical M key goes down and remains latched
until its release. Fn takes precedence over Shift when both are held. Changing
modifiers while holding M does not fire another assignment. Either Shift works;
physical Shift remains part of ordinary keyboard state. Fn suppresses physical
typing while held, but permits Fn-triggered macro output.

Flash schema 7 stores the same lighting prefix followed by nine 536-byte macro
slots, two speed bytes, static interval and Wave delay. The payload is 5645 bytes,
the committed record 5672 bytes. The existing 16 KiB region and alternating 8 KiB
logical banks remain; one full record fits per bank. Each changed explicit save
therefore rotates to the other bank. Identical configurations skip writes.
Schemas 1..6 load with their original colors, macros and settings; six additional
slots start empty. The first migration save commits in the opposite bank, leaving
the old record recoverable throughout interrupted writes. All write boundaries
are tested, including nine fully populated 128-block macros.

Journal scratch buffers occupy 11,320 bytes of RAM2 instead of large stack
copies. Decoders validate first and write directly only after success, with one
macro temporary at a time. The STM32 linker reserves 16 KiB for stack and emits
stack-usage reports. This synchronous journal API is foreground-only and
non-reentrant; scratch is filled before use and does not require startup zeroing.


## Lighting effects (firmware 0.6.0)

HELLO capability bit 6 and color format 2 advertise these flags. No new transport
commands are needed: GET_KEY_COLORS reads the complete flags and SET_KEY_COLOR
sets one complete layer record atomically for a selection. Hosts changing only a
color must preserve each key's unrelated effect/direction bits, grouping identical
resulting records into batches. The app does this for mixed selections too.

- **Nanokey**: the original reactive accent while held, followed by its release
  fade. The fade now follows elapsed time rather than main-loop frequency.
- **Rainbow**: background source, independent of the selected effect; four
  directions with a common clock (4096 ms per full-board cycle at 1×).
- **Wave**: a moving accent band over the background, using the same clock and
  physical coordinate field; four independent per-key direction choices.
- **Sniper**: a rising physical press on a Sniper key launches two fronts on its
  row, moving left/right at 12.5 key units/second. Every physical key on that row
  can receive them, including keys using Wave or Nanokey. Each pulse uses its
  origin's accent, including one sampled Random accent. It does not fire from
  macro playback. Background generators continue underneath. Pulse half-width is
  1 key unit with a half-key full-accent core, and lifetime is 1600 ms. Each key
  sees roughly 80 ms at full accent, with short fading shoulders. Strongest pulse wins; latest wins ties, including
  simultaneous detections in matrix scan order. Sixteen pulses are retained;
  a new one replaces the oldest if full.

All changes preview in RAM, share the existing explicit save/error response and
persist through the configuration journal. Generator speeds are configurable as described below. See [lighting.md](../lighting.md) for scheduling and driver details.


## Generator speeds (firmware 0.7.0)

HELLO capability bit 7 advertises speed support. Protocol version and color
format remain unchanged. Two settings apply globally:

| Setting ID | Meaning |
| --- | --- |
| 2 | Shared speed for Rainbow, Wave and Nanokey |
| 3 | Independent speed for Sniper pulses |

Use SET_SETTING with the existing `[setting_id:u16, value:u32]` request and
three-byte settings response. Values 0..6 mean **1/8×, 1/4×, 1/2×, 1×, 2×, 4×,
8×**; default is 3 (1×). Other values are OUT_OF_RANGE without changing RAM.
Changes preview immediately and use the existing explicit SAVE_SETTINGS and
storage-error response. Fn brightness saves do not persist pending speed edits.
Reset colors keeps both speed choices, brightness and macros unchanged.

Command **12 GET_SPEEDS** has an empty request and a four-byte response:
`[current_shared, current_sniper, saved_shared, saved_sniper]`. Nonempty requests
are BAD_REQUEST. The app reads this once during recognition on capable firmware;
there is no idle polling. Unsupported older firmware keeps speed controls disabled.

Directional signals use normalized physical coordinates over the complete board.
Left-to-right uses x; right-to-left uses `65535-x`. Top-to-bottom uses y;
bottom-to-top uses `65535-y`. All use the same advancing phase, without separate
start times. Opposite directions reach their destination edges together; both
axes complete their cycle in the same period. At 1× the period is 4096 ms;
multiply/divide the rate by the selected power of two. Wave's cycle includes
complete entry and exit, as described under Wave delay.
Speed changes advance to the change boundary at the old rate, then continue at
the new rate, preserving generator phase and positions of active Sniper pulses.

The canonical configuration retains its 2425-byte schema-3 prefix and appends
`[shared_speed:u8, sniper_speed:u8]`. Schema 4 still fits three 2456-byte records
per 8 KiB bank, preserving the existing wear leveling and commit strategy. All
previous formats migrate to 1×; interrupted migration is tested at every write.


## Static and dynamic rainbow (firmware 0.8.0 / color format 3)

Background flag bit 0 selects **Static rainbow**: independent saturated random
colors retained between refreshes. Bit 1 selects **Dynamic rainbow**: the moving
directional field. They are mutually exclusive. Clearing both restores RGB
selection. Accent bit 0 remains random-on-press; periodic refresh never changes
accent colors. Dynamic rainbow keeps its own direction in background bits 5..6;
Wave direction remains in the accent flags.

Setting **4 STATIC_INTERVAL** uses SET_SETTING's existing u16 ID/u32 value and
three-byte settings response. Values are real minutes **0..60**, where 0 means
Off and 1 is the default. Generator speed does not scale this timer. A change
restarts its countdown; Off retains cached static colors until reactivation or
restart. Invalid values are OUT_OF_RANGE and leave settings unchanged.

Command **13 GET_STATIC_INTERVAL** has an empty request and a two-byte response:
`[current_minutes, saved_minutes]`. Nonempty requests are BAD_REQUEST. Color
format 3 in HELLO advertises support without changing the report envelope. The
app reads it once during discovery. Old formats 1/2 keep interval editing disabled.

Each periodic batch samples hardware randomness once and uses a bounded integer
PRNG to select a new hue for every static background. There are no per-key tasks,
allocations or flash writes during refresh; inactive USB lighting skips sampling.

Schema 5 appends one interval byte to the existing 2427-byte schema-4 prefix.
Records remain 2456 bytes, three per bank. Schema 4 retains both speed values;
all older schemas receive a default interval of one minute. Explicit Save
settings persists the interval with the full configuration. Fn brightness saves
and Reset colors do not implicitly save or change the interval.


## Wave delay (firmware 0.9.0 / color format 4)

Color format 4 in HELLO advertises Wave-delay support; the per-key flag encoding
is unchanged. Setting **5 WAVE_DELAY** uses SET_SETTING's existing u16 ID/u32
value and three-byte settings response. Values are **0..10 real seconds**,
default 0. Invalid values return OUT_OF_RANGE without changing RAM.

Command **14 GET_WAVE_DELAY** takes an empty request and returns two bytes:
`[current_seconds, saved_seconds]`. Nonempty requests return BAD_REQUEST. The app
reads this once during discovery; older firmware keeps the delay slider disabled.

Since firmware 0.9.2 the delay applies exclusively to Wave. Wave enters from
outside the board and exits completely before pausing; it never wraps its tail
to the entry edge. Its active cycle, including entry and exit, is 4096 virtual
ms at 1×. During the pause Wave contributes no accent. Dynamic rainbow uses a
separate continuous clock and keeps moving, including on Wave keys. Wave's four
directions pause and resume together; the four background directions remain
synchronized independently. Speed changes preserve both phases and do not scale
the pause. Nanokey release fades, Sniper pulses, Static rainbow refresh, key scanning
and USB service continue during the pause. Changing the delay during a pause
preserves the elapsed pause; reducing it below the time already spent resumes
immediately. Zero restores continuous cycling.

Schema 6 appends one delay byte to the 2428-byte schema-5 prefix, retaining
2456-byte records and three records per 8 KiB logical bank. Schemas 1..5 migrate
with zero delay and retain their existing settings. Explicit Save settings
persists the delay with the complete configuration; Reset colors and Fn
brightness saves preserve it. Interrupted migration is tested at every write.


Firmware 0.9.2 renames the former CYCLE_DELAY/GET_CYCLE_DELAY symbols to
WAVE_DELAY/GET_WAVE_DELAY. Wire setting ID 5, command ID 14, the saved byte offset,
color format 4 and journal schema 6 remain compatible; existing delay values now
apply only to Wave. Editing Wave delay cannot change the background clock.
