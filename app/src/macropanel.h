#pragma once
#include <QWidget>

#include "macrolibrary.h"
class MacroList;
class QLineEdit;
class QComboBox;
class MacroBlocks;
class QLabel;
class QPushButton;
class MacroPanel final : public QWidget
{
    Q_OBJECT
   public:
    explicit MacroPanel(QWidget *parent = nullptr, QString libraryPath = {});
    void setDevice(const QString &serial, const MacroSet &saved, bool supported);
    void setEditingEnabled(bool enabled);
    MacroSet assignedMacros() const;
    bool validAssignments() const;
    QString libraryFile() const { return library.filePath(); }
   signals:
    void assignmentsChanged();
    void libraryError(const QString &message);

   private:
    MacroLibrary library;
    QString serial;
    bool loading = false, healthy = true, supported = false;
    MacroList *list;
    QLineEdit *name;
    QComboBox *mode, *trigger;
    MacroBlocks *blocks;
    QLabel *details, *error;
    QPushButton *add, *remove, *press, *release, *wait, *up, *down, *removeBlock, *duplicateBlock;
    nk_macro_t *current();
    void rebuildList(quint32 selected = 0);
    void loadSelection();
    void rebuildBlocks();
    void changed();
    void persist();
    void addBlock(uint8_t action);
    void moveBlock(int direction);
    void duplicateSelection();
    void removeSelection();
    void refreshBlockActions();
};
