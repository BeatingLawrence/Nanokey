# Input for the physical key layout

The initial layout is now implemented in [layouts/k8-pro.json](layouts/k8-pro.json),
using `IMG_20261213_185058538.jpg` as reference. It is an editable first draft of
87 ANSI TKL keys, normalized to standard keyboard units rather than distorted
photo pixels. Positions, key widths and gaps can be refined individually.

Each record has `id`, `label`, `row`, `column`, `x`, `y`, `width` and `height`.
The matrix addresses match `keymap.h` and `ledmatrix.h`. The draft includes
1.5u Tab/backslash, 1.75u Caps Lock, 2u Backspace, 2.25u Enter/left Shift,
2.75u right Shift, 6.25u Space and 1.25u bottom-row modifiers. Function and
navigation groups have independent spacing; unused matrix positions are omitted.
Labels are inferred from the existing firmware rather than photographed legends.

The preview draws and selects each key independently and exposes a `keySelected`
signal with key ID and matrix address. Per-key RGB/random background and accent settings use these matrix addresses in the management protocol. There is no general KLE/SVG importer yet.

## Suitable input

- **KLE JSON export**: preferred when available. It describes key positions,
  sizes and legends. Use Download JSON in
  [Keyboard Layout Editor](https://www.keyboard-layout-editor.com/).
- **Top-down photo**: show every key with readable legends and minimal perspective.
  State whether the keyboard is ANSI or ISO and which legends are installed
  (for example US or Italian). A photo is sufficient to reconstruct a layout;
  the user does not need to draw a new CAD file.
- **SVG or dimensioned drawing**: preserve separate key shapes, labels, widths,
  gaps and the shape of Enter/Shift. Existing plate/PCB layout drawings can also
  supply positions and spacing.

A flat image can be used as reference, but clickable/recolorable keys will be
independent vector objects rather than painted regions of that image. Each key
will need a stable ID, its geometry and legend, and its firmware matrix row/column.

`keymap.h` already identifies matrix positions and usages; `ledmatrix.h` maps
those positions to the LED driver and RGB registers. These mappings can be reused
when the physical geometry is available. The Fn key and the three upper-right
keys need their own identities even when their HID usage is custom or absent.

Per-key background and accent editing is now implemented. Geometry changes must preserve the matching matrix addresses for existing hardware.
