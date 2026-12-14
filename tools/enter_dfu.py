#!/usr/bin/env python3
"""Enter NanoKey's ROM DFU through the dedicated vendor HID command.

Uses Python's standard library and an installed HIDAPI (or the packaged app's
copy on macOS). Close NanoKey Control before running: use one protocol client.
Identifiers are read from the shared C header, not maintained separately here.
"""
import argparse
import ctypes as C
import ctypes.util
from pathlib import Path
import re
import secrets
import struct
import sys
import time

ROOT = Path(__file__).resolve().parents[1]
HEADER = (ROOT / 'protocol/nanokey_protocol.h').read_text()


def constant(name):
    match = re.search(r'\b' + re.escape(name) + r'\s*(?:=\s*)?(0x[0-9a-fA-F]+|[0-9]+)[Uu]?\b', HEADER)
    if not match:
        raise RuntimeError('Cannot read shared constant: ' + name)
    return int(match.group(1), 0)


class HidInfo(C.Structure):
    pass


# Stable HIDAPI device-info prefix; fields added after next are not accessed.
HidInfo._fields_ = [
    ('path', C.c_char_p), ('vendor_id', C.c_ushort), ('product_id', C.c_ushort),
    ('serial_number', C.c_wchar_p), ('release_number', C.c_ushort),
    ('manufacturer_string', C.c_wchar_p), ('product_string', C.c_wchar_p),
    ('usage_page', C.c_ushort), ('usage', C.c_ushort), ('interface_number', C.c_int),
    ('next', C.POINTER(HidInfo)),
]


def load_hidapi(explicit):
    names = [explicit] if explicit else [
        str(ROOT / 'build/NanoKey Control.app/Contents/Frameworks/libhidapi.0.dylib'),
        ctypes.util.find_library('hidapi'), ctypes.util.find_library('hidapi-hidraw'),
        ctypes.util.find_library('hidapi-libusb'),
        '/opt/homebrew/opt/hidapi/lib/libhidapi.dylib', 'hidapi.dll',
    ]
    for name in filter(None, names):
        try:
            lib = C.CDLL(name)
            break
        except OSError:
            continue
    else:
        raise RuntimeError('HIDAPI not found. Install HIDAPI or pass --library PATH.')
    signatures = {
        'hid_init': (C.c_int, []), 'hid_exit': (C.c_int, []),
        'hid_enumerate': (C.POINTER(HidInfo), [C.c_ushort, C.c_ushort]),
        'hid_free_enumeration': (None, [C.POINTER(HidInfo)]),
        'hid_open_path': (C.c_void_p, [C.c_char_p]), 'hid_close': (None, [C.c_void_p]),
        'hid_write': (C.c_int, [C.c_void_p, C.c_void_p, C.c_size_t]),
        'hid_read_timeout': (C.c_int, [C.c_void_p, C.c_void_p, C.c_size_t, C.c_int]),
    }
    for name, (result, args) in signatures.items():
        function = getattr(lib, name)
        function.restype, function.argtypes = result, args
    if lib.hid_init() != 0:
        raise RuntimeError('HIDAPI initialization failed.')
    if sys.platform == 'darwin' and hasattr(lib, 'hid_darwin_set_open_exclusive'):
        lib.hid_darwin_set_open_exclusive.argtypes = [C.c_int]
        lib.hid_darwin_set_open_exclusive.restype = None
        lib.hid_darwin_set_open_exclusive(0)
    return lib


def find_device(lib, serial):
    listing = lib.hid_enumerate(constant('NK_USB_VID'), constant('NK_USB_PID'))
    paths = set()
    try:
        item = listing
        while item:
            d = item.contents
            if (d.usage_page == constant('NK_USB_USAGE_PAGE') and d.usage == constant('NK_USB_USAGE')
                    and d.interface_number in (-1, constant('NK_USB_INTERFACE'))
                    and (not serial or d.serial_number == serial)):
                paths.add(d.path)
            item = d.next
    finally:
        lib.hid_free_enumeration(listing)
    if len(paths) != 1:
        raise RuntimeError('Expected one NanoKey vendor HID interface; found %d. '
                           'Connect one keyboard or select --serial.' % len(paths))
    device = lib.hid_open_path(paths.pop())
    if not device:
        raise RuntimeError('Cannot open NanoKey. Close NanoKey Control and check HID permissions.')
    return device


def exchange(lib, device, command, sequence):
    size = constant('NK_REPORT_SIZE')
    header = struct.pack('<2sBBHBBBB', b'NK', constant('NK_PROTOCOL_VERSION'), command,
                         sequence, constant('NK_REQUEST'), 0, 0, 0)
    frame = b'\0' + header.ljust(size, b'\0')  # HIDAPI's leading report-ID byte.
    output = C.create_string_buffer(frame)
    incoming = C.create_string_buffer(size + 1)
    for _ in range(3):
        if lib.hid_write(device, output, len(frame)) != len(frame):
            raise RuntimeError('HID write failed.')
        deadline = time.monotonic() + 1
        while time.monotonic() < deadline:
            n = lib.hid_read_timeout(device, incoming, len(incoming), 100)
            if n < 0:
                raise RuntimeError('USB disconnected before the command response was read.')
            if n != size:
                continue
            data = incoming.raw[:n]
            magic, version, cmd, seq, kind, status, length, reserved = struct.unpack('<2sBBHBBBB', data[:10])
            if (magic != b'NK' or version != constant('NK_PROTOCOL_VERSION')
                    or cmd != command or seq != sequence or kind != constant('NK_RESPONSE')):
                continue
            if reserved or length > size - 10 or any(data[10 + length:]):
                raise RuntimeError('Malformed response.')
            if status != constant('NK_STATUS_OK'):
                raise RuntimeError('Firmware rejected command (status %d).' % status)
            return data[10:10 + length]
    raise RuntimeError('Firmware response timed out. Close other NanoKey clients and retry.')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--serial', help='Select the runtime MCU serial reported by HELLO.')
    parser.add_argument('--library', help='Explicit HIDAPI shared-library path.')
    parser.add_argument('--check', action='store_true', help='Read HELLO only; do not enter DFU.')
    args = parser.parse_args()
    lib, device = None, None
    try:
        lib = load_hidapi(args.library)
        device = find_device(lib, args.serial)
        sequence = secrets.randbelow(65534) + 1
        info = exchange(lib, device, constant('NK_CMD_HELLO'), sequence)
        if len(info) != constant('NK_INFO_SIZE'):
            raise RuntimeError('Unsupported HELLO format; update the firmware first.')
        print('NanoKey firmware %d.%d.%d / %s / serial %s' %
              (*info[:3], 'NKRO' if info[6] else 'Boot keyboard', info[28:52].decode('ascii')))
        if args.check:
            return 0
        if not info[5] & constant('NK_CAP_DFU'):
            raise RuntimeError('Firmware has no DFU command; use Fn then Ins for this update.')
        response = exchange(lib, device, constant('NK_CMD_ENTER_DFU'), sequence + 1)
        if response:
            raise RuntimeError('Unexpected DFU response payload.')
        print('DFU command acknowledged. The keyboard is entering the STM32 ROM bootloader.')
        return 0
    except (RuntimeError, OSError, UnicodeError) as error:
        print('Error: ' + str(error), file=sys.stderr)
        return 1
    finally:
        if lib is not None:
            if device:
                lib.hid_close(device)
            lib.hid_exit()


if __name__ == '__main__':
    sys.exit(main())
