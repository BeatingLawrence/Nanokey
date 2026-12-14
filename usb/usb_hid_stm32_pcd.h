#ifndef USB_HID_STM32_PCD_H
#define USB_HID_STM32_PCD_H
#include "stm32l4xx_hal.h"
#include "usb_hid.h"
#ifdef __cplusplus
extern "C"
{
#endif
    /* Bind an already initialized HAL PCD handle for STM32L432 USB FS.
       The adapter owns the PCD callbacks and PMA allocation. HAL PCD callback
       registration must be disabled (the Cube default). Use HAL_GetTick() as
       the time base for usb_hid_poll(). See README.md and HAL_PCD_NOTES.md. */
    bool usb_hid_stm32_pcd_init(PCD_HandleTypeDef *pcd, const usb_hid_config_t *config);
    /* Route USB_IRQHandler here: this delegates all interrupt handling to HAL. */
    void usb_hid_stm32_pcd_irq_handler(PCD_HandleTypeDef *pcd);
#ifdef __cplusplus
}
#endif
#endif
