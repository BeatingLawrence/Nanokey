"""Prove that a missing/mismatched HAL EP0 patch stops the build, not runtime.

Use disposable HAL header/IRQ copies; never alter a working driver or firmware.
"""
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

compiler, tests_dir, module_dir = sys.argv[1:]
tests = Path(tests_dir).resolve()
module = Path(module_dir).resolve()
symbol = "USB_HID_HAL_PCD_EP0_Patch_v1_Required"
diagnostic = "HAL PCD EP0 patch v1 missing/incompatible"


def run(command, success, message=None):
    result = subprocess.run(command, capture_output=True, text=True)
    output = result.stdout + result.stderr
    if (result.returncode == 0) != success or (message and message not in output):
        raise SystemExit(f"Unexpected build result ({result.returncode}):\n{output}")


with tempfile.TemporaryDirectory(prefix="usb-hal-contract-") as temporary:
    work = Path(temporary)
    model = work / "model"
    shutil.copytree(tests / "pcd_model", model)
    header = model / "stm32l4xx_hal.h"
    original = header.read_text()
    flags = [compiler, "-std=c11", "-I", str(model), "-I", str(module)]
    adapter = str(module / "usb_hid_stm32_pcd.c")
    obj = work / "adapter.o"
    compile_adapter = flags + ["-c", adapter, "-o", str(obj)]
    header.write_text(original.replace("#define USB_HID_HAL_PCD_EP0_PATCH_VERSION 1U\n", ""))
    run(compile_adapter, False, diagnostic)
    header.write_text(original.replace("USB_HID_HAL_PCD_EP0_PATCH_VERSION 1U",
                                       "USB_HID_HAL_PCD_EP0_PATCH_VERSION 2U"))
    run(compile_adapter, False, diagnostic)
    header.write_text(original)
    run(compile_adapter, True)

    irq = work / "hal_irq.c"
    source = module.parent / "Drivers/STM32L4xx_HAL_Driver/Src/stm32l4xx_hal_pcd.c"
    run([sys.executable, str(tests / "extract_pcd_irq.py"), str(source), str(irq)], True)
    text, count = re.subn(r"void " + symbol + r"\(void\)\s*\{\s*\}", "", irq.read_text())
    assert count == 1, "Expected the compatibility marker extracted from the real HAL"
    irq.write_text(text)
    # Header still advertises v1, but the compiled HAL source lacks its marker.
    # This catches updating only the .c, without relying on a CMake-only check.
    link = flags + [str(obj), str(module / "usb_hid.c"), str(module / "usb_hid_descriptors.c"),
                    str(tests / "test_stm32_pcd.c"), str(model / "hal_model.c"), str(irq),
                    "-o", str(work / "must-not-link")]
    # Nanokey's serial is provided by its application; it is unrelated to this test.
    link.insert(1, '-DUSB_HID_SERIAL="contract-test"')
    run(link, False, symbol)

print("HAL patch contract: missing header, wrong revision and unpatched source all rejected")
