/* Minimal CMSIS register model for the HAL PCD adapter tests. */
#ifndef TEST_STM32L4XX_H
#define TEST_STM32L4XX_H
#include <stdint.h>
#define STM32L432xx 1
typedef struct
{
    volatile uint16_t CNTR, ISTR, FNR, DADDR, BTABLE, LPMCSR, BCDR;
} USB_TypeDef;
extern USB_TypeDef test_usb;
extern uint16_t test_pma[512];
extern uint32_t SystemCoreClock;
#define USB (&test_usb)
#define USB_EP_CTR_RX 0x8000U
#define USB_EP_DTOG_RX 0x4000U
#define USB_EPRX_STAT 0x3000U
#define USB_EP_SETUP 0x0800U
#define USB_EP_T_FIELD 0x0600U
#define USB_EP_KIND 0x0100U
#define USB_EP_CTR_TX 0x0080U
#define USB_EP_DTOG_TX 0x0040U
#define USB_EPTX_STAT 0x0030U
#define USB_EPADDR_FIELD 0x000fU
#define USB_EP_CONTROL 0x0200U
#define USB_EP_INTERRUPT 0x0600U
#define USB_EP_TX_NAK 0x0020U
#define USB_EP_TX_STALL 0x0010U
#define USB_EP_TX_VALID 0x0030U
#define USB_EP_RX_NAK 0x2000U
#define USB_EP_RX_STALL 0x1000U
#define USB_EP_RX_VALID 0x3000U
#define USB_CNTR_CTRM 0x8000U
#define USB_CNTR_PMAOVRM 0x4000U
#define USB_CNTR_ERRM 0x2000U
#define USB_CNTR_WKUPM 0x1000U
#define USB_CNTR_SUSPM 0x0800U
#define USB_CNTR_RESETM 0x0400U
#define USB_CNTR_FSUSP 0x0008U
#define USB_CNTR_LPMODE 0x0004U
#define USB_CNTR_FRES 0x0001U
#define USB_ISTR_CTR 0x8000U
#define USB_ISTR_PMAOVR 0x4000U
#define USB_ISTR_ERR 0x2000U
#define USB_ISTR_WKUP 0x1000U
#define USB_ISTR_SUSP 0x0800U
#define USB_ISTR_RESET 0x0400U
#define USB_ISTR_EP_ID 0x000fU
#define USB_DADDR_EF 0x0080U
#define USB_BCDR_DPPU 0x8000U
uint16_t model_ep_read(uint8_t ep);
void model_ep_write(uint8_t ep, uint16_t value);
void model_clear_interrupt(uint16_t flags);
static inline uint32_t __get_PRIMASK(void) { return 0; }
static inline void __disable_irq(void) {}
static inline void __set_PRIMASK(uint32_t key) { (void)key; }
static inline void __DMB(void) {}
static inline void __NOP(void) {}
#endif
