# Bundled HAL PCD compatibility

The adapter uses HAL PCD for endpoint operations, transfers, STALL, addressing
and connection. Peripheral register writes remain inside the ST driver.

## Verified base and patch revision

Patch **v1** is validated against the components included in both projects:

| Component | Identification in source |
| --- | --- |
| STM32L4 HAL | **1.13.5**, `0x010d0500` in `stm32l4xx_hal.c` |
| CMSIS Device STM32L4 | **1.7.4**, in `stm32l4xx.h` |
| CMSIS Core | `cmsis_version.h` declares revision **V5.0.3**; `__CM_CMSIS_VERSION = 0x00050003` |

The patch changes the **HAL PCD driver, not CMSIS**. These component identifiers
are not the STM32CubeL4 distribution version. The validated peripheral is
STM32L432xx USB FS/PMA, not USB OTG.

Original HAL file SHA-256 values before patching:

- `Inc/stm32l4xx_hal_pcd.h`: `e18c1fdb82a1c7f7f9ec3d74abe0523f30c299881384b6934cf0e9d59b3682ab`
- `Src/stm32l4xx_hal_pcd.c`: `ceee6abd2294cc25ab81805b0fb95a18ac430207287a64e9e26379af0b30d135`

The same version and hashes appear in the patch preamble.
A successful `git apply` on a different HAL does not prove behavioral
compatibility: review the corresponding functions and rerun the regressions.

## EP0 fixes

Two changes are applied to the FS/PMA `PCD_EP_ISR_Handler()` in
`Drivers/STM32L4xx_HAL_Driver/Src/stm32l4xx_hal_pcd.c`:

1. **Notify zero-length status OUT completion.** The original driver invoked
   `HAL_PCD_DataOutStageCallback()` only inside its nonempty-payload copy block.
   The callback is moved immediately after that block, preserving its original
   copy guards. This lets the core finish control reads, including an early
   host status OUT, rather than leaving a control timeout pending.
2. **Finish an ACKed IN before a simultaneous SETUP.** If both EP0 CTR flags
   are pending, service the already-ACKed IN first. The core can then commit
   SET_ADDRESS/SET_CONFIGURATION before processing the next request.

These changes are limited to that IRQ handler. They do not alter descriptors
or other peripherals. [hal_pcd_ep0.patch](hal_pcd_ep0.patch) includes the fixes
and the compatibility markers described below. They are already applied;
do not reapply the patch at every build.

For an unmodified matching HAL, from the USB project root:

```sh
git apply --check usb_hid/hal_pcd_ep0.patch
git apply usb_hid/hal_pcd_ep0.patch
```

In Nanokey the path is `usb/hal_pcd_ep0.patch`.
For another HAL, review the code first. If it already implements the required
behavior, do not duplicate the fixes: validate/adapt the compatibility contract
and rerun the IRQ tests.

## Missing patch: build-time failure

Previously an unpatched HAL could compile and fail only during USB operation.
The dependency is now explicit:

1. The patched HAL header declares `USB_HID_HAL_PCD_EP0_PATCH_VERSION = 1`.
   If absent or incompatible, the adapter emits:
   `USB HID: HAL PCD EP0 patch v1 missing/incompatible. Apply hal_pcd_ep0.patch; see HAL_PCD_NOTES.md.`
2. The patched HAL source defines `USB_HID_HAL_PCD_EP0_Patch_v1_Required()`.
   The adapter requires that symbol. Restoring only the original `.c` while
   retaining the patched `.h` therefore fails to link. An application compiler
   definition cannot substitute for this source-level dependency.

The markers are part of the patch. They cannot prove that arbitrary manual
driver edits preserve behavior; the EP0 regressions remain necessary. They
prevent normal replacement/regeneration of the original driver from silently
producing a firmware image.

`usb_hid_hal_patch_contract_tests` uses disposable copies to check missing
header markers, incompatible patch revisions and a source without the required
symbol. Each case must fail compilation or linking.

## Adapter and regression tests

The adapter retains padded, persistent TX buffers because the bundled HAL PMA
writer reads whole halfwords even for odd-sized packets. That writer does not
need modification.

RX/TX rearming requested by callbacks is deferred until the end of
`HAL_PCD_IRQHandler()`, after old completions have drained. A stale completion
after ClearFeature/SETUP must not consume a newly queued report.
The wrapper observes bus/PMA errors through HAL macros because this HAL clears
them without an application error callback.

`usb_hid_stm32_pcd_tests` compiles IRQ functions extracted from the actual HAL
against a register/endpoint model. It covers simultaneous status IN/new SETUP,
zero-length OUT, early control termination, pending ACKs during ClearFeature,
odd PMA lengths, bidirectional vendor traffic and event timing.
AddressSanitizer/UBSan are enabled in host tests.
