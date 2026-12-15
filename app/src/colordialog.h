#pragma once
#include <QDialog>

#include "colortypes.h"
class QColorDialog;
class QCheckBox;
class QComboBox;
class ColorDialog final : public QDialog
{
    Q_OBJECT
   public:
    ColorDialog(const QString &title, nk_color_t initial, QWidget *parent = nullptr, bool background = false,
                bool dynamicSupported = true);
    nk_color_t selectedColor() const;

   private:
    QColorDialog *picker;
    QCheckBox *random, *dynamic = nullptr;
    QComboBox *direction = nullptr;
};
