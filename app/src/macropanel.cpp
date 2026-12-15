#include "macropanel.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRandomGenerator>
#include <QRegularExpressionValidator>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QVBoxLayout>
#include <algorithm>
#include <cstring>

#include "macrowidgets.h"
static QString macroName(const nk_macro_t &m)
{
    auto name = QString::fromLatin1(m.name, strnlen(m.name, NK_MACRO_NAME_SIZE));
    return name.isEmpty() ? QStringLiteral("Unnamed macro") : name;
}
static QString keyName(unsigned key)
{
    if (key >= 4 && key <= 29) return QString(QChar('A' + key - 4));
    if (key >= 30 && key <= 38) return QString::number(key - 29);
    if (key >= 0x3a && key <= 0x45) return QStringLiteral("F%1").arg(key - 0x3a + 1);
    if (key >= 0x68 && key <= 0x73) return QStringLiteral("F%1").arg(key - 0x68 + 13);
    if (key >= 0x59 && key <= 0x61) return QStringLiteral("Keypad %1").arg(key - 0x59 + 1);
    static const char *mods[] = {"Left Ctrl",  "Left Shift",  "Left Alt / Option",  "Left Win / Command",
                                 "Right Ctrl", "Right Shift", "Right Alt / Option", "Right Win / Command"};
    if (key >= 0xe0 && key <= 0xe7) return QString::fromLatin1(mods[key - 0xe0]);
    switch (key)
    {
        case 0x27:
            return "0";
        case 0x28:
            return "Enter";
        case 0x29:
            return "Esc";
        case 0x2a:
            return "Backspace";
        case 0x2b:
            return "Tab";
        case 0x2c:
            return "Space";
        case 0x2d:
            return "-";
        case 0x2e:
            return "=";
        case 0x2f:
            return "[";
        case 0x30:
            return "]";
        case 0x31:
            return "Backslash";
        case 0x32:
            return "Non-US #";
        case 0x33:
            return ";";
        case 0x34:
            return "Quote";
        case 0x35:
            return "Grave accent";
        case 0x36:
            return ",";
        case 0x37:
            return ".";
        case 0x38:
            return "/";
        case 0x39:
            return "Caps Lock";
        case 0x46:
            return "Print Screen";
        case 0x47:
            return "Scroll Lock";
        case 0x48:
            return "Pause";
        case 0x49:
            return "Insert";
        case 0x4a:
            return "Home";
        case 0x4b:
            return "Page Up";
        case 0x4c:
            return "Delete";
        case 0x4d:
            return "End";
        case 0x4e:
            return "Page Down";
        case 0x4f:
            return "Right arrow";
        case 0x50:
            return "Left arrow";
        case 0x51:
            return "Down arrow";
        case 0x52:
            return "Up arrow";
        case 0x53:
            return "Num Lock";
        case 0x54:
            return "Keypad /";
        case 0x55:
            return "Keypad *";
        case 0x56:
            return "Keypad -";
        case 0x57:
            return "Keypad +";
        case 0x58:
            return "Keypad Enter";
        case 0x62:
            return "Keypad 0";
        case 0x63:
            return "Keypad .";
        case 0x64:
            return "Non-US Backslash";
        case 0x65:
            return "Menu / Application";
        case 0x66:
            return "Power";
        case 0x67:
            return "Keypad =";
        case 0x74:
            return "Execute";
        case 0x75:
            return "Help";
        case 0x76:
            return "Menu";
        case 0x77:
            return "Select";
        case 0x78:
            return "Stop (keyboard)";
        case 0x79:
            return "Again";
        case 0x7a:
            return "Undo";
        case 0x7b:
            return "Cut";
        case 0x7c:
            return "Copy";
        case 0x7d:
            return "Paste";
        case 0x7e:
            return "Find";
        case 0x7f:
            return "Mute (keyboard)";
        case 0x80:
            return "Volume up (keyboard)";
        case 0x81:
            return "Volume down (keyboard)";
        case 0x82:
            return "Locking Caps Lock";
        case 0x83:
            return "Locking Num Lock";
        case 0x84:
            return "Locking Scroll Lock";
        case 0x85:
            return "Keypad comma";
        case 0x86:
            return "Keypad = (AS/400)";
        case 0x87:
            return "International 1";
        case 0x88:
            return "International 2";
        case 0x89:
            return "International 3";
        case 0x8a:
            return "International 4";
        case 0x8b:
            return "International 5";
        case 0x8c:
            return "International 6";
        case 0x8d:
            return "International 7";
        case 0x8e:
            return "International 8";
        case 0x8f:
            return "International 9";
        case 0x90:
            return "Language 1";
        case 0x91:
            return "Language 2";
        case 0x92:
            return "Language 3";
        case 0x93:
            return "Language 4";
        case 0x94:
            return "Language 5";
        case 0x95:
            return "Language 6";
        case 0x96:
            return "Language 7";
        case 0x97:
            return "Language 8";
        case 0x98:
            return "Language 9";
        case 0x99:
            return "Alternate Erase";
        case 0x9a:
            return "SysReq / Attention";
        case 0x9b:
            return "Cancel";
        case 0x9c:
            return "Clear";
        case 0x9d:
            return "Prior";
        case 0x9e:
            return "Return";
        case 0x9f:
            return "Separator";
        case 0xa0:
            return "Out";
        case 0xa1:
            return "Oper";
        case 0xa2:
            return "Clear / Again";
        case 0xa3:
            return "CrSel / Props";
        case 0xa4:
            return "ExSel";
        case 0xb0:
            return "Keypad 00";
        case 0xb1:
            return "Keypad 000";
        case 0xb2:
            return "Thousands separator";
        case 0xb3:
            return "Decimal separator";
        case 0xb4:
            return "Currency unit";
        case 0xb5:
            return "Currency sub-unit";
        case 0xb6:
            return "Keypad (";
        case 0xb7:
            return "Keypad )";
        case 0xb8:
            return "Keypad {";
        case 0xb9:
            return "Keypad }";
        case 0xba:
            return "Keypad Tab";
        case 0xbb:
            return "Keypad Backspace";
        case 0xbc:
            return "Keypad A";
        case 0xbd:
            return "Keypad B";
        case 0xbe:
            return "Keypad C";
        case 0xbf:
            return "Keypad D";
        case 0xc0:
            return "Keypad E";
        case 0xc1:
            return "Keypad F";
        case 0xc2:
            return "Keypad XOR";
        case 0xc3:
            return "Keypad ^";
        case 0xc4:
            return "Keypad %";
        case 0xc5:
            return "Keypad <";
        case 0xc6:
            return "Keypad >";
        case 0xc7:
            return "Keypad &";
        case 0xc8:
            return "Keypad &&";
        case 0xc9:
            return "Keypad |";
        case 0xca:
            return "Keypad ||";
        case 0xcb:
            return "Keypad :";
        case 0xcc:
            return "Keypad #";
        case 0xcd:
            return "Keypad Space";
        case 0xce:
            return "Keypad @";
        case 0xcf:
            return "Keypad !";
        case 0xd0:
            return "Keypad Memory store";
        case 0xd1:
            return "Keypad Memory recall";
        case 0xd2:
            return "Keypad Memory clear";
        case 0xd3:
            return "Keypad Memory add";
        case 0xd4:
            return "Keypad Memory subtract";
        case 0xd5:
            return "Keypad Memory multiply";
        case 0xd6:
            return "Keypad Memory divide";
        case 0xd7:
            return "Keypad +/-";
        case 0xd8:
            return "Keypad Clear";
        case 0xd9:
            return "Keypad Clear entry";
        case 0xda:
            return "Keypad Binary";
        case 0xdb:
            return "Keypad Octal";
        case 0xdc:
            return "Keypad Decimal";
        case 0xdd:
            return "Keypad Hexadecimal";
        default:
            return {};
    }
}
MacroPanel::MacroPanel(QWidget *parent, QString path)
    : QWidget(parent),
      library(std::move(path))
{
    setObjectName("macroPanel");
    setStyleSheet(QStringLiteral(R"(
        QLineEdit, QComboBox, QSpinBox {background:#1a2230; color:#e8edf5; border:1px solid #344052; border-radius:5px; padding:4px;}
        QHeaderView::section {background:#293443; color:#b9c9dc; padding:6px; border:0;}
        QComboBox QAbstractItemView {background:#1a2230; color:#e8edf5; selection-background-color:#2b5748;}
        QPushButton {padding:8px 10px; border-radius:6px;}
    )"));
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    auto *description = new QLabel(QStringLiteral(
        "Library on this computer · Assign M1/M2/M3, Fn or Shift combinations, then Save settings."));
    description->setWordWrap(true);
    root->addWidget(description);
    auto *body = new QHBoxLayout;
    root->addLayout(body, 1);
    auto *left = new QVBoxLayout;
    list       = new MacroList;
    list->setObjectName("macroList");
    list->setMinimumWidth(180);
    list->setMaximumWidth(250);
    left->addWidget(list, 1);
    auto *buttons = new QHBoxLayout;
    add           = new QPushButton("New macro");
    add->setObjectName("newMacroButton");
    remove = new QPushButton("Delete");
    remove->setObjectName("deleteMacroButton");
    buttons->addWidget(add);
    buttons->addWidget(remove);
    left->addLayout(buttons);
    body->addLayout(left);
    auto *right = new QVBoxLayout;
    body->addLayout(right, 1);
    auto *properties = new QHBoxLayout;
    name             = new QLineEdit;
    name->setObjectName("macroName");
    name->setPlaceholderText("Name (16 characters)");
    name->setMaxLength(NK_MACRO_NAME_SIZE);
    name->setValidator(new QRegularExpressionValidator(QRegularExpression("[ -~]{0,16}"), name));
    mode = new QComboBox;
    mode->setObjectName("macroMode");
    mode->addItem("Once", NK_MACRO_ONCE);
    mode->addItem("Loop", NK_MACRO_LOOP);
    mode->addItem("Continuous", NK_MACRO_CONTINUOUS);
    trigger = new QComboBox;
    trigger->setObjectName("macroTrigger");
    trigger->addItem("Disabled", 0);
    for (int group = 0; group < 3; ++group)
        for (int i = 1; i <= 3; ++i)
            trigger->addItem((group == 1   ? QStringLiteral("Fn + ")
                              : group == 2 ? QStringLiteral("Shift + ")
                                           : QString()) +
                                 QStringLiteral("M%1").arg(i),
                             group * 3 + i);
    properties->addWidget(name, 1);
    properties->addWidget(mode);
    properties->addWidget(trigger);
    right->addLayout(properties);
    details = new QLabel;
    details->setObjectName("macroDetails");
    right->addWidget(details);
    blocks = new MacroBlocks;
    blocks->setObjectName("macroBlocks");
    auto *blockHeader = new QHBoxLayout;
    blockHeader->addSpacing(36);
    for (const char *label : {"Action", "Key / duration"})
        blockHeader->addWidget(new QLabel(QString::fromLatin1(label)), 1);
    right->addLayout(blockHeader);
    right->addWidget(blocks, 1);
    auto *actions = new QHBoxLayout;
    press         = new QPushButton("+ Press");
    press->setObjectName("addPressButton");
    release = new QPushButton("+ Release");
    release->setObjectName("addReleaseButton");
    wait = new QPushButton("+ Wait");
    wait->setObjectName("addWaitButton");
    duplicateBlock = new QPushButton("Duplicate");
    duplicateBlock->setObjectName("duplicateBlocksButton");
    duplicateBlock->setToolTip(
        QStringLiteral("Copy selected blocks after the last selection (128 blocks maximum)."));
    up   = new QPushButton("↑");
    down = new QPushButton("↓");
    up->setObjectName("moveBlocksUpButton");
    down->setObjectName("moveBlocksDownButton");
    removeBlock = new QPushButton("Remove");
    removeBlock->setObjectName("removeBlockButton");
    for (auto *button : {press, release, wait, duplicateBlock, up, down, removeBlock})
        actions->addWidget(button);
    right->addLayout(actions);
    error = new QLabel;
    error->setObjectName("macroError");
    error->setWordWrap(true);
    error->setStyleSheet("color:#ffb6ad;");
    root->addWidget(error);
    QString issue;
    healthy = library.load(&issue);
    if (!healthy) error->setText(issue);
    connect(list, &MacroList::currentRowChanged, this, [this] { loadSelection(); });
    connect(add, &QPushButton::clicked, this,
            [this]
            {
                nk_macro_t m{};
                do
                {
                    m.id = QRandomGenerator::global()->generate();
                } while (!m.id || std::any_of(library.entries.begin(), library.entries.end(),
                                              [&](const nk_macro_t &x) { return x.id == m.id; }));
                memcpy(m.name, "New macro", 9);
                m.mode     = NK_MACRO_ONCE;
                m.count    = 2;
                m.steps[0] = {NK_MACRO_PRESS, 4, 0};
                m.steps[1] = {NK_MACRO_RELEASE, 4, 0};
                library.entries.push_back(m);
                persist();
                rebuildList(m.id);
            });
    connect(remove, &QPushButton::clicked, this,
            [this]
            {
                auto *m = current();
                if (!m) return;
                quint32 id = m->id;
                for (auto it = library.assignments.begin(); it != library.assignments.end(); ++it)
                    for (auto &assigned : it.value())
                        if (assigned == id) assigned = 0;
                library.entries.removeAt(list->currentRow());
                persist();
                rebuildList();
                emit assignmentsChanged();
            });
    connect(name, &QLineEdit::textEdited, this,
            [this](const QString &value)
            {
                auto *m = current();
                if (!m || loading) return;
                memset(m->name, 0, sizeof m->name);
                auto bytes = value.toLatin1();
                memcpy(m->name, bytes.constData(), bytes.size());
                list->currentItem()->setText(macroName(*m));
                changed();
            });
    connect(mode, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [this]
            {
                if (auto *m = current(); m && !loading)
                {
                    m->mode = mode->currentData().toUInt();
                    changed();
                }
            });
    connect(trigger, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [this]
            {
                auto *m = current();
                if (!m || loading || serial.isEmpty()) return;
                auto &map = library.assignments[serial];
                for (auto &id : map)
                    if (id == m->id) id = 0;
                unsigned t = trigger->currentData().toUInt();
                if (t) map[t - 1] = m->id;
                changed();
                rebuildList(m->id);
            });
    connect(press, &QPushButton::clicked, this, [this] { addBlock(NK_MACRO_PRESS); });
    connect(release, &QPushButton::clicked, this, [this] { addBlock(NK_MACRO_RELEASE); });
    connect(wait, &QPushButton::clicked, this, [this] { addBlock(NK_MACRO_WAIT); });
    connect(duplicateBlock, &QPushButton::clicked, this, &MacroPanel::duplicateSelection);
    connect(blocks, &MacroBlocks::selectionChanged, this, &MacroPanel::refreshBlockActions);
    connect(up, &QPushButton::clicked, this, [this] { moveBlock(-1); });
    connect(down, &QPushButton::clicked, this, [this] { moveBlock(1); });
    connect(removeBlock, &QPushButton::clicked, this, &MacroPanel::removeSelection);
    add->setEnabled(healthy);
    rebuildList();
}
nk_macro_t *MacroPanel::current()
{
    int row = list->currentRow();
    return row >= 0 && row < library.entries.size() ? &library.entries[row] : nullptr;
}
void MacroPanel::rebuildList(quint32 selected)
{
    QSignalBlocker blocker(list);
    list->clearSelection();
    list->setCurrentRow(-1);
    list->clear();
    int row = 0;
    for (int i = 0; i < library.entries.size(); ++i)
    {
        const auto &m = library.entries[i];
        QString label = macroName(m);
        auto map      = library.assignments.value(serial);
        for (int t = 0; t < map.size(); ++t)
            if (map[t] == m.id) label += QStringLiteral(" · M%1").arg(t + 1);
        list->addItem(label);
        if (m.id == selected) row = i;
    }
    list->setCurrentRow(library.entries.isEmpty() ? -1 : row);
    loadSelection();
}
void MacroPanel::loadSelection()
{
    loading = true;
    auto *m = current();
    name->setText(m ? macroName(*m) : QString());
    mode->setCurrentIndex(mode->findData(m ? m->mode : NK_MACRO_ONCE));
    unsigned t = 0;
    if (m)
    {
        auto map = library.assignments.value(serial);
        for (int i = 0; i < map.size(); ++i)
            if (map[i] == m->id) t = i + 1;
    }
    trigger->setCurrentIndex(trigger->findData(t));
    for (auto *w : QList<QWidget *>{name, mode, trigger, remove, press, release, wait, up, down, removeBlock})
        w->setEnabled(m && healthy);
    trigger->setEnabled(m && healthy && !serial.isEmpty() && supported);
    loading = false;
    rebuildBlocks();
}
void MacroPanel::rebuildBlocks()
{
    loading = true;
    blocks->resetRows();
    auto *m = current();
    if (m)
        for (unsigned row = 0; row < m->count; ++row)
        {
            auto *action = new QComboBox;
            action->addItem("Press", NK_MACRO_PRESS);
            action->addItem("Release", NK_MACRO_RELEASE);
            action->addItem("Wait", NK_MACRO_WAIT);
            action->setCurrentIndex(m->steps[row].action == NK_MACRO_CONSUMER_PRESS ? NK_MACRO_PRESS
                                    : m->steps[row].action == NK_MACRO_CONSUMER_RELEASE
                                        ? NK_MACRO_RELEASE
                                        : m->steps[row].action);
            auto *key = new QComboBox;
            /* Modifiers first so chords are easy to compose. */
            for (unsigned k = 0xe0; k <= 0xe7; ++k) key->addItem(keyName(k), k);
            key->insertSeparator(key->count());
            const struct
            {
                unsigned usage;
                const char *name;
            } media[] = {{NK_MEDIA_PLAY_PAUSE, "Media: Play / Pause"},
                         {NK_MEDIA_VOLUME_UP, "Media: Volume up"},
                         {NK_MEDIA_VOLUME_DOWN, "Media: Volume down"},
                         {NK_MEDIA_MUTE, "Media: Mute"},
                         {NK_MEDIA_NEXT_TRACK, "Media: Next track"},
                         {NK_MEDIA_PREVIOUS_TRACK, "Media: Previous track"},
                         {NK_MEDIA_STOP, "Media: Stop"}};
            for (const auto &item : media) key->addItem(QString::fromLatin1(item.name), 0x100U | item.usage);
            key->insertSeparator(key->count());
            for (unsigned k = 4; k < 0xe0; ++k)
                if (!keyName(k).isEmpty()) key->addItem(keyName(k), k);
            unsigned selected = m->steps[row].key ? m->steps[row].key : 4;
            if (m->steps[row].action == NK_MACRO_CONSUMER_PRESS ||
                m->steps[row].action == NK_MACRO_CONSUMER_RELEASE)
                selected |= 0x100U;
            if (key->findData(selected) < 0)
                key->addItem(QStringLiteral("Reserved keyboard usage 0x%1").arg(selected, 2, 16, QChar('0')),
                             selected);
            key->setCurrentIndex(key->findData(selected));
            auto *time = new QSpinBox;
            time->setRange(1, 65535);
            time->setSuffix(QStringLiteral(" ms"));
            time->setValue(m->steps[row].time_ms ? m->steps[row].time_ms : 500);
            key->setEnabled(m->steps[row].action != NK_MACRO_WAIT);
            time->setEnabled(m->steps[row].action == NK_MACRO_WAIT);
            blocks->appendRow(action, key, time, m->steps[row].action == NK_MACRO_WAIT);
            auto update = [this, row, action, key, time]
            {
                if (loading) return;
                auto *m = current();
                if (!m || row >= m->count) return;
                auto &b                 = m->steps[row];
                unsigned selectedAction = action->currentData().toUInt();
                unsigned selectedKey    = key->currentData().toUInt();
                b.action                = selectedAction == NK_MACRO_WAIT ? NK_MACRO_WAIT
                                          : selectedKey & 0x100U
                                              ? (selectedAction == NK_MACRO_PRESS ? NK_MACRO_CONSUMER_PRESS
                                                                                  : NK_MACRO_CONSUMER_RELEASE)
                                              : selectedAction;
                b.key                   = selectedAction == NK_MACRO_WAIT ? 0 : selectedKey & 0xffU;
                b.time_ms               = selectedAction == NK_MACRO_WAIT ? time->value() : 0;
                key->setEnabled(selectedAction != NK_MACRO_WAIT);
                time->setEnabled(selectedAction == NK_MACRO_WAIT);
                blocks->setWaiting(row, selectedAction == NK_MACRO_WAIT);
                changed();
            };
            connect(action, qOverload<int>(&QComboBox::currentIndexChanged), this, update);
            connect(key, qOverload<int>(&QComboBox::currentIndexChanged), this, update);
            connect(time, qOverload<int>(&QSpinBox::valueChanged), this,
                    [this, row](int value)
                    {
                        if (auto *m = current();
                            m && !loading && row < m->count && m->steps[row].action == NK_MACRO_WAIT)
                        {
                            m->steps[row].time_ms = value;
                            changed();
                        }
                    });
        }
    details->setText(
        m ? QStringLiteral("ID %1 · %2 / %3 blocks").arg(m->id).arg(m->count).arg(NK_MACRO_MAX_STEPS)
          : QStringLiteral("No macro selected"));
    press->setEnabled(m && healthy && m->count < NK_MACRO_MAX_STEPS);
    release->setEnabled(press->isEnabled());
    wait->setEnabled(press->isEnabled());
    loading = false;
    refreshBlockActions();
}
void MacroPanel::persist()
{
    QString issue;
    if (!library.save(&issue))
    {
        healthy = false;
        error->setText(issue);
        emit libraryError(issue);
    }
    else
    {
        healthy = true;
        error->clear();
    }
}
void MacroPanel::changed()
{
    persist();
    emit assignmentsChanged();
}
void MacroPanel::addBlock(uint8_t action)
{
    auto *m = current();
    if (!m || m->count >= NK_MACRO_MAX_STEPS) return;
    auto &b = m->steps[m->count++];
    b       = {action, static_cast<uint8_t>(action == NK_MACRO_WAIT ? 0 : 4),
               static_cast<uint16_t>(action == NK_MACRO_WAIT ? 500 : 0)};
    rebuildBlocks();
    blocks->selectRow(m->count - 1);
    changed();
}
void MacroPanel::refreshBlockActions()
{
    auto *m          = current();
    auto selected    = blocks->selectedRows();
    const bool valid = m && healthy && !selected.isEmpty();
    duplicateBlock->setEnabled(valid && m->count + selected.size() <= NK_MACRO_MAX_STEPS);
    removeBlock->setEnabled(valid);
    up->setEnabled(valid && selected.front() > 0);
    down->setEnabled(valid && selected.back() + 1 < m->count);
}
void MacroPanel::duplicateSelection()
{
    auto *m       = current();
    auto selected = blocks->selectedRows();
    if (!m || !healthy || selected.isEmpty() || m->count + selected.size() > NK_MACRO_MAX_STEPS) return;
    QVector<nk_macro_step_t> copies;
    for (int row : selected) copies.push_back(m->steps[row]);
    int insert = selected.back() + 1, n = copies.size();
    for (int i = m->count - 1; i >= insert; --i) m->steps[i + n] = m->steps[i];
    for (int i = 0; i < n; ++i) m->steps[insert + i] = copies[i];
    m->count += n;
    rebuildBlocks();
    QVector<int> inserted;
    for (int i = 0; i < n; ++i) inserted.push_back(insert + i);
    blocks->setSelectedRows(inserted);
    blocks->revealRow(insert);
    changed();
}
void MacroPanel::removeSelection()
{
    auto *m       = current();
    auto selected = blocks->selectedRows();
    if (!m || !healthy || selected.isEmpty()) return;
    for (auto it = selected.crbegin(); it != selected.crend(); ++it)
    {
        for (unsigned i = *it; i + 1 < m->count; ++i) m->steps[i] = m->steps[i + 1];
        m->steps[--m->count] = {};
    }
    rebuildBlocks();
    blocks->selectRow(qMin(selected.front(), int(m->count) - 1));
    changed();
}
void MacroPanel::moveBlock(int direction)
{
    auto *m       = current();
    auto selected = blocks->selectedRows();
    if (!m || !healthy || selected.isEmpty() || (direction != 1 && direction != -1) ||
        selected.front() + direction < 0 || selected.back() + direction >= m->count)
        return;
    if (direction < 0)
        for (int row : selected) std::swap(m->steps[row], m->steps[row - 1]);
    else
        for (auto it = selected.crbegin(); it != selected.crend(); ++it)
            std::swap(m->steps[*it], m->steps[*it + 1]);
    for (int &row : selected) row += direction;
    rebuildBlocks();
    blocks->setSelectedRows(selected);
    blocks->revealRow(selected.front());
    changed();
}
void MacroPanel::setDevice(const QString &uid, const MacroSet &saved, bool available)
{
    serial    = uid;
    supported = available;
    QString issue;
    if (healthy && !library.importDevice(serial, saved, &issue))
    {
        healthy = false;
        error->setText(issue);
        emit libraryError(issue);
    }
    rebuildList();
}
void MacroPanel::setEditingEnabled(bool enabled) { setEnabled(enabled); }
MacroSet MacroPanel::assignedMacros() const { return library.assigned(serial); }
bool MacroPanel::validAssignments() const
{
    auto macros = assignedMacros();
    return healthy && nk_macros_valid(macros.constData());
}
