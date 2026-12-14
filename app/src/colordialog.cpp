#include "colordialog.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QDialogButtonBox>
#include <QVBoxLayout>

#include "colorui.h"
ColorDialog::ColorDialog(const QString &title, nk_color_t initial, QWidget *parent)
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
    picker->setCurrentColor(displayColor(initial));
    picker->setObjectName(QStringLiteral("rgbPicker"));
    layout->addWidget(picker);
    random = new QCheckBox(QStringLiteral("Random color"), this);
    random->setObjectName(QStringLiteral("randomColor"));
    random->setChecked((initial.flags & NK_COLOR_RANDOM) != 0);
    picker->setEnabled(!random->isChecked());
    layout->addWidget(random);
    connect(random, &QCheckBox::toggled, picker, [this](bool on) { picker->setEnabled(!on); });
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
}
nk_color_t ColorDialog::selectedColor() const
{
    if (random->isChecked()) return nk_color_t{NK_COLOR_RANDOM, 0, 0, 0};
    QColor c = picker->currentColor();
    return nk_color_t{0, static_cast<uint8_t>(c.red()), static_cast<uint8_t>(c.green()),
                      static_cast<uint8_t>(c.blue())};
}
