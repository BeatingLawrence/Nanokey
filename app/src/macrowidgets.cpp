#include "macrowidgets.h"

#include <QApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <algorithm>
MacroList::MacroList(QWidget *parent)
    : QScrollArea(parent)
{
    setWidgetResizable(true);
    body   = new QWidget;
    layout = new QVBoxLayout(body);
    layout->setContentsMargins(4, 4, 4, 4);
    layout->setSpacing(4);
    layout->addStretch();
    setWidget(body);
    setStyleSheet(
        "QScrollArea {background:#1a2230; border:1px solid #344052; border-radius:5px;} QPushButton "
        "{background:transparent; color:#e8edf5; text-align:left; padding:8px; border:0;} "
        "QPushButton:checked {background:#2b5748; color:#d5ffed;}");
}
void MacroList::clear()
{
    selected = -1;
    for (auto *button : buttons)
    {
        layout->removeWidget(button);
        delete button;
    }
    buttons.clear();
}
void MacroList::clearSelection() { setCurrentRow(-1); }
void MacroList::addItem(const QString &name)
{
    int row      = buttons.size();
    auto *button = new QPushButton(name);
    button->setCheckable(true);
    buttons.push_back(button);
    layout->insertWidget(layout->count() - 1, button);
    connect(button, &QPushButton::clicked, this, [this, row] { setCurrentRow(row); });
}
void MacroList::setCurrentRow(int row)
{
    if (row < 0 || row >= buttons.size()) row = -1;
    bool changed = selected != row;
    selected     = row;
    for (int i = 0; i < buttons.size(); ++i) buttons[i]->setChecked(i == row);
    if (changed) emit currentRowChanged(row);
}
QPushButton *MacroList::currentItem() const
{
    return selected >= 0 && selected < buttons.size() ? buttons[selected] : nullptr;
}
MacroBlocks::MacroBlocks(QWidget *parent)
    : QScrollArea(parent)
{
    setWidgetResizable(true);
    body   = new QWidget;
    layout = new QVBoxLayout(body);
    layout->setContentsMargins(4, 4, 4, 4);
    layout->setSpacing(4);
    layout->addStretch();
    setWidget(body);
    setAccessibleName("Macro blocks");
}
void MacroBlocks::resetRows()
{
    const bool hadSelection = !selection.isEmpty();
    selection.clear();
    selected = anchor = -1;
    for (auto *row : rows)
    {
        layout->removeWidget(row);
        delete row;
    }
    rows.clear();
    fields.clear();
    editors.clear();
    selectors.clear();
    if (hadSelection) emit selectionChanged();
}
void MacroBlocks::appendRow(QWidget *action, QWidget *key, QWidget *time, bool waiting)
{
    int index  = rows.size();
    auto *row  = new QWidget;
    auto *line = new QHBoxLayout(row);
    line->setContentsMargins(0, 0, 0, 0);
    line->setSpacing(6);
    auto *selector = new QPushButton(QString::number(index + 1));
    selector->setFixedWidth(30);
    selector->setCheckable(true);
    selector->setAccessibleName(QStringLiteral("Select block %1").arg(index + 1));
    selector->setObjectName(QStringLiteral("macroBlockSelector%1").arg(index + 1));
    selector->setToolTip(QStringLiteral("Ctrl/Command-click to toggle; Shift-click to select a range."));
    selector->setStyleSheet(
        "QPushButton {background:#293443; color:#9aa8bb; padding:5px; border-radius:4px;} "
        "QPushButton:checked {background:#2b5748; color:#d5ffed;}");
    line->addWidget(selector);
    line->addWidget(action, 1);
    auto *editor = new QStackedWidget;
    editor->addWidget(key);
    editor->addWidget(time);
    editor->setCurrentIndex(waiting ? 1 : 0);
    /* A stacked editor must keep the same compact height as a normal field. */
    key->ensurePolished();
    time->ensurePolished();
    action->ensurePolished();
    const int rowHeight =
        qMax(action->sizeHint().height(), qMax(key->sizeHint().height(), time->sizeHint().height()));
    editor->setFixedHeight(rowHeight);
    row->setFixedHeight(rowHeight);
    line->addWidget(editor, 1);
    editors.push_back(editor);
    action->setAccessibleName(QStringLiteral("Block %1 action").arg(index + 1));
    key->setAccessibleName(QStringLiteral("Block %1 key").arg(index + 1));
    time->setAccessibleName(QStringLiteral("Block %1 wait in milliseconds").arg(index + 1));
    rows.push_back(row);
    fields.push_back({action, key, time});
    selectors.push_back(selector);
    layout->insertWidget(layout->count() - 1, row);
    connect(selector, &QPushButton::toggled, this,
            [this, index] { clickRow(index, QApplication::keyboardModifiers()); });
}
QWidget *MacroBlocks::cellWidget(int row, int column) const
{
    return row >= 0 && row < fields.size() && column >= 0 && column < 3 ? fields[row][column] : nullptr;
}
void MacroBlocks::selectRow(int row) { setSelectedRows({row}); }
QVector<int> MacroBlocks::selectedRows() const
{
    QVector<int> result(selection.begin(), selection.end());
    std::sort(result.begin(), result.end());
    return result;
}
void MacroBlocks::setSelectedRows(const QVector<int> &values)
{
    QSet<int> next;
    for (int row : values)
        if (row >= 0 && row < rows.size()) next.insert(row);
    const bool changed = next != selection;
    selection          = next;
    auto ordered       = selectedRows();
    selected           = ordered.isEmpty() ? -1 : ordered.back();
    anchor             = ordered.isEmpty() ? -1 : ordered.front();
    refreshSelection();
    if (changed) emit selectionChanged();
}
void MacroBlocks::clickRow(int row, Qt::KeyboardModifiers modifiers)
{
    if (row < 0 || row >= rows.size()) return;
    auto previous = selection;
    bool additive = modifiers.testFlag(Qt::ControlModifier) || modifiers.testFlag(Qt::MetaModifier);
    if (modifiers.testFlag(Qt::ShiftModifier) && anchor >= 0)
    {
        if (!additive) selection.clear();
        for (int i = qMin(anchor, row); i <= qMax(anchor, row); ++i) selection.insert(i);
    }
    else if (additive)
    {
        if (selection.contains(row))
            selection.remove(row);
        else
            selection.insert(row);
        anchor = row;
    }
    else
    {
        selection = {row};
        anchor    = row;
    }
    selected = selection.contains(row) ? row : (selection.isEmpty() ? -1 : selectedRows().back());
    refreshSelection();
    if (previous != selection) emit selectionChanged();
}
void MacroBlocks::refreshSelection()
{
    for (int i = 0; i < selectors.size(); ++i)
    {
        const QSignalBlocker blocker(selectors[i]);
        selectors[i]->setChecked(selection.contains(i));
    }
}
void MacroBlocks::revealRow(int row)
{
    if (row >= 0 && row < rows.size()) ensureWidgetVisible(rows[row], 0, 8);
}

void MacroBlocks::setWaiting(int row, bool waiting)
{
    if (row >= 0 && row < editors.size()) editors[row]->setCurrentIndex(waiting ? 1 : 0);
}
