#pragma once
#include <QScrollArea>
#include <QSet>
#include <QVector>
#include <array>
class QStackedWidget;
class QVBoxLayout;
class QPushButton;
/* Ordinary widgets keep editor fields directly accessible on macOS, including
 * while rows and definitions are replaced. No item-view cell interfaces. */
class MacroList final : public QScrollArea
{
    Q_OBJECT
   public:
    explicit MacroList(QWidget *parent = nullptr);
    void clear();
    void clearSelection();
    void addItem(const QString &name);
    void setCurrentRow(int row);
    int currentRow() const { return selected; }
    QPushButton *currentItem() const;
   signals:
    void currentRowChanged(int row);

   private:
    QWidget *body;
    QVBoxLayout *layout;
    QVector<QPushButton *> buttons;
    int selected = -1;
};
class MacroBlocks final : public QScrollArea
{
    Q_OBJECT
   public:
    explicit MacroBlocks(QWidget *parent = nullptr);
    void resetRows();
    void appendRow(QWidget *action, QWidget *key, QWidget *time, bool waiting);
    void setWaiting(int row, bool waiting);
    int rowCount() const { return fields.size(); }
    QWidget *cellWidget(int row, int column) const;
    int currentRow() const { return selected; }
    void selectRow(int row);
    QVector<int> selectedRows() const;
    void setSelectedRows(const QVector<int> &selection);
    void revealRow(int row);
   signals:
    void selectionChanged();

   private:
    QWidget *body;
    QVBoxLayout *layout;
    QVector<QWidget *> rows;
    QVector<QStackedWidget *> editors;
    QVector<std::array<QWidget *, 3>> fields;
    QVector<QPushButton *> selectors;
    QSet<int> selection;
    int selected = -1, anchor = -1;
    void clickRow(int row, Qt::KeyboardModifiers modifiers);
    void refreshSelection();
};
