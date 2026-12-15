#include "colordialog.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QLabel>
#include <QVBoxLayout>

#include "colorui.h"
ColorDialog::ColorDialog(const QString &title, nk_color_t initial, QWidget *parent, bool background,
                         bool dynamicSupported)
    : QDialog(parent)
{
    setWindowTitle(title);
    setObjectName(QStringLiteral("keyColorDialog"));
    QPalette p = palette();
    p.setColor(QPalette::Window, QColor("#1a2230"));
    p.setColor(QPalette::WindowText, QColor("#e8edf5"));
    p.setColor(QPalette::Base, QColor("#10151e"));
    p.setColor(QPalette::Text, QColor("#e8edf5"));
    p.setColor(QPalette::Button, QColor("#2b3544"));
    p.setColor(QPalette::ButtonText, QColor("#e8edf5"));
    p.setColor(QPalette::Highlight, QColor("#91efc9"));
    p.setColor(QPalette::HighlightedText, QColor("#14251e"));
    setPalette(p);
    setAutoFillBackground(true);
    setStyleSheet(QStringLiteral("QDialog {background:#1a2230;} QCheckBox {color:#e8edf5;}"));
    auto *layout = new QVBoxLayout(this);
    picker       = new QColorDialog(this);
    picker->setWindowFlags(Qt::Widget);
    picker->setOptions(QColorDialog::DontUseNativeDialog | QColorDialog::NoButtons);
    nk_color_t rgbInitial = initial;
    rgbInitial.flags &= NK_COLOR_RANDOM;
    picker->setCurrentColor(displayColor(rgbInitial));
    picker->setObjectName(QStringLiteral("rgbPicker"));
    layout->addWidget(picker);
    random =
        new QCheckBox(background ? QStringLiteral("Static rainbow") : QStringLiteral("Random color"), this);
    random->setObjectName(background ? QStringLiteral("staticRainbow") : QStringLiteral("randomColor"));
    random->setChecked((initial.flags & NK_COLOR_RANDOM) != 0);
    picker->setEnabled(!random->isChecked());
    layout->addWidget(random);
    connect(random, &QCheckBox::toggled, picker, [this](bool on) { picker->setEnabled(!on); });
    if (background)
    {
        dynamic = new QCheckBox(QStringLiteral("Dynamic rainbow"), this);
        dynamic->setObjectName(QStringLiteral("dynamicRainbow"));
        dynamic->setChecked(initial.flags & NK_COLOR_RAINBOW);
        dynamic->setEnabled(dynamicSupported);
        layout->addWidget(dynamic);
        direction = new QComboBox(this);
        direction->setObjectName(QStringLiteral("backgroundDirection"));
        direction->setAccessibleName(QStringLiteral("Direction"));
        direction->addItems({QStringLiteral("Left to right"), QStringLiteral("Right to left"),
                             QStringLiteral("Top to bottom"), QStringLiteral("Bottom to top")});
        direction->setCurrentIndex((initial.flags & NK_DIRECTION_MASK) >> NK_DIRECTION_SHIFT);
        layout->addWidget(new QLabel(QStringLiteral("Direction"), this));
        layout->addWidget(direction);
        auto refreshSource = [=]
        {
            picker->setEnabled(!random->isChecked() && !dynamic->isChecked());
            direction->setEnabled(dynamic->isChecked() && dynamicSupported);
        };
        connect(random, &QCheckBox::toggled, this,
                [=](bool on)
                {
                    if (on) dynamic->setChecked(false);
                    refreshSource();
                });
        connect(dynamic, &QCheckBox::toggled, this,
                [=](bool on)
                {
                    if (on) random->setChecked(false);
                    refreshSource();
                });
        refreshSource();
    }
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
}
nk_color_t ColorDialog::selectedColor() const
{
    if (dynamic && dynamic->isChecked())
    {
        QColor c = picker->currentColor();
        return nk_color_t{
            static_cast<uint8_t>(NK_COLOR_RAINBOW | (direction->currentIndex() << NK_DIRECTION_SHIFT)),
            static_cast<uint8_t>(c.red()), static_cast<uint8_t>(c.green()), static_cast<uint8_t>(c.blue())};
    }
    if (random->isChecked()) return nk_color_t{NK_COLOR_RANDOM, 0, 0, 0};
    QColor c = picker->currentColor();
    return nk_color_t{0, static_cast<uint8_t>(c.red()), static_cast<uint8_t>(c.green()),
                      static_cast<uint8_t>(c.blue())};
}
