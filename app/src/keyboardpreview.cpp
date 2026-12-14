#include "keyboardpreview.h"

#include <QApplication>
#include <QContextMenuEvent>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QSet>
#include <algorithm>
#include <cmath>

#include "colorui.h"

KeyboardPreview::KeyboardPreview(QWidget *parent)
    : QWidget(parent)
{
    setMinimumHeight(190);
    setObjectName(QStringLiteral("keyboardPreview"));
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setAccessibleName(QStringLiteral("K8 Pro physical keyboard layout"));
    loadLayout();
}
bool KeyboardPreview::loadLayout()
{
    QFile file(QStringLiteral(":/layout/k8-pro.json"));
    if (!file.open(QIODevice::ReadOnly)) return false;
    const auto doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject() || doc.object().value(QStringLiteral("version")).toInt() != 1) return false;
    QSet<QString> ids, matrix;
    QVector<PhysicalKey> parsed;
    QRectF bounds;
    for (const auto &entry : doc.object().value(QStringLiteral("keys")).toArray())
    {
        const auto key = entry.toObject();
        PhysicalKey p;
        p.id                  = key.value(QStringLiteral("id")).toString();
        p.label               = key.value(QStringLiteral("label")).toString();
        p.row                 = key.value(QStringLiteral("row")).toInt(-1);
        p.column              = key.value(QStringLiteral("column")).toInt(-1);
        const double x        = key.value(QStringLiteral("x")).toDouble(-1);
        const double y        = key.value(QStringLiteral("y")).toDouble(-1);
        const double w        = key.value(QStringLiteral("width")).toDouble(0);
        const double h        = key.value(QStringLiteral("height")).toDouble(0);
        const QString address = QStringLiteral("%1,%2").arg(p.row).arg(p.column);
        if (p.id.isEmpty() || ids.contains(p.id) || matrix.contains(address) || p.row < 0 || p.row >= 6 ||
            p.column < 0 || p.column >= 17 || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(w) ||
            !std::isfinite(h) || x < 0 || y < 0 || w <= 0.12 || w > 8 || h <= 0.12 || h > 2 || x + w > 24 ||
            y + h > 10)
            return false;
        p.bounds = QRectF(x, y, w, h);
        for (const auto &previous : parsed)
            if (previous.bounds.intersects(p.bounds)) return false;
        ids.insert(p.id);
        matrix.insert(address);
        bounds = bounds.isNull() ? p.bounds : bounds.united(p.bounds);
        parsed.push_back(p);
    }
    if (parsed.isEmpty()) return false;
    for (const auto &key : parsed)
        if (!nk_key_exists(key.row * NK_MATRIX_COLS + key.column)) return false;
    layout = parsed;
    board  = bounds.adjusted(-0.25, -0.25, 0.25, 0.25);
    return true;
}
void KeyboardPreview::setLevel(int value, bool connected)
{
    if (brightness == value && online == connected) return;
    brightness = value;
    online     = connected;
    update();
}
QTransform KeyboardPreview::viewTransform() const
{
    if (board.isEmpty()) return {};
    const qreal scale = qMin((width() - 12) / board.width(), (height() - 12) / board.height());
    QTransform t;
    t.translate((width() - board.width() * scale) / 2, (height() - board.height() * scale) / 2);
    t.scale(scale, scale);
    t.translate(-board.left(), -board.top());
    return t;
}
QRectF KeyboardPreview::keyRect(const QString &id) const
{
    for (const auto &key : layout)
        if (key.id == id) return viewTransform().mapRect(key.bounds.adjusted(0.045, 0.045, -0.045, -0.045));
    return {};
}
QString KeyboardPreview::selectedKey() const
{
    if (selected >= 0 && selection.contains(selected)) return layout[selected].id;
    return selection.isEmpty() ? QString() : layout[*selection.begin()].id;
}
QVector<int> KeyboardPreview::selectedKeys() const
{
    QVector<int> result;
    for (int i : selection) result.push_back(layout[i].row * NK_MATRIX_COLS + layout[i].column);
    std::sort(result.begin(), result.end());
    return result;
}
void KeyboardPreview::setColors(const KeyColorMap &value)
{
    if (value.size() != NK_KEY_COUNT) return;
    colors = value;
    update();
}
void KeyboardPreview::announceSelection()
{
    emit selectionChanged(selectedKeys());
    update();
}
int KeyboardPreview::keyAt(const QPointF &position) const
{
    if (layout.isEmpty()) return -1;
    const QPointF point = viewTransform().inverted().map(position);
    for (int i = 0; i < layout.size(); ++i)
        if (layout[i].bounds.adjusted(0.045, 0.045, -0.045, -0.045).contains(point)) return i;
    return -1;
}
void KeyboardPreview::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setClipRect(rect());
    p.setRenderHint(QPainter::Antialiasing);
    if (layout.isEmpty())
    {
        p.setPen(QColor("#9aa8bb"));
        p.drawText(rect(), Qt::AlignCenter, QStringLiteral("Keyboard layout unavailable"));
        return;
    }
    const auto transform = viewTransform();
    const auto frame     = transform.mapRect(board);
    QLinearGradient body(frame.topLeft(), frame.bottomRight());
    body.setColorAt(0, QColor("#303743"));
    body.setColorAt(1, QColor("#141b25"));
    p.setBrush(body);
    p.setPen(QPen(QColor("#485365"), 1));
    p.drawRoundedRect(frame, 10, 10);
    QFont legend = font();
    legend.setPixelSize(qBound(7, qRound(transform.m11() * 0.23), 11));
    p.setFont(legend);
    for (int i = 0; i < layout.size(); ++i)
    {
        const auto &key = layout[i];
        const QRectF r  = transform.mapRect(key.bounds.adjusted(0.045, 0.045, -0.045, -0.045));
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#0c1118"));
        p.drawRoundedRect(r.translated(0, 2), 4, 4);
        if (online)
        {
            p.setBrush(QColor(119, 228, 185, 35 + brightness * 11));
            p.drawRoundedRect(r.adjusted(-1, 0, 1, 3), 5, 5);
        }
        const int address = key.row * NK_MATRIX_COLS + key.column;
        const auto config = colors[address];
        QColor background = displayColor(config.background, address, NK_BACKGROUND);
        QColor accent     = displayColor(config.accent, address, NK_ACCENT);
        if (selection.contains(i))
        {
            background = QColor((background.red() + 90) / 2, (background.green() + 230) / 2,
                                (background.blue() + 150) / 2);
        }
        else if (i == hovered)
            background = background.lighter(115);
        p.setBrush(background);
        p.setPen(QPen(selection.contains(i) ? QColor("#91efc9") : background.darker(125),
                      selection.contains(i) ? 2 : 0.7));
        p.drawRoundedRect(r, 4, 4);
        p.setPen(Qt::NoPen);
        p.setBrush(accent);
        p.drawRoundedRect(QRectF(r.left() + 2, r.bottom() - 4, r.width() - 4, 2.5), 1, 1);
        const int luminance =
            (background.red() * 299 + background.green() * 587 + background.blue() * 114) / 1000;
        p.setPen(luminance > 140 ? QColor("#25303a") : QColor("#f0f3f5"));
        p.drawText(r.adjusted(2, 1, -2, -3), Qt::AlignCenter, key.label);
        if ((config.background.flags | config.accent.flags) & NK_COLOR_RANDOM)
            p.drawText(r.adjusted(2, 0, -2, -1), Qt::AlignTop | Qt::AlignRight, QStringLiteral("R"));
    }
    if (dragging)
    {
        p.setPen(QPen(Qt::white, 1.3));
        p.setBrush(QColor(255, 255, 255, 18));
        p.drawRect(rubberBand);
    }
}
static bool addModifier(Qt::KeyboardModifiers m)
{
    return m.testFlag(Qt::ControlModifier) || m.testFlag(Qt::MetaModifier);
}
void KeyboardPreview::mousePressEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton &&
        !(event->button() == Qt::RightButton && addModifier(event->modifiers())))
        return;
    setFocus();
    additive      = addModifier(event->modifiers());
    pressPosition = event->position();
    dragBase      = selection;
    leftDown      = true;
    dragging      = false;
    const int key = keyAt(event->position());
    if (!additive) selection.clear();
    if (key >= 0)
    {
        if (additive && selection.contains(key))
            selection.remove(key);
        else
            selection.insert(key);
        selected = key;
        emit keySelected(layout[key].id, layout[key].row, layout[key].column);
    }
    announceSelection();
    event->accept();
}
void KeyboardPreview::mouseMoveEvent(QMouseEvent *event)
{
    if (leftDown &&
        (event->position() - pressPosition).manhattanLength() >= QApplication::startDragDistance())
    {
        dragging   = true;
        rubberBand = QRectF(pressPosition, event->position()).normalized().intersected(rect());
        selection  = additive ? dragBase : QSet<int>{};
        for (int i = 0; i < layout.size(); ++i)
            if (keyRect(layout[i].id).intersects(rubberBand)) selection.insert(i);
        setCursor(Qt::CrossCursor);
        announceSelection();
        return;
    }
    const int key = keyAt(event->position());
    if (hovered == key) return;
    hovered = key;
    setCursor(key < 0 ? Qt::ArrowCursor : Qt::PointingHandCursor);
    setToolTip(key < 0 ? QString()
                       : QStringLiteral("%1 · matrix %2,%3")
                             .arg(layout[key].label)
                             .arg(layout[key].row)
                             .arg(layout[key].column));
    update();
}
void KeyboardPreview::mouseReleaseEvent(QMouseEvent *event)
{
    leftDown   = false;
    dragging   = false;
    rubberBand = {};
    unsetCursor();
    update();
    event->accept();
}
void KeyboardPreview::contextMenuEvent(QContextMenuEvent *event)
{
    if (addModifier(event->modifiers()))
    {
        event->accept();
        return;
    }
    const int key = keyAt(event->pos());
    if (key < 0) return;
    if (!selection.contains(key))
    {
        selection = {key};
        selected  = key;
        announceSelection();
    }
    emit colorMenuRequested(event->globalPos());
    event->accept();
}
void KeyboardPreview::keyPressEvent(QKeyEvent *event)
{
    if (event->matches(QKeySequence::SelectAll))
    {
        selection.clear();
        for (int i = 0; i < layout.size(); ++i) selection.insert(i);
        announceSelection();
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}
void KeyboardPreview::leaveEvent(QEvent *event)
{
    hovered = -1;
    if (!dragging) unsetCursor();
    update();
    QWidget::leaveEvent(event);
}
