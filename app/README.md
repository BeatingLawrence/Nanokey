# NanoKey Control

A small Qt 6 / C++17 desktop app for the Nanokey K8 Pro. It automatically finds
the keyboard, recognizes its firmware, previews brightness and per-key RGB/random
colors, and saves the configuration explicitly. The Qt Widgets panel shows USB
status, model, firmware, serial, boot/NKRO mode and lighting controls. All device I/O runs on a worker thread. The window/header
logo and macOS app icon use the repository's existing `keyboard.png`.

The app opens only the vendor HID collection, with **HIDAPI** rather than raw
libusb. The keyboard's normal HID drivers remain attached. There is no connect
button, background heartbeat or application status polling after recognition.

## Shared protocol

Both projects compile `../protocol/nanokey_protocol.c` and include the same C
header. See [protocol.md](../protocol/protocol.md) for wire layout and commands.
The firmware side includes `../settings.c`, `../usb_management.c`, `../key_lighting.c` and the flash journal in `../settings_store.c`.

The connected keyboard must run firmware **0.3.0** or later with protocol v1.
An older firmware is detected at the USB level but does not answer recognition;
the app explains that a firmware update/reconnection is required.

## Build

Requirements: native C/C++ compiler, CMake 3.22+, Qt 6.5+ Widgets/Test, and
HIDAPI 0.14+ with its CMake package. The app has its own CMake root; do not
configure it with the firmware's ARM toolchain.

```sh
cmake -S app -B /tmp/nanokey-app -G Ninja -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_PREFIX_PATH="/path/to/Qt/macos;/path/to/hidapi/prefix"
cmake --build /tmp/nanokey-app
ctest --test-dir /tmp/nanokey-app --output-on-failure
```

On this development Mac the available prefixes are
`$HOME/Qt/6.10.2/macos` and `/opt/homebrew/opt/hidapi`.
For Qt Creator, open `app/CMakeLists.txt` with a desktop Qt kit.

On macOS, launch the installed `build/NanoKey Control.app`. On Windows/Linux the
executable is `NanoKey Control` (with `.exe` on Windows). Source code supports
the HIDAPI backends on these systems; physical validation is recorded separately.
Linux may require a udev rule for the vendor interface.

To assemble an installed macOS app with runtime dependencies:

```sh
cmake --install /tmp/nanokey-app --prefix "$PWD/build"
open "build/NanoKey Control.app"
```

The macOS install step signs the completed local bundle ad hoc, including Qt
frameworks and HIDAPI, then runs `codesign --verify --deep --strict`. Signing
must happen after dependency deployment because deployment changes Mach-O load
commands. This check is part of `cmake --install`, not a manual repair step.

## Behavior

- Discovery matches VID/PID and vendor usage page/usage, not the keyboard endpoint.
  If several NanoKey devices are present, editing stays disabled until one remains.
- HELLO loads model, serial, firmware version, boot/NKRO mode and current/saved brightness. Current and saved per-key color tables are read once before editing is enabled.
- Moving the slider previews levels 1..10 in RAM. Rapid changes are coalesced;
  a 90 ms UI debounce avoids sending every mouse event.
- Editing the slider shows a stable `Unsaved changes` label and keeps Save settings
  available, including while preview requests await acknowledgement. Returning to
  the previous value still leaves the edit available for explicit saving.
- Save settings submits the final brightness and color previews, then saves the
  complete configuration. The button is
  disabled during that explicit save and after success; the label becomes
  `Changes saved` only after a successful response. A failed save remains retryable.
  Preview acknowledgements never alter the save label or toggle the button.
  Merely opening/closing the app never writes flash.
- Disconnects disable editing and cancel unsent changes. Reconnection recognizes
  firmware again and loads actual keyboard state instead of replaying stale edits.
- Application errors and storage failures are displayed without blocking the UI.
- The app only communicates with the selected vendor HID collection. Typing,
  NKRO and multimedia interfaces remain independent.

Brightness changes made with keyboard shortcuts while the app is idle are not
polled. Reopening/reconnecting refreshes the snapshot. USB-mode lighting remains
subject to the firmware's enumeration policy.

## Verification

The client tests run against the **same C settings handler as the firmware** via
a simulated HID backend. They cover discovery, HELLO, silence while idle,
coalescing, preview/save ordering, storage errors, a lost SAVE response without
duplicate persistence, and reconnect without replaying an unsent edit.
UI tests verify disabled controls offline, no writes while loading HELLO,
debounced slider changes, a stable save label/button across preview ACKs,
explicit save/retry, cancellation on disconnect, multiple/rectangle selection,
RGB/random picker initialization and cancellation, live mode updates and the
repository logo.

To generate an offline UI preview without opening a USB device:

```sh
"/tmp/nanokey-app/NanoKey Control.app/Contents/MacOS/NanoKey Control" \
  -platform offscreen --screenshot /tmp/nanokey-control.png
```

References: [Qt CMake guide](https://doc.qt.io/qt-6/cmake-get-started.html),
[HIDAPI API](https://github.com/libusb/hidapi/blob/master/hidapi/hidapi.h).

## Physical verification

On December 13, 2026, the app's real HIDAPI backend recognized the K8 Pro running
firmware 0.2.0. The optional hardware check previewed brightness 1 while the saved
value remained 6, saved 1, then restored both RAM and saved brightness to 6.
The packaged GUI also recognized the keyboard automatically; its slider and Save
settings button were exercised successfully, ending at level 6 with no unsaved
changes. Power-cycle persistence was not separately exercised in that session.

The subsequent firmware 0.3.0 check verified HELLO reporting NKRO, RGB background
and random accent previews on Esc and Space without changing saved colors, an
explicit full-configuration save and restoration of the original colors. A DFU
flash readback verified the committed record and CRC; the final restart reloaded
brightness 6 and the original white/red colors. A separate host check decoded the
actual pre-update flash backup to validate legacy brightness migration. The GUI
verified automatic recognition, multiple selection, the RGB/random picker and
Cancel without saving. Physical appearance of the LEDs still needs owner review.

An optional hardware tool is built with tests. It is read-only by default and
is never run automatically by CTest:

```sh
/tmp/nanokey-app/nanokey_hid_smoke
/tmp/nanokey-app/nanokey_hid_smoke --exercise-settings
/tmp/nanokey-app/nanokey_hid_smoke --exercise-colors
```

The exercise commands temporarily preview and save brightness or per-key
RGB/random colors, then restore the initial RAM and saved configuration on success. Run it with the GUI closed so two
application clients do not compete for the same response stream.

## Global actions

Save settings lives in the footer outside the brightness panel and saves all
pending brightness/color edits. Reset colors previews white backgrounds and red
accents on every key, clears random flags and leaves brightness unchanged. It
does not save; Save settings persists the reset.

Go to DFU sends the dedicated ENTER_DFU command, without implicitly saving edits.
The button requires firmware 0.4.0 with the DFU capability advertised in HELLO;
color editing still works with 0.3.0. Firmware waits for the response's USB ACK
before detaching and entering the ROM bootloader. The app disables editing during
entry and resumes automatic recognition when normal firmware returns.

## Key color editing

Click to select one key. Ctrl-click (also Command-click on macOS) adds/removes
individual keys; dragging selects a rectangle, and Ctrl/Command-drag adds that
rectangle to the existing selection. Selected keys are tinted green. Right-click
a key to open Change background / Change accent; a right-click inside a selection
preserves the whole selected group. Ctrl/Command+A selects all physical keys.

The two color buttons open an RGB picker with a Random color checkbox. Cancel
makes no changes; OK previews the selected layer immediately in the app and on
the keyboard without saving. The bottom edge of each drawn key shows its accent.
An R marker indicates a random color; its preview hue is illustrative, since
actual random samples are generated by the keyboard. Save settings persists the
whole configuration after pending previews complete. The mode column updates
from firmware events without status polling.

## Physical key layout

The first physical layout draft is in `layouts/k8-pro.json`, reconstructed from
the supplied top-down photo and normalized to key units. It contains 87 ANSI TKL
keys with independent position, size, ID and firmware matrix address. Standard
QWERTY labels follow the existing firmware; the photographed keycap tops are blank.
The geometry remains editable for later corrections. Each key supports hit testing,
selection and a matrix-address tooltip. The same matrix identities are used by per-key color edits.
See [layout-input.md](layout-input.md) for geometry details.

The repository keeps only the two current deliverables in `build/`: the firmware
ELF and the installed app bundle. Test executables, old app bundles, previous
readbacks and CMake caches are not retained there.

The optional physical check also supports `--exercise-colors`, which verifies
RAM-only RGB/random changes, explicit save, then restores the original current
and saved configuration. Run hardware checks with the GUI closed.

## CLI DFU helper

With the desktop app closed, run from the repository root:

```sh
python3 tools/enter_dfu.py --check   # HELLO only
python3 tools/enter_dfu.py           # Enter DFU; does not save settings
```

The script uses Python 3's standard library and HIDAPI. On macOS it can use the
library deployed inside `build/NanoKey Control.app`; elsewhere install HIDAPI or
select `--library PATH`. `--serial UID` selects one keyboard if several are
connected. Constants are read from `protocol/nanokey_protocol.h`. Firmware 0.4.0
or later is required for entry; older firmware still needs Fn followed by Ins.
After entry, use STM32CubeProgrammer CLI to program/verify `build/firmware.elf`
and start at `0x08000000`. Never use mass erase for a normal update.

## Macro library and playback

The Macros tab edits a library stored on the computer in
`QStandardPaths::AppDataLocation/macros.json` (normally
`~/Library/Application Support/NanoKey/NanoKey Control/macros.json` on macOS).
The exact path is exposed by the panel's libraryFile API. JSON is written through
QSaveFile; a malformed existing library is left unchanged and editing disabled.
Definitions have stable 32-bit IDs, printable ASCII names up to 16 characters,
Once/Loop/Continuous mode and at most 128 blocks. Add Press, Release and Wait,
change their key/duration, reorder or remove blocks. Wait supports 1..65535 ms.
Only keyboard keys/modifiers are actions; multimedia/system/macro triggers are not.

Create and edit definitions offline. Disabled means no trigger. Assigning M1/M2/M3
replaces that trigger's previous assignment; each trigger invokes at most one
macro. The library has no three-definition limit: only three assignments are
uploaded. Draft mappings are stored per keyboard serial and survive closing the
app without saving to the keyboard. Delete removes a local definition and its
assignments; Save settings removes it from the keyboard if it was assigned.

On connection, current and saved assigned sets are downloaded. Unknown IDs are
imported into the local library. Existing local definitions and draft mappings
are preserved; the PC's draft becomes the desired configuration. If it differs
from the keyboard, Save settings is available. Editing an unassigned definition
never uploads it. Assigned edits are also local until Save settings, which sends
the entire set through begin/write/commit, then saves all keyboard settings.
Color preview/reset does not modify the macro library.

Once plays once. Loop toggles on/off with successive trigger presses. Continuous
loops until the trigger is released. Starting another macro stops the old one.
Playback releases its held keys on stop and merges with physical typing. The USB
engine waits through backpressure instead of losing rapid presses/releases.
Macro playback requires firmware 0.5.0. The optional physical transport check is
`nanokey_hid_smoke --exercise-macros`, which saves a temporary F24 macro and then
restores the original RAM and saved configuration; run it with the GUI closed.

In USB mode, suspended, disconnected, failed or unpowered links darken the keys,
including a powered USB port after host shutdown. Resume restores lighting.
All DFU entry paths also turn off the backlight and indicator LEDs.

On December 14, 2026, the owner verified the packaged macro editor's trigger menu,
assigned `Macro test` to M1, saved it and confirmed a single A from the physical
M1 key. The example remains in the local library and on the keyboard in Once
mode. The local library survives app restarts and is separate from build outputs.

In app 0.4.1 each macro block has one value editor: Press/Release show only the
key selector, while Wait shows only milliseconds. Switching action preserves the
previous key and delay for reuse, and stores only the fields required by the
selected action. Modifier keys appear first, with left/right Ctrl, Shift,
Alt/Option and Win/Command; function keys through F24, navigation and keypad keys
also have readable names. Chords are ordinary overlapping press/release blocks:
Press Left Ctrl, Wait 100 ms, Press A, Wait 100 ms, Release A, Release Left Ctrl.

In app 0.4.2 click block numbers to select them. Ctrl/Command-click toggles
individual blocks; Shift-click selects a range (Ctrl/Command+Shift adds a range).
Duplicate inserts exact copies in their original order immediately after the
last selected block and selects the new copies. It is disabled if the result
would exceed 128 blocks. Remove and the arrow buttons act on the whole selection.
Edits remain in the local library until Save settings uploads assigned macros.
