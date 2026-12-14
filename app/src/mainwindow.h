#pragma once
#include <QMainWindow>

#include "deviceworker.h"

class QLabel;
class QPushButton;
class QSlider;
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
    void showError(const QString &message);
    void saved(bool success);
    void setColors(const KeyColorMap &colors);
    void setKeyboardMode(int mode, bool switching);
    void dfuFinished(bool success);
   signals:
    void brightnessRequested(int value);
    void saveRequested();
    void resetColorsRequested();
    void dfuRequested();
    void macrosRequested(const MacroSet &macros);
    void keyColorsRequested(const QVector<int> &indices, int layer, nk_color_t color);

   private:
    QLabel *statusDetail, *badge, *model, *firmware, *serial, *keyboardMode;
    QLabel *level, *saveState, *message;
    QPushButton *save, *resetColorsButton, *dfuButton;
    QPushButton *backgroundButton, *accentButton;
    QLabel *selectionCount;
    QSlider *slider;
    KeyboardPreview *preview;
    MacroPanel *macroPanel;
    bool macrosAvailable = false;
    QByteArray lastAssignedMacros;
    QTimer debounce;
    int savedValue = 2;
    bool connected = false, saving = false, unsaved = false;
    bool dfuAvailable = false, enteringDfu = false;
    KeyColorMap colors = defaultKeyColors();
    void editSelectionColor(int layer);
    void refresh();
    void setSaveStatus(const QString &status);
};
