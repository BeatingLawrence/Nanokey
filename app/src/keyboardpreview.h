#pragma once
#include <QRectF>
#include <QSet>
#include <QString>
#include <QTransform>
#include <QVector>
#include <QWidget>

#include "colortypes.h"

struct PhysicalKey
{
    QString id, label;
    int row = -1, column = -1;
    QRectF bounds;  // Keyboard units: normal key pitch = 1u.
};

class KeyboardPreview final : public QWidget
{
    Q_OBJECT
   public:
    explicit KeyboardPreview(QWidget *parent = nullptr);
    void setLevel(int value, bool connected);
    const QVector<PhysicalKey> &keys() const { return layout; }
    QString selectedKey() const;
    QRectF keyRect(const QString &id) const;
    QVector<int> selectedKeys() const;
    void setColors(const KeyColorMap &colors);
   signals:
    void keySelected(const QString &id, int row, int column);
    void selectionChanged(const QVector<int> &indices);
    void colorMenuRequested(const QPoint &globalPosition);

   protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void leaveEvent(QEvent *event) override;

   private:
    QVector<PhysicalKey> layout;
    QRectF board;
    int brightness = 2, selected = -1, hovered = -1;
    bool online = false;
    QSet<int> selection, dragBase;
    QPointF pressPosition;
    QRectF rubberBand;
    bool dragging = false, leftDown = false, additive = false;
    KeyColorMap colors = defaultKeyColors();
    void announceSelection();
    bool loadLayout();
    QTransform viewTransform() const;
    int keyAt(const QPointF &position) const;
};
