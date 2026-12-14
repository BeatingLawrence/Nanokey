#include <QSignalSpy>
#include <QtTest>
#include <cstring>
#include <deque>

#include "deviceworker.h"
#include "settings.h"

class FakeHid final : public HidBackend
{
   public:
    nk_settings_t settings{};
    bool present = true, opened = false, dropNext = false, storageOk = true, supportsDfu = true;
    int writes = 0, saves = 0;
    std::deque<QByteArray> incoming;
    FakeHid()
    {
        nk_configuration_t initial;
        nk_configuration_defaults(&initial);
        initial.brightness = 3;
        nk_settings_init(
            &settings, &initial, "0123456789ABCDEF01234567",
            [](void *user, const nk_configuration_t *)
            {
                auto *self = static_cast<FakeHid *>(user);
                ++self->saves;
                return self->storageOk;
            },
            this);
    }
    QVector<HidCandidate> enumerate() override
    {
        return present ? QVector<HidCandidate>{{"fake-path", "fake"}} : QVector<HidCandidate>{};
    }
    bool open(const QByteArray &) override
    {
        opened = present;
        nk_settings_new_session(&settings);
        return opened;
    }
    void close() override
    {
        opened = false;
        incoming.clear();
    }
    int write(const QByteArray &frame) override
    {
        ++writes;
        uint8_t out[NK_REPORT_SIZE];
        if (!opened || !present) return -1;
        if (nk_settings_handle(&settings, reinterpret_cast<const uint8_t *>(frame.constData()), out))
        {
            if (!supportsDfu && uint8_t(frame[3]) == NK_CMD_HELLO) out[NK_HEADER_SIZE + 5] &= ~NK_CAP_DFU;
            if (!dropNext) incoming.emplace_back(reinterpret_cast<const char *>(out), sizeof out);
            dropNext = false;
        }
        return NK_REPORT_SIZE;
    }
    int read(QByteArray &frame) override
    {
        if (!present) return -1;
        if (incoming.empty()) return 0;
        frame = incoming.front();
        incoming.pop_front();
        return frame.size();
    }
    QString error() const override { return QStringLiteral("mock HID error"); }
};

class ClientTests final : public QObject
{
    Q_OBJECT
   private slots:
    void handshake_idle_preview_save_reconnect()
    {
        auto backend = std::make_unique<FakeHid>();
        auto *hid    = backend.get();
        DeviceWorker worker(std::move(backend));
        QSignalSpy recognized(&worker, &DeviceWorker::recognized);
        QSignalSpy saved(&worker, &DeviceWorker::saveFinished);
        worker.start();
        QTRY_COMPARE(recognized.count(), 1);
        QCOMPARE(hid->writes, 102);
        const auto info = qvariant_cast<DeviceInfo>(recognized.front().front());
        QCOMPARE(info.brightness, 3);
        QCOMPARE(info.model, QStringLiteral("Nanokey K8 Pro"));
        QTest::qWait(1100);
        QCOMPARE(hid->writes, 102);  // No status polling/heartbeat after HELLO.
        worker.setBrightness(5);
        worker.setBrightness(8);
        worker.saveSettings();  // SAVE must follow the final accepted preview.
        QTRY_COMPARE(saved.count(), 1);
        QCOMPARE(saved.front().front().toBool(), true);
        QCOMPARE(hid->settings.current.brightness, 8);
        QCOMPARE(hid->settings.saved.brightness, 8);
        QCOMPARE(hid->saves, 1);
        int before = hid->writes;
        QTest::qWait(150);
        QCOMPARE(hid->writes, before);
        hid->present = false;
        QTest::qWait(50);
        worker.setBrightness(2);
        QCOMPARE(hid->writes, before);
        hid->present = true;
        QTRY_COMPARE_WITH_TIMEOUT(recognized.count(), 2, 2000);
        QCOMPARE(hid->settings.current.brightness, 8);  // No stale edit is replayed after reconnect.
        worker.stop();
    }
    void multi_key_background_accent_and_save_ordering()
    {
        auto backend = std::make_unique<FakeHid>();
        auto *hid    = backend.get();
        DeviceWorker worker(std::move(backend));
        QSignalSpy recognized(&worker, &DeviceWorker::recognized),
            saved(&worker, &DeviceWorker::saveFinished);
        worker.start();
        QTRY_COMPARE(recognized.count(), 1);
        QVector<int> keys;
        for (unsigned i = 0; i < NK_KEY_COUNT; ++i)
            if (nk_key_exists(i)) keys.push_back(i);
        QCOMPARE(keys.size(), 87);
        worker.setKeyColors(keys, NK_BACKGROUND, nk_color_t{0, 12, 34, 56});
        worker.setKeyColors(keys, NK_ACCENT, nk_color_t{NK_COLOR_RANDOM, 99, 88, 77});
        worker.saveSettings();
        QTRY_COMPARE(saved.count(), 1);
        QCOMPARE(hid->saves, 1);
        for (int i : keys)
        {
            QVERIFY(nk_color_equal(hid->settings.saved.keys[i].background, nk_color_t{0, 12, 34, 56}));
            QCOMPARE(hid->settings.saved.keys[i].accent.flags, NK_COLOR_RANDOM);
            QCOMPARE(hid->settings.saved.keys[i].accent.r, 0);
        }
        worker.stop();
    }
    void reset_colors_without_implicit_save()
    {
        auto backend                             = std::make_unique<FakeHid>();
        auto *hid                                = backend.get();
        hid->settings.current.keys[0].background = {NK_COLOR_RANDOM, 0, 0, 0};
        hid->settings.saved                      = hid->settings.current;
        DeviceWorker worker(std::move(backend));
        QSignalSpy recognized(&worker, &DeviceWorker::recognized),
            saved(&worker, &DeviceWorker::saveFinished);
        worker.start();
        QTRY_COMPARE(recognized.count(), 1);
        worker.setKeyColors({0, 91}, NK_ACCENT, {0, 12, 34, 56});
        worker.resetColors();  // Override even previews still in flight.
        QTRY_VERIFY(nk_color_equal(hid->settings.current.keys[0].background, (nk_color_t{0, 255, 255, 255})));
        QTRY_VERIFY(nk_color_equal(hid->settings.current.keys[91].accent, (nk_color_t{0, 255, 0, 0})));
        QCOMPARE(hid->settings.current.brightness, 3);
        QCOMPARE(hid->settings.saved.keys[0].background.flags, NK_COLOR_RANDOM);
        QCOMPARE(hid->saves, 0);
        worker.saveSettings();
        QTRY_COMPARE(saved.count(), 1);
        for (unsigned i = 0; i < NK_KEY_COUNT; ++i)
            if (nk_key_exists(i))
            {
                QVERIFY(nk_color_equal(hid->settings.saved.keys[i].background, nk_color_t{0, 255, 255, 255}));
                QVERIFY(nk_color_equal(hid->settings.saved.keys[i].accent, nk_color_t{0, 255, 0, 0}));
            }
        worker.stop();
    }
    void dfu_waits_for_current_transaction_without_saving()
    {
        auto backend = std::make_unique<FakeHid>();
        auto *hid    = backend.get();
        DeviceWorker worker(std::move(backend));
        QSignalSpy recognized(&worker, &DeviceWorker::recognized), dfu(&worker, &DeviceWorker::dfuFinished);
        worker.start();
        QTRY_COMPARE(recognized.count(), 1);
        QVERIFY(qvariant_cast<DeviceInfo>(recognized.front().front()).dfuAvailable);
        hid->dropNext = true;
        worker.setBrightness(5);
        worker.enterDfu();
        worker.resetColors();
        worker.saveSettings();
        QTRY_COMPARE_WITH_TIMEOUT(dfu.count(), 1, 2000);
        QVERIFY(dfu.front().front().toBool());
        QVERIFY(hid->settings.dfu_requested);
        QCOMPARE(hid->settings.saved.brightness, 3);
        QCOMPARE(hid->saves, 0);
        const int writes = hid->writes;
        QTest::qWait(1100);
        QCOMPARE(hid->writes, writes);  // No reopen while runtime path still exists.
        worker.stop();
    }
    void dfu_requires_advertised_capability()
    {
        auto backend     = std::make_unique<FakeHid>();
        auto *hid        = backend.get();
        hid->supportsDfu = false;
        DeviceWorker worker(std::move(backend));
        QSignalSpy recognized(&worker, &DeviceWorker::recognized);
        worker.start();
        QTRY_COMPARE(recognized.count(), 1);
        QVERIFY(!qvariant_cast<DeviceInfo>(recognized.front().front()).dfuAvailable);
        int writes = hid->writes;
        worker.enterDfu();
        QTest::qWait(50);
        QCOMPARE(hid->writes, writes);
        worker.stop();
    }
    void macro_upload_roundtrip_and_clear_assignments()
    {
        auto backend = std::make_unique<FakeHid>();
        auto *hid    = backend.get();
        DeviceWorker worker(std::move(backend));
        QSignalSpy recognized(&worker, &DeviceWorker::recognized),
            saved(&worker, &DeviceWorker::saveFinished);
        worker.start();
        QTRY_COMPARE(recognized.count(), 1);
        QVERIFY(qvariant_cast<DeviceInfo>(recognized.front().front()).macrosAvailable);
        MacroSet macros = emptyMacros();
        auto &m         = macros[0];
        m.id            = 999;
        memcpy(m.name, "Macro test", 10);
        m.trigger        = 1;
        m.mode           = NK_MACRO_ONCE;
        m.count          = 3;
        m.steps[0]       = {NK_MACRO_PRESS, 4, 0};
        m.steps[1]       = {NK_MACRO_WAIT, 0, 500};
        m.steps[2]       = {NK_MACRO_RELEASE, 4, 0};
        const int before = hid->writes;
        worker.setMacros(macros);
        QTest::qWait(100);
        QCOMPARE(hid->writes, before);
        QCOMPARE(hid->settings.current.macros[0].id, 0U);
        worker.saveSettings();
        QTRY_COMPARE(saved.count(), 1);
        QVERIFY(saved.front().front().toBool());
        QCOMPARE(hid->saves, 1);
        QCOMPARE(hid->settings.saved.macros[0].id, 999U);
        QCOMPARE(hid->settings.saved.macros[0].steps[1].time_ms, 500);
        int writes = hid->writes;
        QTest::qWait(100);
        QCOMPARE(hid->writes, writes);
        hid->present = false;
        QTest::qWait(50);
        hid->present = true;
        QTRY_COMPARE_WITH_TIMEOUT(recognized.count(), 2, 4000);
        QCOMPARE(qvariant_cast<DeviceInfo>(recognized.back().front()).savedMacros[0].id, 999U);
        worker.setMacros(emptyMacros());
        worker.saveSettings();
        QTRY_COMPARE(saved.count(), 2);
        QCOMPARE(hid->settings.saved.macros[0].id, 0U);
        worker.stop();
    }
    void mode_notification_without_polling()
    {
        auto backend                = std::make_unique<FakeHid>();
        auto *hid                   = backend.get();
        hid->settings.keyboard_mode = 1;
        DeviceWorker worker(std::move(backend));
        QSignalSpy recognized(&worker, &DeviceWorker::recognized),
            modes(&worker, &DeviceWorker::keyboardModeChanged);
        worker.start();
        QTRY_COMPARE(recognized.count(), 1);
        QCOMPARE(qvariant_cast<DeviceInfo>(recognized.front().front()).keyboardMode, 1);
        const int writes = hid->writes;
        nk_packet_t event{};
        event.type    = NK_EVENT;
        event.command = NK_CMD_GET_STATUS;
        event.length  = 2;
        uint8_t bytes[64];
        QVERIFY(nk_packet_encode(bytes, &event));
        hid->incoming.emplace_back(reinterpret_cast<const char *>(bytes), sizeof bytes);
        QTRY_COMPARE(modes.count(), 1);
        QCOMPARE(modes.front()[0].toInt(), 0);
        QCOMPARE(hid->writes, writes);
        worker.stop();
    }
    void lost_save_ack_and_storage_error()
    {
        auto backend = std::make_unique<FakeHid>();
        auto *hid    = backend.get();
        DeviceWorker worker(std::move(backend));
        QSignalSpy recognized(&worker, &DeviceWorker::recognized);
        QSignalSpy saved(&worker, &DeviceWorker::saveFinished);
        QSignalSpy failed(&worker, &DeviceWorker::operationFailed);
        worker.start();
        QTRY_COMPARE(recognized.count(), 1);
        hid->dropNext = true;
        worker.saveSettings();
        QTRY_COMPARE_WITH_TIMEOUT(saved.count(), 1, 2000);
        QCOMPARE(hid->saves, 1);  // Same sequence retry is served from firmware cache.
        worker.setBrightness(7);
        QTRY_COMPARE(hid->settings.current.brightness, 7);
        hid->storageOk = false;
        worker.saveSettings();
        QTRY_COMPARE(saved.count(), 2);
        QCOMPARE(saved.back().front().toBool(), false);
        QCOMPARE(hid->settings.saved.brightness, 3);
        QCOMPARE(failed.count(), 1);
        worker.stop();
    }
};
QTEST_GUILESS_MAIN(ClientTests)
#include "test_client.moc"
