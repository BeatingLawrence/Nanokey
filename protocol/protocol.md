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
| 5 | 1 | Capabilities: bit 0 brightness, bit 1 explicit save, bit 2 per-key colors, bit 3 live status, bit 4 DFU entry, bit 5 macros |
| 6 | 1 | Active keyboard mode: `0` boot keyboard, `1` NKRO |
| 7 | 1 | Keyboard interface switch in progress: `0` or `1` |
| 8 | 20 | ASCII model name, zero-padded |
| 28 | 24 | ASCII MCU UID serial, fixed-width, no terminator required |
| 52 | 1 | Any unsaved configuration changes: `0` or `1` |
| 53 | 1 | Color encoding version: `1` |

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

A color is exactly four bytes: **flags, R, G, B**. Flag bit 0 means random;
all other flag bits are reserved and currently rejected. In random mode the RGB
bytes are ignored and canonicalized to zero. A key has two such records:
background followed by accent. No compiler struct padding is placed on USB.

Indices are `row * 17 + column` in the existing 6x17 electrical matrix. There
are 102 slots and 87 physical keys. The shared `nk_key_exists()` mask rejects
writes to ghost positions; the photo-based app layout uses the same addresses.
Background is the idle color. Accent is used by the existing press/fade effect.
Global brightness scales both colors. Defaults are white background and red accent.
Random background is resolved once on activation/edit or boot; random accent
is resolved on each new press and remains stable through the release fade.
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
it sets every physical key to flags=0, RGB white background and RGB red accent,
leaves brightness unchanged and requires explicit SAVE_SETTINGS for persistence.

## Macros (firmware 0.5.0)

The computer owns the complete macro library. Only the definitions assigned to
M1/M2/M3 are transferred by Save settings. Disabled/unassigned definitions remain
on the computer. The keyboard contains three slots, at most one definition per
trigger. IDs must be unique and nonzero; an unused slot is entirely zero.

Each definition is encoded in 536 bytes, with no C ABI padding:

| Offset | Bytes | Meaning |
| --- | --- | --- |
| 0 | 4 | Persistent macro ID, little-endian |
| 4 | 16 | Printable ASCII name, zero-padded; all 16 bytes may be used |
| 20 | 1 | Trigger: 1 M1, 2 M2, 3 M3 (0 only for an unused slot) |
| 21 | 1 | Mode: 0 loop, 1 once, 2 continuous |
| 22 | 2 | Block count, 1..128 |
| 24 | 512 | Up to 128 four-byte blocks; unused blocks zero |

Each block contains action (byte), Keyboard/Keypad HID usage (byte), time in
milliseconds (little-endian uint16). Actions: 0 press, 1 release, 2 wait.
Press/release require usage 0x04..0xe7 and time zero. Wait requires key zero and
1..65535 ms. Consumer/system reports, Fn, M1/M2/M3 and recursive macro calls are
not macro actions. Modifiers use ordinary HID usages 0xe0..0xe7.

The complete assigned set is three encoded definitions (1608 bytes).

- **8 GET_MACROS**: request `[source, offsetLE16, count]`, source 0 RAM / 1 saved,
  count 1..50. Response repeats the four request bytes followed by the data.
- **9 MACROS_BEGIN**: empty request/response. Starts/replaces a temporary upload.
- **10 MACROS_WRITE**: `[offsetLE16, count, bytes...]`, count 1..51. Offsets must
  be contiguous from zero; response empty. Normal identical-sequence retries are
  idempotent and do not append twice.
- **11 MACROS_COMMIT**: empty request. Requires all 1608 bytes and validates the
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
scan/transport latency. Fn suppression, USB session loss/suspend, transport
switches and definition replacement cancel playback. Bluetooth uses the existing
six-key transport and its existing delivery behavior.

Flash schema 2 stores lighting plus assigned macros (2425-byte payload, 2456-byte
committed record, three records per 8 KiB logical bank). Schema 1 color/brightness
records are read and migrated with empty macro slots; the first schema 2 write
uses the opposite logical bank. Both old brightness-only and schema 1 recovery
are tested under interrupted writes. The settings region remains 16 KiB.
