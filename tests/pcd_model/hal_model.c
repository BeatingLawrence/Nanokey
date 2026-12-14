/* Simulate HAL endpoint APIs. The IRQ state machine itself is extracted from
   the repository's real HAL source, including its EP0 compatibility fixes. */
#include <assert.h>
#include <string.h>

#include "stm32l4xx_hal.h"
bool model_fail_start;
#define FIXED (USB_EP_T_FIELD | USB_EP_KIND | USB_EPADDR_FIELD)
#define CTR (USB_EP_CTR_RX | USB_EP_CTR_TX)
void model_set_status(uint8_t ep, uint16_t mask, uint16_t status)
{
    uint16_t old = model_ep_read(ep);
    model_ep_write(ep, (uint16_t)((old & FIXED) | CTR | ((old ^ status) & mask)));
}
void model_clear_ctr(uint8_t ep, uint16_t flags)
{
    model_ep_write(ep, (uint16_t)((model_ep_read(ep) & FIXED) | (CTR & ~flags)));
}
uint32_t HAL_GetTick(void) { return model_now; }
PCD_StateTypeDef HAL_PCD_GetState(PCD_HandleTypeDef *pcd) { return pcd->State; }
HAL_StatusTypeDef HAL_PCD_Start(PCD_HandleTypeDef *pcd)
{
    if (model_fail_start) return HAL_ERROR;
    pcd->Instance->CNTR = USB_CNTR_CTRM | USB_CNTR_RESETM | USB_CNTR_SUSPM | USB_CNTR_WKUPM;
    pcd->Instance->BCDR |= USB_BCDR_DPPU;
    return HAL_OK;
}
HAL_StatusTypeDef HAL_PCD_Stop(PCD_HandleTypeDef *pcd)
{
    pcd->Instance->BCDR &= (uint16_t)~USB_BCDR_DPPU;
    memset(model_registers, 0, sizeof(uint16_t) * 8);
    model_clear_interrupt(0xffff);
    pcd->Instance->CNTR = USB_CNTR_FRES | 2U; /* HAL powers down on Stop. */
    return HAL_OK;
}
HAL_StatusTypeDef HAL_PCD_SetAddress(PCD_HandleTypeDef *pcd, uint8_t address)
{
    pcd->USB_Address = address;
    if (!address) pcd->Instance->DADDR = USB_DADDR_EF;
    return HAL_OK;
}
HAL_StatusTypeDef HAL_PCDEx_PMAConfig(PCD_HandleTypeDef *pcd, uint16_t address, uint16_t kind, uint32_t pma)
{
    assert(kind == PCD_SNG_BUF);
    PCD_EPTypeDef *ep = address & 0x80 ? &pcd->IN_ep[address & 0x7f] : &pcd->OUT_ep[address];
    ep->pmaadress     = (uint16_t)pma;
    ep->doublebuffer  = 0;
    return HAL_OK;
}
HAL_StatusTypeDef HAL_PCD_EP_Open(PCD_HandleTypeDef *pcd, uint8_t address, uint16_t max, uint8_t type)
{
    uint8_t i         = address & 0x7f;
    PCD_EPTypeDef *ep = address & 0x80 ? &pcd->IN_ep[i] : &pcd->OUT_ep[i];
    ep->num           = i;
    ep->is_in         = (address & 0x80) != 0;
    ep->maxpacket     = max;
    ep->type          = type;
    uint16_t old      = model_ep_read(i);
    uint16_t fixed =
        (uint16_t)((old & USB_EP_KIND) | i | (type == EP_TYPE_CTRL ? USB_EP_CONTROL : USB_EP_INTERRUPT));
    model_ep_write(i, (uint16_t)(fixed | CTR | (old & (ep->is_in ? USB_EP_DTOG_TX : USB_EP_DTOG_RX))));
    test_pma[i * 4U + (ep->is_in ? 0 : 2)] = ep->pmaadress;
    if (!ep->is_in) test_pma[i * 4U + 3] = 0x8400;
    model_set_status(i, ep->is_in ? USB_EPTX_STAT : USB_EPRX_STAT,
                     ep->is_in ? USB_EP_TX_NAK : USB_EP_RX_VALID);
    return HAL_OK;
}
HAL_StatusTypeDef HAL_PCD_EP_Close(PCD_HandleTypeDef *pcd, uint8_t address)
{
    (void)pcd;
    uint8_t i    = address & 0x7f;
    uint16_t old = model_ep_read(i), toggle = address & 0x80 ? USB_EP_DTOG_TX : USB_EP_DTOG_RX;
    model_ep_write(i, (uint16_t)((old & FIXED) | CTR | (old & toggle)));
    model_set_status(i, address & 0x80 ? USB_EPTX_STAT : USB_EPRX_STAT, 0);
    return HAL_OK;
}
HAL_StatusTypeDef HAL_PCD_EP_Abort(PCD_HandleTypeDef *pcd, uint8_t address)
{
    (void)pcd;
    model_set_status(address & 0x7f, address & 0x80 ? USB_EPTX_STAT : USB_EPRX_STAT,
                     address & 0x80 ? USB_EP_TX_NAK : USB_EP_RX_NAK);
    return HAL_OK;
}
void USB_ReadPMA(USB_TypeDef *usb, uint8_t *bytes, uint16_t address, uint16_t length)
{
    (void)usb;
    assert(address + length <= sizeof test_pma);
    for (uint16_t i = 0; i < length; ++i)
        bytes[i] = (uint8_t)(test_pma[(address + i) / 2U] >> ((i & 1U) * 8U));
}
HAL_StatusTypeDef USB_EPStartXfer(USB_TypeDef *usb, PCD_EPTypeDef *ep)
{
    (void)usb;
    uint8_t i = ep->num;
    if (ep->is_in)
    {
        uint32_t count = ep->xfer_len < ep->maxpacket ? ep->xfer_len : ep->maxpacket;
        assert(ep->pmaadress + count <= sizeof test_pma);
        /* Match HAL's whole-halfword read, including the final padding byte. */
        for (uint32_t n = 0; n < count; n += 2)
            test_pma[(ep->pmaadress + n) / 2] =
                (uint16_t)(ep->xfer_buff[n] | ((uint16_t)ep->xfer_buff[n + 1] << 8));
        test_pma[i * 4U + 1] = (uint16_t)count;
        model_set_status(i, USB_EPTX_STAT, USB_EP_TX_VALID);
    }
    else
    {
        uint16_t old   = model_ep_read(i);
        uint16_t fixed = (uint16_t)(old & (FIXED & ~USB_EP_KIND));
        if (!ep->xfer_len && ep->type == EP_TYPE_CTRL) fixed |= USB_EP_KIND;
        model_ep_write(i, (uint16_t)(fixed | CTR));
        ep->xfer_len         = ep->xfer_len > ep->maxpacket ? ep->xfer_len - ep->maxpacket : 0;
        test_pma[i * 4U + 3] = 0x8400;
        model_set_status(i, USB_EPRX_STAT, USB_EP_RX_VALID);
    }
    return HAL_OK;
}
HAL_StatusTypeDef HAL_PCD_EP_Transmit(PCD_HandleTypeDef *pcd, uint8_t address, uint8_t *bytes,
                                      uint32_t length)
{
    PCD_EPTypeDef *ep = &pcd->IN_ep[address & 0x7f];
    ep->xfer_buff     = bytes;
    ep->xfer_len      = length;
    ep->xfer_count    = 0;
    ep->is_in         = 1;
    return USB_EPStartXfer(pcd->Instance, ep);
}
HAL_StatusTypeDef HAL_PCD_EP_Receive(PCD_HandleTypeDef *pcd, uint8_t address, uint8_t *bytes, uint32_t length)
{
    PCD_EPTypeDef *ep = &pcd->OUT_ep[address & 0x7f];
    ep->xfer_buff     = bytes;
    ep->xfer_len      = length;
    ep->xfer_count    = 0;
    ep->is_in         = 0;
    return USB_EPStartXfer(pcd->Instance, ep);
}
uint32_t HAL_PCD_EP_GetRxCount(const PCD_HandleTypeDef *pcd, uint8_t address)
{
    return pcd->OUT_ep[address & 0x7f].xfer_count;
}
HAL_StatusTypeDef HAL_PCD_EP_SetStall(PCD_HandleTypeDef *pcd, uint8_t address)
{
    PCD_EPTypeDef *ep = address & 0x80 ? &pcd->IN_ep[address & 0x7f] : &pcd->OUT_ep[address];
    ep->is_stall      = 1;
    model_set_status(address & 0x7f, address & 0x80 ? USB_EPTX_STAT : USB_EPRX_STAT,
                     address & 0x80 ? USB_EP_TX_STALL : USB_EP_RX_STALL);
    return HAL_OK;
}
HAL_StatusTypeDef HAL_PCD_EP_ClrStall(PCD_HandleTypeDef *pcd, uint8_t address)
{
    PCD_EPTypeDef *ep = address & 0x80 ? &pcd->IN_ep[address & 0x7f] : &pcd->OUT_ep[address];
    ep->is_stall      = 0;
    uint8_t i         = address & 0x7f;
    uint16_t old      = model_ep_read(i);
    model_ep_write(i,
                   (uint16_t)((old & FIXED) | CTR | (old & (ep->is_in ? USB_EP_DTOG_TX : USB_EP_DTOG_RX))));
    model_set_status(i, ep->is_in ? USB_EPTX_STAT : USB_EPRX_STAT,
                     ep->is_in ? USB_EP_TX_NAK : USB_EP_RX_VALID);
    return HAL_OK;
}
uint32_t USB_ReadInterrupts(USB_TypeDef *usb) { return usb->ISTR; }
void HAL_PCDEx_LPM_Callback(PCD_HandleTypeDef *pcd, unsigned state)
{
    (void)pcd;
    (void)state;
}
void HAL_PCD_SOFCallback(PCD_HandleTypeDef *pcd) { (void)pcd; }
