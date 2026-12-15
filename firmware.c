#include "firmware.h"

#include <string.h>

#include "Core/Inc/main.h"
#include "battery.h"
#include "bt.h"
#include "hal.h"
#include "key_lighting.h"
#include "keyboard_reports.h"
#include "keymap.h"
#include "ledmatrix.h"
#include "macro_player.h"
#include "nvmem.h"
#include "settings.h"
#include "settings_store_stm32.h"
#include "types.h"
#include "usb_keyboard.h"
#include "usb_management.h"

bool btMode                    = false;
BluetoothDeviceStatus btstatus = BDS_Disconnected;

static uint32_t lastLightingFrame;
static bool wasBacklightEnabled;
static nk_rgb_t lightingFrame[NK_KEY_COUNT];
static nk_settings_t settings;
static nk_lighting_t lighting;
static nk_macro_player_t macroPlayer;
static nk_macro_triggers_t macroTriggers;
static uint16_t btConsumer;
uint8_t brightness = 255;

uint8_t map(uint8_t val, uint8_t min, uint8_t max, uint8_t newmin, uint8_t newmax)
{
    return (val - min) * (newmax - newmin) / (max - min) + newmin;
}

void updateBrightnessRaw() { brightness = map(settings.current.brightness, 1, 10, 10, 255); }

static uint32_t lightingRandom(void *user)
{
    (void)user;
    return getRandom();
}

void flashLeds()
{
    bool l1 = readPin(LED_BATLOW);
    bool l2 = readPin(LED_BT);
    bool l3 = readPin(LED_CAPS);

    writePin(LED_BATLOW, true);
    writePin(LED_BT, true);
    writePin(LED_CAPS, true);

    delayms(200);

    writePin(LED_BATLOW, l1);
    writePin(LED_BT, l2);
    writePin(LED_CAPS, l3);
}

void newHostPressed(uint8_t idx)
{
    if (btstatus == BDS_Connected)
    {
        btDisconnect();
        btConnect(idx, 2);
    }
    else if (btstatus == BDS_Disconnected)
        btConnect(idx, 2);
}

void changeBrightness(bool inc)
{
    uint8_t value = settings.current.brightness;
    if (inc && value < NK_BRIGHTNESS_MAX)
        value++;
    else if (!inc && value > NK_BRIGHTNESS_MIN)
        value--;

    /* Keep the existing Fn shortcut's immediate persistence behavior. */
    nk_settings_set_brightness(&settings, value);
    nk_settings_save_brightness(&settings);
    updateBrightnessRaw();
}

// implement 'keep pressed' shortcuts
void kpShortcuts(KBShortcut sh)
{
    static uint8_t shCounter = 0;

    if (sh == KBS_NONE)
        // keep reset
        shCounter = 0;
    else if (shCounter < 100)
    {
        // mask and increment
        sh = KBS_NONE;
        shCounter++;
    }
    else if (shCounter == 100)
        // increment only
        shCounter++;
    else  // mask only
        sh = KBS_NONE;

    // process:

    if (btMode)
    {
        if (sh == KBS_FN_4)
        {
            if (btstatus == BDS_Disconnected)
                btSetDiscoverable(btGetHostIndex());

            else if (btstatus == BDS_Connected)
                btDisconnect();
        }
        else if (sh == KBS_FN_ESC)
        {
            btModuleFactoryReset();
        }
    }

    switch (sh)
    {
        case KBS_FN_INS:
            JumpToBootloader();  // go to DFU
            break;

        case KBS_FN_DEL:
            nvFormat();   // restore to factory settings
            flashLeds();  // flash all 3 leds to give feedback
            break;

        default:
            break;
    }
}

// implement 'pressed once' shortcuts
void onceShortcuts(KBShortcut sh)
{
    static KBShortcut old = KBS_NONE;

    if (sh != old)
        old = sh;
    else
        sh = KBS_NONE;  // mask

    if (sh == KBS_NONE) return;

    // process:

    if (btMode)
    {
        uint8_t idx = 0;

        switch (sh)
        {
            case KBS_FN_1:
                idx = 1;
                break;

            case KBS_FN_2:
                idx = 2;
                break;

            case KBS_FN_3:
                idx = 3;
                break;

            default:
                break;
        }

        if (idx != 0) newHostPressed(idx);
    }

    switch (sh)
    {
        case KBS_FN_PGDN:
            changeBrightness(false);
            break;

        case KBS_FN_PGUP:
            changeBrightness(true);
            break;

        case KBS_FN_M1:
            break;

        case KBS_FN_M2:
            break;

        case KBS_FN_M3:
            break;

        default:
            break;
    }
}

bool isBluetoothIndicator(uint8_t i, uint8_t j)
{
    if (i != 1) return false;

    return j == 1 || j == 2 || j == 3;
}

void setBluetoothIndicatorLed(uint8_t i, uint8_t j, rgb color)
{
    if (btGetHostIndex() == j)
    {
        color.r = 0;
        color.g = 0;
        color.b = 255;
    }

    setLed(i, j, color);
}

void startup(setupInstructions setup)
{
    HALsetup(setup);

    // check DFU mode
    if (isESCPressed()) JumpToBootloader();

    nk_configuration_t initial;
    settings_storage_load(&initial);
    nk_settings_init(&settings, &initial, USB_HID_SERIAL, settings_storage_save, NULL);
    nk_lighting_init(&lighting, lightingRandom, NULL);
    nk_macro_player_init(&macroPlayer);
    updateBrightnessRaw();

    btInit();
    initLedMatrix();

    delayms(2);  // wait for switch voltage to settle
    btMode = readPin(SW_BTMODE);
    usbInit();
    usb_management_init(&settings);
}

typedef struct
{
    usb_hid_nkro_report_t physical;
    bool bluetooth, sent;
} macro_output_t;
static usb_hid_nkro_report_t mergeMacro(const usb_hid_nkro_report_t *physical,
                                        const usb_hid_nkro_report_t *macro)
{
    usb_hid_nkro_report_t out = *physical;
    out.modifiers |= macro->modifiers;
    for (unsigned i = 0; i < sizeof out.keys; ++i) out.keys[i] |= macro->keys[i];
    return out;
}
static bool sendMacro(void *user, const usb_hid_nkro_report_t *keys, uint16_t consumer)
{
    macro_output_t *context        = user;
    usb_hid_nkro_report_t combined = mergeMacro(&context->physical, keys);
    if (context->bluetooth)
    {
        report_keyboard_t report = {0};
        usb_hid_keyboard_report_t boot;
        keyboard_to_boot(&combined, &boot);
        memcpy(&report.std, &boot, sizeof boot);
        btSendKeys(&report);
        if (btConsumer != consumer)
        {
            btSendConsumer(consumer);
            btConsumer = consumer;
        }
        context->sent = true;
        return true;
    }
    return usb_keyboard_try_update(&combined, true) && usb_consumer_try_update(consumer, true);
}

void loop()
{
    static keymap km;
    static report_keyboard_t kbReport;
    static KBLeds kbLeds;
    static uint8_t blinker   = 0;
    static uint32_t timeTick = 0;

    static uint8_t kcmode;
    kcmode = readPin(SW_MACMODE) ? KCMODE_MAC : KCMODE_WIN;

    timeTick = getCurrentTicks();
    usb_hid_poll(timeTick);
    usb_management_poll();
    if (usb_management_take_dfu_request()) JumpToBootloader();
    updateBrightnessRaw();
    bool nextBtMode = readPin(SW_BTMODE);
    if (btMode && !nextBtMode && btstatus == BDS_Connected)
    {
        report_keyboard_t released = {0};
        btSendKeys(&released);
        btSendConsumer(0);
        btConsumer = 0;
    }
    btMode = nextBtMode;

    bool fnkey = false;

    getKeys(&km);

    KBShortcut shcut = getShortcut(&km, &fnkey, kcmode);

    memset(&kbReport, 0x00, sizeof(report_keyboard_t));
    memset(&kbLeds, 0x00, sizeof(KBLeds));

    usb_hid_nkro_report_t usbReport;
    usb_hid_keyboard_report_t bluetoothReport;
    keyboard_build_reports(km.row, keycodes, kcmode, &usbReport, &bluetoothReport);
    memcpy(&kbReport.std, &bluetoothReport, sizeof bluetoothReport);

    btstatus = btGetStatus();

    btTask();

    checkBattery();

    kpShortcuts(shcut);
    onceShortcuts(shcut);

    usb_hid_status_t usbStatus = usb_hid_get_status();
    bool macroEnabled          = (btMode ? btstatus == BDS_Connected
                                         : usbStatus.state == USB_HID_CONFIGURED && !usbStatus.suspended &&
                                               !usbStatus.transport_fault && !usbStatus.keyboard_switching);
    bool canStep =
        btMode
            ? btstatus == BDS_Connected
            : usbStatus.state == USB_HID_CONFIGURED && !usbStatus.suspended && !usbStatus.transport_fault &&
                  !usbStatus.keyboard_switching && !usbStatus.consumer_pending &&
                  (usbStatus.keyboard_mode == USB_HID_KEYBOARD_NKRO ? usbStatus.nkro_pending == 0
                                                                    : usbStatus.keyboard_pending == 0);
    static uint32_t macroSession = UINT32_MAX;
    static bool macroBluetooth;
    if (macroSession != usbStatus.session || macroBluetooth != btMode) macroEnabled = false;
    macroSession      = usbStatus.session;
    macroBluetooth    = btMode;
    uint16_t triggers = nk_macro_triggers_update(&macroTriggers, (uint8_t)((km.row[0] >> 14) & 7U), fnkey,
                                                 (usbReport.modifiers & 0x22U) != 0);
    macro_output_t macroOutput = {.physical = usbReport, .bluetooth = btMode, .sent = false};
    if (fnkey) memset(&macroOutput.physical, 0, sizeof macroOutput.physical);
    /* Lost/suppressed sessions invalidate macro ownership immediately. The
     * ordinary output helpers retry neutral state, never replay old presses. */
    if (!macroEnabled) nk_macro_player_init(&macroPlayer);
    nk_macro_player_tick(&macroPlayer, settings.current.macros, settings.macro_revision, triggers, timeTick,
                         macroEnabled, canStep, sendMacro, &macroOutput);
    if (fnkey) memset(&usbReport, 0, sizeof usbReport);
    bool macroVisible                   = macroEnabled;
    usb_hid_nkro_report_t releasedMacro = {0};
    usbReport = mergeMacro(&usbReport, macroVisible ? &macroPlayer.keys : &releasedMacro);
    keyboard_to_boot(&usbReport, &bluetoothReport);
    memcpy(&kbReport.std, &bluetoothReport, sizeof bluetoothReport);

    /* Fn suppresses physical keys, while Fn-triggered macros remain active. */
    usb_keyboard_update(&usbReport, !btMode);
    usb_consumer_update(macroVisible ? macroPlayer.consumer : 0, !btMode);

    if (btMode)
    {
        static uint8_t retryConnection = 0;

        if (btstatus == BDS_Connected)
        {
            blinker = 0;
            writePin(LED_BT, true);
            kbLeds = btGetLeds();
            if (!macroOutput.sent) btSendKeys(&kbReport);
            if (btConsumer != macroPlayer.consumer)
            {
                btSendConsumer(macroPlayer.consumer);
                btConsumer = macroPlayer.consumer;
            }
        }
        else if (btstatus == BDS_Disconnected)
        {
            blinker = 0;
            writePin(LED_BT, false);

            // roughly half a second after power on
            if (retryConnection == 50) btConnect(btGetHostIndex(), 2);
            if (retryConnection <= 50) retryConnection++;
        }
        else  // pairing
        {
            writePin(LED_BT, blinker++ < 10);
            if (blinker == 20) blinker = 0;
        }
    }
    else
    {
        kbLeds = usbGetLeds();
    }

    //
    //============= LEDs
    //

    writePin(LED_CAPS, kbLeds.capslock);
    /* Standby USB power can remain present after the host stops the link. */
    usb_hid_status_t lightingStatus = usb_hid_get_status();
    bool backlightEnabled           = btMode || usb_keyboard_link_active(&lightingStatus);
    if (!backlightEnabled) writePin(LED_CAPS, false);
    const uint32_t now = getCurrentTicks();
    nk_lighting_set_speeds(&lighting, settings.current.speeds, now);
    nk_lighting_set_wave_delay(&lighting, settings.current.wave_delay_seconds, now);
    nk_lighting_set_static_interval(&lighting, settings.current.static_rainbow_minutes);
    nk_lighting_update(&lighting, settings.current.keys, km.row, now, backlightEnabled);
    /* Shared 100 Hz renderer; link loss bypasses the frame limiter to blank promptly. */
    if ((uint32_t)(now - lastLightingFrame) >= 10U || backlightEnabled != wasBacklightEnabled)
    {
        lastLightingFrame   = now;
        wasBacklightEnabled = backlightEnabled;
        nk_lighting_frame(&lighting, settings.current.keys, brightness, lightingFrame);
        for (unsigned i = 0; i < MATRIX_H; ++i)
            for (unsigned j = 0; j < MATRIX_W; ++j)
            {
                nk_rgb_t c = lightingFrame[i * NK_MATRIX_COLS + j];
                rgb color  = backlightEnabled ? (rgb){c.r, c.g, c.b} : (rgb){0};
                if (btMode && btstatus == BDS_Pairing && isBluetoothIndicator(i, j))
                    setBluetoothIndicatorLed(i, j, color);
                else
                    setLed(i, j, color);
            }
    }
    pollLedMatrix(now);

    // loop time is 12ms for bluetooth 90Hz, or 1ms for USB 1kHz
    pauseUntil(timeTick, btMode ? 12 : 1);
}
