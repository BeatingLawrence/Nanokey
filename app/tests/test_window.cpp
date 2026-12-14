#include <QAbstractItemView>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QFile>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QSignalSpy>
#include <QSlider>
#include <QSpinBox>
#include <QStyleFactory>
#include <QTabWidget>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QUuid>
#include <QtTest>

#include "colordialog.h"
#include "keyboardpreview.h"
#include "macrolibrary.h"
#include "macropanel.h"
#include "macrowidgets.h"
#include "mainwindow.h"

class WindowTests final : public QObject
{
    Q_OBJECT
    QTemporaryDir libraryDirectory;
    QString libraryPath()
    {
        return libraryDirectory.filePath(QUuid::createUuid().toString() + QStringLiteral(".json"));
    }
   private slots:
    void initTestCase() { QApplication::setStyle(QStyleFactory::create(QStringLiteral("Fusion"))); }
    void preview_does_not_overlap_device_details()
    {
        MainWindow window(nullptr, libraryPath());
        DeviceInfo info;
        info.model    = QStringLiteral("Nanokey K8 Pro");
        info.serial   = QStringLiteral("0123456789ABCDEF01234567");
        info.firmware = QStringLiteral("0.2.0");
        window.setDevice(info);
        window.setConnection(DeviceWorker::Ready, QStringLiteral("Connected"));
        window.resize(window.minimumSize());
        window.show();
        QApplication::processEvents();
        auto *preview = window.findChild<QWidget *>(QStringLiteral("keyboardPreview"));
        QVERIFY(preview);
        const int bottom = preview->mapTo(&window, QPoint(0, preview->height())).y();
        bool found       = false;
        for (auto *label : window.findChildren<QLabel *>())
        {
            if (label->text() == QStringLiteral("DEVICE"))
            {
                found = true;
                QVERIFY(label->mapTo(&window, QPoint()).y() >= bottom);
            }
        }
        QVERIFY(found);
    }
    void connection_and_user_commands()
    {
        MainWindow window(nullptr, libraryPath());
        window.show();
        auto *slider = window.findChild<QSlider *>(QStringLiteral("brightnessSlider"));
        auto *save   = window.findChild<QPushButton *>(QStringLiteral("saveButton"));
        auto *status = window.findChild<QLabel *>(QStringLiteral("saveStatus"));
        QVERIFY(slider && save && status);
        QSignalSpy changed(&window, &MainWindow::brightnessRequested);
        QSignalSpy saved(&window, &MainWindow::saveRequested);
        QVERIFY(!slider->isEnabled() && !save->isEnabled());
        DeviceInfo info;
        info.brightness = info.savedBrightness = 4;
        window.setDevice(info);
        window.setConnection(DeviceWorker::Ready, QStringLiteral("Connected"));
        QTest::qWait(130);
        QCOMPARE(changed.count(), 0);  // Loading keyboard state must never write it back.
        QVERIFY(slider->isEnabled() && !save->isEnabled());
        QCOMPARE(status->text(), QStringLiteral("Changes saved"));
        const QRect initialStatusGeometry = status->geometry();
        slider->setValue(5);
        slider->setValue(9);
        QVERIFY(save->isEnabled());
        QCOMPARE(status->text(), QStringLiteral("Unsaved changes"));
        // Every intermediate preview ACK must leave button, text and geometry stable.
        for (int value : {5, 6, 8, 9})
        {
            window.setSettings(value, 4);
            QApplication::processEvents();
            QVERIFY(save->isEnabled());
            QCOMPARE(status->text(), QStringLiteral("Unsaved changes"));
            QCOMPARE(status->geometry(), initialStatusGeometry);
        }
        QTRY_COMPARE(changed.count(), 1);
        QCOMPARE(changed.front().front().toInt(), 9);
        QCOMPARE(saved.count(), 0);  // Preview is never an implicit SAVE.
        QVERIFY(save->isEnabled());
        save->click();
        QCOMPARE(saved.count(), 1);
        QVERIFY(!slider->isEnabled());
        QVERIFY(!save->isEnabled());
        QCOMPARE(status->text(), QStringLiteral("Unsaved changes"));
        window.setSettings(9, 9);
        window.saved(true);
        QVERIFY(slider->isEnabled() && !save->isEnabled());
        QCOMPARE(status->text(), QStringLiteral("Changes saved"));
        slider->setValue(3);
        window.setConnection(DeviceWorker::Searching, QStringLiteral("Disconnected"));
        int before = changed.count();
        QTest::qWait(130);
        QCOMPARE(changed.count(), before);  // Disconnect cancels the unsent slider debounce.
        QVERIFY(!slider->isEnabled() && !save->isEnabled());
    }
    void save_stays_available_until_explicit_success()
    {
        MainWindow window(nullptr, libraryPath());
        auto *slider = window.findChild<QSlider *>(QStringLiteral("brightnessSlider"));
        auto *save   = window.findChild<QPushButton *>(QStringLiteral("saveButton"));
        auto *status = window.findChild<QLabel *>(QStringLiteral("saveStatus"));
        DeviceInfo info;
        info.brightness = info.savedBrightness = 4;
        window.setDevice(info);
        window.setConnection(DeviceWorker::Ready, QStringLiteral("Connected"));
        slider->setValue(8);
        slider->setValue(4);
        window.setSettings(4, 4);
        QVERIFY(save->isEnabled());  // Returning to the original value does not clear a user edit.
        QCOMPARE(status->text(), QStringLiteral("Unsaved changes"));
        save->click();
        window.saved(false);
        QVERIFY(save->isEnabled());
        QCOMPARE(status->text(), QStringLiteral("Unsaved changes"));
        save->click();
        window.setSettings(4, 4);
        window.saved(true);
        QVERIFY(!save->isEnabled());
        QCOMPARE(status->text(), QStringLiteral("Changes saved"));
    }
    void physical_layout_geometry_and_key_selection()
    {
        MainWindow window(nullptr, libraryPath());
        auto *preview = window.findChild<KeyboardPreview *>(QStringLiteral("keyboardPreview"));
        QVERIFY(preview);
        QCOMPARE(preview->keys().size(), 87);
        QSet<QString> ids, addresses;
        for (const auto &key : preview->keys())
        {
            QVERIFY(!ids.contains(key.id));
            ids.insert(key.id);
            const QString address = QStringLiteral("%1,%2").arg(key.row).arg(key.column);
            QVERIFY(!addresses.contains(address));
            addresses.insert(address);
            for (const auto &other : preview->keys())
                if (key.id != other.id) QVERIFY(!key.bounds.intersects(other.bounds));
            if (key.id == QStringLiteral("space"))
            {
                QCOMPARE(key.bounds.width(), 6.25);
                QCOMPARE(key.row, 5);
                QCOMPARE(key.column, 6);
            }
            if (key.id == QStringLiteral("left_shift")) QCOMPARE(key.bounds.width(), 2.25);
            if (key.id == QStringLiteral("enter")) QCOMPARE(key.bounds.width(), 2.25);
            if (key.id == QStringLiteral("backspace")) QCOMPARE(key.bounds.width(), 2.0);
        }
        window.show();
        QApplication::processEvents();
        QSignalSpy selected(preview, &KeyboardPreview::keySelected);
        for (const QString id : {QStringLiteral("esc"), QStringLiteral("space"), QStringLiteral("fn"),
                                 QStringLiteral("arrow_right")})
        {
            QTest::mouseClick(preview, Qt::LeftButton, Qt::NoModifier,
                              preview->keyRect(id).center().toPoint());
            QCOMPARE(preview->selectedKey(), id);
        }
        QCOMPARE(selected.count(), 4);
        QCOMPARE(selected.at(1).at(1).toInt(), 5);
        QCOMPARE(selected.at(1).at(2).toInt(), 6);
    }
    void multiple_selection_and_rubber_band()
    {
        KeyboardPreview preview;
        preview.resize(780, 280);
        preview.show();
        QSignalSpy context(&preview, &KeyboardPreview::colorMenuRequested);
        QTest::mouseClick(&preview, Qt::LeftButton, Qt::NoModifier,
                          preview.keyRect(QStringLiteral("esc")).center().toPoint());
        QTest::mouseClick(&preview, Qt::LeftButton, Qt::ControlModifier,
                          preview.keyRect(QStringLiteral("space")).center().toPoint());
        QCOMPARE(preview.selectedKeys(), QVector<int>({0, 91}));
        QTest::mouseClick(&preview, Qt::LeftButton, Qt::ControlModifier,
                          preview.keyRect(QStringLiteral("space")).center().toPoint());
        QCOMPARE(preview.selectedKeys(), QVector<int>({0}));
        QPoint first = (preview.keyRect(QStringLiteral("a")).topLeft() - QPointF(1, 1)).toPoint();
        QPoint last  = (preview.keyRect(QStringLiteral("d")).bottomRight() + QPointF(1, 1)).toPoint();
        QTest::mousePress(&preview, Qt::LeftButton, Qt::NoModifier, first);
        QTest::mouseMove(&preview, last);
        QTest::mouseRelease(&preview, Qt::LeftButton, Qt::NoModifier, last);
        QCOMPARE(preview.selectedKeys(), QVector<int>({52, 53, 54}));
        QContextMenuEvent menu(QContextMenuEvent::Mouse,
                               preview.keyRect(QStringLiteral("s")).center().toPoint(), QPoint(100, 100));
        QApplication::sendEvent(&preview, &menu);
        QCOMPARE(context.count(), 1);
        QCOMPARE(preview.selectedKeys(), QVector<int>({52, 53, 54}));
        QContextMenuEvent single(QContextMenuEvent::Mouse,
                                 preview.keyRect(QStringLiteral("esc")).center().toPoint(), QPoint(100, 100));
        QApplication::sendEvent(&preview, &single);
        QCOMPARE(preview.selectedKeys(), QVector<int>({0}));
    }
    void rgb_random_picker_and_explicit_save()
    {
        qRegisterMetaType<nk_color_t>();
        MainWindow window(nullptr, libraryPath());
        window.show();
        DeviceInfo info;
        info.keyboardMode = 1;
        window.setDevice(info);
        window.setConnection(DeviceWorker::Ready, QStringLiteral("Connected"));
        auto *preview    = window.findChild<KeyboardPreview *>();
        auto *background = window.findChild<QPushButton *>(QStringLiteral("backgroundButton"));
        auto *accent     = window.findChild<QPushButton *>(QStringLiteral("accentButton"));
        auto *save       = window.findChild<QPushButton *>(QStringLiteral("saveButton"));
        auto *status     = window.findChild<QLabel *>(QStringLiteral("saveStatus"));
        auto *mode       = window.findChild<QLabel *>(QStringLiteral("keyboardMode"));
        QCOMPARE(mode->text(), QStringLiteral("NKRO"));
        window.setKeyboardMode(0, true);
        QCOMPARE(mode->text(), QStringLiteral("Boot keyboard"));
        QVERIFY(!background->isEnabled() && !accent->isEnabled());
        QTest::mouseClick(preview, Qt::LeftButton, Qt::NoModifier,
                          preview->keyRect(QStringLiteral("esc")).center().toPoint());
        QTest::mouseClick(preview, Qt::LeftButton, Qt::ControlModifier,
                          preview->keyRect(QStringLiteral("space")).center().toPoint());
        QVERIFY(background->isEnabled() && accent->isEnabled());
        QSignalSpy changed(&window, &MainWindow::keyColorsRequested),
            saved(&window, &MainWindow::saveRequested);
        QTimer::singleShot(0, &window,
                           [&]
                           {
                               auto *dialog = window.findChild<ColorDialog *>();
                               QVERIFY(dialog);
                               QCOMPARE(dialog->findChild<QColorDialog *>()->currentColor(),
                                        QColor(255, 255, 255));
                               dialog->findChild<QColorDialog *>()->setCurrentColor(QColor(12, 34, 56));
                               dialog->accept();
                           });
        background->click();
        QCOMPARE(changed.count(), 1);
        QCOMPARE(qvariant_cast<QVector<int>>(changed.front()[0]), QVector<int>({0, 91}));
        QCOMPARE(changed.front()[1].toInt(), int(NK_BACKGROUND));
        auto c = qvariant_cast<nk_color_t>(changed.front()[2]);
        QVERIFY(nk_color_equal(c, nk_color_t{0, 12, 34, 56}));
        QCOMPARE(saved.count(), 0);
        QCOMPARE(status->text(), QStringLiteral("Unsaved changes"));
        QTimer::singleShot(
            0, &window,
            [&]
            {
                auto *dialog = window.findChild<ColorDialog *>();
                QCOMPARE(dialog->findChild<QColorDialog *>()->currentColor(), QColor(255, 0, 0));
                dialog->findChild<QCheckBox *>(QStringLiteral("randomColor"))->setChecked(true);
                dialog->accept();
            });
        accent->click();
        QCOMPARE(changed.count(), 2);
        c = qvariant_cast<nk_color_t>(changed.back()[2]);
        QCOMPARE(c.flags, NK_COLOR_RANDOM);
        QVERIFY(!c.r && !c.g && !c.b);
        QTimer::singleShot(0, &window, [&] { window.findChild<ColorDialog *>()->reject(); });
        background->click();
        QCOMPARE(changed.count(), 2);
        save->click();
        QCOMPARE(saved.count(), 1);
        QVERIFY(!save->isEnabled());
        window.saved(true);
        QCOMPARE(status->text(), QStringLiteral("Changes saved"));
    }
    void global_save_reset_and_dfu_controls()
    {
        MainWindow window(nullptr, libraryPath());
        auto *save   = window.findChild<QPushButton *>(QStringLiteral("saveButton"));
        auto *reset  = window.findChild<QPushButton *>(QStringLiteral("resetColorsButton"));
        auto *dfu    = window.findChild<QPushButton *>(QStringLiteral("dfuButton"));
        auto *slider = window.findChild<QSlider *>(QStringLiteral("brightnessSlider"));
        QVERIFY(save && reset && dfu);
        QCOMPARE(save->parentWidget()->objectName(), QStringLiteral("settingsActions"));
        QVERIFY(save->parentWidget() != slider->parentWidget());
        QVERIFY(!reset->isEnabled() && !dfu->isEnabled());
        DeviceInfo info;
        info.brightness = info.savedBrightness = 6;
        info.colors[0].background              = {NK_COLOR_RANDOM, 0, 0, 0};
        window.setDevice(info);
        window.setConnection(DeviceWorker::Ready, QString());
        QVERIFY(reset->isEnabled() && !dfu->isEnabled());
        info.dfuAvailable = true;
        window.setDevice(info);
        QSignalSpy resets(&window, &MainWindow::resetColorsRequested),
            saves(&window, &MainWindow::saveRequested), dfus(&window, &MainWindow::dfuRequested);
        reset->click();
        QCOMPARE(resets.count(), 1);
        QCOMPARE(saves.count(), 0);
        QCOMPARE(slider->value(), 6);
        QVERIFY(save->isEnabled());
        dfu->click();
        QCOMPARE(dfus.count(), 1);
        QCOMPARE(saves.count(), 0);
        QVERIFY(!save->isEnabled() && !reset->isEnabled() && !dfu->isEnabled());
        window.dfuFinished(false);
        QVERIFY(save->isEnabled() && reset->isEnabled() && dfu->isEnabled());
        window.setConnection(DeviceWorker::Searching, QString());
        QVERIFY(!save->isEnabled() && !reset->isEnabled() && !dfu->isEnabled());
    }
    void macro_library_preserves_disabled_definitions_and_profiles()
    {
        QString path = libraryPath(), issue;
        MacroLibrary library(path);
        for (unsigned id = 1; id <= 6; ++id)
        {
            nk_macro_t m{};
            m.id = id;
            memcpy(m.name, "Local", 5);
            m.mode     = NK_MACRO_ONCE;
            m.count    = 2;
            m.steps[0] = {NK_MACRO_PRESS, 4, 0};
            m.steps[1] = {NK_MACRO_RELEASE, 4, 0};
            library.entries.push_back(m);
        }
        library.assignments.insert("board1", {1, 2, 0});
        QVERIFY(library.save(&issue));
        MacroLibrary restored(path);
        QVERIFY(restored.load(&issue));
        QCOMPARE(restored.entries.size(), 6);
        auto assigned = restored.assigned("board1");
        QCOMPARE(assigned[0].id, 1U);
        QCOMPARE(assigned[1].id, 2U);
        QCOMPARE(assigned[2].id, 0U);
        auto imported       = emptyMacros();
        imported[2]         = library.entries[5];
        imported[2].id      = 77;
        imported[2].trigger = 3;
        QVERIFY(restored.importDevice("board2", imported, &issue));
        QCOMPARE(restored.entries.size(), 7);
        QCOMPARE(restored.assigned("board1")[0].id, 1U);
        QCOMPARE(restored.assigned("board2")[2].id, 77U);
        // Reconnecting must preserve the PC's pending unassignment and local edits.
        restored.assignments["board2"][2] = 0;
        restored.entries.last().name[0]   = 'X';
        QVERIFY(restored.save(&issue));
        QVERIFY(restored.importDevice("board2", imported, &issue));
        QCOMPARE(restored.assigned("board2")[2].id, 0U);
        QCOMPARE(restored.entries.last().name[0], 'X');
        MacroLibrary reopened(path);
        QVERIFY(reopened.load(&issue));
        QCOMPARE(reopened.entries.size(), 7);
        QCOMPARE(reopened.assigned("board2")[2].id, 0U);
    }
    void macro_assignment_only_uploads_on_global_save()
    {
        QString path = libraryPath(), issue;
        MacroLibrary library(path);
        nk_macro_t macro{};
        macro.id = 123;
        memcpy(macro.name, "A then B", 8);
        macro.mode     = NK_MACRO_ONCE;
        macro.count    = 3;
        macro.steps[0] = {NK_MACRO_PRESS, 4, 0};
        macro.steps[1] = {NK_MACRO_WAIT, 0, 500};
        macro.steps[2] = {NK_MACRO_RELEASE, 4, 0};
        library.entries.push_back(macro);
        QVERIFY(library.save(&issue));
        MainWindow window(nullptr, path);
        DeviceInfo info;
        info.serial          = "board";
        info.macrosAvailable = true;
        window.setDevice(info);
        window.setConnection(DeviceWorker::Ready, QString());
        auto *panel   = window.findChild<MacroPanel *>();
        auto *trigger = panel->findChild<QComboBox *>("macroTrigger");
        auto *save    = window.findChild<QPushButton *>("saveButton");
        auto *blocks  = panel->findChild<MacroBlocks *>("macroBlocks");
        window.show();
        auto *tabs = window.findChild<QTabWidget *>(QStringLiteral("settingsTabs"));
        tabs->setCurrentWidget(panel);
        QApplication::processEvents();
        QVERIFY(trigger->isEnabled());
        QTest::mouseClick(trigger, Qt::LeftButton);
        QVERIFY(trigger->view()->isVisible());
        trigger->hidePopup();
        QSignalSpy uploads(&window, &MainWindow::macrosRequested), saves(&window, &MainWindow::saveRequested);
        QCOMPARE(blocks->rowCount(), 3);
        QCOMPARE(qobject_cast<QSpinBox *>(blocks->cellWidget(1, 2))->value(), 500);
        trigger->setCurrentIndex(trigger->findData(NK_MACRO_M1));
        QCOMPARE(uploads.count(), 0);
        QVERIFY(save->isEnabled());
        save->click();
        QCOMPARE(uploads.count(), 1);
        QCOMPARE(saves.count(), 1);
        auto assigned = qvariant_cast<MacroSet>(uploads.front().front());
        QCOMPARE(assigned[0].id, 123U);
        QCOMPARE(assigned[0].steps[1].time_ms, 500);
        window.saved(true);
        trigger->setCurrentIndex(0);
        QCOMPARE(uploads.count(), 1);
        QVERIFY(save->isEnabled());
        save->click();
        QCOMPARE(uploads.count(), 2);
        QCOMPARE(qvariant_cast<MacroSet>(uploads.back().front())[0].id, 0U);
        MacroLibrary local(path);
        QVERIFY(local.load(&issue));
        QCOMPARE(local.entries.size(), 1);
        QCOMPARE(local.entries[0].id, 123U);
    }
    void macro_action_specific_fields_and_ctrl_a()
    {
        QString path = libraryPath(), issue;
        MacroLibrary library(path);
        nk_macro_t macro{};
        macro.id = 456;
        memcpy(macro.name, "Ctrl+A", 6);
        macro.mode     = NK_MACRO_ONCE;
        macro.count    = 6;
        macro.steps[0] = {NK_MACRO_PRESS, 0xe0, 0};
        macro.steps[1] = {NK_MACRO_WAIT, 0, 100};
        macro.steps[2] = {NK_MACRO_PRESS, 4, 0};
        macro.steps[3] = {NK_MACRO_WAIT, 0, 100};
        macro.steps[4] = {NK_MACRO_RELEASE, 4, 0};
        macro.steps[5] = {NK_MACRO_RELEASE, 0xe0, 0};
        library.entries.push_back(macro);
        QVERIFY(library.save(&issue));
        MacroPanel panel(nullptr, path);
        panel.show();
        QApplication::processEvents();
        auto *blocks = panel.findChild<MacroBlocks *>("macroBlocks");
        QCOMPARE(blocks->rowCount(), 6);
        for (int row = 0; row < 6; ++row)
        {
            auto *key    = blocks->cellWidget(row, 1);
            auto *time   = qobject_cast<QSpinBox *>(blocks->cellWidget(row, 2));
            bool waiting = macro.steps[row].action == NK_MACRO_WAIT;
            QVERIFY(key->parentWidget()->parentWidget()->height() <= 3 * key->fontMetrics().height());
            QVERIFY(key->parentWidget()->height() <=
                    qMax(key->sizeHint().height(), time->sizeHint().height()) + 2);
            QCOMPARE(key->isHidden(), waiting);
            QCOMPARE(time->isHidden(), !waiting);
            if (waiting)
            {
                QCOMPARE(time->value(), 100);
                QCOMPARE(time->suffix(), QStringLiteral(" ms"));
            }
        }
        auto *key = qobject_cast<QComboBox *>(blocks->cellWidget(0, 1));
        QCOMPARE(key->currentData().toUInt(), 0xe0U);
        QCOMPARE(key->itemText(0), QStringLiteral("Left Ctrl"));
        QCOMPARE(key->itemText(key->findData(0xe4)), QStringLiteral("Right Ctrl"));
        QCOMPARE(key->itemText(key->findData(0x73)), QStringLiteral("F24"));
        QCOMPARE(key->itemText(key->findData(0x4f)), QStringLiteral("Right arrow"));
        QCOMPARE(key->itemText(key->findData(0x58)), QStringLiteral("Keypad Enter"));
        auto *action = qobject_cast<QComboBox *>(blocks->cellWidget(0, 0));
        auto *time   = qobject_cast<QSpinBox *>(blocks->cellWidget(0, 2));
        action->setCurrentIndex(action->findData(NK_MACRO_WAIT));
        QVERIFY(key->isHidden() && !time->isHidden());
        time->setValue(100);
        action->setCurrentIndex(action->findData(NK_MACRO_PRESS));
        QVERIFY(!key->isHidden() && time->isHidden());
        QCOMPARE(key->currentData().toUInt(), 0xe0U);
        MacroLibrary restored(path);
        QVERIFY(restored.load(&issue));
        QCOMPARE(restored.entries.front().steps[0].action, NK_MACRO_PRESS);
        QCOMPARE(restored.entries.front().steps[0].key, 0xe0);
        QCOMPARE(restored.entries.front().steps[0].time_ms, 0);
        action->setCurrentIndex(action->findData(NK_MACRO_WAIT));
        QCOMPARE(time->value(), 100);
        QVERIFY(restored.load(&issue));
        QCOMPARE(restored.entries.front().steps[0].key, 0);
        QCOMPARE(restored.entries.front().steps[0].time_ms, 100);
    }
    void macro_block_multiple_selection()
    {
        MacroBlocks blocks;
        for (int i = 0; i < 6; ++i)
            blocks.appendRow(new QLabel("Press"), new QLabel("A"), new QLabel("100 ms"), false);
        blocks.resize(600, 300);
        blocks.show();
        QApplication::processEvents();
        auto click = [&](int row, Qt::KeyboardModifiers modifiers)
        {
            auto *button =
                blocks.findChild<QPushButton *>(QStringLiteral("macroBlockSelector%1").arg(row + 1));
            QVERIFY(button);
            QTest::mouseClick(button, Qt::LeftButton, modifiers);
        };
        click(1, Qt::NoModifier);
        QCOMPARE(blocks.selectedRows(), QVector<int>({1}));
        click(3, Qt::ControlModifier);
        QCOMPARE(blocks.selectedRows(), QVector<int>({1, 3}));
        click(1, Qt::MetaModifier);
        QCOMPARE(blocks.selectedRows(), QVector<int>({3}));
        click(1, Qt::NoModifier);
        click(4, Qt::ShiftModifier);
        QCOMPARE(blocks.selectedRows(), QVector<int>({1, 2, 3, 4}));
        click(0, Qt::ControlModifier | Qt::ShiftModifier);
        QCOMPARE(blocks.selectedRows(), QVector<int>({0, 1, 2, 3, 4}));
        click(5, Qt::NoModifier);
        QCOMPARE(blocks.selectedRows(), QVector<int>({5}));
        // macOS accessibility toggles checkable buttons without emitting clicked.
        auto *first = blocks.findChild<QPushButton *>(QStringLiteral("macroBlockSelector1"));
        first->setChecked(true);
        QCOMPARE(blocks.selectedRows(), QVector<int>({0}));
        blocks.resetRows();
        QVERIFY(blocks.selectedRows().isEmpty());
    }
    void macro_duplicate_preserves_order_values_and_local_library()
    {
        QString path = libraryPath(), issue;
        MacroLibrary library(path);
        nk_macro_t original{};
        original.id = 654;
        memcpy(original.name, "Duplicate test", 14);
        original.mode     = NK_MACRO_ONCE;
        original.count    = 5;
        original.steps[0] = {NK_MACRO_PRESS, 0xe0, 0};
        original.steps[1] = {NK_MACRO_WAIT, 0, 100};
        original.steps[2] = {NK_MACRO_PRESS, 4, 0};
        original.steps[3] = {NK_MACRO_WAIT, 0, 200};
        original.steps[4] = {NK_MACRO_RELEASE, 0xe0, 0};
        library.entries.push_back(original);
        QVERIFY(library.save(&issue));
        MacroPanel panel(nullptr, path);
        auto *blocks    = panel.findChild<MacroBlocks *>("macroBlocks");
        auto *duplicate = panel.findChild<QPushButton *>("duplicateBlocksButton");
        auto *remove    = panel.findChild<QPushButton *>("removeBlockButton");
        QVERIFY(duplicate && !duplicate->isEnabled());
        blocks->setSelectedRows({2, 0});
        QVERIFY(duplicate->isEnabled());
        duplicate->click();
        QCOMPARE(blocks->selectedRows(), QVector<int>({3, 4}));
        QCOMPARE(blocks->rowCount(), 7);
        MacroLibrary restored(path);
        QVERIFY(restored.load(&issue));
        const auto &copied = restored.entries.front();
        QCOMPARE(copied.id, original.id);
        QCOMPARE(copied.mode, original.mode);
        QCOMPARE(copied.count, 7);
        const int expected[] = {0, 1, 2, 0, 2, 3, 4};
        for (int i = 0; i < 7; ++i)
        {
            QCOMPARE(copied.steps[i].action, original.steps[expected[i]].action);
            QCOMPARE(copied.steps[i].key, original.steps[expected[i]].key);
            QCOMPARE(copied.steps[i].time_ms, original.steps[expected[i]].time_ms);
        }
        remove->click();
        QCOMPARE(blocks->rowCount(), 5);
        QVERIFY(restored.load(&issue));
        for (int i = 0; i < 5; ++i)
        {
            QCOMPARE(restored.entries.front().steps[i].action, original.steps[i].action);
            QCOMPARE(restored.entries.front().steps[i].key, original.steps[i].key);
            QCOMPARE(restored.entries.front().steps[i].time_ms, original.steps[i].time_ms);
        }
        // Existing move actions apply to the selected group and retain its order.
        blocks->setSelectedRows({1, 2});
        auto *down = panel.findChild<QPushButton *>("moveBlocksDownButton");
        auto *up   = panel.findChild<QPushButton *>("moveBlocksUpButton");
        QVERIFY(down && up);
        down->click();
        QCOMPARE(blocks->selectedRows(), QVector<int>({2, 3}));
        up->click();
        QCOMPARE(blocks->selectedRows(), QVector<int>({1, 2}));
        QVERIFY(restored.load(&issue));
        QCOMPARE(restored.entries.front().steps[1].time_ms, 100);
        QCOMPARE(restored.entries.front().steps[2].key, 4);
        // Duplicating a contiguous range copies its Wait block exactly as well.
        duplicate->click();
        QCOMPARE(blocks->selectedRows(), QVector<int>({3, 4}));
        QVERIFY(restored.load(&issue));
        QCOMPARE(restored.entries.front().steps[3].time_ms, 100);
        QCOMPARE(restored.entries.front().steps[4].key, 4);
    }
    void macro_duplicate_respects_capacity()
    {
        QString path = libraryPath(), issue;
        MacroLibrary library(path);
        nk_macro_t macro{};
        macro.id    = 655;
        macro.mode  = NK_MACRO_ONCE;
        macro.count = 127;
        for (unsigned i = 0; i < macro.count; ++i)
            macro.steps[i] = {NK_MACRO_WAIT, 0, static_cast<uint16_t>(i + 1)};
        library.entries.push_back(macro);
        QVERIFY(library.save(&issue));
        MacroPanel panel(nullptr, path);
        auto *blocks    = panel.findChild<MacroBlocks *>("macroBlocks");
        auto *duplicate = panel.findChild<QPushButton *>("duplicateBlocksButton");
        blocks->setSelectedRows({0, 1});
        QVERIFY(!duplicate->isEnabled());
        duplicate->click();
        QCOMPARE(blocks->rowCount(), 127);
        blocks->selectRow(0);
        QVERIFY(duplicate->isEnabled());
        duplicate->click();
        QCOMPARE(blocks->rowCount(), 128);
        QVERIFY(!duplicate->isEnabled());
        MacroLibrary restored(path);
        QVERIFY(restored.load(&issue));
        QCOMPARE(restored.entries.front().count, 128);
        QCOMPARE(restored.entries.front().steps[0].time_ms, 1);
        QCOMPARE(restored.entries.front().steps[1].time_ms, 1);
        QCOMPARE(restored.entries.front().steps[2].time_ms, 2);
    }
    void corrupt_macro_library_is_not_overwritten()
    {
        QString path = libraryPath();
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("invalid");
        file.close();
        MacroPanel panel(nullptr, path);
        auto *add = panel.findChild<QPushButton *>("newMacroButton");
        QVERIFY(add && !add->isEnabled());
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), QByteArray("invalid"));
    }
    void technical_copy_and_repository_logo()
    {
        MainWindow window(nullptr, libraryPath());
        QVERIFY(!window.windowIcon().isNull());
        auto *logo = window.findChild<QLabel *>(QStringLiteral("appLogo"));
        QVERIFY(logo && !logo->pixmap().isNull());
        const QStringList removed = {QStringLiteral("Make it yours"),   QStringLiteral("Your keyboard"),
                                     QStringLiteral("Ready when"),      QStringLiteral("more glow"),
                                     QStringLiteral("Changes preview"), QStringLiteral("DESIGNED FOR"),
                                     QStringLiteral("PROTOCOL 01")};
        for (auto *label : window.findChildren<QLabel *>())
            for (const auto &phrase : removed) QVERIFY(!label->text().contains(phrase, Qt::CaseInsensitive));
    }
};
QTEST_MAIN(WindowTests)
#include "test_window.moc"
