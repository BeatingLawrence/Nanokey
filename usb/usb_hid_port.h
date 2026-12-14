#ifndef USB_HID_PORT_H
#define USB_HID_PORT_H

#include "usb_hid.h"

/* Internal platform contract. Core entry points below run with the USB IRQ
   excluded. A backend must copy TX data synchronously, retain a pending packet
   for hardware retries until ACK, and call completion exactly once per ACK. */
uint32_t usb_hid_port_lock(void);
void usb_hid_port_unlock(uint32_t key);
void usb_hid_port_connect(void);
void usb_hid_port_disconnect(void);
void usb_hid_port_bus_reset(void);
void usb_hid_port_configure(bool configured);
void usb_hid_port_set_address(uint8_t address);
void usb_hid_port_control_reset(void);
void usb_hid_port_control_listen(void);
void usb_hid_port_control_receive(bool status_only);
void usb_hid_port_control_stall(void);
void usb_hid_port_transmit(uint8_t endpoint, const uint8_t *data, uint16_t length);
/* Arm exactly one vendor OUT report. Leave NAK until this is called again. */
void usb_hid_port_message_receive(void);
/* Cancel a packet without changing the host's data-toggle synchronization. */
void usb_hid_port_cancel(uint8_t endpoint);
/* Setting halt cancels the pending packet; clearing it resets DATA toggle to 0. */
void usb_hid_port_set_halt(uint8_t endpoint, bool halted);

void usb_hid_on_reset(uint32_t now_ms);
void usb_hid_on_setup(const uint8_t setup[8], uint32_t now_ms);
void usb_hid_on_in_complete(uint8_t endpoint, uint32_t now_ms);
void usb_hid_on_control_out(const uint8_t *data, uint16_t length, uint32_t now_ms);
void usb_hid_on_message_out(const uint8_t *data, uint16_t length, uint32_t now_ms);
void usb_hid_on_suspend(uint32_t now_ms);
void usb_hid_on_resume(uint32_t now_ms);
void usb_hid_on_bus_error(bool fatal, uint32_t now_ms);

#endif
