#include "mainwindow.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QMenu>
#include <QPixmap>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QTabWidget>
#include <QVBoxLayout>

#include "colordialog.h"
#include "keyboardpreview.h"
#include "macropanel.h"

static QString speedText(int value)
{
    static const QStringList labels{QStringLiteral("1/8×"), QStringLiteral("1/4×"), QStringLiteral("1/2×"),
                                    QStringLiteral("1×"),   QStringLiteral("2×"),   QStringLiteral("4×"),
                                    QStringLiteral("8×")};
    return labels.value(value);
}
static QLabel *text(const QString &value, const char *name = nullptr)
{
    auto *label = new QLabel(value);
    if (name) label->setObjectName(QString::fromLatin1(name));
    return label;
}
MainWindow::MainWindow(QWidget *parent, QString macroLibraryPath)
    : QMainWindow(parent)
{
    setWindowTitle(QStringLiteral("NanoKey · Control"));
    setWindowIcon(QIcon(QStringLiteral(":/brand/keyboard.png")));
    setMinimumSize(780, 860);
    resize(860, 860);
    setStyleSheet(QStringLiteral(R"(
        QMainWindow, QWidget#root { background: #10151e; }
        QWidget { color: #e8edf5; font-size: 13px; }
        QLabel { background: transparent; }
        QLabel#brand { font-size: 23px; font-weight: 600; }
        QLabel#eyebrow { color: #8d9bad; font-size: 10px; font-weight: 600; letter-spacing: 1.5px; }
        QLabel#title { font-size: 19px; font-weight: 600; }
        QLabel#muted, QLabel#saveStatus { color: #9aa8bb; }
        QLabel[controlValue="true"] { font-size: 15px; font-weight: 600; color: #a4f5d2; }
        QLabel#connectionError, QLabel#operationError { color: #ffb6ad; }
        QFrame#card { background: #1a2230; border: 1px solid #2a3545; border-radius: 16px; }
        QLabel#badge { background: #293443; color: #a9b5c5; border-radius: 12px; padding: 6px 12px; font-size: 11px; font-weight: 600; }
        QPushButton { background: #a4f5d2; color: #14251e; border: 0; border-radius: 10px; padding: 13px 22px; font-weight: 600; }
        QPushButton:hover { background: #c4ffe7; }
        QPushButton:pressed { background: #7bd5b0; }
        QPushButton:disabled { background: #2b3544; color: #7b899b; }
        QSlider { background: transparent; }
        QSlider::groove:horizontal { height: 6px; background: #344052; border-radius: 3px; }
        QSlider::handle:horizontal { background: #d7ffee; border: 3px solid #729b8a; width: 18px; margin: -8px 0; border-radius: 11px; }
    )"));
    auto *root = new QWidget;
    root->setObjectName(QStringLiteral("root"));
    setCentralWidget(root);
    auto *layout = new QVBoxLayout(root);
    layout->setContentsMargins(28, 24, 28, 24);
    layout->setSpacing(16);
    auto *header = new QHBoxLayout;
    auto *logo   = new QLabel;
    logo->setObjectName(QStringLiteral("appLogo"));
    logo->setFixedSize(40, 40);
    logo->setPixmap(QPixmap(QStringLiteral(":/brand/keyboard.png"))
                        .scaled(40, 40, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    header->addWidget(logo);
    header->addSpacing(10);
    header->addWidget(text(QStringLiteral("NanoKey Control"), "brand"));
    header->addStretch();
    badge = text(QStringLiteral("USB · DISCONNECTED"), "badge");
    badge->setFixedHeight(29);
    header->addWidget(badge, 0, Qt::AlignVCenter);
    layout->addLayout(header);

    auto *tabs = new QTabWidget;
    tabs->setObjectName(QStringLiteral("settingsTabs"));
    tabs->setStyleSheet(QStringLiteral(
        "QTabWidget::pane {border:0;} QTabBar::tab {background:#1a2230; padding:10px 24px; margin-right:4px; "
        "border-radius:6px;} QTabBar::tab:selected {background:#2b443d; color:#a4f5d2;}"));
    auto *lightingTab       = new QWidget;
    auto *lightingTabLayout = new QVBoxLayout(lightingTab);
    lightingTabLayout->setContentsMargins(0, 12, 0, 0);
    lightingTabLayout->setSpacing(16);
    tabs->addTab(lightingTab, QStringLiteral("Lighting"));
    macroPanel = new MacroPanel(nullptr, std::move(macroLibraryPath));
    tabs->addTab(macroPanel, QStringLiteral("Macros"));
    layout->addWidget(tabs, 1);
    connect(macroPanel, &MacroPanel::libraryError, this, &MainWindow::showError);
    connect(macroPanel, &MacroPanel::assignmentsChanged, this,
            [this]
            {
                QByteArray assigned = macroBytes(macroPanel->assignedMacros());
                if (connected && macrosAvailable && assigned != lastAssignedMacros)
                {
                    unsaved = true;
                    setSaveStatus(QStringLiteral("Unsaved changes"));
                }
                lastAssignedMacros = assigned;
                if (!macroPanel->validAssignments())
                    showError(QStringLiteral(
                        "Assigned macros need at least one valid block and a unique trigger."));
                else
                    message->hide();
                refresh();
            });
    auto *deviceCard = new QFrame;
    deviceCard->setObjectName(QStringLiteral("card"));
    auto *deviceLayout = new QVBoxLayout(deviceCard);
    deviceLayout->setContentsMargins(24, 20, 24, 20);
    statusDetail = text(QString(), "error");
    statusDetail->setObjectName(QStringLiteral("connectionError"));
    statusDetail->setWordWrap(true);
    statusDetail->hide();
    deviceLayout->addWidget(statusDetail);
    preview = new KeyboardPreview;
    deviceLayout->addWidget(preview, 1);
    auto *meta   = new QHBoxLayout;
    auto addMeta = [meta](const QString &heading, QLabel **value)
    {
        auto *column = new QVBoxLayout;
        column->addWidget(text(heading, "eyebrow"));
        *value = text(QStringLiteral("—"), "muted");
        (*value)->setTextInteractionFlags(Qt::TextSelectableByMouse);
        column->addWidget(*value);
        meta->addLayout(column);
    };
    addMeta(QStringLiteral("DEVICE"), &model);
    addMeta(QStringLiteral("FIRMWARE"), &firmware);
    addMeta(QStringLiteral("SERIAL"), &serial);
    addMeta(QStringLiteral("MODE"), &keyboardMode);
    keyboardMode->setObjectName(QStringLiteral("keyboardMode"));
    deviceLayout->addLayout(meta);
    auto *colorActions = new QHBoxLayout;
    selectionCount     = text(QStringLiteral("No keys selected"), "muted");
    selectionCount->setObjectName(QStringLiteral("selectionCount"));
    selectionCount->setMinimumWidth(140);
    colorActions->addWidget(selectionCount, 1);
    backgroundButton = new QPushButton(QStringLiteral("Change background"));
    backgroundButton->setObjectName(QStringLiteral("backgroundButton"));
    accentButton = new QPushButton(QStringLiteral("Change accent"));
    accentButton->setObjectName(QStringLiteral("accentButton"));
    colorActions->addWidget(backgroundButton);
    colorActions->addWidget(accentButton);
    effectButton = new QPushButton(QStringLiteral("Change effect"));
    effectButton->setObjectName(QStringLiteral("effectButton"));
    colorActions->addWidget(effectButton);
    connect(effectButton, &QPushButton::clicked, this, &MainWindow::editSelectionEffect);
    deviceLayout->addLayout(colorActions);
    connect(backgroundButton, &QPushButton::clicked, this, [this] { editSelectionColor(NK_BACKGROUND); });
    connect(accentButton, &QPushButton::clicked, this, [this] { editSelectionColor(NK_ACCENT); });
    connect(preview, &KeyboardPreview::selectionChanged, this,
            [this](const QVector<int> &indices)
            {
                const QString label =
                    indices.isEmpty()
                        ? QStringLiteral("No keys selected")
                        : QStringLiteral("%1 %2 selected")
                              .arg(indices.size())
                              .arg(indices.size() == 1 ? QStringLiteral("key") : QStringLiteral("keys"));
                if (selectionCount->text() != label) selectionCount->setText(label);
                refresh();
            });
    connect(preview, &KeyboardPreview::colorMenuRequested, this,
            [this](const QPoint &position)
            {
                QMenu menu(this);
                auto *background = menu.addAction(QStringLiteral("Change background"));
                auto *accent     = menu.addAction(QStringLiteral("Change accent"));
                auto *effect     = menu.addAction(QStringLiteral("Change effect"));
                background->setEnabled(backgroundButton->isEnabled());
                accent->setEnabled(accentButton->isEnabled());
                effect->setEnabled(effectButton->isEnabled());
                auto *chosen = menu.exec(position);
                if (chosen == background)
                    editSelectionColor(NK_BACKGROUND);
                else if (chosen == accent)
                    editSelectionColor(NK_ACCENT);
                else if (chosen == effect)
                    editSelectionEffect();
            });
    lightingTabLayout->addWidget(deviceCard, 1);

    auto *lighting = new QFrame;
    lighting->setObjectName(QStringLiteral("brightnessCard"));
    lighting->setStyleSheet(QStringLiteral(
        "QFrame#brightnessCard {background:#1a2230; border:1px solid #2a3545; border-radius:16px;}"));
    auto *lightingLayout = new QVBoxLayout(lighting);
    lightingLayout->setContentsMargins(24, 20, 24, 20);
    auto *controls = new QGridLayout;
    controls->setHorizontalSpacing(28);
    controls->setVerticalSpacing(14);
    auto addControl = [&](const QString &title, const QString &id, int min, int max, int value,
                          QLabel *&indicator, int row, int column, const QString &low, const QString &high)
    {
        auto *box = new QVBoxLayout;
        box->setSpacing(4);
        auto *header = new QHBoxLayout;
        header->addWidget(text(title, "muted"));
        header->addStretch();
        indicator = text(QString(), "controlValue");
        indicator->setObjectName(id + QStringLiteral("Value"));
        indicator->setProperty("controlValue", true);
        header->addWidget(indicator);
        box->addLayout(header);
        auto *control = new QSlider(Qt::Horizontal);
        control->setObjectName(id);
        control->setAccessibleName(title);
        control->setRange(min, max);
        control->setValue(value);
        control->setFixedHeight(24);
        box->addWidget(control);
        auto *scale = new QHBoxLayout;
        scale->addWidget(text(low, "eyebrow"));
        scale->addStretch();
        scale->addWidget(text(high, "eyebrow"));
        box->addLayout(scale);
        controls->addLayout(box, row, column);
        return control;
    };
    slider = addControl(QStringLiteral("Brightness"), QStringLiteral("brightnessSlider"), NK_BRIGHTNESS_MIN,
                        NK_BRIGHTNESS_MAX, 2, level, 0, 0, QStringLiteral("1"), QStringLiteral("10"));
    level->setText(QStringLiteral("2 / 10"));
    for (unsigned i = 0; i < NK_SPEED_COUNT; ++i)
    {
        auto *control = speedControls[i] = addControl(
            i == NK_SPEED_GENERATORS ? QStringLiteral("Effects speed") : QStringLiteral("Sniper speed"),
            i == NK_SPEED_GENERATORS ? QStringLiteral("generatorSpeed") : QStringLiteral("sniperSpeed"),
            NK_SPEED_MIN, NK_SPEED_MAX, NK_SPEED_DEFAULT, speedValues[i], i == NK_SPEED_GENERATORS ? 0 : 1,
            i == NK_SPEED_GENERATORS ? 1 : 0, QStringLiteral("1/8×"), QStringLiteral("8×"));
        speedValues[i]->setText(speedText(NK_SPEED_DEFAULT));
        control->setToolTip(i == NK_SPEED_GENERATORS
                                ? QStringLiteral("Shared speed for Rainbow, Wave and Nanokey.")
                                : QStringLiteral("Speed of reactive Sniper pulses."));
        connect(control, &QSlider::valueChanged, this,
                [this, i](int value)
                {
                    speedValues[i]->setText(speedText(value));
                    if (!connected || saving || enteringDfu || !speedsAvailable) return;
                    unsaved = true;
                    setSaveStatus(QStringLiteral("Unsaved changes"));
                    message->hide();
                    emit speedRequested(static_cast<int>(i), value);
                    refresh();
                });
    }
    waveDelaySlider =
        addControl(QStringLiteral("Wave delay"), QStringLiteral("waveDelay"), 0, NK_WAVE_DELAY_MAX, 0,
                   waveDelayValue, 1, 1, QStringLiteral("0 s"), QStringLiteral("10 s"));
    waveDelayValue->setText(QStringLiteral("0 s"));
    waveDelaySlider->setToolTip(QStringLiteral("Pause after each complete Wave pass; Rainbow keeps moving."));
    connect(waveDelaySlider, &QSlider::valueChanged, this,
            [this](int value)
            {
                waveDelayValue->setText(QStringLiteral("%1 s").arg(value));
                if (!connected || saving || enteringDfu || !waveDelayAvailable) return;
                unsaved = true;
                setSaveStatus(QStringLiteral("Unsaved changes"));
                message->hide();
                emit waveDelayRequested(value);
                refresh();
            });
    staticIntervalSlider =
        addControl(QStringLiteral("Static rainbow interval"), QStringLiteral("staticInterval"), 0,
                   NK_STATIC_INTERVAL_MAX, NK_STATIC_INTERVAL_DEFAULT, staticIntervalValue, 2, 0,
                   QStringLiteral("Off"), QStringLiteral("60 min"));
    staticIntervalValue->setText(QStringLiteral("%1 min").arg(NK_STATIC_INTERVAL_DEFAULT));
    staticIntervalSlider->setToolTip(
        QStringLiteral("Time between color changes for all Static rainbow keys."));
    connect(
        staticIntervalSlider, &QSlider::valueChanged, this,
        [this](int value)
        {
            staticIntervalValue->setText(value ? QStringLiteral("%1 min").arg(value) : QStringLiteral("Off"));
            if (!connected || saving || enteringDfu || !staticIntervalAvailable) return;
            unsaved = true;
            setSaveStatus(QStringLiteral("Unsaved changes"));
            message->hide();
            emit staticIntervalRequested(value);
            refresh();
        });
    lightingLayout->addLayout(controls);
    lightingTabLayout->addWidget(lighting);

    auto *settingsActions = new QWidget;
    settingsActions->setObjectName(QStringLiteral("settingsActions"));
    auto *footer = new QVBoxLayout(settingsActions);
    footer->setContentsMargins(0, 0, 0, 0);
    auto *actions = new QHBoxLayout;
    dfuButton     = new QPushButton(QStringLiteral("Go to DFU"));
    dfuButton->setObjectName(QStringLiteral("dfuButton"));
    dfuButton->setToolTip(QStringLiteral("Enter the ROM bootloader without saving pending changes."));
    resetColorsButton = new QPushButton(QStringLiteral("Reset colors"));
    resetColorsButton->setObjectName(QStringLiteral("resetColorsButton"));
    actions->addWidget(dfuButton);
    actions->addWidget(resetColorsButton);
    actions->addSpacing(12);
    saveState = text(QString(), "muted");
    saveState->setObjectName(QStringLiteral("saveStatus"));
    saveState->setFixedHeight(22);
    saveState->setMinimumWidth(180);
    saveState->setAccessibleName(QStringLiteral("Settings save status"));
    auto statusPolicy = saveState->sizePolicy();
    statusPolicy.setRetainSizeWhenHidden(true);
    saveState->setSizePolicy(statusPolicy);
    actions->addWidget(saveState, 1);
    save = new QPushButton(QStringLiteral("Save settings"));
    save->setObjectName(QStringLiteral("saveButton"));
    save->setFixedWidth(160);
    actions->addWidget(save);
    footer->addLayout(actions);
    message = text(QString(), "error");
    message->setObjectName(QStringLiteral("operationError"));
    message->setWordWrap(true);
    message->hide();
    footer->addWidget(message);
    layout->addWidget(settingsActions);
    connect(resetColorsButton, &QPushButton::clicked, this,
            [this]
            {
                if (!connected || saving || enteringDfu) return;
                resetKeyColors(colors);
                preview->setColors(colors);
                unsaved = true;
                setSaveStatus(QStringLiteral("Unsaved changes"));
                message->hide();
                emit resetColorsRequested();
                refresh();
            });
    connect(dfuButton, &QPushButton::clicked, this,
            [this]
            {
                if (!connected || saving || enteringDfu || !dfuAvailable) return;
                debounce.stop();
                enteringDfu = true;
                message->hide();
                emit dfuRequested();
                refresh();
            });

    debounce.setSingleShot(true);
    debounce.setInterval(90);
    connect(&debounce, &QTimer::timeout, this, [this] { emit brightnessRequested(slider->value()); });
    connect(slider, &QSlider::valueChanged, this,
            [this]
            {
                level->setText(QStringLiteral("%1 / 10").arg(slider->value()));
                if (connected && !saving)
                {
                    unsaved = true;
                    setSaveStatus(QStringLiteral("Unsaved changes"));
                    message->hide();
                    debounce.start();
                }
                refresh();
            });
    connect(save, &QPushButton::clicked, this,
            [this]
            {
                if (!connected || saving || enteringDfu || !unsaved) return;
                debounce.stop();
                saving = true;
                message->hide();
                if (macrosAvailable) emit macrosRequested(macroPanel->assignedMacros());
                emit brightnessRequested(slider->value());
                emit saveRequested();
                refresh();
            });
    refresh();
}
void MainWindow::setSaveStatus(const QString &status)
{
    if (saveState->text() != status) saveState->setText(status);
}
void MainWindow::setConnection(int state, const QString &detail)
{
    connected = state == DeviceWorker::Ready;
    if (!connected)
    {
        debounce.stop();
        saving      = false;
        enteringDfu = false;
    }
    statusDetail->setText(state == DeviceWorker::Error ? detail : QString());
    statusDetail->setVisible(state == DeviceWorker::Error);
    badge->setText(connected                            ? QStringLiteral("● USB CONNECTED")
                   : state == DeviceWorker::Recognizing ? QStringLiteral("USB · RECOGNIZING")
                   : state == DeviceWorker::Error       ? QStringLiteral("USB · ERROR")
                                                        : QStringLiteral("USB · DISCONNECTED"));
    badge->setStyleSheet(connected ? QStringLiteral("background: #253f38; color: #a4f5d2;") : QString());
    if (!connected)
    {
        model->setText(QStringLiteral("—"));
        firmware->setText(QStringLiteral("—"));
        serial->setText(QStringLiteral("—"));
        keyboardMode->setText(QStringLiteral("—"));
        message->hide();
    }
    saveState->setVisible(connected);
    refresh();
}
void MainWindow::setDevice(const DeviceInfo &info)
{
    waveDelayAvailable = info.waveDelayAvailable;
    setWaveDelay(info.waveDelay);
    staticIntervalAvailable = info.staticIntervalAvailable;
    setStaticInterval(info.staticInterval);
    speedsAvailable = info.speedsAvailable;
    setSpeeds(info.speeds[0], info.speeds[1]);
    effectsAvailable = info.effectsAvailable;
    dfuAvailable     = info.dfuAvailable;
    macrosAvailable  = info.macrosAvailable;
    macroPanel->setDevice(info.serial, info.savedMacros, info.macrosAvailable);
    lastAssignedMacros = macroBytes(macroPanel->assignedMacros());
    model->setText(info.model);
    firmware->setText(QStringLiteral("v") + info.firmware);
    serial->setText(info.serial);
    setKeyboardMode(info.keyboardMode, info.keyboardSwitching);
    const QSignalBlocker blocker(slider);
    slider->setRange(info.minimum, info.maximum);
    slider->setValue(info.brightness);
    savedValue = info.savedBrightness;
    unsaved    = info.dirty || info.brightness != savedValue || info.speeds != info.savedSpeeds ||
                 info.waveDelay != info.savedWaveDelay || info.staticInterval != info.savedStaticInterval ||
                 (macrosAvailable && lastAssignedMacros != macroBytes(info.savedMacros));
    colors     = info.colors;
    preview->setColors(colors);
    setSaveStatus(unsaved ? QStringLiteral("Unsaved changes") : QStringLiteral("Changes saved"));
    level->setText(QStringLiteral("%1 / 10").arg(slider->value()));
    message->hide();
    refresh();
}
void MainWindow::setWaveDelay(int seconds)
{
    const QSignalBlocker blocker(waveDelaySlider);
    waveDelaySlider->setValue(seconds);
    waveDelayValue->setText(QStringLiteral("%1 s").arg(seconds));
}
void MainWindow::setStaticInterval(int minutes)
{
    const QSignalBlocker blocker(staticIntervalSlider);
    staticIntervalSlider->setValue(minutes);
    staticIntervalValue->setText(minutes ? QStringLiteral("%1 min").arg(minutes) : QStringLiteral("Off"));
}
void MainWindow::setSpeeds(int generators, int sniper)
{
    const QSignalBlocker commonBlocker(speedControls[NK_SPEED_GENERATORS]);
    const QSignalBlocker sniperBlocker(speedControls[NK_SPEED_SNIPER]);
    speedControls[NK_SPEED_GENERATORS]->setValue(generators);
    speedValues[NK_SPEED_GENERATORS]->setText(speedText(generators));
    speedControls[NK_SPEED_SNIPER]->setValue(sniper);
    speedValues[NK_SPEED_SNIPER]->setText(speedText(sniper));
}
void MainWindow::setSettings(int brightness, int savedBrightness)
{
    Q_UNUSED(brightness)
    savedValue = savedBrightness;
    // Preview acknowledgements do not change the UI's save status or availability.
}
void MainWindow::showError(const QString &value)
{
    if (message->text() != value) message->setText(value);
    message->show();
}
void MainWindow::saved(bool success)
{
    saving = false;
    if (success)
    {
        unsaved = false;
        setSaveStatus(QStringLiteral("Changes saved"));
        message->hide();
    }
    else
    {
        setSaveStatus(QStringLiteral("Unsaved changes"));
    }
    refresh();
}
void MainWindow::setColors(const KeyColorMap &value)
{
    if (value.size() != NK_KEY_COUNT) return;
    colors = value;
    preview->setColors(colors);
}
void MainWindow::editSelectionColor(int layer)
{
    const auto indices = preview->selectedKeys();
    if (!connected || saving || enteringDfu || indices.isEmpty()) return;
    nk_color_t initial =
        layer == NK_BACKGROUND ? colors[indices.front()].background : colors[indices.front()].accent;
    ColorDialog dialog(
        layer == NK_BACKGROUND ? QStringLiteral("Change background") : QStringLiteral("Change accent"),
        initial, this, layer == NK_BACKGROUND, effectsAvailable);
    if (dialog.exec() != QDialog::Accepted || !connected || saving || enteringDfu) return;
    const nk_color_t color = dialog.selectedColor();
    for (int index : indices)
    {
        nk_color_t &target = layer == NK_BACKGROUND ? colors[index].background : colors[index].accent;
        const unsigned mask =
            layer == NK_BACKGROUND
                ? NK_COLOR_SOURCE_MASK | ((color.flags & NK_COLOR_RAINBOW) ? NK_DIRECTION_MASK : 0U)
                : NK_COLOR_RANDOM;
        target = {static_cast<uint8_t>((target.flags & ~mask) | color.flags), color.r, color.g, color.b};
        /* Per-key metadata can differ within one selection. The worker coalesces identical values. */
    }
    emitSelectionColors(indices, layer);
    preview->setColors(colors);
    unsaved = true;
    setSaveStatus(QStringLiteral("Unsaved changes"));
    message->hide();
    refresh();
}
void MainWindow::refresh()
{
    const bool editing = connected && !saving && !enteringDfu;
    slider->setEnabled(editing);
    waveDelaySlider->setEnabled(editing && waveDelayAvailable);
    staticIntervalSlider->setEnabled(editing && staticIntervalAvailable);
    for (auto *control : speedControls) control->setEnabled(editing && speedsAvailable);
    save->setEnabled(editing && unsaved && (!macrosAvailable || macroPanel->validAssignments()));
    macroPanel->setEditingEnabled(!saving && !enteringDfu);
    resetColorsButton->setEnabled(editing);
    dfuButton->setEnabled(editing && dfuAvailable);
    const bool colorEditing = editing && !preview->selectedKeys().isEmpty();
    backgroundButton->setEnabled(colorEditing);
    accentButton->setEnabled(colorEditing);
    effectButton->setEnabled(colorEditing && effectsAvailable);
    preview->setLevel(slider->value(), connected);
}

void MainWindow::dfuFinished(bool success)
{
    if (!success) enteringDfu = false;
    refresh();
}
void MainWindow::setKeyboardMode(int mode, bool switching)
{
    keyboardMode->setText(mode == 1 ? QStringLiteral("NKRO") : QStringLiteral("Boot keyboard"));
    keyboardMode->setToolTip(switching ? QStringLiteral("Keyboard interface switch in progress") : QString());
}

void MainWindow::editSelectionEffect()
{
    const auto indices = preview->selectedKeys();
    if (!connected || saving || enteringDfu || indices.isEmpty()) return;
    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("keyEffectDialog"));
    dialog.setWindowTitle(QStringLiteral("Change effect"));
    QPalette palette = dialog.palette();
    palette.setColor(QPalette::Window, QColor("#1a2230"));
    palette.setColor(QPalette::WindowText, QColor("#e8edf5"));
    palette.setColor(QPalette::Base, QColor("#10151e"));
    palette.setColor(QPalette::Text, QColor("#e8edf5"));
    palette.setColor(QPalette::Button, QColor("#2b3544"));
    palette.setColor(QPalette::ButtonText, QColor("#e8edf5"));
    palette.setColor(QPalette::Highlight, QColor("#91efc9"));
    palette.setColor(QPalette::HighlightedText, QColor("#14251e"));
    dialog.setPalette(palette);
    dialog.setAutoFillBackground(true);
    dialog.setStyleSheet(
        QStringLiteral("QDialog {background:#1a2230;} QComboBox {padding:6px; min-width:190px;}"));
    auto *form   = new QFormLayout(&dialog);
    auto *effect = new QComboBox(&dialog);
    effect->setObjectName(QStringLiteral("keyEffect"));
    effect->addItem(QStringLiteral("Mixed — keep unchanged"), -1);
    effect->addItem(QStringLiteral("Nanokey"), NK_EFFECT_NANOKEY);
    effect->addItem(QStringLiteral("Wave"), NK_EFFECT_WAVE);
    effect->addItem(QStringLiteral("Sniper"), NK_EFFECT_SNIPER);
    int commonEffect = (colors[indices.front()].background.flags & NK_EFFECT_MASK) >> NK_EFFECT_SHIFT;
    for (int index : indices)
        if (((colors[index].background.flags & NK_EFFECT_MASK) >> NK_EFFECT_SHIFT) != commonEffect)
            commonEffect = -1;
    effect->setCurrentIndex(effect->findData(commonEffect));
    auto *direction = new QComboBox(&dialog);
    direction->setObjectName(QStringLiteral("effectDirection"));
    direction->setAccessibleName(QStringLiteral("Direction"));
    direction->addItem(QStringLiteral("Mixed — keep unchanged"), -1);
    direction->addItem(QStringLiteral("Left to right"), NK_DIRECTION_RIGHT);
    direction->addItem(QStringLiteral("Right to left"), NK_DIRECTION_LEFT);
    direction->addItem(QStringLiteral("Top to bottom"), NK_DIRECTION_DOWN);
    direction->addItem(QStringLiteral("Bottom to top"), NK_DIRECTION_UP);
    bool directionEdited = false;
    auto effectiveWave   = [&](int index)
    {
        int chosen = effect->currentData().toInt();
        if (chosen < 0) chosen = (colors[index].background.flags & NK_EFFECT_MASK) >> NK_EFFECT_SHIFT;
        return chosen == NK_EFFECT_WAVE;
    };
    auto refreshDirection = [&]
    {
        int common   = -2;
        auto include = [&](uint8_t flags)
        {
            int value = (flags & NK_DIRECTION_MASK) >> NK_DIRECTION_SHIFT;
            if (common == -2)
                common = value;
            else if (common != value)
                common = -1;
        };
        for (int index : indices)
        {
            if (effectiveWave(index)) include(colors[index].accent.flags);
        }
        direction->setEnabled(common != -2);
        if (!directionEdited)
        {
            const QSignalBlocker blocker(direction);
            direction->setCurrentIndex(direction->findData(common < 0 ? -1 : common));
        }
    };
    connect(direction, &QComboBox::currentIndexChanged, &dialog, [&] { directionEdited = true; });
    connect(effect, &QComboBox::currentIndexChanged, &dialog, refreshDirection);
    refreshDirection();
    form->addRow(QStringLiteral("Effect"), effect);
    form->addRow(QStringLiteral("Direction"), direction);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted || !connected || saving || enteringDfu) return;
    const int chosen = effect->currentData().toInt();
    const int selectedDirection =
        directionEdited && direction->isEnabled() ? direction->currentData().toInt() : -1;
    for (int index : indices)
    {
        auto &key = colors[index];
        if (chosen >= 0)
        {
            key.background.flags =
                static_cast<uint8_t>((key.background.flags & ~NK_EFFECT_MASK) | (chosen << NK_EFFECT_SHIFT));
        }
        if (effectiveWave(index) && selectedDirection >= 0)
        {
            key.accent.flags = static_cast<uint8_t>((key.accent.flags & ~NK_DIRECTION_MASK) |
                                                    (selectedDirection << NK_DIRECTION_SHIFT));
        }
    }
    emitSelectionColors(indices, NK_BACKGROUND);
    if (selectedDirection >= 0)
    {
        QVector<int> waveKeys;
        for (int index : indices)
            if (effectiveWave(index)) waveKeys.append(index);
        emitSelectionColors(waveKeys, NK_ACCENT);
    }
    preview->setColors(colors);
    unsaved = true;
    setSaveStatus(QStringLiteral("Unsaved changes"));
    message->hide();
    refresh();
}

void MainWindow::emitSelectionColors(const QVector<int> &indices, int layer)
{
    QSet<int> sent;
    for (int index : indices)
    {
        if (sent.contains(index)) continue;
        const nk_color_t value = layer == NK_BACKGROUND ? colors[index].background : colors[index].accent;
        QVector<int> group;
        for (int other : indices)
        {
            const nk_color_t candidate =
                layer == NK_BACKGROUND ? colors[other].background : colors[other].accent;
            if (nk_color_equal(candidate, value))
            {
                group.append(other);
                sent.insert(other);
            }
        }
        emit keyColorsRequested(group, layer, value);
    }
}
