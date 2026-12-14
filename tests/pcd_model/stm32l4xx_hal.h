#ifndef TEST_STM32_HAL_H
#define TEST_STM32_HAL_H
#include <stdbool.h>
#include <stddef.h>

#include "stm32l4xx.h"
#define USB_HID_HAL_PCD_EP0_PATCH_VERSION 1U
/* Implementation is extracted from the real patched HAL, not mocked here. */
void USB_HID_HAL_PCD_EP0_Patch_v1_Required(void);
#define USE_HAL_PCD_REGISTER_CALLBACKS 0
#define USE_USB_DOUBLE_BUFFER 0
#define PCD_SPEED_FULL 2U
#define PCD_SNG_BUF 0U
#define EP_TYPE_CTRL 0U
#define EP_TYPE_ISOC 1U
#define EP_TYPE_BULK 2U
#define EP_TYPE_INTR 3U
#define PCD_ENDP0 0U
#define USB_ISTR_DIR 0x10U
#define USB_ISTR_L1REQ 0x80U
#define USB_ISTR_SOF 0x200U
#define USB_ISTR_ESOF 0x100U
#define USB_EP_RX_STRX USB_EPRX_STAT
#define USB_LPMCSR_BESL 0xf0U
#define LPM_L0 0U
#define LPM_L1 1U
#define PCD_LPM_L0_ACTIVE 0U
#define PCD_LPM_L1_ACTIVE 1U
typedef enum
{
    HAL_OK,
    HAL_ERROR,
    HAL_BUSY
} HAL_StatusTypeDef;
typedef enum
{
    HAL_PCD_STATE_RESET,
    HAL_PCD_STATE_READY
} PCD_StateTypeDef;
typedef struct
{
    uint8_t num, is_in, is_stall, type, doublebuffer;
    uint16_t pmaadress;
    uint8_t *xfer_buff;
    uint32_t xfer_len, xfer_count, maxpacket;
} PCD_EPTypeDef;
typedef struct
{
    uint32_t dev_endpoints, speed, lpm_enable, low_power_enable;
} PCD_InitTypeDef;
typedef struct
{
    USB_TypeDef *Instance;
    PCD_InitTypeDef Init;
    PCD_StateTypeDef State;
    uint8_t USB_Address;
    PCD_EPTypeDef IN_ep[8], OUT_ep[8];
    uint32_t Setup[12];
    uint32_t LPM_State, BESL;
} PCD_HandleTypeDef;
extern uint32_t model_now;
extern uint16_t model_registers[8];
extern bool model_fail_start;
uint32_t HAL_GetTick(void);
PCD_StateTypeDef HAL_PCD_GetState(PCD_HandleTypeDef *pcd);
HAL_StatusTypeDef HAL_PCD_Start(PCD_HandleTypeDef *pcd);
HAL_StatusTypeDef HAL_PCD_Stop(PCD_HandleTypeDef *pcd);
HAL_StatusTypeDef HAL_PCD_SetAddress(PCD_HandleTypeDef *pcd, uint8_t address);
HAL_StatusTypeDef HAL_PCDEx_PMAConfig(PCD_HandleTypeDef *pcd, uint16_t ep, uint16_t kind, uint32_t address);
HAL_StatusTypeDef HAL_PCD_EP_Open(PCD_HandleTypeDef *pcd, uint8_t ep, uint16_t max, uint8_t type);
HAL_StatusTypeDef HAL_PCD_EP_Close(PCD_HandleTypeDef *pcd, uint8_t ep);
HAL_StatusTypeDef HAL_PCD_EP_Abort(PCD_HandleTypeDef *pcd, uint8_t ep);
HAL_StatusTypeDef HAL_PCD_EP_Transmit(PCD_HandleTypeDef *pcd, uint8_t ep, uint8_t *bytes, uint32_t length);
HAL_StatusTypeDef HAL_PCD_EP_Receive(PCD_HandleTypeDef *pcd, uint8_t ep, uint8_t *bytes, uint32_t length);
uint32_t HAL_PCD_EP_GetRxCount(const PCD_HandleTypeDef *pcd, uint8_t ep);
HAL_StatusTypeDef HAL_PCD_EP_SetStall(PCD_HandleTypeDef *pcd, uint8_t ep);
HAL_StatusTypeDef HAL_PCD_EP_ClrStall(PCD_HandleTypeDef *pcd, uint8_t ep);
void HAL_PCD_IRQHandler(PCD_HandleTypeDef *pcd);
void HAL_PCD_ResetCallback(PCD_HandleTypeDef *pcd);
void HAL_PCD_SetupStageCallback(PCD_HandleTypeDef *pcd);
void HAL_PCD_DataInStageCallback(PCD_HandleTypeDef *pcd, uint8_t ep);
void HAL_PCD_DataOutStageCallback(PCD_HandleTypeDef *pcd, uint8_t ep);
void HAL_PCD_SuspendCallback(PCD_HandleTypeDef *pcd);
void HAL_PCD_ResumeCallback(PCD_HandleTypeDef *pcd);
void HAL_PCD_SOFCallback(PCD_HandleTypeDef *pcd);
void HAL_PCDEx_LPM_Callback(PCD_HandleTypeDef *pcd, unsigned state);
uint32_t USB_ReadInterrupts(USB_TypeDef *usb);
void USB_ReadPMA(USB_TypeDef *usb, uint8_t *bytes, uint16_t address, uint16_t length);
HAL_StatusTypeDef USB_EPStartXfer(USB_TypeDef *usb, PCD_EPTypeDef *ep);
void model_set_status(uint8_t ep, uint16_t mask, uint16_t status);
void model_clear_ctr(uint8_t ep, uint16_t flags);
#define __HAL_PCD_GET_FLAG(pcd, flag) ((pcd)->Instance->ISTR & (flag))
#define __HAL_PCD_CLEAR_FLAG(pcd, flag) model_clear_interrupt(flag)
#define PCD_GET_ENDPOINT(usb, ep) model_ep_read(ep)
#define PCD_GET_EP_TX_CNT(usb, ep) (test_pma[(ep) * 4U + 1U])
#define PCD_GET_EP_RX_CNT(usb, ep) (test_pma[(ep) * 4U + 3U] & 0x3ffU)
#define PCD_CLEAR_TX_EP_CTR(usb, ep) model_clear_ctr(ep, USB_EP_CTR_TX)
#define PCD_CLEAR_RX_EP_CTR(usb, ep) model_clear_ctr(ep, USB_EP_CTR_RX)
#define PCD_SET_EP_RX_STATUS(usb, ep, status) model_set_status(ep, USB_EPRX_STAT, status)
#endif
