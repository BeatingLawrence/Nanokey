#pragma once
#include <QDialog>

#include "colortypes.h"
class QColorDialog;
class QCheckBox;
class ColorDialog final : public QDialog
{
    Q_OBJECT
   public:
    ColorDialog(const QString &title, nk_color_t initial, QWidget *parent = nullptr);
    nk_color_t selectedColor() const;

   private:
    QColorDialog *picker;
    QCheckBox *random;
};
