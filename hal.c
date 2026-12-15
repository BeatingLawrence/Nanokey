#include "hal.h"

#include "Drivers/STM32L4xx_HAL_Driver/Inc/stm32l4xx_hal.h"
#include "ledmatrix.h"
#include "stm32l4xx_hal_i2c.h"
#include "stm32l4xx_hal_pcd.h"
#include "stm32l4xx_hal_rng.h"
#include "stm32l4xx_hal_uart.h"
#include "types.h"
#include "usb_hid.h"
#include "usb_hid_stm32_pcd.h"

#define TXRX_BUF_SIZE 128

static setupInstructions _setup;
uint8_t rxBuf[TXRX_BUF_SIZE];
uint8_t txBuf[TXRX_BUF_SIZE];
uint16_t rxBufSize   = 0;
uint16_t txBufSize   = 0;
uint8_t rxByte       = 0;
uint16_t rxBufCursor = 0;
bool txInProgress;

void clearBuf();
void rxEnable();

//=======================GENERAL===========================

void HALsetup(setupInstructions setup)
{
    _setup = setup;

    clearBuf();
    rxEnable();
}

void delayms(uint32_t ms) { HAL_Delay(ms); }

void deinitHAL()
{
    HAL_I2C_DeInit(_setup.i2ch);
    HAL_RNG_DeInit(_setup.rngh);
    usb_hid_shutdown();
    HAL_PCD_DeInit(_setup.pcdh);
    HAL_UART_DeInit(_setup.uarth);
}

uint32_t getCurrentTicks() { return HAL_GetTick(); }

void pauseUntil(uint32_t prevTicks, uint32_t minimum)
{
    while ((HAL_GetTick() - prevTicks) < minimum)
    {
        __WFI();
    }
}

//=========================GPIO============================

void writePin(uint8_t pin, bool state)
{
    state = syspins[pin].inverted ? !state : state;
    HAL_GPIO_WritePin(syspins[pin].port, syspins[pin].pin, state ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

bool readPin(uint8_t pin)
{
    return HAL_GPIO_ReadPin(syspins[pin].port, syspins[pin].pin) ==
           (syspins[pin].inverted ? GPIO_PIN_RESET : GPIO_PIN_SET);
}

//===========================I2C============================

static uint8_t i2cHALSlaveAddr;

void i2csetSlaveAddr(uint8_t addr) { i2cHALSlaveAddr = addr; }

bool i2cWriteReg(uint8_t reg, uint8_t data)
{
    uint8_t d[2] = {reg, data};
    return HAL_I2C_Master_Transmit(_setup.i2ch, i2cHALSlaveAddr << 1, &d[0], 2, 100) == HAL_OK;
}

void i2cSelectBank(uint8_t bank) { i2cWriteReg(0xFD, bank); }

/* Only LED output owns I2C1 after startup. USB has a higher IRQ priority. */
bool i2cWriteAsync(uint8_t addr, const uint8_t* bytes, unsigned count)
{
    return HAL_I2C_Master_Transmit_IT(_setup.i2ch, (uint16_t)addr << 1, (uint8_t*)bytes, (uint16_t)count) ==
           HAL_OK;
}
void HAL_I2C_MasterTxCpltCallback(I2C_HandleTypeDef* h)
{
    if (h == _setup.i2ch) ledMatrixTransferComplete(true);
}
void HAL_I2C_ErrorCallback(I2C_HandleTypeDef* h)
{
    if (h == _setup.i2ch) ledMatrixTransferComplete(false);
}
void i2cStopAsync(void)
{
    HAL_NVIC_DisableIRQ(I2C1_EV_IRQn);
    HAL_NVIC_DisableIRQ(I2C1_ER_IRQn);
    HAL_I2C_DeInit(_setup.i2ch);
    HAL_NVIC_ClearPendingIRQ(I2C1_EV_IRQn);
    HAL_NVIC_ClearPendingIRQ(I2C1_ER_IRQn);
}
void i2cResetAsync(void)
{
    i2cStopAsync();
    HAL_I2C_Init(_setup.i2ch);
}

//========================RANDOM============================

uint32_t getRandom()
{
    uint32_t ret = 0;
    HAL_RNG_GenerateRandomNumber(_setup.rngh, &ret);
    return ret;
}

//==========================KEYS============================

// one unit is approx 10ns @ 80MHz
void _delay(uint16_t n)
{
    while (n-- > 0)
    {
        __NOP();
    }
}

void clock()
{
    writePin(SRCLK, true);
    _delay(4);
    writePin(SRCLK, false);
    _delay(4);
}

void show()
{
    // clock on the SR storage clock pin
    writePin(SRSTG, true);
    _delay(4);
    writePin(SRSTG, false);
    _delay(4);
}

void selectFirstCol()
{
    writePin(SRDAT, true);
    writePin(COL_0, true);
    _delay(5);

    // set the whole shift register
    for (uint8_t i = 0; i < 16; i++) clock();

    // clock in one '0'
    writePin(SRDAT, false);
    _delay(5);
    clock();
    writePin(SRDAT, true);

    _delay(5);
    show();
}

void nextCol()
{
    clock();
    _delay(5);
    show();
}

void setBit(uint32_t* data, uint8_t index, bool state)
{
    if (state)
        *data |= (0x00000001) << index;
    else
        *data &= ~((0x00000001) << index);
}

void getKeys(keymap* km)
{
    selectFirstCol();

    for (uint8_t i = 1; i < 17; i++)
    {
        setBit(&(km->row[0]), i, readPin(ROW_0));
        setBit(&(km->row[1]), i, readPin(ROW_1));
        setBit(&(km->row[2]), i, readPin(ROW_2));
        setBit(&(km->row[3]), i, readPin(ROW_3));
        setBit(&(km->row[4]), i, readPin(ROW_4));
        setBit(&(km->row[5]), i, readPin(ROW_5));

        nextCol();
        _delay(40);
    }

    writePin(COL_0, false);
    _delay(50);

    setBit(&(km->row[0]), 0, readPin(ROW_0));
    setBit(&(km->row[1]), 0, readPin(ROW_1));
    setBit(&(km->row[2]), 0, readPin(ROW_2));
    setBit(&(km->row[3]), 0, readPin(ROW_3));
    setBit(&(km->row[4]), 0, readPin(ROW_4));
    setBit(&(km->row[5]), 0, readPin(ROW_5));

    writePin(COL_0, true);
}

bool isESCPressed()
{
    writePin(COL_0, false);
    _delay(50);

    bool esc = readPin(ROW_0);

    writePin(COL_0, true);

    return esc;
}

//========================USB===============================

char nanokey_usb_serial[25];

bool usbVbusPresent(void)
{
    /* K8 Pro PB1: USB_POWER_CONNECTED_LEVEL = 0; syspins inverts this input. */
    return readPin(USB_POWER_SENSE);
}

static bool read_usb_vbus(void* user)
{
    (void)user;
    return usbVbusPresent();
}

void usbInit(void)
{
    static const char hex[] = "0123456789ABCDEF";
    const uint32_t uid[]    = {HAL_GetUIDw0(), HAL_GetUIDw1(), HAL_GetUIDw2()};
    for (unsigned word = 0; word < 3; ++word)
        for (unsigned nibble = 0; nibble < 8; ++nibble)
            nanokey_usb_serial[word * 8 + nibble] = hex[(uid[word] >> (28U - nibble * 4U)) & 15U];
    nanokey_usb_serial[24]  = 0;
    usb_hid_config_t config = usb_hid_default_config();
    config.read_vbus        = read_usb_vbus;
    if (!usb_hid_stm32_pcd_init(_setup.pcdh, &config)) Error_Handler();
}

KBLeds usbGetLeds(void)
{
    uint8_t value   = usb_hid_get_status().leds;
    KBLeds leds     = {0};
    leds.numlock    = (value >> 0) & 1U;
    leds.capslock   = (value >> 1) & 1U;
    leds.scrolllock = (value >> 2) & 1U;
    leds.compose    = (value >> 3) & 1U;
    leds.kana       = (value >> 4) & 1U;
    return leds;
}

//========================UART==============================

void wwait()
{
    uint32_t c = 250000;
    while (c) c--;
}

void rxEnable() { HAL_UART_Receive_IT(_setup.uarth, &rxByte, 1); }

// Interrupt handler for receive one byte and manage rx buffer.
// This function is called by the ST UART stack
void HAL_UART_RxCpltCallback(UART_HandleTypeDef* huart)
{
    (void)huart;
    if (rxBufSize == TXRX_BUF_SIZE) clearBuf();  // limit reached, auto-clear
    rxBuf[rxBufSize] = rxByte;
    rxBufSize++;
    rxEnable();
}

// Interrupt handler to signal completed transmissions.
// This function is called by the ST UART stack
void HAL_UART_TxCpltCallback(UART_HandleTypeDef* huart)
{
    (void)huart;
    txInProgress = false;
}

uint16_t uartRecvBlock(uint8_t* buf, uint16_t size)
{
    // enter critical section
    HAL_NVIC_DisableIRQ(USART2_IRQn);

    uint16_t s = (rxBufSize < size ? rxBufSize : size);

    for (uint16_t i = 0; i < s; i++) buf[i] = rxBuf[i];

    clearBuf();

    // exit critical section
    HAL_NVIC_EnableIRQ(USART2_IRQn);

    return s;
}

void uartSendBlock(uint8_t* buf, uint16_t size)
{
    if (size == 0) return;

    txBufSize = (TXRX_BUF_SIZE < size ? TXRX_BUF_SIZE : size);

    for (uint16_t i = 0; i < txBufSize; i++) txBuf[i] = buf[i];

    txInProgress = true;

    HAL_UART_Transmit_IT(_setup.uarth, txBuf, txBufSize);

    while (txInProgress) __NOP();
}

bool uartRecvChar(uint8_t* c)
{
    // enter critical section
    HAL_NVIC_DisableIRQ(USART2_IRQn);

    if (!rxBufSize)
    {
        // exit critical section
        HAL_NVIC_EnableIRQ(USART2_IRQn);
        return false;
    }

    *c = rxBuf[rxBufCursor];
    rxBufCursor++;

    if (rxBufCursor == rxBufSize) clearBuf();  // autoclear to save time

    // exit critical section
    HAL_NVIC_EnableIRQ(USART2_IRQn);

    return true;
}

void clearBuf()
{
    for (int i = 0; i < TXRX_BUF_SIZE; i++) rxBuf[i] = 0;
    rxBufSize   = 0;
    rxBufCursor = 0;
}

//==========================================================

#define BOOT_ADDR 0x1FFF0000U

/* No C stack access is allowed after replacing MSP. Arguments arrive in r0/r1. */
__attribute__((naked, noreturn)) static void enterRomBootloader(uint32_t stack __attribute__((unused)),
                                                                uint32_t entry __attribute__((unused)))
{
    __asm volatile(
        "msr msp, r0\n"
        "cpsie i\n"
        "bx r1\n");
}

void JumpToBootloader(void)
{
    /* Every entry path, including USB management, must blank the backlight. */
    writePin(MATRIX_ENA, false);
    writePin(LED_CAPS, false);
    writePin(LED_BT, false);
    writePin(LED_BATLOW, false);
    stopLedMatrix();
    /* Detach while the time base still runs so the host sees a real disconnect. */
    usb_hid_shutdown();
    delayms(20);
    deinitHAL();

    /* RCC deinit calls HAL_InitTick(): stop SysTick AFTER it, with timeouts working. */
    if (HAL_RCC_DeInit() != HAL_OK) Error_Handler();
    __disable_irq();
    SysTick->CTRL = 0;
    SysTick->LOAD = 0;
    SysTick->VAL  = 0;
    SCB->ICSR     = SCB_ICSR_PENDSTCLR_Msk | SCB_ICSR_PENDSVCLR_Msk;

    uint32_t banks = (SCnSCB->ICTR & 0x0FU) + 1U;
    for (uint32_t i = 0; i < banks; ++i)
    {
        NVIC->ICER[i] = 0xFFFFFFFFU;
        NVIC->ICPR[i] = 0xFFFFFFFFU;
    }

    __HAL_RCC_SYSCFG_CLK_ENABLE();
    __HAL_SYSCFG_REMAPMEMORY_SYSTEMFLASH();
    SCB->VTOR = BOOT_ADDR;
    __set_CONTROL(0);
    __set_BASEPRI(0);
    __set_FAULTMASK(0);
    __DSB();
    __ISB();

    const uint32_t* vectors = (const uint32_t*)BOOT_ADDR;
    enterRomBootloader(vectors[0], vectors[1]);
}

//==========================================================