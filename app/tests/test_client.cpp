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
    bool supportsEffects = true, supportsSpeeds = true, supportsInterval = true, supportsWaveDelay = true;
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
            if (!supportsEffects && uint8_t(frame[3]) == NK_CMD_HELLO)
            {
                out[NK_HEADER_SIZE + 5] &= ~NK_CAP_EFFECTS;
                out[NK_HEADER_SIZE + 53] = 1;
            }
            if (!supportsSpeeds && uint8_t(frame[3]) == NK_CMD_HELLO)
                out[NK_HEADER_SIZE + 5] &= ~NK_CAP_SPEEDS;
            if (!supportsWaveDelay && supportsEffects && supportsInterval &&
                uint8_t(frame[3]) == NK_CMD_HELLO)
                out[NK_HEADER_SIZE + 53] = 3;
            if (!supportsInterval && supportsEffects && uint8_t(frame[3]) == NK_CMD_HELLO)
                out[NK_HEADER_SIZE + 53] = 2;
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
        QCOMPARE(hid->writes, 39 + 2 * int((NK_MACROS_SIZE + NK_MACRO_PAGE_MAX - 1) / NK_MACRO_PAGE_MAX));
        const auto info = qvariant_cast<DeviceInfo>(recognized.front().front());
        QCOMPARE(info.brightness, 3);
        QCOMPARE(info.model, QStringLiteral("Nanokey K8 Pro"));
        QTest::qWait(1100);
        QCOMPARE(hid->writes, 39 + 2 * int((NK_MACROS_SIZE + NK_MACRO_PAGE_MAX - 1) /
                                           NK_MACRO_PAGE_MAX));  // No status polling/heartbeat after HELLO.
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

    void effects_preview_save_reset_and_old_firmware()
    {
        auto backend = std::make_unique<FakeHid>();
        auto *hid    = backend.get();
        DeviceWorker worker(std::move(backend));
        QSignalSpy recognized(&worker, &DeviceWorker::recognized),
            saved(&worker, &DeviceWorker::saveFinished);
        worker.start();
        QTRY_COMPARE(recognized.count(), 1);
        QVERIFY(qvariant_cast<DeviceInfo>(recognized.front().front()).effectsAvailable);
        const uint8_t flags = NK_COLOR_RAINBOW | (NK_EFFECT_SNIPER << NK_EFFECT_SHIFT) |
                              (NK_DIRECTION_LEFT << NK_DIRECTION_SHIFT);
        worker.setKeyColors({0, 91}, NK_BACKGROUND, {flags, 12, 34, 56});
        worker.setKeyColors({0, 91}, NK_ACCENT, {NK_DIRECTION_UP << NK_DIRECTION_SHIFT, 10, 20, 30});
        worker.saveSettings();
        QTRY_COMPARE(saved.count(), 1);
        QCOMPARE(hid->settings.saved.keys[0].background.flags, flags);
        QCOMPARE(hid->settings.saved.keys[0].background.r, 12);
        worker.resetColors();
        worker.saveSettings();
        QTRY_COMPARE(saved.count(), 2);
        QCOMPARE(hid->settings.saved.keys[0].background.flags, uint8_t(0));
        QCOMPARE(hid->settings.saved.keys[0].background.r, 255);
        QCOMPARE(hid->settings.saved.keys[0].accent.flags, uint8_t(0));
        QCOMPARE(hid->settings.saved.keys[0].accent.r, 255);
        worker.stop();
        auto oldBackend         = std::make_unique<FakeHid>();
        auto *oldHid            = oldBackend.get();
        oldHid->supportsEffects = false;
        oldHid->supportsSpeeds  = false;
        DeviceWorker oldWorker(std::move(oldBackend));
        QSignalSpy oldRecognized(&oldWorker, &DeviceWorker::recognized);
        oldWorker.start();
        QTRY_COMPARE(oldRecognized.count(), 1);
        QVERIFY(!qvariant_cast<DeviceInfo>(oldRecognized.front().front()).effectsAvailable);
        const int before = oldHid->writes;
        oldWorker.setKeyColors({0}, NK_BACKGROUND, {flags, 0, 0, 0});
        QTest::qWait(50);
        QCOMPARE(oldHid->writes, before);
        oldWorker.setBrightness(5);
        QTRY_COMPARE(oldHid->settings.current.brightness, 5);
        oldWorker.stop();
    }

    void speed_preview_coalescing_save_and_old_firmware()
    {
        auto backend = std::make_unique<FakeHid>();
        auto *hid    = backend.get();
        DeviceWorker worker(std::move(backend));
        QSignalSpy recognized(&worker, &DeviceWorker::recognized),
            saved(&worker, &DeviceWorker::saveFinished);
        worker.start();
        QTRY_COMPARE(recognized.count(), 1);
        QVERIFY(qvariant_cast<DeviceInfo>(recognized.front().front()).speedsAvailable);
        worker.setSpeed(NK_SPEED_GENERATORS, 1);
        worker.setSpeed(NK_SPEED_GENERATORS, 6);
        worker.setSpeed(NK_SPEED_SNIPER, 0);
        worker.setSpeed(2, 5);
        worker.setSpeed(0, 7);
        worker.saveSettings();
        QTRY_COMPARE(saved.count(), 1);
        QCOMPARE(hid->settings.saved.speeds[0], 6);
        QCOMPARE(hid->settings.saved.speeds[1], 0);
        worker.resetColors();
        worker.saveSettings();
        QTRY_COMPARE(saved.count(), 2);
        QCOMPARE(hid->settings.saved.speeds[0], 6);
        QCOMPARE(hid->settings.saved.speeds[1], 0);
        const int before = hid->writes;
        QTest::qWait(100);
        QCOMPARE(hid->writes, before);
        hid->storageOk = false;
        worker.setSpeed(0, 4);
        worker.saveSettings();
        QTRY_COMPARE(saved.count(), 3);
        QCOMPARE(saved.back().front().toBool(), false);
        QCOMPARE(hid->settings.current.speeds[0], 4);
        QCOMPARE(hid->settings.saved.speeds[0], 6);
        worker.stop();
        auto old               = std::make_unique<FakeHid>();
        auto *oldHid           = old.get();
        oldHid->supportsSpeeds = false;
        DeviceWorker oldWorker(std::move(old));
        QSignalSpy oldRecognized(&oldWorker, &DeviceWorker::recognized);
        oldWorker.start();
        QTRY_COMPARE(oldRecognized.count(), 1);
        QVERIFY(!qvariant_cast<DeviceInfo>(oldRecognized.front().front()).speedsAvailable);
        int writes = oldHid->writes;
        oldWorker.setSpeed(0, 5);
        QTest::qWait(50);
        QCOMPARE(oldHid->writes, writes);
        oldWorker.stop();
    }
    void static_interval_preview_save_and_old_firmware()
    {
        auto backend = std::make_unique<FakeHid>();
        auto *hid    = backend.get();
        DeviceWorker worker(std::move(backend));
        QSignalSpy recognized(&worker, &DeviceWorker::recognized),
            saved(&worker, &DeviceWorker::saveFinished);
        worker.start();
        QTRY_COMPARE(recognized.count(), 1);
        QVERIFY(qvariant_cast<DeviceInfo>(recognized.front().front()).staticIntervalAvailable);
        worker.setStaticInterval(60);
        worker.setStaticInterval(0);
        worker.setStaticInterval(61);
        worker.saveSettings();
        QTRY_COMPARE(saved.count(), 1);
        QCOMPARE(hid->settings.saved.static_rainbow_minutes, 0);
        worker.stop();
        auto old                = std::make_unique<FakeHid>();
        auto *older             = old.get();
        older->supportsInterval = false;
        DeviceWorker oldWorker(std::move(old));
        QSignalSpy oldRecognized(&oldWorker, &DeviceWorker::recognized);
        oldWorker.start();
        QTRY_COMPARE(oldRecognized.count(), 1);
        QVERIFY(!qvariant_cast<DeviceInfo>(oldRecognized.front().front()).staticIntervalAvailable);
        QVERIFY(qvariant_cast<DeviceInfo>(oldRecognized.front().front()).effectsAvailable);
        int writes = older->writes;
        oldWorker.setStaticInterval(5);
        QTest::qWait(50);
        QCOMPARE(older->writes, writes);
        oldWorker.stop();
    }
    void wave_delay_preview_save_and_compatibility()
    {
        auto backend = std::make_unique<FakeHid>();
        auto *hid    = backend.get();
        DeviceWorker worker(std::move(backend));
        QSignalSpy recognized(&worker, &DeviceWorker::recognized),
            saved(&worker, &DeviceWorker::saveFinished);
        worker.start();
        QTRY_COMPARE(recognized.count(), 1);
        QVERIFY(qvariant_cast<DeviceInfo>(recognized.front().front()).waveDelayAvailable);
        worker.setWaveDelay(3);
        worker.setWaveDelay(10);
        worker.setWaveDelay(11);
        worker.saveSettings();
        QTRY_COMPARE(saved.count(), 1);
        QCOMPARE(hid->settings.saved.wave_delay_seconds, 10);
        worker.resetColors();
        worker.saveSettings();
        QTRY_COMPARE(saved.count(), 2);
        QCOMPARE(hid->settings.saved.wave_delay_seconds, 10);
        worker.stop();
        auto old                 = std::make_unique<FakeHid>();
        auto *older              = old.get();
        older->supportsWaveDelay = false;
        DeviceWorker oldWorker(std::move(old));
        QSignalSpy oldRecognized(&oldWorker, &DeviceWorker::recognized);
        oldWorker.start();
        QTRY_COMPARE(oldRecognized.count(), 1);
        QVERIFY(!qvariant_cast<DeviceInfo>(oldRecognized.front().front()).waveDelayAvailable);
        int writes = older->writes;
        oldWorker.setWaveDelay(5);
        QTest::qWait(50);
        QCOMPARE(older->writes, writes);
        oldWorker.stop();
    }
    void reset_colors_without_implicit_save()
    {
        auto backend = std::make_unique<FakeHid>();
        auto *hid    = backend.get();
        for (unsigned i = 0; i < NK_KEY_COUNT; ++i)
            if (nk_key_exists(i))
            {
                hid->settings.current.keys[i].background = {
                    static_cast<uint8_t>((i % 2 ? NK_COLOR_RAINBOW : NK_COLOR_RANDOM) |
                                         ((i % 3) << NK_EFFECT_SHIFT) | ((i % 4) << NK_DIRECTION_SHIFT)),
                    0, 0, 0};
                hid->settings.current.keys[i].accent = {
                    static_cast<uint8_t>(NK_COLOR_RANDOM | ((i % 4) << NK_DIRECTION_SHIFT)), 0, 0, 0};
            }
        hid->settings.saved = hid->settings.current;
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
        m.trigger          = 1;
        m.mode             = NK_MACRO_ONCE;
        m.count            = 3;
        m.steps[0]         = {NK_MACRO_PRESS, 4, 0};
        m.steps[1]         = {NK_MACRO_WAIT, 0, 500};
        m.steps[2]         = {NK_MACRO_RELEASE, 4, 0};
        macros[8]          = m;
        macros[8].id       = 1000;
        macros[8].trigger  = NK_MACRO_SHIFT_M3;
        macros[8].steps[0] = {NK_MACRO_CONSUMER_PRESS, NK_MEDIA_PLAY_PAUSE, 0};
        macros[8].steps[2] = {NK_MACRO_CONSUMER_RELEASE, NK_MEDIA_PLAY_PAUSE, 0};
        const int before   = hid->writes;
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
        QCOMPARE(hid->settings.saved.macros[8].trigger, uint8_t(NK_MACRO_SHIFT_M3));
        QCOMPARE(hid->settings.saved.macros[8].steps[0].action, uint8_t(NK_MACRO_CONSUMER_PRESS));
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
