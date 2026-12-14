#include "keyboard_reports.h"

#include <string.h>

void keyboard_build_reports(const uint32_t rows[KEYBOARD_REPORT_ROWS],
                            const uint16_t keycodes[KEYBOARD_REPORT_ROWS][KEYBOARD_REPORT_COLS][2],
                            uint8_t layout, usb_hid_nkro_report_t *usb, usb_hid_keyboard_report_t *bluetooth)
{
    memset(usb, 0, sizeof *usb);
    memset(bluetooth, 0, sizeof *bluetooth);
    unsigned ordinary = 0;
    if (layout > 1) layout = 0;
    for (unsigned row = 0; row < KEYBOARD_REPORT_ROWS; ++row)
        for (unsigned col = 0; col < KEYBOARD_REPORT_COLS; ++col)
        {
            if (!(rows[row] & (1UL << col))) continue;
            uint16_t usage = keycodes[row][col][layout];
            if (usage < 4 || usage > 0xe7) continue;
            uint8_t mask = (uint8_t)(1U << (usage % 8));
            if (usage >= 0xe0)
            {
                usb->modifiers |= mask;
                bluetooth->modifiers |= mask;
            }
            else if (!(usb->keys[usage / 8] & mask))
            {
                usb->keys[usage / 8] |= mask;
                if (ordinary < 6) bluetooth->keys[ordinary++] = (uint8_t)usage;
            }
        }
}

void keyboard_to_boot(const usb_hid_nkro_report_t *keys, usb_hid_keyboard_report_t *out)
{
    memset(out, 0, sizeof *out);
    out->modifiers = keys->modifiers;
    unsigned n     = 0;
    for (unsigned key = 4; key < 0xe0 && n < 6; ++key)
        if (keys->keys[key / 8] & (1U << (key % 8))) out->keys[n++] = (uint8_t)key;
}
