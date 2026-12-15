<h2>Nanokey</h2>
<img src="keyboard.png" align="left" width=30% title="keyboard icons">

<p align="left"><img src="https://img.shields.io/badge/compiler-arm--none--eabi--gcc-brightgreen?style=flat" alt="shields"> <img src="https://img.shields.io/badge/language-C%2Fasm-red?style=flat" alt="shields"> <img src="https://img.shields.io/badge/build_system-CMake-purple?style=flat" alt="shields"> <img src="https://img.shields.io/badge/platform-ARM-blue?style=flat" alt="shields"></p>

<p id="description" style="text-size:20">A minimal firmware for the Keychron K8 Pro keyboard</p>

  
### Features

*   Complete USB/Bluetooth support
*   Firmware upgrade via USB
*   Easily customizable light effects

<br><br><br>
<h2>Installation Steps 🛠️</h2>

The `arm-none-eabi-gcc` toolchain is located through PATH:

```sh
cmake -S . -B /tmp/nanokey-firmware -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build /tmp/nanokey-firmware
mkdir -p build
cp /tmp/nanokey-firmware/firmware.elf build/firmware.elf
```

Python 3 is required to check the generated physical key geometry.
Keep CMake caches and intermediate outputs outside the checkout. The two delivered
outputs in `build/` are `firmware.elf` and `NanoKey Control.app`; the app build and
installation steps are documented in [app/README.md](app/README.md).
To select another toolchain, pass
`-DARM_GNU_TOOLCHAIN_PREFIX=/path/to/bin/arm-none-eabi-`.

To enter the MCU's DFU bootloader:

- Press **Fn** first, then **Ins**, and hold both until the backlight turns off.
- Alternatively, hold **Esc** while connecting/powering the keyboard.

With firmware 0.4.0 or later, the app also provides **Go to DFU**. With the app
closed, `python3 tools/enter_dfu.py` sends the same dedicated command;
`--check` only reads HELLO. No settings are saved implicitly.

In DFU the keyboard enumerates as `0483:df11`. Load the ELF through the CLI with
verification, preserving the settings area starting at `0x08030000`.
The linker limits firmware to the first 192 KiB to avoid overlapping settings.
Do not use mass erase for a normal update.

The reusable USB module is in [`usb`](usb/README.md).
K8 Pro board integration is documented in
[`usb/INTEGRATION.md`](usb/INTEGRATION.md).

### Desktop settings app

The Qt desktop project is in [`app/`](app/README.md). It automatically recognizes
NanoKey and supports brightness, per-key background/accent colors and an explicit save. The firmware and
app compile the same [C protocol](protocol/nanokey_protocol.h), documented in
[protocol.md](protocol/protocol.md). This requires the updated firmware with
protocol v1; older images cannot answer the recognition request.

<h2>Roadmap</h2>

- [x] USB protocol
- [x] Bluetooth features
- [x] Battery management with emergency sleep state
- [x] Improve the timing, removing the delayms in the event loop
- [x] Implement non-volatile storage
- [x] Implement brightness control
- [X] Implement OS switch feature (Win/MacOS)
- [x] Assign M1/M2/M3 and Fn/Shift combinations to macros
- [x] Implement Consumer Control macro actions (media playback, tracks and volume)
- [x] Turn off key backlighting when USB enumeration is lost
- [x] Add a local macro library, block editor, M1/M2/M3 assignments and once/loop/continuous playback
- [x] Add a desktop settings app with automatic USB discovery, brightness preview and save
- [x] Add per-key background/accent RGB or random colors, multi-selection and flash persistence
- [x] Add per-key Nanokey, Wave and Sniper effects, independent four-direction Rainbow backgrounds and asynchronous LED output
- [ ] Extend the settings app and protocol to additional keyboard parameters
- [ ] Rewrite the BT module firmware and its protocol

<h2>Contribution Guidelines</h2>

Feel free to improve the code and ask for a pull request

<h2>License 🛡️</h2>

This project contains some STM and Keychron code.

Please refer to the licensing information contained in the relevant directories.

<br>
<h4>Credits</h4>

<a href="https://www.flaticon.com/free-icons/keyboard" title="keyboard icons">Keyboard icons created by Freepik - Flaticon</a>
