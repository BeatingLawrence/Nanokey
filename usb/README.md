# USB HID module for STM32L432

> This copy is integrated into Nanokey. See [INTEGRATION.md](INTEGRATION.md)
> for board and build details. Demonstration sections refer to the separate
> usb_stack_stm32 project, not the Nanokey firmware.

This directory contains the reusable USB module. The usb/HID core uses C11 and
the C library; the peripheral adapter uses **HAL PCD**. It has no dependency on
the demonstration `firmware.c`, keyboard matrix code, the ST USBD middleware,
or TinyUSB. There is one device instance per MCU, no dynamic allocation, and
no blocking waits in USB callbacks.

## Files to integrate

Compile these three source files and add this directory to the include path:

- `usb_hid.c`: usb/HID requests, control transfers, device state, events and queues.
- `usb_hid_descriptors.c`: USB descriptors and HID report descriptors.
- `usb_hid_stm32_pcd.c`: endpoint operations and callbacks through HAL PCD.

Copy all headers as well. Applications include `usb_hid.h` and
`usb_hid_stm32_pcd.h`. `usb_hid_port.h` and `usb_hid_descriptors.h` are internal.
Configure VID/PID, strings, declared current and queue sizes in
`usb_hid_config.h` or through compiler definitions. Strings use at most
63 ASCII characters. A serial string may also be a fixed-size persistent array
populated before initialization, as in the Nanokey integration. Replace the
demonstration VID/PID and serial for the target product.

The adapter and PMA allocation target **STM32L432xx USB FS with 1 KiB PMA**.
For other families, adapt the HAL headers and PMA/FIFO resources while keeping
the core and descriptors.

Enable `HAL_PCD_MODULE_ENABLED` and compile ST's `stm32l4xx_hal_pcd.c`,
`stm32l4xx_hal_pcd_ex.c` and `stm32l4xx_ll_usb.c`. The included HAL requires
two EP0 fixes; [HAL_PCD_NOTES.md](HAL_PCD_NOTES.md) documents the patch,
its exact base files and its build-time compatibility checks.

The validated base is **STM32L4 HAL 1.13.5**, with **CMSIS Device STM32L4 1.7.4**.
A missing/incompatible patched header causes a compilation error. Replacing
only the patched HAL source causes an undefined-symbol error at link time.

## Board requirements

Before starting the module:

1. Enable VDDUSB and provide an accurate 48 MHz USB peripheral clock.
2. Configure PA11/PA12 for USB FS, without GPIO pull-ups or pull-downs.
3. Initialize a `PCD_HandleTypeDef` using `HAL_PCD_Init()` with at least five
   hardware endpoints, Full Speed, and LPM/low-power disabled.
4. Configure and enable `USB_IRQn`.
5. Keep `HAL_GetTick()` running during USB suspend. Its 32-bit wraparound is supported.

The standalone demonstration initializes PCD in `Core/Src/main.c`.
`HAL_PCD_MspInit()` configures **HSI48 with CRS synchronized to USB SOF**,
GPIO and the interrupt. The adapter assigns PMA through `HAL_PCDEx_PMAConfig()`;
do not duplicate that assignment in CubeMX-generated code.

The adapter owns the `HAL_PCD_*Callback` implementations.
Keep `USE_HAL_PCD_REGISTER_CALLBACKS=0` and exclude callbacks from other USB
middleware. The peripheral and PCD handle must belong exclusively to this module.
Route the interrupt through the adapter wrapper:

```c
#include "usb_hid.h"
#include "usb_hid_stm32_pcd.h"

extern PCD_HandleTypeDef hpcd_USB_FS; /* Already initialized by HAL_PCD_Init(). */

void application_usb_start(void)
{
    usb_hid_config_t config = usb_hid_default_config();
    config.read_vbus = board_usb_vbus_present; /* bool function(void *user) */
    config.user = NULL;
    if (!usb_hid_stm32_pcd_init(&hpcd_USB_FS, &config)) {
        /* Handle invalid configuration or initialization failure. */
    }
}

void USB_IRQHandler(void)
{
    usb_hid_stm32_pcd_irq_handler(&hpcd_USB_FS);
}

void application_poll(void)
{
    usb_hid_poll(HAL_GetTick()); /* Ideally every millisecond. */
}
```

Call application APIs from the foreground. Shared operations preserve PRIMASK
and exclude interrupts; an application with multiple tasks must serialize its
foreground calls. No user callback runs from the USB ISR. Read status, events,
errors and LEDs through the API. The module does not enter STOP or change board
clocks automatically. The application owns power management and must preserve
the time base and VBUS sensing. **Remote wakeup is not implemented.**

## Keyboard, LEDs and consumer controls

The device exposes four HID interfaces without Report IDs:

| Interface | Endpoint | Report |
| --- | --- | --- |
| 0, Boot Keyboard | `0x81` IN, interrupt 1 ms | 8 bytes: modifiers, zero, six usages |
| 1, Consumer Control | `0x82` IN, interrupt 1 ms | One 16-bit little-endian usage on page `0x0c` |
| 2, NKRO Keyboard | `0x83` IN, interrupt 1 ms | 29 bytes: modifiers and a 28-byte bitmap |
| 3, Vendor messages | `0x84` IN and `0x04` OUT, interrupt 1 ms | 64 bytes in each direction |

Interface 0 uses the eight-byte format in both Boot and Report protocols.
Interface 2 is Report-only and does not advertise the Boot subclass.
The core handles `GET/SET_PROTOCOL` on the boot interface, `GET/SET_IDLE`,
`GET_REPORT`, `SET_REPORT(Output)`, endpoint status/halt, and alternate setting zero.

Both keyboard interfaces receive LED output through EP0 and share the same
state. `status.leds` contains Num Lock, Caps Lock, Scroll Lock, Compose and Kana
in bits 0..4. Unsupported requests receive STALL; a subsequent SETUP recovers.
Control transfers support 64-byte packetization, short packets and terminating ZLPs.

Provide the complete physical keyboard state through the unified API:

```c
usb_hid_nkro_report_t keys = {0};
usb_hid_key_set(&keys, 0x04, true); /* A */
usb_hid_key_set(&keys, 0xe1, true); /* Left Shift */
/* Add all other pressed keys, including more than six. */
usb_hid_result_t result = usb_hid_send_keys(&keys);
/* Retain/retry the event if result != USB_HID_OK. */
```

The module chooses the active interface. NKRO sends every key bit. Boot converts
the state into six usages; more than six ordinary keys become six `0x01`
ErrorRollOver usages while preserving modifiers. Usage `0x04..0xdf` maps to
bit `usage % 8` in `keys[usage / 8]`; the first four bitmap bits are constant
zero padding. Modifier usages `0xe0..0xe7` occupy `modifiers`.
`usb_hid_key_set()` validates arguments and handles modifiers too.
An all-zero report releases every key.

The legacy `usb_hid_send_keyboard()` API also routes through the selected
interface, so it cannot produce duplicate keyboard events. It accepts at most
six ordinary keys. Boot error usages `1..3` cannot be represented in the NKRO
bitmap and return `USB_HID_INVALID_ARGUMENT` in NKRO mode. Use the complete-state
API for rollover handling.

Accepted reports are copied into bounded FIFOs. A FIFO includes the report
in flight; a hardware ACK removes it. `USB_HID_QUEUE_FULL` and `USB_HID_NOT_READY`
do not accept the event. The caller must retain it or deliberately keep only
the latest physical state. Press/release order is preserved for accepted reports,
including when they overlap an idle report. Matrix scanning, debounce, mapping
and the caller's retry/loss policy remain application responsibilities.

Consumer Control accepts usages `0..0x03ff`. Send zero separately to release a
control. Constants cover play/pause, volume, mute, stop and track navigation:

```c
usb_hid_send_consumer(USB_HID_CONSUMER_PLAY_PAUSE);
/* After this event is accepted, send the release as a separate event. */
usb_hid_send_consumer(USB_HID_CONSUMER_RELEASE);
```

Check each return value and retain/retry each event before advancing.

### Automatic NKRO selection and boot fallback

The device initially sends keys on interface 0. NKRO becomes available after:

1. The host finishes reading the complete interface 2 Report Descriptor,
   including its control status OUT. Partial/aborted reads do not qualify.
2. The host ACKs a neutral NKRO report on `0x83`, proving it polls that interface.
3. The boot interface is in Report protocol, its default.
   `SET_PROTOCOL(0)` explicitly selects the boot fallback.

HID has no explicit NKRO-support confirmation. Descriptor completion plus a
neutral interrupt report ACK are the observations used here; they do not prove
a host application has already processed an event. A host ignoring NKRO leaves
the probe pending and continues using boot. The probe never triggers the TX watchdog.

During handover, the module finishes accepted reports on the old interface,
sends a release if needed, and waits for its ACK before sending keys on the new
interface. If the last ACKed state and all pending states are neutral, those
packets can be cancelled without waiting, allowing hosts that poll only NKRO.
The new interface then receives the latest accepted state. The old interface
stays silent, including idle reports; its `GET_REPORT` remains released.

The reverse switch follows the same release rule. If keys were held, the host
must continue polling the old endpoint until release completes. A USB reset
immediately restores the default boot mode.

`keyboard_mode`, `keyboard_switching` and `nkro_available` expose the selection.
Keyboard APIs return `USB_HID_NOT_READY` during handover. Consumer controls and
vendor messages operate independently. `keyboard_pending` counts the active
keyboard FIFO; `nkro_pending` also includes the neutral probe.
Suspend/resume preserves the mode. Reset/deconfiguration/detach invalidate report
queues; `status.session` changes so callers can resynchronize current state.

## Event getter

`usb_hid_get_event()` returns the oldest unread `usb_hid_event_t`:

```c
usb_hid_event_t event;
while (usb_hid_get_event(&event)) {
    switch (event) {
        case USB_HID_EVENT_ENUMERATED:
            /* A host has configured this USB device. */
            break;
        case USB_HID_EVENT_DISCONNECTED:
            /* The previously enumerated session has ended. */
            break;
        default:
            break;
    }
}
```

The getter writes the argument **only when returning true**, consuming that one
event. An empty/uninitialized queue or a NULL argument returns false without
modifying output. NULL never consumes an event.

| Event | Trigger |
| --- | --- |
| `USB_HID_EVENT_ENUMERATED` | A previously unconfigured session completes `SET_CONFIGURATION(1)` and its status ACK |
| `USB_HID_EVENT_DISCONNECTED` | A configured session is lost through VBUS loss, USB reset, deconfiguration, shutdown or local recovery |
| `USB_HID_EVENT_VBUS_ABSENT` | Physical sensing initially reports absence or changes to absent |
| `USB_HID_EVENT_VBUS_PRESENT` | Physical sensing initially reports presence or changes to present |
| `USB_HID_EVENT_SWITCH_TO_NKRO` | Keyboard handover actually completes |
| `USB_HID_EVENT_SWITCH_TO_BOOT_KEYBOARD` | Handover completes back to boot, or reset/deconfiguration/detach restores boot from NKRO |

Repeated observations of the same state do not duplicate events. The initial
boot default is not a switch. Reapplying configuration 1 to an already configured
session does not report a new host, although it can reset keyboard mode.
Suspend/resume does not emit a disconnection/reconnection pair.

VBUS and host-session events are separate: a charger can provide VBUS without
enumerating. When configured NKRO loses VBUS, the order is VBUS_ABSENT,
DISCONNECTED, then SWITCH_TO_BOOT_KEYBOARD. With no `read_vbus` callback, the
module assumes power for operation but emits no physical VBUS observations.
A physical host disconnect that leaves VBUS present cannot always be distinguished
from suspend; the API does not invent a disconnect from inactivity alone.

The FIFO holds **64 events** by default. `USB_HID_EVENT_QUEUE_DEPTH` can be set
from 1 to 64. If full, it drops the oldest unread event and retains the newest;
`status.events_lost` counts overwritten events, and `events_pending` gives the
current count. After overflow, use `usb_hid_get_status()` to resynchronize state.
Events remain readable across bus reset, shutdown and reconfiguration. A fresh
`usb_hid_init()` clears the FIFO/counter and, with sensing enabled, reports the
initial VBUS level. Poll/drain events regularly in foreground.

## Raw custom message transport

Interface 3 is a vendor HID application collection, Usage Page `0xff00`,
Usage `1`, independent of keyboard/consumer collections. A configuration GUI
can use the OS HID driver and a library such as HIDAPI without a CDC serial port.
Linux may require device permissions/a udev rule; host access policy belongs
to the host application.

**The module implements transport only.** Each message is an opaque 64-byte
report. All bytes belong to the application. No opcode, Report ID, length prefix,
sequence number, application checksum, fragmentation, automatic reply or settings
protocol is added. Nanokey and its app will define any such fields and behavior.

```c
usb_hid_message_t request;
if (usb_hid_receive_message(&request) == USB_HID_OK) {
    /* Interpret the request in application firmware. */
}

usb_hid_message_t response = {0};
/* Populate the report according to the application's protocol. */
usb_hid_result_t result = usb_hid_send_message(&response);
/* Retain/retry response if result != USB_HID_OK. */
```

Both APIs are nonblocking and copy reports. An accepted send returns
`USB_HID_OK`; a full TX FIFO returns `USB_HID_QUEUE_FULL`. Empty RX returns
`USB_HID_QUEUE_EMPTY` without touching the buffer. Suspend or an unconfigured
device returns `USB_HID_NOT_READY`. Keyboard handover does not stop this channel.
`message_tx_pending` and `message_rx_pending` expose queue counts.

TX uses `USB_HID_QUEUE_DEPTH`, default 8. RX uses `USB_HID_MESSAGE_RX_DEPTH`,
default 4. A full RX FIFO leaves interrupt OUT in NAK until the caller frees a
slot: accepted reports are not overwritten. The host handles normal USB retries.
Only complete 64-byte reports are delivered. Short interrupt reports are discarded
and counted in `message_rx_errors`.

EP0 also supports 64-byte `SET_REPORT(Output)` for host APIs using control
transfers. The core reserves RX capacity before data reception and publishes the
report after the status IN ACK. If no capacity is available it returns STALL;
the host application must handle/retry the failed transfer. Aborted control
requests are not published. `GET_REPORT(Input/Output)` reads a snapshot without
consuming either FIFO. Use interrupt IN/OUT for the message stream.

The vendor collection supports no Feature reports, Boot protocol or periodic
idle reports. `SET_IDLE(0)` succeeds; nonzero durations receive STALL.
Suspend/resume preserves reports. Reset, deconfiguration and detach invalidate
them. Halt recovery preserves queued TX reports against stale completions; an
in-flight OUT transfer may be cancelled during pipe recovery. A USB ACK confirms
bus delivery, not application processing of a setting.

### Host API and echo test

With HIDAPI, select **VID/PID plus Usage Page `0xff00`, Usage `1`**, not a
keyboard collection. With Python's `hidapi` package:

```python
device.write(b'\x00' + payload_64_bytes)
reply = bytes(device.read(64, 2000))
```

HIDAPI requires the leading zero as its Report ID parameter for unnumbered
reports. That byte is not included in the 64 bytes on USB. `read()` returns
64 bytes without that prefix.

The standalone `firmware.c` demonstration echoes reports unchanged. It retains
a pending reply if TX is full and discards it on a session change. This demo
is outside the reusable module and can be disabled with
`-DUSB_DEMO_MESSAGE_ECHO=OFF`. With `hidapi` installed in the Python environment:

```sh
python3 tools/hid_echo.py --count 32
```

A native macOS test requires no Python dependencies:

```sh
clang -std=c11 -Wall -Wextra -Werror tools/hid_echo_macos.c \
  -framework IOKit -framework CoreFoundation -o /tmp/hid_echo_macos
/tmp/hid_echo_macos 256 1
/tmp/hid_echo_macos 1024 8
```

Arguments select report count and burst size, maximum 8. The native test targets
the demo vendor collection (`0xfeca:0xfeca`), checks every byte and report order,
and never opens keyboard collections. IOKit takes Report ID as a separate
argument, without HIDAPI's prefix. These tests send no settings commands.

## Connection, enumeration and errors

`read_vbus` must read connector VBUS through appropriate board sensing, not the
MCU supply, which may remain powered from battery/debugger. VBUS absence removes
the pull-up and produces `USB_HID_DISCONNECTED`. Presence reconnects and waits
for host reset. With a NULL callback, `vbus_sensing` is false and physical unplug
cannot reliably be distinguished from suspend.

States are Disconnected, Attached, Default, Addressed and Configured.
Suspended is a separate condition preserving state/queues.
`usb_hid_ready()` requires Configured, not suspended, and no transport fault.
Address/configuration changes commit after the control status IN ACK.

Default policy:

- 5 seconds to enumerate. With no USB reset, report `ERROR_NO_HOST` without
  repeated reconnects: this can be a charger or a cable without data.
- After a reset, incomplete enumeration reports `ERROR_ENUMERATION_TIMEOUT`.
- 1 second for a control transfer.
- The IN watchdog is disabled by default. Hosts may ignore optional interfaces.
  Queues remain bounded without disrupting other interfaces. Enable
  `transmit_timeout_ms` only when the host is expected to poll queued reports.
  The neutral NKRO probe is always excluded.
- Up to two reconnect attempts for failed enumeration, blocked transmission or
  fatal PMA errors, with a one-second delay and at least 20 ms detached.
  USB resets do not reset this retry budget.

Timeouts are configurable; zero disables the corresponding timeout.
Suspend freezes deadlines. `error_count` and `bus_error_count` aid diagnostics.
Normal CRC/bit errors rely on USB retries. `status.error` clears after successful
configuration. `usb_hid_reconnect(now)` requests explicit recovery;
`usb_hid_shutdown()` disconnects and prevents automatic reconnects.

## Standalone demonstration and validation

From the `usb_stack_stm32` project root:

```sh
cmake -S . -B build/usb-hid-debug -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build/usb-hid-debug
cmake --build build/usb-hid-debug --target flash
```

The compiler is found on PATH. Override it with
`-DARM_GNU_TOOLCHAIN_PREFIX=/path/to/bin/arm-none-eabi-`.
The build produces `firmware.elf`, `firmware.bin` and `firmware.hex`.
The optional `flash` target requires OpenOCD: it builds the current ELF,
downloads it through ST-LINK, verifies flash and restarts the board.

Five seconds after configuration, the demo types `usb hid demo` plus Enter once
per session. It uses the unified state API and therefore exercises the selected
keyboard interface. It also sends one Volume Up per MCU boot: neutral consumer
report, wait for ACK, press, wait for ACK and 100 ms hold, then release.
A reconfiguration after the press does not repeat the command. The delay lets
the host's HID event consumer attach before the first key edge. B1 is not used.
The LED stays on when Configured and blinks on errors.

`-DUSB_DEMO_TYPE_SEQUENCE=OFF` disables typing.
`-DUSB_DEMO_CONSUMER_ON_STARTUP=OFF` disables Volume Up.
`-DUSB_DEMO_MESSAGE_ECHO=OFF` disables the vendor echo, which otherwise sends
nothing unsolicited. These options affect the demo only.

For a real board input wired to connector VBUS, for example PA0:

```sh
cmake -S . -B build/usb-hid-vbus -G Ninja \
  -DUSB_DEMO_VBUS_PORT=GPIOA -DUSB_DEMO_VBUS_PIN=GPIO_PIN_0
```

Both GPIO options must be defined. They configure an input but do not replace
the physical sensing circuit. Do not select USB data pins or other assigned pins.

Host tests:

```sh
cmake -S tests -B build/host-tests -G Ninja
cmake --build build/host-tests
ctest --test-dir build/host-tests --output-on-failure
```

Tests cover descriptors, multi-packet strings/ZLPs, HID requests, FIFOs, idle,
LEDs, halt, cancelled/completed control requests, reset, suspend/resume, VBUS,
timeouts/retries and clock wraparound/stale foreground samples. NKRO tests cover
more than six keys, boot rollover, host detection, mutually exclusive keyboard
delivery and handover with full queues. Vendor tests cover simultaneous IN/OUT,
NAK backpressure, EP0 reservations, malformed reports and stale completions.
Event tests cover one-shot retrieval, unchanged output on failure, initial VBUS,
enumeration ACK timing, mode-change timing, disconnect/suspend distinction,
64-entry FIFO wrap/overflow and recovery. Missing/incompatible HAL patch builds
are tested as expected failures.

The PCD model reproduces toggle bits, CTR and PMA. IRQ functions and the patch
marker are extracted from the actual bundled HAL; endpoint APIs are simulated.
Separate tests exercise the real typing-independent consumer startup and echo
demo policies. AddressSanitizer and UBSan are enabled.

Physical tests on NUCLEO-L432KC/macOS, December 6, 2026, USB revision 1.01:
flash matched the binary; NKRO was active with drained queues, 26 demo key events
and three consumer reports. The inactive boot keyboard sent no reports during
the typing sequence. Large chords and the reverse switch were model-tested.

Physical vendor tests on December 12, 2026, USB revision 1.02: verified CLI flash
and exact readback; 256 sequential plus 1024 burst reports echoed unchanged and
in order on `0x04/0x84`. Another 32 reports used EP0 `SET_REPORT(Output)` with
vendor IN replies. Queues drained with no observed vendor RX/USB errors.
The event API was added after those physical tests and is covered by host tests.

Host tests do not certify electrical behavior. Also validate Windows/Linux,
BIOS/UEFI as required, LEDs, battery-powered unplug, suspend/resume and power-only
ports on the final board. When regenerating CubeMX code preserve the USB clock,
IRQ wrapper and HAL compatibility patch.

References: [HID 1.11](https://www.usb.org/sites/default/files/hid1_11.pdf),
[HIDAPI](https://github.com/libusb/hidapi/blob/master/hidapi/hidapi.h),
[Windows HID collections](https://learn.microsoft.com/en-us/windows-hardware/drivers/hid/top-level-collections),
[RM0394](https://www.st.com/resource/en/reference_manual/rm0394-stm32l41xxx42xxx43xxx44xxx45xxx46xxx-advanced-armbased-32bit-mcus-stmicroelectronics.pdf),
[ST AN4879](https://www.st.com/resource/en/application_note/an4879-introduction-to-usb-hardware-and-pcb-guidelines-using-stm32-mcus-stmicroelectronics.pdf).
