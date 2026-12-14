#ifndef KEYBOARD_REPORTS_H
#define KEYBOARD_REPORTS_H

#include <stdint.h>

#include "usb_hid.h"

#define KEYBOARD_REPORT_ROWS 6
#define KEYBOARD_REPORT_COLS 17

/* USB gets the complete state; the existing Bluetooth module keeps six keys.
   Custom firmware keycodes and empty matrix positions are never sent as HID. */
void keyboard_build_reports(const uint32_t rows[KEYBOARD_REPORT_ROWS],
                            const uint16_t keycodes[KEYBOARD_REPORT_ROWS][KEYBOARD_REPORT_COLS][2],
                            uint8_t layout, usb_hid_nkro_report_t *usb, usb_hid_keyboard_report_t *bluetooth);
void keyboard_to_boot(const usb_hid_nkro_report_t *, usb_hid_keyboard_report_t *);
#endif
