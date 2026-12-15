#pragma once
#include <QMainWindow>

#include "deviceworker.h"

class QLabel;
class QPushButton;
class QSlider;
class QComboBox;
class KeyboardPreview;
class MacroPanel;

class MainWindow final : public QMainWindow
{
    Q_OBJECT
   public:
    explicit MainWindow(QWidget *parent = nullptr, QString macroLibraryPath = {});
    void setConnection(int state, const QString &detail);
    void setDevice(const DeviceInfo &info);
    void setSettings(int brightness, int savedBrightness);
    void setSpeeds(int generators, int sniper);
    void setStaticInterval(int minutes);
    void setWaveDelay(int seconds);
    void showError(const QString &message);
    void saved(bool success);
    void setColors(const KeyColorMap &colors);
    void setKeyboardMode(int mode, bool switching);
    void dfuFinished(bool success);
   signals:
    void brightnessRequested(int value);
    void speedRequested(int generator, int value);
    void staticIntervalRequested(int minutes);
    void waveDelayRequested(int seconds);
    void saveRequested();
    void resetColorsRequested();
    void dfuRequested();
    void macrosRequested(const MacroSet &macros);
    void keyColorsRequested(const QVector<int> &indices, int layer, nk_color_t color);

   private:
    QLabel *statusDetail, *badge, *model, *firmware, *serial, *keyboardMode;
    QLabel *level, *saveState, *message;
    QPushButton *save, *resetColorsButton, *dfuButton;
    QPushButton *backgroundButton, *accentButton, *effectButton;
    QLabel *selectionCount;
    QSlider *slider;
    QSlider *speedControls[NK_SPEED_COUNT];
    QLabel *speedValues[NK_SPEED_COUNT];
    QSlider *staticIntervalSlider;
    QLabel *staticIntervalValue;
    QSlider *waveDelaySlider;
    QLabel *waveDelayValue;
    bool waveDelayAvailable      = false;
    bool speedsAvailable         = false;
    bool staticIntervalAvailable = false;
    KeyboardPreview *preview;
    MacroPanel *macroPanel;
    bool macrosAvailable = false, effectsAvailable = false;
    QByteArray lastAssignedMacros;
    QTimer debounce;
    int savedValue = 2;
    bool connected = false, saving = false, unsaved = false;
    bool dfuAvailable = false, enteringDfu = false;
    KeyColorMap colors = defaultKeyColors();
    void editSelectionColor(int layer);
    void editSelectionEffect();
    void emitSelectionColors(const QVector<int> &indices, int layer);
    void refresh();
    void setSaveStatus(const QString &status);
};
