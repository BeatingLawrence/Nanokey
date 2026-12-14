# USB integration in Nanokey

The `usb` directory contains the reusable transport: its three source files and
headers come from `usb_stack_stm32`. `usb_hid_config.h` selects Nanokey's identity.
VID/PID remain `0483:572b`, the product is `Nanokey K8 Pro`, and its serial number
is constructed from the MCU's 96-bit UID before USB initialization.

PCD is initialized in `main.c`; `usbInit()` in `hal.c` connects the module.
`USB_IRQHandler()` forwards to `usb_hid_stm32_pcd_irq_handler()`.
The two EP0 fixes are applied to this project's HAL. Preserve
[hal_pcd_ep0.patch](hal_pcd_ep0.patch) when regenerating or upgrading the driver.
Patch revision **v1** is validated against **STM32L4 HAL 1.13.5**.
CMSIS Device STM32L4 is **1.7.4** and is not modified. Component identifiers and
original file hashes are recorded in the patch and [HAL_PCD_NOTES.md](HAL_PCD_NOTES.md).
A HAL header without the marker causes `#error`; a HAL source without
`USB_HID_HAL_PCD_EP0_Patch_v1_Required` causes a linker error. This requirement
does not depend on an optional definition in the calling firmware.

USB uses HSI48 with CRS synchronized to SOF. The CPU and RNG use separate clocks.
`hal.c` senses VBUS through PB1, an active-low input on the K8 Pro, previously
named BATPOW. Its polarity follows `USB_POWER_SENSE_PIN B1` and
`USB_POWER_CONNECTED_LEVEL 0` in the
[Keychron firmware](https://raw.githubusercontent.com/Keychron/qmk_firmware/bluetooth_playground/keyboards/keychron/k8_pro/config.h).
This signal also prevents critical-battery shutdown while USB supplies power.

`keyboard_reports.c` scans the entire matrix: USB receives the full NKRO state,
while Bluetooth retains its six-key report. Modifiers are collected even after
the sixth key; custom keycodes are excluded from HID usages.
`usb_keyboard.c` avoids resending accepted states on every scan, resynchronizes
after a new session and retries the current state after NOT_READY/QUEUE_FULL.
Rejected intermediate states are intentionally lossy at the caller.
Fn handling and Bluetooth mode send a released USB keyboard state.

The USB/Bluetooth selector is sampled during operation. With VBUS present, USB
remains enumerated in Bluetooth mode so the custom channel remains accessible;
keys are routed to the selected transport. Leaving Bluetooth also sends a release
to the BT module. Caps Lock is read from the selected transport.
`usb_hid_poll()` runs on every main-loop iteration.

In USB mode, key backlighting is black unless the current USB state is
`USB_HID_CONFIGURED`. It therefore stays off before enumeration or on a charger,
turns off after reset, deconfiguration, detach or enumeration failure, and restores
the normal effect and selected brightness after successful enumeration. Bluetooth
lighting is independent of USB enumeration. Suspend preserves the enumeration state but now turns off key backlighting
and the Caps Lock indicator, including when host standby power keeps VBUS high.
Resume restores lighting without requiring a new configuration. Boot/NKRO handovers do
not affect lighting, and Esc uses the same normal effect as the other keys.
The LED drivers remain awake while black PWM values are written, preserving
configuration and avoiding I2C accesses to sleeping drivers.
This policy has been compiled, flashed and read back successfully. Visual
verification of unplug/re-enumeration lighting behavior is still pending.

## Transport events

The calling firmware can drain the shared 64-element event FIFO:

```c
usb_hid_event_t event;
while (usb_hid_get_event(&event)) {
    /* Handle the event in application code. */
}
```

The getter returns true and consumes one event only when an unread event exists.
Otherwise it returns false and leaves the supplied variable unchanged.
Passing NULL also returns false without consuming anything.
The enum includes enumeration, disconnection, VBUS absent/present, and completed
switches to NKRO or the boot keyboard. Enumeration is reported after the host
ACKs SET_CONFIGURATION(1); mode changes are reported after handover completes.

VBUS events use the PB1 sensing callback, including its initial level at init.
Suspend is not a disconnection. A disconnection event means loss of a configured
session, including bus reset, deconfiguration and local shutdown/recovery.
Events survive those transitions until read; initialization clears the FIFO.
If the caller leaves more than 64 unread events, the oldest event is replaced;
`usb_hid_get_status()` exposes `events_pending` and `events_lost`.
Nanokey currently leaves these events available for future application handlers.
The temporary Esc mode indicator and its event consumer have been removed;
Esc follows the normal key lighting effect. NKRO selection and transport events
remain enabled in the USB module.
See [README.md](README.md) for the full API contract.

## Custom messages and application features

The vendor HID IN/OUT channel carries fixed 64-byte messages through the module
APIs. `usb_management.c` consumes these messages in foreground and dispatches the
shared application protocol to `settings.c`. It handles one request at a time,
retains replies under TX backpressure and clears exchange state on a new USB
session. HELLO, SET_SETTING(BRIGHTNESS), SAVE_SETTINGS, GET_KEY_COLORS,
SET_KEY_COLOR, GET_STATUS, ENTER_DFU and transactional macro commands are implemented; the
wire format is documented in [protocol.md](../protocol/protocol.md). The Qt app
lives in [app/](../app/README.md). Neither the echo demo nor automatic typing or
volume sequences from the USB test project are included.

The board's `usb_hid_config.h` now imports VID/PID from the shared protocol header.
When extracting the reusable USB module for another firmware, provide that
firmware's own configuration header, as with its product and serial identity.
Consumer Control APIs are available; multimedia key mapping is a separate
application change. Remote wakeup is not implemented.

USB is disconnected before entering the bootloader or shutting down.
The ROM handover stops and clears SysTick after RCC deinitialization (which
reinitializes the HAL time base), clears pending interrupts, remaps system memory
and changes MSP/branches without further C stack access.
For DFU, press Fn first, then Ins, and hold both until the backlight turns off.
Alternatively, hold Esc while connecting/powering the keyboard.
The ROM bootloader enumerates as `0483:df11`; there is no runtime DFU class.

## Build and tests

```sh
cmake -S . -B /tmp/nanokey-firmware -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build /tmp/nanokey-firmware
cmake -S tests -B /tmp/nanokey-host-tests -G Ninja
cmake --build /tmp/nanokey-host-tests
ctest --test-dir /tmp/nanokey-host-tests --output-on-failure
mkdir -p build
cp /tmp/nanokey-firmware/firmware.elf build/firmware.elf
```

The eight host test suites compile the actual core/descriptors and IRQ logic
extracted from Nanokey's HAL. Coverage includes EP0 timing, the event getter and
64-element FIFO overflow, patch compatibility failures, matrices with more than
six keys, BT report compatibility, Fn/BT suppression, retries and new sessions.
Management tests also verify frame encoding, invalid requests, explicit
persistence, duplicate-request retries and USB response backpressure/recovery.
The macro player suite covers timing, USB backpressure, modes, replacement,
modifier release and timer wraparound. The color/storage suite covers per-key
lighting, random sampling, legacy format
migration and every interrupted doubleword write during journal migration, append
and bank rollover. Host tests enable AddressSanitizer and UndefinedBehaviorSanitizer.

The linker reserves flash from `0x08030000` onward for existing settings, limiting
firmware to the first 192 KiB. Normal updates must write only the firmware pages;
do not use mass erase.

## Integration verification record

On December 12, 2026 the initial Debug port was built with Arm GNU 15.3.1:
62,424 bytes of flash and 10,904 bytes of RAM, with four host suites passing.
The reusable core/API/adapter matched the USB project's copy, with only the
product configuration customized.

The keyboard was programmed through STM32CubeProgrammer CLI in DFU, verified,
then read back byte-for-byte against the binary. A full flash backup was saved
before writing as `build/usb-port/backup-before-usb-port.bin`.
The 16 KiB settings area was read back and matched its pre-update copy.

macOS enumerated `Nanokey K8 Pro` with four HID interfaces. The NKRO collection
received its initial report; the owner confirmed typing and Caps Lock/LED operation
on the physical keyboard. An opaque 64-byte vendor OUT report was read back
unchanged with GET_REPORT(Output), without executing application commands.
USB/Bluetooth switching and battery-powered unplug behavior were not physically
verified in that session. Remote wakeup is not implemented.

### Event indicator and ROM handover update

The subsequent image includes the patch compatibility guards, 64-element event
FIFO, Esc mode indicator and corrected ROM handover. The Debug build uses
63,264 bytes of flash and 10,984 bytes of RAM; all five host suites pass.
The ELF SHA-256 is
`57e294e2d21f87fbcc50b8ab2b398bd87f67546ea387c931452c0efbec2811fd`.

This image was loaded through STM32CubeProgrammer CLI after entering hardware DFU
with the button under the space bar. A fresh full-flash backup is saved as
`build/usb-port/backup-before-mode-led.bin`; the post-write full readback is
`build/usb-port/readback-mode-led.bin`. The firmware matches the binary byte for
byte and flash from `0x08030000` onward, including settings, is unchanged.

macOS enumerated the updated keyboard. The owner confirmed a green Esc LED.
After Fn followed by Ins and release of both keys, the CLI detected the keyboard
remaining in ROM DFU, serial `205F32675242`. The keyboard was then restarted
through the CLI. This verifies the corrected software bootloader entry on the
physical board. The white boot-mode indicator is implemented through completed
mode events; switching the physical host to boot protocol was not separately
tested in this session.

The temporary Esc indicator was subsequently removed, restoring the normal key
animation. The ROM handover correction remains.

### Enumeration-dependent backlighting update

The next image restores normal Esc lighting and turns USB-mode key backlighting
off while USB is not configured. It uses 63,056 bytes of flash and 10,976 bytes
of RAM. The ELF SHA-256 is
`9706e51ee21d607d485a1bf66af9c869257cb492d6457b86746c498a4d1d185f`.

The keyboard was programmed in DFU through STM32CubeProgrammer CLI with
verification. A full backup was saved as
`build/usb-port/backup-before-enumeration-lighting.bin`, followed by a full
readback to `build/usb-port/readback-enumeration-lighting.bin`.
All firmware bytes match the binary; flash from `0x08030000` onward, including
settings, is unchanged. The keyboard was restarted through the CLI.
Visual verification of lighting across loss and restoration of enumeration is
still pending.

If software entry is unavailable, the K8 Pro also provides hardware recovery:
with USB connected and the selector at Off, hold the button beneath the space
bar and move the selector to Cable/USB, as described in
[Keychron's recovery instructions](https://www.keychron.com/pages/how-to-flash-k8-pro-with-entire-chip-erase).
Only the entry procedure is needed; normal Nanokey updates must preserve settings
and must not use the mass-erase command shown on that page.

To load a compiled update after entering DFU:

```sh
STM32_Programmer_CLI -l usb
STM32_Programmer_CLI -c port=USB1 sn=YOUR_DFU_SERIAL -w build/firmware.elf -v
STM32_Programmer_CLI -c port=USB1 sn=YOUR_DFU_SERIAL -s 0x08000000
```

If the executable is not on PATH, use its full STM32CubeProgrammer installation
path. With multiple DFU devices connected, select the keyboard's USB index and
serial number. Do not use mass erase for a normal firmware update.

## Management app integration

The folder name is now lowercase `usb/` throughout source and build files.
On December 13, 2026, firmware 0.2.0 was compiled and loaded with verified CLI DFU
programming. It uses 65,128 bytes of flash and 11,200 bytes of RAM. ELF SHA-256:
`5dee131adc410e2408c7a78d5a9592b23b3b8fcb1a24c663c8704ebbaa36064b`.
The full pre-update backup and post-write readback are
`build/usb-port/backup-before-management-v1.bin` and
`build/usb-port/readback-management-v1.bin`. Firmware bytes matched the binary,
and the settings area was unchanged by programming.

All six firmware host suites and both desktop suites passed. The real HIDAPI
client recognized model, serial and firmware, previewed brightness in RAM,
explicitly saved it and restored the original RAM/saved level 6. The packaged
Qt GUI also completed recognition, brightness preview and Save successfully.
The local macOS bundle is signed after deployment and its signature verified,
preventing the invalid-signature launch failure found during initial packaging.
See [app/README.md](../app/README.md) for builds, behavior and the optional
hardware check. Previous firmware images cannot answer HELLO.

## Per-key colors and mode reporting

On December 13, 2026, firmware 0.3.0 was loaded through CLI DFU and verified by
full flash readback. The Debug image uses 70,408 bytes of flash and 10,480 bytes
of RAM. ELF SHA-256:
`7d56fb0711f1dd38baf0fa622f8f668bbcfe1cc7ba9dd6ce879fc3edc4de3cf2`.
All seven firmware host suites and both desktop suites passed.

HELLO now includes the actual boot/NKRO mode and handover flag. GET_STATUS
subscribes the current USB session to change notifications, with no idle polling.
The real HIDAPI client reported firmware 0.3.0 and NKRO, previewed RGB backgrounds
and random accents on Esc and Space, verified saved colors stayed unchanged until
Save, then restored the original configuration. A subsequent DFU readback verified
the latest committed flash record and CRC; restart reloaded brightness 6 and the
original white/red colors. The corrected legacy reader was also tested against
the actual pre-update flash backup, including its swapped-doubleword layout.

`settings_store.c` owns the existing 16 KiB settings region and uses two logical
8 KiB journal banks; `settings_store_stm32.c` adapts its I/O to HAL flash.
`key_lighting.c` maps each key's background/accent configuration to the existing
press/fade effect. Random background samples remain stable; random accents change
on physical key-down. `nvWrite()` must not be used alongside the new journal.
The legacy `nvFormat()` remains only for the existing factory-reset shortcut.

The packaged GUI verified recognition and mode display, multi-selection and the
RGB/random picker with cancellation. It is signed after runtime deployment and
passes strict signature verification. LED appearance and a physical power-cycle
with custom saved colors still need owner review. Scratch build/readback files
are kept outside the checkout during verification and removed afterward.

## Global actions and CLI DFU helper

On December 13, 2026, firmware 0.4.0 and desktop app 0.3.0 were built. The ARM
Debug build with GNU 16.2.1 uses 70,224 bytes of flash and 10,488 bytes of RAM.
ELF SHA-256:
`545e8b6126bd6287c413e28917d15f78a01bdf2bbdfad6d77636a95eb2619948`.
All seven firmware host suites and both desktop suites passed. Tests cover DFU
payload validation, TX backpressure, waiting for the host ACK, suspend/fault
handling, one-shot handover, session cancellation, capability gating, in-flight
client transactions and reset-color preview/save ordering.

CLI DFU programming was verified by full flash readback; firmware bytes matched
the binary and the entire settings region and remaining flash were unchanged.
The packaged GUI recognized firmware 0.4.0/NKRO, displayed Save settings in the
general footer and exercised Reset colors followed by Go to DFU without Save.
CubeProgrammer detected the actual STM32 ROM bootloader; a settings readback
remained byte-for-byte identical to its pre-update copy.

With the GUI closed, `python3 tools/enter_dfu.py --check` read HELLO successfully.
Running the script without flags received the dedicated DFU response and entered
the ROM bootloader, independently confirmed by CLI discovery. The keyboard was
then restarted normally. Saved brightness remains 6 with white/red key colors.
The app bundle passes strict signature verification. Scratch builds and flash
readbacks were kept outside the checkout and removed after verification.

## Macro library, playback and host inactivity

On December 14, 2026, firmware 0.5.0 and desktop app 0.4.0 were built. The GNU
16.2.1 Debug firmware uses 76,384 bytes of flash and 15,376 bytes of RAM.
ELF SHA-256:
`f0d280e49d2ae18b04d3cf07766833a526b4e9c539d3b113c6d8fb891c602091`.
Eight firmware suites and both desktop suites passed. Tests include macro upload
atomicity and duplicate retries, exclusive triggers, local disabled definitions,
per-device draft assignments, download/import without overwriting local edits,
no macro traffic before Save, playback modes/timing/backpressure and interrupted
migration from the previous color-storage schema.

The full pre-update flash and post-programming readback were compared. Firmware
bytes matched the binary and the entire settings area and remaining flash were
unchanged by programming. The real HIDAPI client uploaded a temporary F24 macro
into RAM, verified the saved set was unchanged, explicitly saved and read it,
then restored the complete original RAM/saved configuration. The app now uses
ordinary scrollable controls for library entries and block rows, avoiding stale
item-view accessibility interfaces observed during macOS inspection.

The owner also assigned the local `Macro test` definition (ID 1177398094) to M1,
saved through the packaged GUI and confirmed that pressing the physical M1 key
produced one letter A. The trigger menu worked normally with the mouse. The
example remains assigned to M1; its two blocks press/release HID usage 0x04 in
Once mode. The final GUI inspection showed M1 and a disabled Save settings button.

The USB DFU script was exercised on firmware 0.5.0 and the owner confirmed all
backlighting and indicator LEDs were off. This shutdown is centralized in
JumpToBootloader and applies to all entry paths. USB-mode lighting also requires
an active, configured, non-suspended/non-faulted link with VBUS present when
sensed. Suspend darkens keys and Caps Lock even if host standby power keeps VBUS
high; resume restores the configured colors. This policy is covered by host
status tests and the HAL suspend/resume IRQ model. A full physical computer
shutdown/resume test remains for the owner; the development host was not shut down.
Bluetooth lighting remains independent of USB state. Bluetooth macro delivery
uses the existing six-key module; physical Bluetooth playback was not exercised.

## Macro editor field refinement

Desktop app 0.4.1 shows a single value editor per block: a key selector for
Press/Release, milliseconds for Wait. Hidden key/delay choices are retained when
changing action, while only valid action fields are serialized. Modifier keys
appear first, and function/navigation/keypad usages have readable labels.
Both desktop suites and the targeted macro player suite passed, including the
explicit Ctrl-down, Wait 100 ms, A-down, Wait 100 ms, A-up, Ctrl-up sequence.
This update changes the desktop editor and tests; the firmware ELF remains the
verified 0.5.0 image recorded above. The macOS bundle is signed after deployment.

## Macro block duplication

Desktop app 0.4.2 adds Ctrl/Command toggle selection, Shift range selection and
Duplicate for macro blocks. Copies retain their exact action/key/time values,
are inserted after the last selected block and become the new selection.
Selections can be disjoint; their original ordering is preserved. The action is
disabled before exceeding 128 blocks. Remove and move up/down operate on the
whole selection. The local library is persisted as with other edits; assigned
macros still reach the keyboard only through Save settings.
Both desktop suites passed, including modifier/range selection, disjoint and
contiguous copies, persisted values, group removal/movement and the 127/128-block
boundary. Firmware remains the previously verified 0.5.0 image.

## Current delivered artifacts

After the development-output cleanup, `build/` contains only `firmware.elf` and
`NanoKey Control.app`. Earlier build trees, debug/test executables, old app
packages and flash backup/readback artifacts named in the historical records
above were removed. Source files, test sources, the reference photo and the
original reference firmware under `resources/` remain in the repository.
