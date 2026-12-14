"""Compile the actual bundled HAL IRQ functions against the host register model.

Only hardware access APIs/macros are simulated; callback ordering and ZLP
handling are taken verbatim from the HAL source instead of duplicating them.
"""
from pathlib import Path
import re
import sys

source = Path(sys.argv[1]).read_text()

def function(pattern):
    matches = list(re.finditer(pattern, source))
    if not matches:
        raise SystemExit('HAL PCD source missing required function/EP0 compatibility marker: ' + pattern)
    match = matches[-1]
    opening = source.index('{', match.start())
    depth = 1
    end = opening + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[match.start():end]

irq = function(r'void HAL_PCD_IRQHandler\(PCD_HandleTypeDef \*hpcd\)\s*\{')
ep = function(r'static HAL_StatusTypeDef PCD_EP_ISR_Handler\(PCD_HandleTypeDef \*hpcd\)\s*\{')
marker = function(r'void USB_HID_HAL_PCD_EP0_Patch_v1_Required\(void\)\s*\{')
Path(sys.argv[2]).write_text(
    '/* Generated from the bundled ST HAL source; do not edit. */\n'
    '#include "stm32l4xx_hal.h"\n'
    'static HAL_StatusTypeDef PCD_EP_ISR_Handler(PCD_HandleTypeDef *hpcd);\n'
    + marker + '\n' + irq + '\n' + ep + '\n')
