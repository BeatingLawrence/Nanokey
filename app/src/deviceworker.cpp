#include "deviceworker.h"

#include <algorithm>
#include <cstring>

DeviceWorker::DeviceWorker(std::unique_ptr<HidBackend> backend, QObject *parent)
    : QObject(parent),
      hid(std::move(backend))
{
}
DeviceWorker::~DeviceWorker() { hid->close(); }
void DeviceWorker::start()
{
    if (timer) return;
    clock.start();
    timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, &DeviceWorker::tick);
    timer->start(20);
    emit stateChanged(Searching, QStringLiteral("Waiting for USB device."));
    tick();
}
void DeviceWorker::stop()
{
    if (timer) timer->stop();
    hid->close();
    path.clear();
    pending.clear();
    macroUpload.clear();
    ready = false;
}
void DeviceWorker::disconnect(const QString &message, bool block)
{
    if (block) blockedPath = path;
    hid->close();
    path.clear();
    pending.clear();
    macroUpload.clear();
    ready                  = false;
    desired                = -1;
    const bool enteringDfu = dfuRequested;
    dfuRequested           = false;
    if (enteringDfu) emit dfuFinished(false);
    const bool saving = saveRequested;
    saveRequested     = false;
    emit busyChanged(false);
    if (saving) emit saveFinished(false);
    emit stateChanged(block ? Error : Searching, message);
}
void DeviceWorker::discover()
{
    const auto candidates = hid->enumerate();
    if (!blockedPath.isEmpty() &&
        std::none_of(candidates.begin(), candidates.end(),
                     [this](const HidCandidate &c) { return c.path == blockedPath; }))
        blockedPath.clear();
    if (!path.isEmpty())
    {
        if (std::none_of(candidates.begin(), candidates.end(),
                         [this](const HidCandidate &c) { return c.path == path; }))
            disconnect(QStringLiteral("USB device disconnected."));
        return;
    }
    if (candidates.size() > 1)
    {
        emit stateChanged(Error,
                          QStringLiteral("More than one NanoKey found. Connect one keyboard at a time."));
        return;
    }
    if (candidates.isEmpty() || candidates.front().path == blockedPath) return;
    if (!hid->open(candidates.front().path))
    {
        emit stateChanged(Error, QStringLiteral("Cannot open the custom HID interface: ") + hid->error());
        return;
    }
    path        = candidates.front().path;
    info.serial = candidates.front().serial;
    emit stateChanged(Recognizing, QStringLiteral("Recognizing firmware…"));
    send(NK_CMD_HELLO);
}
void DeviceWorker::send(uint8_t command, const QByteArray &payload)
{
    nk_packet_t p{};
    if (++sequence == 0) ++sequence;
    p.command  = command;
    p.sequence = sequence;
    p.type     = NK_REQUEST;
    p.length   = static_cast<uint8_t>(payload.size());
    if (!payload.isEmpty()) std::copy(payload.begin(), payload.end(), p.payload);
    uint8_t bytes[NK_REPORT_SIZE];
    if (!nk_packet_encode(bytes, &p)) return;
    pending        = QByteArray(reinterpret_cast<const char *>(bytes), sizeof bytes);
    pendingCommand = command;
    attempts       = 1;
    deadline       = clock.elapsed() + 1000;
    emit busyChanged(true);
    if (hid->write(pending) != NK_REPORT_SIZE)
        disconnect(QStringLiteral("USB write failed: ") + hid->error());
}
void DeviceWorker::setBrightness(int value)
{
    if (!ready || dfuRequested || value < info.minimum || value > info.maximum) return;
    desired = value;
    pump();
}
void DeviceWorker::setSpeed(int generator, int value)
{
    if (!ready || !info.speedsAvailable || dfuRequested || generator < 0 ||
        generator >= int(NK_SPEED_COUNT) || value < int(NK_SPEED_MIN) || value > int(NK_SPEED_MAX))
        return;
    desiredSpeeds[generator] = static_cast<uint8_t>(value);
    pump();
}
void DeviceWorker::setStaticInterval(int minutes)
{
    if (!ready || !info.staticIntervalAvailable || dfuRequested || minutes < 0 ||
        minutes > int(NK_STATIC_INTERVAL_MAX))
        return;
    desiredStaticInterval = minutes;
    pump();
}
void DeviceWorker::setWaveDelay(int seconds)
{
    if (!ready || !info.waveDelayAvailable || dfuRequested || seconds < 0 || seconds > int(NK_WAVE_DELAY_MAX))
        return;
    desiredWaveDelay = seconds;
    pump();
}
void DeviceWorker::requestStatus()
{
    send(info.speedsAvailable           ? NK_CMD_GET_SPEEDS
         : info.staticIntervalAvailable ? NK_CMD_GET_STATIC_INTERVAL
         : info.waveDelayAvailable      ? NK_CMD_GET_WAVE_DELAY
                                        : NK_CMD_GET_STATUS);
}
void DeviceWorker::setKeyColors(const QVector<int> &indices, int layer, nk_color_t color)
{
    if (!ready || dfuRequested || layer < NK_BACKGROUND || layer > NK_ACCENT ||
        !nk_color_layer_valid(color, static_cast<unsigned>(layer)))
        return;
    for (int index : indices)
        if (index < 0 || !nk_key_exists(static_cast<unsigned>(index))) return;
    if (!info.effectsAvailable && (color.flags & (uint8_t)~NK_COLOR_RANDOM)) return;
    color = nk_color_normalize(color);
    for (int index : indices)
    {
        if (layer == NK_BACKGROUND)
            desiredColors[index].background = color;
        else
            desiredColors[index].accent = color;
    }
    pump();
}
void DeviceWorker::requestColors(unsigned kind, unsigned start)
{
    const char fields[] = {static_cast<char>(kind), static_cast<char>(start),
                           static_cast<char>(qMin<unsigned>(NK_COLOR_PAGE_MAX, NK_KEY_COUNT - start))};
    send(NK_CMD_GET_KEY_COLORS, QByteArray(fields, sizeof fields));
}
void DeviceWorker::setMacros(const MacroSet &macros)
{
    if (!ready || dfuRequested || !info.macrosAvailable || macros.size() != NK_MACRO_SLOTS ||
        !nk_macros_valid(macros.constData()))
        return;
    desiredMacros = macros;
    /* Macro definitions remain local until the explicit Save transaction. */
}
void DeviceWorker::requestMacros(unsigned source, unsigned offset)
{
    uint8_t bytes[4];
    bytes[0] = source;
    nk_write_u16(bytes + 1, offset);
    bytes[3] = qMin<unsigned>(NK_MACRO_PAGE_MAX, NK_MACROS_SIZE - offset);
    if (!offset) macroRead[source] = QByteArray(NK_MACROS_SIZE, 0);
    send(NK_CMD_GET_MACROS, QByteArray(reinterpret_cast<const char *>(bytes), 4));
}
void DeviceWorker::writeMacros()
{
    uint8_t bytes[NK_PAYLOAD_SIZE];
    nk_write_u16(bytes, macroUploadOffset);
    bytes[2] = qMin<unsigned>(NK_MACRO_UPLOAD_MAX, NK_MACROS_SIZE - macroUploadOffset);
    memcpy(bytes + 3, macroUpload.constData() + macroUploadOffset, bytes[2]);
    send(NK_CMD_MACROS_WRITE, QByteArray(reinterpret_cast<const char *>(bytes), 3 + bytes[2]));
}
void DeviceWorker::saveSettings()
{
    if (!ready || saveRequested || dfuRequested) return;
    saveRequested = true;
    pump();
}
void DeviceWorker::resetColors()
{
    if (!ready || saveRequested || dfuRequested) return;
    resetKeyColors(desiredColors);
    pump();
}
void DeviceWorker::enterDfu()
{
    if (!ready || !info.dfuAvailable || saveRequested || dfuRequested) return;
    dfuRequested = true;
    pump();
}
void DeviceWorker::pump()
{
    if (!ready || !pending.isEmpty()) return;
    if (dfuRequested)
    {
        send(NK_CMD_ENTER_DFU);
        return;
    }
    if (desired >= 0 && desired != info.brightness)
    {
        uint8_t payload[6];
        nk_write_u16(payload, NK_SETTING_BRIGHTNESS);
        nk_write_u32(payload + 2, static_cast<uint32_t>(desired));
        send(NK_CMD_SET_SETTING, QByteArray(reinterpret_cast<const char *>(payload), sizeof payload));
    }
    else
    {
        if (info.speedsAvailable)
            for (unsigned i = 0; i < NK_SPEED_COUNT; ++i)
                if (desiredSpeeds[i] != info.speeds[i])
                {
                    uint8_t bytes[6];
                    nk_write_u16(bytes, static_cast<uint16_t>(NK_SETTING_GENERATOR_SPEED + i));
                    nk_write_u32(bytes + 2, desiredSpeeds[i]);
                    send(NK_CMD_SET_SETTING, QByteArray(reinterpret_cast<const char *>(bytes), sizeof bytes));
                    return;
                }
        if (info.staticIntervalAvailable && desiredStaticInterval != info.staticInterval)
        {
            uint8_t bytes[6];
            nk_write_u16(bytes, NK_SETTING_STATIC_INTERVAL);
            nk_write_u32(bytes + 2, desiredStaticInterval);
            send(NK_CMD_SET_SETTING, QByteArray(reinterpret_cast<const char *>(bytes), sizeof bytes));
            return;
        }
        if (info.waveDelayAvailable && desiredWaveDelay != info.waveDelay)
        {
            uint8_t bytes[6];
            nk_write_u16(bytes, NK_SETTING_WAVE_DELAY);
            nk_write_u32(bytes + 2, desiredWaveDelay);
            send(NK_CMD_SET_SETTING, QByteArray(reinterpret_cast<const char *>(bytes), sizeof bytes));
            return;
        }
        for (int layer = NK_BACKGROUND; layer <= NK_ACCENT; ++layer)
        {
            for (unsigned index = 0; index < NK_KEY_COUNT; ++index)
            {
                if (!nk_key_exists(index)) continue;
                const nk_color_t wanted =
                    layer == NK_BACKGROUND ? desiredColors[index].background : desiredColors[index].accent;
                const nk_color_t confirmed =
                    layer == NK_BACKGROUND ? info.colors[index].background : info.colors[index].accent;
                if (nk_color_equal(wanted, confirmed)) continue;
                uint8_t bytes[NK_PAYLOAD_SIZE] = {0};
                bytes[0]                       = static_cast<uint8_t>(layer);
                nk_color_encode(bytes + 1, wanted);
                for (unsigned j = index; j < NK_KEY_COUNT && bytes[5] < NK_COLOR_SET_MAX; ++j)
                {
                    if (!nk_key_exists(j)) continue;
                    nk_color_t a =
                        layer == NK_BACKGROUND ? desiredColors[j].background : desiredColors[j].accent;
                    nk_color_t b = layer == NK_BACKGROUND ? info.colors[j].background : info.colors[j].accent;
                    if (nk_color_equal(a, wanted) && !nk_color_equal(a, b))
                        bytes[6 + bytes[5]++] = static_cast<uint8_t>(j);
                }
                send(NK_CMD_SET_KEY_COLOR, QByteArray(reinterpret_cast<const char *>(bytes), 6 + bytes[5]));
                return;
            }
        }
        if (saveRequested && info.macrosAvailable && macroBytes(desiredMacros) != macroBytes(info.macros))
        {
            macroUpload       = macroBytes(desiredMacros);
            macroUploadOffset = 0;
            send(NK_CMD_MACROS_BEGIN);
            return;
        }
        if (saveRequested)
            send(NK_CMD_SAVE_SETTINGS);
        else
            emit busyChanged(false);
        return;
    }
}
void DeviceWorker::handle(const QByteArray &frame)
{
    nk_packet_t p{};
    if (!nk_packet_decode(&p, reinterpret_cast<const uint8_t *>(frame.constData()),
                          static_cast<size_t>(frame.size())))
        return;
    if (p.type == NK_EVENT && p.command == NK_CMD_GET_STATUS && p.sequence == 0 && p.status == NK_STATUS_OK &&
        p.length == 2 && p.payload[0] <= 1 && p.payload[1] <= 1 && ready)
    {
        info.keyboardMode      = p.payload[0];
        info.keyboardSwitching = p.payload[1] != 0;
        emit keyboardModeChanged(info.keyboardMode, info.keyboardSwitching);
        return;
    }
    if (p.type != NK_RESPONSE || pending.isEmpty() || p.sequence != sequence || p.command != pendingCommand)
        return;
    const uint8_t command = pendingCommand;
    nk_packet_t sent{};
    nk_packet_decode(&sent, reinterpret_cast<const uint8_t *>(pending.constData()), NK_REPORT_SIZE);
    pending.clear();
    if (p.status != NK_STATUS_OK)
    {
        const QString message =
            p.status == NK_STATUS_STORAGE_ERROR
                ? QStringLiteral("The keyboard could not save settings. Please try again.")
                : QStringLiteral("Keyboard rejected the request (status %1).").arg(p.status);
        if (!ready)
        {
            disconnect(message, true);
            return;
        }
        if (dfuRequested)
        {
            dfuRequested = false;
            emit dfuFinished(false);
        }
        desired               = info.brightness;
        desiredColors         = info.colors;
        desiredMacros         = info.macros;
        desiredSpeeds         = info.speeds;
        desiredStaticInterval = info.staticInterval;
        emit staticIntervalRestored(info.staticInterval);
        desiredWaveDelay = info.waveDelay;
        emit waveDelayRestored(info.waveDelay);
        emit speedsRestored(info.speeds[0], info.speeds[1]);
        macroUpload.clear();
        emit colorsChanged(info.colors);
        if (saveRequested)
        {
            saveRequested = false;
            emit saveFinished(false);
        }
        emit operationFailed(message);
        emit busyChanged(false);
        return;
    }
    if (command == NK_CMD_MACROS_BEGIN || command == NK_CMD_MACROS_WRITE)
    {
        if (p.length || macroUpload.size() != NK_MACROS_SIZE)
        {
            disconnect(QStringLiteral("Invalid macro upload acknowledgement."), true);
            return;
        }
        if (command == NK_CMD_MACROS_WRITE) macroUploadOffset += sent.payload[2];
        if (macroUploadOffset < NK_MACROS_SIZE)
            writeMacros();
        else
            send(NK_CMD_MACROS_COMMIT);
        return;
    }
    if (command == NK_CMD_GET_MACROS)
    {
        unsigned source = sent.payload[0], offset = nk_read_u16(sent.payload + 1), n = sent.payload[3];
        if (p.length != 4 + n || memcmp(p.payload, sent.payload, 4))
        {
            disconnect(QStringLiteral("Invalid macro page."), true);
            return;
        }
        memcpy(macroRead[source].data() + offset, p.payload + 4, n);
        if (offset + n < NK_MACROS_SIZE)
            requestMacros(source, offset + n);
        else
        {
            MacroSet &macros = source == NK_COLORS_CURRENT ? info.macros : info.savedMacros;
            if (!nk_macros_decode(macros.data(),
                                  reinterpret_cast<const uint8_t *>(macroRead[source].constData())))
            {
                disconnect(QStringLiteral("Invalid keyboard macros."), true);
                return;
            }
            if (source == NK_COLORS_CURRENT)
                requestMacros(NK_COLORS_SAVED, 0);
            else
                requestStatus();
        }
        return;
    }
    if (command == NK_CMD_ENTER_DFU)
    {
        if (p.length != 0)
        {
            disconnect(QStringLiteral("Invalid DFU response."), true);
            return;
        }
        dfuRequested = false;
        emit dfuFinished(true);
        blockedPath = path;  // Do not reopen before the runtime interface disappears.
        disconnect(QStringLiteral("Keyboard entering DFU."));
        return;
    }
    if (command == NK_CMD_HELLO)
    {
        if (p.length != NK_INFO_SIZE ||
            (p.payload[5] & (NK_CAP_BRIGHTNESS | NK_CAP_SAVE | NK_CAP_KEY_COLORS | NK_CAP_STATUS)) !=
                (NK_CAP_BRIGHTNESS | NK_CAP_SAVE | NK_CAP_KEY_COLORS | NK_CAP_STATUS) ||
            p.payload[6] > 1 || p.payload[7] > 1 || p.payload[3] < NK_BRIGHTNESS_MIN ||
            p.payload[3] > NK_BRIGHTNESS_MAX || p.payload[4] < NK_BRIGHTNESS_MIN ||
            p.payload[4] > NK_BRIGHTNESS_MAX || p.payload[52] > 1 ||
            (p.payload[53] < 1 || p.payload[53] > NK_COLOR_FORMAT))
        {
            disconnect(QStringLiteral("Incompatible firmware capabilities. Update NanoKey firmware."), true);
            return;
        }
        info.firmware = QStringLiteral("%1.%2.%3").arg(p.payload[0]).arg(p.payload[1]).arg(p.payload[2]);
        info.model    = QString::fromLatin1(reinterpret_cast<const char *>(p.payload + 8), NK_MODEL_SIZE)
                            .split(QChar(0))
                            .first();
        info.serial   = QString::fromLatin1(reinterpret_cast<const char *>(p.payload + 28), NK_SERIAL_SIZE)
                            .split(QChar(0))
                            .first();
        info.waveDelayAvailable = p.payload[53] >= 4;
        info.waveDelay = info.savedWaveDelay = 0;
        info.staticIntervalAvailable         = p.payload[53] >= 3;
        info.staticInterval = info.savedStaticInterval = NK_STATIC_INTERVAL_DEFAULT;
        info.speedsAvailable                           = p.payload[5] & NK_CAP_SPEEDS;
        info.speeds = info.savedSpeeds = {NK_SPEED_DEFAULT, NK_SPEED_DEFAULT};
        info.effectsAvailable          = p.payload[53] >= 2 && (p.payload[5] & NK_CAP_EFFECTS);
        info.dfuAvailable              = (p.payload[5] & NK_CAP_DFU) != 0;
        info.macrosAvailable           = (p.payload[5] & NK_CAP_MACROS) && p.payload[53] >= 5;
        info.macros = info.savedMacros = emptyMacros();
        info.brightness                = p.payload[3];
        info.savedBrightness           = p.payload[4];
        info.minimum                   = NK_BRIGHTNESS_MIN;
        info.maximum                   = NK_BRIGHTNESS_MAX;
        info.keyboardMode              = p.payload[6];
        info.keyboardSwitching         = p.payload[7] != 0;
        info.dirty                     = p.payload[52] != 0;
        requestColors(NK_COLORS_CURRENT, 0);
        return;
    }
    else if (command == NK_CMD_GET_KEY_COLORS)
    {
        const unsigned kind = sent.payload[0], start = sent.payload[1], count = sent.payload[2];
        if (p.length != 4 + count * 8 || p.payload[0] != kind || p.payload[1] != start ||
            p.payload[2] != count || p.payload[3] > 1)
        {
            disconnect(QStringLiteral("Invalid key color response."), true);
            return;
        }
        auto &colors = kind == NK_COLORS_CURRENT ? info.colors : info.savedColors;
        for (unsigned i = 0; i < count; ++i)
        {
            if (!nk_color_decode(&colors[start + i].background, p.payload + 4 + i * 8) ||
                !nk_color_decode(&colors[start + i].accent, p.payload + 8 + i * 8) ||
                !nk_color_layer_valid(colors[start + i].background, NK_BACKGROUND) ||
                !nk_color_layer_valid(colors[start + i].accent, NK_ACCENT))
            {
                disconnect(QStringLiteral("Unsupported key color flags."), true);
                return;
            }
        }
        info.dirty = p.payload[3] != 0;
        if (start + count < NK_KEY_COUNT)
            requestColors(kind, start + count);
        else if (kind == NK_COLORS_CURRENT)
            requestColors(NK_COLORS_SAVED, 0);
        else
        {
            if (info.macrosAvailable)
                requestMacros(NK_COLORS_CURRENT, 0);
            else
                requestStatus();
        }
        return;
    }
    else if (command == NK_CMD_GET_SPEEDS)
    {
        if (p.length != NK_SPEED_COUNT * 2 || !nk_speeds_valid(p.payload) ||
            !nk_speeds_valid(p.payload + NK_SPEED_COUNT))
        {
            disconnect(QStringLiteral("Invalid generator speed response."), true);
            return;
        }
        std::copy_n(p.payload, NK_SPEED_COUNT, info.speeds.begin());
        std::copy_n(p.payload + NK_SPEED_COUNT, NK_SPEED_COUNT, info.savedSpeeds.begin());
        send(info.staticIntervalAvailable ? NK_CMD_GET_STATIC_INTERVAL : NK_CMD_GET_STATUS);
        return;
    }
    else if (command == NK_CMD_GET_STATIC_INTERVAL)
    {
        if (p.length != 2 || p.payload[0] > NK_STATIC_INTERVAL_MAX || p.payload[1] > NK_STATIC_INTERVAL_MAX)
        {
            disconnect(QStringLiteral("Invalid static rainbow interval."), true);
            return;
        }
        info.staticInterval      = p.payload[0];
        info.savedStaticInterval = p.payload[1];
        send(info.waveDelayAvailable ? NK_CMD_GET_WAVE_DELAY : NK_CMD_GET_STATUS);
        return;
    }
    else if (command == NK_CMD_GET_WAVE_DELAY)
    {
        if (p.length != 2 || p.payload[0] > NK_WAVE_DELAY_MAX || p.payload[1] > NK_WAVE_DELAY_MAX)
        {
            disconnect(QStringLiteral("Invalid wave delay."), true);
            return;
        }
        info.waveDelay      = p.payload[0];
        info.savedWaveDelay = p.payload[1];
        send(NK_CMD_GET_STATUS);
        return;
    }
    else if (command == NK_CMD_GET_STATUS)
    {
        if (p.length != 2 || p.payload[0] > 1 || p.payload[1] > 1)
        {
            disconnect(QStringLiteral("Invalid keyboard mode response."), true);
            return;
        }
        info.keyboardMode      = p.payload[0];
        info.keyboardSwitching = p.payload[1] != 0;
        desired                = info.brightness;
        desiredColors          = info.colors;
        desiredMacros          = info.macros;
        desiredSpeeds          = info.speeds;
        desiredStaticInterval  = info.staticInterval;
        desiredWaveDelay       = info.waveDelay;
        ready                  = true;
        emit recognized(info);
        emit stateChanged(Ready, QStringLiteral("USB connected."));
    }
    else
    {
        if (p.length != NK_SETTINGS_SIZE || p.payload[0] < info.minimum || p.payload[0] > info.maximum ||
            p.payload[1] < info.minimum || p.payload[1] > info.maximum || p.payload[2] > 1)
        {
            disconnect(QStringLiteral("Invalid settings response. Reconnect the keyboard."), true);
            return;
        }
        info.brightness      = p.payload[0];
        info.savedBrightness = p.payload[1];
        info.dirty           = p.payload[2] != 0;
        if (command == NK_CMD_SET_SETTING)
        {
            unsigned setting = nk_read_u16(sent.payload);
            if (setting >= NK_SETTING_GENERATOR_SPEED && setting <= NK_SETTING_SNIPER_SPEED)
                info.speeds[setting - NK_SETTING_GENERATOR_SPEED] =
                    static_cast<uint8_t>(nk_read_u32(sent.payload + 2));
            if (setting == NK_SETTING_STATIC_INTERVAL)
                info.staticInterval = static_cast<int>(nk_read_u32(sent.payload + 2));
            if (setting == NK_SETTING_WAVE_DELAY)
                info.waveDelay = static_cast<int>(nk_read_u32(sent.payload + 2));
        }
        if (command == NK_CMD_SET_KEY_COLOR)
        {
            nk_color_t color{};
            nk_color_decode(&color, sent.payload + 1);
            for (unsigned i = 0; i < sent.payload[5]; ++i)
            {
                auto &key = info.colors[sent.payload[6 + i]];
                if (sent.payload[0] == NK_BACKGROUND)
                    key.background = color;
                else
                    key.accent = color;
            }
        }
        if (command == NK_CMD_MACROS_COMMIT)
        {
            if (!nk_macros_decode(info.macros.data(),
                                  reinterpret_cast<const uint8_t *>(macroUpload.constData())))
            {
                disconnect(QStringLiteral("Invalid committed macro set."), true);
                return;
            }
            macroUpload.clear();
        }
        if (command == NK_CMD_SET_KEY_COLOR) emit colorsConfirmed(info.colors, info.savedColors, info.dirty);
        emit settingsChanged(info.brightness, info.savedBrightness);
        if (command == NK_CMD_SAVE_SETTINGS)
        {
            info.savedWaveDelay      = info.waveDelay;
            info.savedStaticInterval = info.staticInterval;
            info.savedSpeeds         = info.speeds;
            info.savedColors         = info.colors;
            info.savedMacros         = info.macros;
            emit colorsConfirmed(info.colors, info.savedColors, info.dirty);
            saveRequested = false;
            emit saveFinished(true);
        }
    }
    pump();
}
void DeviceWorker::tick()
{
    if (!clock.isValid()) return;
    const qint64 now = clock.elapsed();
    if (now >= nextDiscovery)
    {
        nextDiscovery = now + 1000;
        discover();
    }
    if (path.isEmpty()) return;
    for (unsigned i = 0; i < 8; ++i)
    {
        QByteArray frame;
        const int n = hid->read(frame);
        if (n < 0)
        {
            disconnect(QStringLiteral("USB device disconnected."));
            return;
        }
        if (!n) break;
        handle(frame);
        if (path.isEmpty()) return;
    }
    if (!pending.isEmpty() && now >= deadline)
    {
        if (attempts >= 3)
        {
            disconnect(pendingCommand == NK_CMD_HELLO
                           ? QStringLiteral("USB found, but firmware did not answer. Install firmware with "
                                            "protocol v1, then reconnect.")
                           : QStringLiteral("Keyboard response timed out. Reconnect USB to try again."),
                       true);
        }
        else
        {
            ++attempts;
            deadline = now + 1000;
            if (hid->write(pending) != NK_REPORT_SIZE)
                disconnect(QStringLiteral("USB write failed: ") + hid->error());
        }
    }
}
