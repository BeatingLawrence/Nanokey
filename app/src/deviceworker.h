#pragma once
#include <QElapsedTimer>
#include <QObject>
#include <QTimer>

#include "colortypes.h"
#include "hidbackend.h"
#include "nanokey_protocol.h"

struct DeviceInfo
{
    QString model, serial, firmware;
    int brightness = 2, savedBrightness = 2;
    int minimum = NK_BRIGHTNESS_MIN, maximum = NK_BRIGHTNESS_MAX;
    bool dirty           = false;
    bool dfuAvailable    = false;
    bool macrosAvailable = false;
    MacroSet macros = emptyMacros(), savedMacros = emptyMacros();
    int keyboardMode       = 0;
    bool keyboardSwitching = false;
    KeyColorMap colors = defaultKeyColors(), savedColors = defaultKeyColors();
};
Q_DECLARE_METATYPE(DeviceInfo)

class DeviceWorker final : public QObject
{
    Q_OBJECT
   public:
    enum State
    {
        Searching,
        Recognizing,
        Ready,
        Error
    };
    explicit DeviceWorker(std::unique_ptr<HidBackend> backend, QObject *parent = nullptr);
    ~DeviceWorker() override;
   public slots:
    void start();
    void stop();
    void setBrightness(int value);
    void setKeyColors(const QVector<int> &indices, int layer, nk_color_t color);
    void saveSettings();
    void setMacros(const MacroSet &macros);
    void resetColors();
    void enterDfu();
    void tick();
   signals:
    void stateChanged(int state, const QString &detail);
    void recognized(const DeviceInfo &info);
    void settingsChanged(int brightness, int savedBrightness);
    void keyboardModeChanged(int mode, bool switching);
    void colorsChanged(const KeyColorMap &colors);
    void colorsConfirmed(const KeyColorMap &current, const KeyColorMap &saved, bool dirty);
    void busyChanged(bool busy);
    void saveFinished(bool success);
    void dfuFinished(bool success);
    void operationFailed(const QString &message);

   private:
    std::unique_ptr<HidBackend> hid;
    QTimer *timer = nullptr;
    QElapsedTimer clock;
    qint64 nextDiscovery = 0, deadline = 0;
    QByteArray path, blockedPath, pending;
    uint16_t sequence      = 0;
    uint8_t pendingCommand = 0;
    unsigned attempts      = 0;
    bool ready = false, saveRequested = false, dfuRequested = false;
    int desired = -1;
    DeviceInfo info;
    MacroSet desiredMacros = emptyMacros();
    QByteArray macroRead[2], macroUpload;
    unsigned macroUploadOffset = 0;
    void requestMacros(unsigned source, unsigned offset);
    void writeMacros();
    KeyColorMap desiredColors = defaultKeyColors();
    void discover();
    void send(uint8_t command, const QByteArray &payload = {});
    void handle(const QByteArray &frame);
    void pump();
    void requestColors(unsigned kind, unsigned start);
    void disconnect(const QString &message, bool block = false);
};
