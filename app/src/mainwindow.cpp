#include "mainwindow.h"

#include <QApplication>
#include <QFrame>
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
    setMinimumSize(780, 710);
    resize(860, 780);
    setStyleSheet(QStringLiteral(R"(
        QMainWindow, QWidget#root { background: #10151e; }
        QWidget { color: #e8edf5; font-size: 13px; }
        QLabel { background: transparent; }
        QLabel#brand { font-size: 23px; font-weight: 600; }
        QLabel#eyebrow { color: #8d9bad; font-size: 10px; font-weight: 600; letter-spacing: 1.5px; }
        QLabel#title { font-size: 19px; font-weight: 600; }
        QLabel#muted, QLabel#saveStatus { color: #9aa8bb; }
        QLabel#number { font-size: 30px; font-weight: 600; color: #a4f5d2; }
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
                background->setEnabled(backgroundButton->isEnabled());
                accent->setEnabled(accentButton->isEnabled());
                auto *chosen = menu.exec(position);
                if (chosen == background)
                    editSelectionColor(NK_BACKGROUND);
                else if (chosen == accent)
                    editSelectionColor(NK_ACCENT);
            });
    lightingTabLayout->addWidget(deviceCard, 1);

    auto *lighting = new QFrame;
    lighting->setObjectName(QStringLiteral("brightnessCard"));
    lighting->setStyleSheet(QStringLiteral(
        "QFrame#brightnessCard {background:#1a2230; border:1px solid #2a3545; border-radius:16px;}"));
    auto *lightingLayout = new QVBoxLayout(lighting);
    lightingLayout->setContentsMargins(24, 20, 24, 20);
    auto *lightingHeader = new QHBoxLayout;
    lightingHeader->addWidget(text(QStringLiteral("Brightness"), "title"));
    lightingHeader->addStretch();
    level = text(QStringLiteral("02 / 10"), "number");
    lightingHeader->addWidget(level);
    lightingLayout->addLayout(lightingHeader);
    slider = new QSlider(Qt::Horizontal);
    slider->setObjectName(QStringLiteral("brightnessSlider"));
    slider->setAccessibleName(QStringLiteral("Keyboard brightness"));
    slider->setFixedHeight(32);
    slider->setRange(NK_BRIGHTNESS_MIN, NK_BRIGHTNESS_MAX);
    slider->setValue(2);
    lightingLayout->addWidget(slider);
    auto *scale = new QHBoxLayout;
    scale->addWidget(text(QStringLiteral("1"), "eyebrow"));
    scale->addStretch();
    scale->addWidget(text(QStringLiteral("10"), "eyebrow"));
    lightingLayout->addLayout(scale);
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
                colors = defaultKeyColors();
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
                level->setText(QStringLiteral("%1 / 10").arg(slider->value(), 2, 10, QChar('0')));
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
    dfuAvailable    = info.dfuAvailable;
    macrosAvailable = info.macrosAvailable;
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
    unsaved    = info.dirty || info.brightness != savedValue ||
                 (macrosAvailable && lastAssignedMacros != macroBytes(info.savedMacros));
    colors     = info.colors;
    preview->setColors(colors);
    setSaveStatus(unsaved ? QStringLiteral("Unsaved changes") : QStringLiteral("Changes saved"));
    level->setText(QStringLiteral("%1 / 10").arg(slider->value(), 2, 10, QChar('0')));
    message->hide();
    refresh();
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
        initial, this);
    if (dialog.exec() != QDialog::Accepted || !connected || saving || enteringDfu) return;
    const nk_color_t color = dialog.selectedColor();
    for (int index : indices)
    {
        if (layer == NK_BACKGROUND)
            colors[index].background = color;
        else
            colors[index].accent = color;
    }
    preview->setColors(colors);
    unsaved = true;
    setSaveStatus(QStringLiteral("Unsaved changes"));
    message->hide();
    emit keyColorsRequested(indices, layer, color);
    refresh();
}
void MainWindow::refresh()
{
    const bool editing = connected && !saving && !enteringDfu;
    slider->setEnabled(editing);
    save->setEnabled(editing && unsaved && (!macrosAvailable || macroPanel->validAssignments()));
    macroPanel->setEditingEnabled(!saving && !enteringDfu);
    resetColorsButton->setEnabled(editing);
    dfuButton->setEnabled(editing && dfuAvailable);
    const bool colorEditing = editing && !preview->selectedKeys().isEmpty();
    backgroundButton->setEnabled(colorEditing);
    accentButton->setEnabled(colorEditing);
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
