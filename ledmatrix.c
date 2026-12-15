#include "ledmatrix.h"

#include <string.h>

#include "hal.h"
#include "led_output.h"

static nk_led_output_t output;
static uint8_t pending[2][192];
static bool started, retrying;
static uint32_t retry, pendingRevision, submittedRevision;
static bool startTransfer(void *user, unsigned driver, const uint8_t *bytes, unsigned n)
{
    (void)user;
    return i2cWriteAsync(driver ? DRIVER_ADDR_2 : DRIVER_ADDR_1, bytes, n);
}
void ledMatrixTransferComplete(bool success) { nk_led_output_complete(&output, success); }
void pollLedMatrix(uint32_t now)
{
    if (!started) return;
    if (output.failed || (output.busy && (uint32_t)(now - output.started) >= 50))
    {
        i2cResetAsync();
        nk_led_output_invalidate(&output);
        retry             = now;
        retrying          = true;
        submittedRevision = pendingRevision - 1U;
    }
    if (retrying && (uint32_t)(now - retry) < 100U) return;
    retrying = false;
    if (!output.busy && submittedRevision != pendingRevision &&
        nk_led_output_begin(&output, (const uint8_t (*)[192])pending, now))
        submittedRevision = pendingRevision;
}
void stopLedMatrix(void)
{
    started = false;
    i2cStopAsync();
    nk_led_output_invalidate(&output);
}

void _initLedDriver()
{
    i2cSelectBank(0x03);

    // go to shutdown mode
    i2cWriteReg(0x00, 0x00);
    // set internal pullup and pulldown
    i2cWriteReg(0x13, 0xAA);
    // set number of scan phases
    i2cWriteReg(0x14, 0x00);
    // set PWM delay phase
    i2cWriteReg(0x15, 0x04);
    // set sink/source slew rates
    i2cWriteReg(0x16, 0xC0);
    // disable IREF mode
    i2cWriteReg(0x1A, 0x00);

    i2cSelectBank(0x00);

    // disable all LEDs
    for (int i = 0; i < 0x18; i++) i2cWriteReg(i, 0x00);

    i2cSelectBank(0x01);

    // set light intensity to zero
    for (int i = 0; i < 0xC0; i++) i2cWriteReg(i, 0x00);

    i2cSelectBank(0x04);

    // set LEDs current source to 8,8mA to preserve LED life
    uint8_t buf[12];
    memset(buf, 0x38, sizeof(buf));

    for (int i = 0; i < 12; i++) i2cWriteReg(i, buf[i]);

    i2cSelectBank(0x00);

    // enable all LEDs
    for (int i = 0; i < 0x18; i++) i2cWriteReg(i, 0xff);

    i2cSelectBank(0x03);
    // exit from shutdown mode
    i2cWriteReg(0x00, 0x01);
    // leave PWM control register selected
    i2cSelectBank(0x01);
}

void initLedMatrix()
{
    // disable hardware shutdown if enabled
    writePin(MATRIX_ENA, true);

    delayms(25);

    // init both LED drivers
    i2csetSlaveAddr(DRIVER_ADDR_1);
    _initLedDriver();

    i2csetSlaveAddr(DRIVER_ADDR_2);
    _initLedDriver();
    memset(pending, 0, sizeof pending);
    nk_led_output_init(&output, startTransfer, NULL);
    pendingRevision   = 0;
    submittedRevision = UINT32_MAX;
    started           = true;
    retrying          = false;
}

void setLed(uint8_t row, uint8_t col, rgb color)
{
    if (row >= MATRIX_H || col >= MATRIX_W || ledconf[row][col].driver == DRIVER_UNUSED) return;
    const rgbledconf *led = &ledconf[row][col];
    unsigned driver       = led->driver == DRIVER_ADDR_1 ? 0 : 1;
    if (pending[driver][led->g] == color.g && pending[driver][led->r] == color.r &&
        pending[driver][led->b] == color.b)
        return;
    ++pendingRevision;
    pending[driver][led->g] = color.g;
    pending[driver][led->r] = color.r;
    pending[driver][led->b] = color.b;
}
