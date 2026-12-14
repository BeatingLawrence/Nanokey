#include "usb_hid_stm32_pcd.h"

#include <stddef.h>
#include <string.h>

#include "usb_hid_descriptors.h"
#include "usb_hid_port.h"

#if !defined(STM32L432xx)
#error "This adapter's PMA layout targets STM32L432xx USB FS."
#endif
#if USE_HAL_PCD_REGISTER_CALLBACKS != 0
#error "This adapter provides the PCD callbacks; use USE_HAL_PCD_REGISTER_CALLBACKS=0."
#endif
#if !defined(USB_HID_HAL_PCD_EP0_PATCH_VERSION) || USB_HID_HAL_PCD_EP0_PATCH_VERSION != 1U
#error "USB HID: HAL PCD EP0 patch v1 missing/incompatible. Apply hal_pcd_ep0.patch; see HAL_PCD_NOTES.md."
#endif

/* Reserve all eight BTABLE entries, then the control and four HID interfaces. */
enum
{
    PMA_EP0_RX      = 0x40,
    PMA_EP0_TX      = 0x80,
    PMA_KEYBOARD_TX = 0xc0,
    PMA_CONSUMER_TX = 0xc8,
    PMA_NKRO_TX     = 0xca,
    PMA_MESSAGE_TX  = 0xe8,
    PMA_MESSAGE_RX  = 0x128
};
_Static_assert(PMA_EP0_RX >= 64 && PMA_EP0_RX + 64 <= PMA_EP0_TX && PMA_EP0_TX + 64 <= PMA_KEYBOARD_TX &&
                   PMA_KEYBOARD_TX + 8 <= PMA_CONSUMER_TX && PMA_CONSUMER_TX + 2 <= PMA_NKRO_TX &&
                   PMA_NKRO_TX + USB_HID_NKRO_SIZE + 1 <= PMA_MESSAGE_TX &&
                   PMA_MESSAGE_TX + USB_HID_MESSAGE_SIZE <= PMA_MESSAGE_RX &&
                   PMA_MESSAGE_RX + USB_HID_MESSAGE_SIZE <= 1024,
               "USB PMA buffers overlap or exceed peripheral memory");
static PCD_HandleTypeDef *device;
static bool started, in_irq, io_failed, receive_pending, receive_status;
static bool message_receive_pending, message_receive_active;
static struct
{
    /* HAL's PMA writer accesses whole halfwords, including odd-sized packets.
       Keep padded, persistent buffers until the transfer has completed. */
    uint8_t bytes[USB_HID_EP0_SIZE];
    uint16_t length;
    bool pending, active;
} tx[USB_HID_INTERFACE_COUNT + 1];
static uint8_t receive_buffer[USB_HID_EP0_SIZE];
static uint8_t message_receive_buffer[USB_HID_MESSAGE_SIZE];
static const uint8_t packet_sizes[] = {USB_HID_EP0_SIZE, 8, 2, USB_HID_NKRO_SIZE, USB_HID_MESSAGE_SIZE};

static void checked(HAL_StatusTypeDef result)
{
    if (result != HAL_OK) io_failed = true;
}
static void flush(void)
{
    if (!device || !started || in_irq) return;
    if (receive_pending)
    {
        receive_pending = false;
        checked(HAL_PCD_EP_Receive(device, 0, receive_buffer, receive_status ? 0 : sizeof receive_buffer));
    }
    if (message_receive_pending)
    {
        message_receive_pending = false;
        message_receive_active  = true;
        checked(HAL_PCD_EP_Receive(device, USB_HID_MESSAGE_OUT_EP, message_receive_buffer,
                                   sizeof message_receive_buffer));
    }
    for (uint8_t ep = 0; ep <= USB_HID_INTERFACE_COUNT; ++ep)
    {
        if (!tx[ep].pending) continue;
        tx[ep].pending = false;
        tx[ep].active  = true;
        checked(HAL_PCD_EP_Transmit(device, (uint8_t)(0x80U | ep), tx[ep].bytes, tx[ep].length));
    }
}
uint32_t usb_hid_port_lock(void)
{
    uint32_t key = __get_PRIMASK();
    __disable_irq();
    __DMB();
    return key;
}
void usb_hid_port_unlock(uint32_t key)
{
    __DMB();
    __set_PRIMASK(key);
}
void usb_hid_port_connect(void)
{
    started = true;
    checked(HAL_PCD_Start(device));
    flush();
}
void usb_hid_port_disconnect(void)
{
    started                 = false;
    receive_pending         = false;
    message_receive_pending = message_receive_active = false;
    memset(tx, 0, sizeof tx);
    checked(HAL_PCD_Stop(device));
}
void usb_hid_port_set_address(uint8_t address) { checked(HAL_PCD_SetAddress(device, address)); }
void usb_hid_port_configure(bool configured)
{
    message_receive_pending = message_receive_active = false;
    checked(HAL_PCD_EP_Close(device, USB_HID_MESSAGE_OUT_EP));
    for (uint8_t ep = 1; ep <= USB_HID_INTERFACE_COUNT; ++ep)
    {
        tx[ep].pending = tx[ep].active = false;
        checked(HAL_PCD_EP_Close(device, (uint8_t)(0x80U | ep)));
        if (configured)
        {
            device->IN_ep[ep].is_stall = 0;
            checked(HAL_PCD_EP_Open(device, (uint8_t)(0x80U | ep), packet_sizes[ep], EP_TYPE_INTR));
        }
    }
    if (configured)
    {
        device->OUT_ep[USB_HID_MESSAGE_OUT_EP].is_stall = 0;
        checked(HAL_PCD_EP_Open(device, USB_HID_MESSAGE_OUT_EP, USB_HID_MESSAGE_SIZE, EP_TYPE_INTR));
        checked(HAL_PCD_EP_Abort(device, USB_HID_MESSAGE_OUT_EP));
    }
}
void usb_hid_port_bus_reset(void)
{
    tx[0].pending = tx[0].active = false;
    device->IN_ep[0].is_stall = device->OUT_ep[0].is_stall = 0;
    checked(HAL_PCD_EP_Open(device, 0, USB_HID_EP0_SIZE, EP_TYPE_CTRL));
    checked(HAL_PCD_EP_Open(device, 0x80, USB_HID_EP0_SIZE, EP_TYPE_CTRL));
    checked(HAL_PCD_SetAddress(device, 0));
    usb_hid_port_control_listen();
}
void usb_hid_port_control_reset(void)
{
    tx[0].pending = tx[0].active = false;
    receive_pending              = false;
    checked(HAL_PCD_EP_Abort(device, 0x80));
    checked(HAL_PCD_EP_Abort(device, 0));
    /* SETUP already resets STALL and sets DATA1 in hardware. ClrStall would
       incorrectly reset those toggles to DATA0. Clear only the HAL metadata. */
    device->IN_ep[0].is_stall = device->OUT_ep[0].is_stall = 0;
}
void usb_hid_port_control_listen(void) { usb_hid_port_control_receive(false); }
void usb_hid_port_control_receive(bool status_only)
{
    receive_pending = true;
    receive_status  = status_only;
    flush();
}
void usb_hid_port_message_receive(void)
{
    message_receive_pending = true;
    flush();
}
void usb_hid_port_control_stall(void)
{
    receive_pending = false;
    tx[0].pending = tx[0].active = false;
    checked(HAL_PCD_EP_SetStall(device, 0));
    checked(HAL_PCD_EP_SetStall(device, 0x80));
}
void usb_hid_port_transmit(uint8_t endpoint, const uint8_t *bytes, uint16_t length)
{
    uint8_t ep = endpoint & 0x7fU;
    if (ep > USB_HID_INTERFACE_COUNT || length > packet_sizes[ep] || (length && !bytes))
    {
        io_failed = true;
        return;
    }
    if (length) memcpy(tx[ep].bytes, bytes, length);
    if (length < sizeof tx[ep].bytes) tx[ep].bytes[length] = 0;
    tx[ep].length  = length;
    tx[ep].pending = true;
    flush();
}
void usb_hid_port_cancel(uint8_t endpoint)
{
    uint8_t ep = endpoint & 0x7fU;
    if (endpoint & 0x80U)
        tx[ep].pending = tx[ep].active = false;
    else
        message_receive_pending = message_receive_active = false;
    checked(HAL_PCD_EP_Abort(device, endpoint));
}
void usb_hid_port_set_halt(uint8_t endpoint, bool halted)
{
    usb_hid_port_cancel(endpoint);
    checked(halted ? HAL_PCD_EP_SetStall(device, endpoint) : HAL_PCD_EP_ClrStall(device, endpoint));
    /* HAL ClearStall makes OUT VALID. Keep it NAK until the core reserves a
       receive slot and flush() has drained any old completion in this IRQ. */
    if (!(endpoint & 0x80U) && !halted) checked(HAL_PCD_EP_Abort(device, endpoint));
}

bool usb_hid_stm32_pcd_init(PCD_HandleTypeDef *pcd, const usb_hid_config_t *config)
{
    if (!pcd || pcd->Instance != USB || HAL_PCD_GetState(pcd) != HAL_PCD_STATE_READY ||
        pcd->Init.dev_endpoints < USB_HID_INTERFACE_COUNT + 1 || pcd->Init.dev_endpoints > 8 ||
        pcd->Init.speed != PCD_SPEED_FULL || pcd->Init.lpm_enable || pcd->Init.low_power_enable)
        return false;
    /* This symbol must come from the patched HAL source, not a build flag.
       It also detects replacement of only the .c while keeping a patched .h. */
    USB_HID_HAL_PCD_EP0_Patch_v1_Required();
    uint32_t key = usb_hid_port_lock();
    usb_hid_shutdown();
    device  = pcd;
    started = in_irq = io_failed = receive_pending = false;
    message_receive_pending = message_receive_active = false;
    memset(tx, 0, sizeof tx);
    checked(HAL_PCDEx_PMAConfig(pcd, 0, PCD_SNG_BUF, PMA_EP0_RX));
    checked(HAL_PCDEx_PMAConfig(pcd, 0x80, PCD_SNG_BUF, PMA_EP0_TX));
    checked(HAL_PCDEx_PMAConfig(pcd, USB_HID_KEYBOARD_EP, PCD_SNG_BUF, PMA_KEYBOARD_TX));
    checked(HAL_PCDEx_PMAConfig(pcd, USB_HID_CONSUMER_EP, PCD_SNG_BUF, PMA_CONSUMER_TX));
    checked(HAL_PCDEx_PMAConfig(pcd, USB_HID_NKRO_EP, PCD_SNG_BUF, PMA_NKRO_TX));
    checked(HAL_PCDEx_PMAConfig(pcd, USB_HID_MESSAGE_IN_EP, PCD_SNG_BUF, PMA_MESSAGE_TX));
    checked(HAL_PCDEx_PMAConfig(pcd, USB_HID_MESSAGE_OUT_EP, PCD_SNG_BUF, PMA_MESSAGE_RX));
    bool ok = !io_failed && usb_hid_init(config, HAL_GetTick()) && !io_failed;
    if (!ok) usb_hid_shutdown();
    usb_hid_port_unlock(key);
    return ok;
}
void usb_hid_stm32_pcd_irq_handler(PCD_HandleTypeDef *pcd)
{
    if (pcd != device || !started) return;
    /* The bundled HAL clears these errors without an application callback.
       Observe them through its public macros; all writes remain inside HAL. */
    bool overflow  = __HAL_PCD_GET_FLAG(pcd, USB_ISTR_PMAOVR) != 0;
    bool bus_error = __HAL_PCD_GET_FLAG(pcd, USB_ISTR_ERR) != 0;
    in_irq         = true;
    HAL_PCD_IRQHandler(pcd);
    /* Delay rearming until HAL has drained old completions. Otherwise a stale
       CTR after ClearFeature/SETUP could consume a newly queued report. */
    in_irq = false;
    if (started && overflow && !__HAL_PCD_GET_FLAG(pcd, USB_ISTR_PMAOVR))
        usb_hid_on_bus_error(true, HAL_GetTick());
    else if (started && bus_error && !__HAL_PCD_GET_FLAG(pcd, USB_ISTR_ERR))
        usb_hid_on_bus_error(false, HAL_GetTick());
    if (io_failed)
    {
        io_failed = false;
        usb_hid_on_bus_error(true, HAL_GetTick());
    }
    flush();
}
void HAL_PCD_ResetCallback(PCD_HandleTypeDef *pcd)
{
    if (pcd == device && started) usb_hid_on_reset(HAL_GetTick());
}
void HAL_PCD_SetupStageCallback(PCD_HandleTypeDef *pcd)
{
    if (pcd == device && started)
    {
        if (HAL_PCD_EP_GetRxCount(pcd, 0) == 8)
            usb_hid_on_setup((const uint8_t *)pcd->Setup, HAL_GetTick());
        else
            usb_hid_port_control_stall();
    }
}
void HAL_PCD_DataInStageCallback(PCD_HandleTypeDef *pcd, uint8_t ep)
{
    if (pcd == device && started && ep <= USB_HID_INTERFACE_COUNT && tx[ep].active)
    {
        tx[ep].active = false;
        usb_hid_on_in_complete(ep, HAL_GetTick());
    }
}
void HAL_PCD_DataOutStageCallback(PCD_HandleTypeDef *pcd, uint8_t ep)
{
    if (pcd == device && started && ep == 0)
        usb_hid_on_control_out(receive_buffer, (uint16_t)HAL_PCD_EP_GetRxCount(pcd, ep), HAL_GetTick());
    else if (pcd == device && started && ep == USB_HID_MESSAGE_OUT_EP && message_receive_active)
    {
        message_receive_active = false;
        usb_hid_on_message_out(message_receive_buffer, (uint16_t)HAL_PCD_EP_GetRxCount(pcd, ep),
                               HAL_GetTick());
    }
}
void HAL_PCD_SuspendCallback(PCD_HandleTypeDef *pcd)
{
    if (pcd == device && started) usb_hid_on_suspend(HAL_GetTick());
}
void HAL_PCD_ResumeCallback(PCD_HandleTypeDef *pcd)
{
    if (pcd == device && started) usb_hid_on_resume(HAL_GetTick());
}
