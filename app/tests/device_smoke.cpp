/* Optional physical HID check. Read-only unless an exercise flag is supplied. */
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QTextStream>
#include <QThread>
#include <algorithm>
#include <cstring>
#include <stdexcept>

#include "hidbackend.h"
#include "nanokey_protocol.h"

class Session
{
    std::unique_ptr<HidBackend> hid = makeHidBackend();
    uint16_t sequence               = 0;

   public:
    Session()
    {
        const auto devices = hid->enumerate();
        if (devices.size() != 1 || !hid->open(devices.front().path))
            throw std::runtime_error("Expected one available NanoKey vendor HID interface");
    }
    nk_packet_t exchange(uint8_t command, const QByteArray &payload = {})
    {
        nk_packet_t request{};
        request.command  = command;
        request.sequence = ++sequence;
        request.length   = payload.size();
        std::copy(payload.begin(), payload.end(), request.payload);
        uint8_t bytes[64];
        if (!nk_packet_encode(bytes, &request)) throw std::runtime_error("Invalid request");
        for (unsigned attempt = 0; attempt < 3; ++attempt)
        {
            if (hid->write(QByteArray(reinterpret_cast<const char *>(bytes), 64)) != 64)
                throw std::runtime_error("HID write failed");
            QElapsedTimer timer;
            timer.start();
            while (timer.elapsed() < 1500)
            {
                QByteArray frame;
                int n = hid->read(frame);
                if (n < 0) throw std::runtime_error("HID disconnected");
                nk_packet_t response{};
                if (n &&
                    nk_packet_decode(&response, reinterpret_cast<const uint8_t *>(frame.constData()),
                                     frame.size()) &&
                    response.type == NK_RESPONSE && response.sequence == sequence &&
                    response.command == command)
                {
                    if (response.status)
                        throw std::runtime_error(
                            QStringLiteral("Firmware status %1").arg(response.status).toStdString());
                    return response;
                }
                QCoreApplication::processEvents();
                QThread::msleep(1);
            }
        }
        throw std::runtime_error("Firmware response timed out");
    }
    nk_packet_t hello()
    {
        auto p = exchange(NK_CMD_HELLO);
        if (p.length != NK_INFO_SIZE || (p.payload[53] < 1 || p.payload[53] > NK_COLOR_FORMAT))
            throw std::runtime_error("Unsupported firmware");
        return p;
    }
    nk_configuration_t read(unsigned kind)
    {
        auto info = hello();
        nk_configuration_t config{};
        nk_configuration_defaults(&config);
        if (info.payload[5] & NK_CAP_SPEEDS)
        {
            auto reply = exchange(NK_CMD_GET_SPEEDS);
            if (reply.length != NK_SPEED_COUNT * 2 || !nk_speeds_valid(reply.payload) ||
                !nk_speeds_valid(reply.payload + NK_SPEED_COUNT))
                throw std::runtime_error("Invalid generator speeds");
            memcpy(config.speeds, reply.payload + (kind == NK_COLORS_CURRENT ? 0 : NK_SPEED_COUNT),
                   NK_SPEED_COUNT);
        }
        if (info.payload[53] >= 3)
        {
            auto reply = exchange(NK_CMD_GET_STATIC_INTERVAL);
            if (reply.length != 2 || reply.payload[0] > NK_STATIC_INTERVAL_MAX ||
                reply.payload[1] > NK_STATIC_INTERVAL_MAX)
                throw std::runtime_error("Invalid static rainbow interval");
            config.static_rainbow_minutes = reply.payload[kind == NK_COLORS_CURRENT ? 0 : 1];
        }
        if (info.payload[53] >= 4)
        {
            auto reply = exchange(NK_CMD_GET_WAVE_DELAY);
            if (reply.length != 2 || reply.payload[0] > NK_WAVE_DELAY_MAX ||
                reply.payload[1] > NK_WAVE_DELAY_MAX)
                throw std::runtime_error("Invalid wave delay");
            config.wave_delay_seconds = reply.payload[kind == NK_COLORS_CURRENT ? 0 : 1];
        }
        config.brightness = info.payload[kind == NK_COLORS_CURRENT ? 3 : 4];
        for (unsigned start = 0; start < NK_KEY_COUNT; start += NK_COLOR_PAGE_MAX)
        {
            unsigned count       = std::min<unsigned>(NK_COLOR_PAGE_MAX, NK_KEY_COUNT - start);
            const char payload[] = {static_cast<char>(kind), static_cast<char>(start),
                                    static_cast<char>(count)};
            auto reply           = exchange(NK_CMD_GET_KEY_COLORS, QByteArray(payload, 3));
            if (reply.length != 4 + count * 8 || reply.payload[0] != kind || reply.payload[1] != start ||
                reply.payload[2] != count)
                throw std::runtime_error("Invalid color page");
            for (unsigned i = 0; i < count; ++i)
                if (!nk_color_decode(&config.keys[start + i].background, reply.payload + 4 + i * 8) ||
                    !nk_color_decode(&config.keys[start + i].accent, reply.payload + 8 + i * 8))
                    throw std::runtime_error("Invalid color flags");
        }
        if (info.payload[5] & NK_CAP_MACROS)
        {
            uint8_t bytes[NK_MACROS_SIZE] = {0};
            unsigned size = info.payload[53] >= 5 ? NK_MACROS_SIZE : NK_MACRO_LEGACY_SLOTS * NK_MACRO_SIZE;
            for (unsigned offset = 0; offset < size;)
            {
                uint8_t request[4];
                request[0] = kind;
                nk_write_u16(request + 1, offset);
                request[3] = std::min<unsigned>(NK_MACRO_PAGE_MAX, size - offset);
                auto reply =
                    exchange(NK_CMD_GET_MACROS, QByteArray(reinterpret_cast<const char *>(request), 4));
                if (reply.length != 4 + request[3] || memcmp(reply.payload, request, 4))
                    throw std::runtime_error("Invalid macro page");
                memcpy(bytes + offset, reply.payload + 4, request[3]);
                offset += request[3];
            }
            if (!nk_macros_decode(config.macros, bytes))
                throw std::runtime_error("Invalid macro configuration");
        }
        return config;
    }
    void macros(const nk_macro_t definitions[NK_MACRO_SLOTS])
    {
        uint8_t bytes[NK_MACROS_SIZE];
        nk_macros_encode(bytes, definitions);
        exchange(NK_CMD_MACROS_BEGIN);
        for (unsigned offset = 0; offset < NK_MACROS_SIZE;)
        {
            uint8_t p[NK_PAYLOAD_SIZE];
            nk_write_u16(p, offset);
            p[2] = std::min<unsigned>(NK_MACRO_UPLOAD_MAX, NK_MACROS_SIZE - offset);
            memcpy(p + 3, bytes + offset, p[2]);
            exchange(NK_CMD_MACROS_WRITE, QByteArray(reinterpret_cast<const char *>(p), 3 + p[2]));
            offset += p[2];
        }
        exchange(NK_CMD_MACROS_COMMIT);
    }
    void brightness(uint8_t value)
    {
        uint8_t p[6];
        nk_write_u16(p, NK_SETTING_BRIGHTNESS);
        nk_write_u32(p + 2, value);
        exchange(NK_CMD_SET_SETTING, QByteArray(reinterpret_cast<const char *>(p), 6));
    }
    void color(const QVector<int> &indices, unsigned layer, nk_color_t color)
    {
        for (qsizetype offset = 0; offset < indices.size(); offset += NK_COLOR_SET_MAX)
        {
            uint8_t p[54] = {0};
            p[0]          = layer;
            nk_color_encode(p + 1, color);
            p[5] = std::min<qsizetype>(NK_COLOR_SET_MAX, indices.size() - offset);
            for (unsigned i = 0; i < p[5]; ++i) p[6 + i] = indices[offset + i];
            exchange(NK_CMD_SET_KEY_COLOR, QByteArray(reinterpret_cast<const char *>(p), 6 + p[5]));
        }
    }
    void apply(const nk_configuration_t &wanted)
    {
        nk_configuration_t current = read(NK_COLORS_CURRENT);
        for (unsigned i = 0; i < NK_SPEED_COUNT; ++i)
            if (current.speeds[i] != wanted.speeds[i]) speed(i, wanted.speeds[i]);
        if (current.static_rainbow_minutes != wanted.static_rainbow_minutes)
            staticInterval(wanted.static_rainbow_minutes);
        if (current.wave_delay_seconds != wanted.wave_delay_seconds) waveDelay(wanted.wave_delay_seconds);
        for (unsigned layer = 0; layer <= 1; ++layer)
            for (unsigned index = 0; index < NK_KEY_COUNT; ++index)
            {
                if (!nk_key_exists(index)) continue;
                auto desired =
                    layer == NK_BACKGROUND ? wanted.keys[index].background : wanted.keys[index].accent;
                auto old =
                    layer == NK_BACKGROUND ? current.keys[index].background : current.keys[index].accent;
                if (nk_color_equal(desired, old)) continue;
                QVector<int> indices;
                for (unsigned j = index; j < NK_KEY_COUNT; ++j)
                {
                    if (!nk_key_exists(j)) continue;
                    auto a = layer == NK_BACKGROUND ? wanted.keys[j].background : wanted.keys[j].accent;
                    auto b = layer == NK_BACKGROUND ? current.keys[j].background : current.keys[j].accent;
                    if (nk_color_equal(a, desired) && !nk_color_equal(a, b))
                    {
                        indices.push_back(j);
                        if (layer == NK_BACKGROUND)
                            current.keys[j].background = a;
                        else
                            current.keys[j].accent = a;
                    }
                }
                color(indices, layer, desired);
            }
        uint8_t a[NK_MACROS_SIZE], b[NK_MACROS_SIZE];
        nk_macros_encode(a, wanted.macros);
        nk_macros_encode(b, current.macros);
        if (memcmp(a, b, sizeof a)) macros(wanted.macros);
        brightness(wanted.brightness);
    }
    void speed(unsigned index, uint8_t value)
    {
        uint8_t bytes[6];
        nk_write_u16(bytes, (uint16_t)(NK_SETTING_GENERATOR_SPEED + index));
        nk_write_u32(bytes + 2, value);
        exchange(NK_CMD_SET_SETTING, QByteArray(reinterpret_cast<const char *>(bytes), sizeof bytes));
    }
    void staticInterval(uint8_t minutes)
    {
        uint8_t bytes[6];
        nk_write_u16(bytes, NK_SETTING_STATIC_INTERVAL);
        nk_write_u32(bytes + 2, minutes);
        exchange(NK_CMD_SET_SETTING, QByteArray(reinterpret_cast<const char *>(bytes), sizeof bytes));
    }
    void waveDelay(uint8_t seconds)
    {
        uint8_t bytes[6];
        nk_write_u16(bytes, NK_SETTING_WAVE_DELAY);
        nk_write_u32(bytes + 2, seconds);
        exchange(NK_CMD_SET_SETTING, QByteArray(reinterpret_cast<const char *>(bytes), sizeof bytes));
    }
    void save() { exchange(NK_CMD_SAVE_SETTINGS); }
};
static bool equal(const nk_configuration_t &a, const nk_configuration_t &b)
{
    uint8_t x[NK_CONFIGURATION_SIZE], y[NK_CONFIGURATION_SIZE];
    nk_configuration_encode(x, &a);
    nk_configuration_encode(y, &b);
    return !memcmp(x, y, sizeof x);
}
int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addOption({QStringLiteral("exercise-settings"),
                      QStringLiteral("Preview/save brightness and restore initial state.")});
    parser.addOption({QStringLiteral("exercise-colors"),
                      QStringLiteral("Preview/save per-key RGB/random colors and restore initial state.")});
    parser.addOption(
        {QStringLiteral("exercise-macros"), QStringLiteral("Preview/save/restore a macro assignment.")});
    parser.addOption({QStringLiteral("exercise-effects"),
                      QStringLiteral("Preview, save and restore mixed lighting effects.")});
    parser.addOption(
        {QStringLiteral("exercise-speeds"), QStringLiteral("Preview, save and restore generator speeds.")});
    parser.addOption({QStringLiteral("exercise-interval"),
                      QStringLiteral("Preview, save and restore the static rainbow interval.")});
    parser.addOption(
        {QStringLiteral("exercise-wave-delay"), QStringLiteral("Preview, save and restore the wave delay.")});
    parser.process(app);
    try
    {
        Session device;
        auto info = device.hello();
        QTextStream(stdout) << "Firmware " << info.payload[0] << '.' << info.payload[1] << '.'
                            << info.payload[2] << " / mode " << (info.payload[6] ? "NKRO" : "Boot keyboard")
                            << " / brightness " << info.payload[3] << "\n";
        if (!parser.isSet(QStringLiteral("exercise-settings")) &&
            !parser.isSet(QStringLiteral("exercise-colors")) &&
            !parser.isSet(QStringLiteral("exercise-macros")) &&
            !parser.isSet(QStringLiteral("exercise-effects")) &&
            !parser.isSet(QStringLiteral("exercise-speeds")) &&
            !parser.isSet(QStringLiteral("exercise-interval")) &&
            !parser.isSet(QStringLiteral("exercise-wave-delay")))
            return 0;
        const auto original = device.read(NK_COLORS_CURRENT), persisted = device.read(NK_COLORS_SAVED);
        auto wanted = original;
        if (parser.isSet(QStringLiteral("exercise-wave-delay")))
        {
            wanted.wave_delay_seconds = original.wave_delay_seconds == 10 ? 0 : 10;
            device.apply(wanted);
        }
        else if (parser.isSet(QStringLiteral("exercise-interval")))
        {
            wanted.static_rainbow_minutes = original.static_rainbow_minutes == 60 ? 0 : 60;
            device.apply(wanted);
        }
        else if (parser.isSet(QStringLiteral("exercise-speeds")))
        {
            wanted.speeds[0] = original.speeds[0] == 6 ? 5 : 6;
            wanted.speeds[1] = original.speeds[1] == 0 ? 1 : 0;
            device.apply(wanted);
        }
        else if (parser.isSet(QStringLiteral("exercise-effects")))
        {
            wanted.keys[18].background = {NK_COLOR_RAINBOW | (NK_EFFECT_SNIPER << NK_EFFECT_SHIFT) |
                                              (NK_DIRECTION_LEFT << NK_DIRECTION_SHIFT),
                                          0, 0, 0};
            wanted.keys[18].accent     = {0, 0, 255, 0};
            wanted.keys[19].background = {NK_EFFECT_WAVE << NK_EFFECT_SHIFT, 12, 24, 36};
            wanted.keys[19].accent     = {NK_DIRECTION_DOWN << NK_DIRECTION_SHIFT, 200, 40, 80};
            wanted.keys[91].background = {NK_COLOR_RAINBOW | (NK_DIRECTION_UP << NK_DIRECTION_SHIFT), 0, 0,
                                          0};
            device.apply(wanted);
        }
        else if (parser.isSet(QStringLiteral("exercise-macros")))
        {
            memset(wanted.macros, 0, sizeof wanted.macros);
            auto &m = wanted.macros[8];
            m.id    = 0x54455354;
            memcpy(m.name, "Transport test", 14);
            m.mode     = NK_MACRO_ONCE;
            m.trigger  = NK_MACRO_FN_M3;
            m.count    = 3;
            m.steps[0] = {NK_MACRO_CONSUMER_PRESS, NK_MEDIA_VOLUME_UP, 0};
            m.steps[1] = {NK_MACRO_WAIT, 0, 10};
            m.steps[2] = {NK_MACRO_CONSUMER_RELEASE, NK_MEDIA_VOLUME_UP, 0};
            device.macros(wanted.macros);
        }
        else if (parser.isSet(QStringLiteral("exercise-colors")))
        {
            QVector<int> indices{0, 91};
            device.color(indices, NK_BACKGROUND, nk_color_t{0, 16, 60, 120});
            device.color(indices, NK_ACCENT, nk_color_t{NK_COLOR_RANDOM, 0, 0, 0});
            for (int index : indices)
            {
                wanted.keys[index].background = nk_color_t{0, 16, 60, 120};
                wanted.keys[index].accent     = nk_color_t{NK_COLOR_RANDOM, 0, 0, 0};
            }
        }
        else
        {
            wanted.brightness = original.brightness == 10 ? 9 : original.brightness + 1;
            device.brightness(wanted.brightness);
        }
        if (!equal(device.read(NK_COLORS_CURRENT), wanted) || !equal(device.read(NK_COLORS_SAVED), persisted))
            throw std::runtime_error("RAM preview or saved-state isolation failed");
        QTextStream(stdout) << "PASS: immediate RAM preview, saved configuration unchanged.\n";
        device.save();
        if (!equal(device.read(NK_COLORS_SAVED), wanted))
            throw std::runtime_error("Saved configuration differs");
        QTextStream(stdout) << "PASS: explicit save returned the expected full configuration.\n";
        device.apply(persisted);
        device.save();
        device.apply(original);
        if (!equal(device.read(NK_COLORS_CURRENT), original) ||
            !equal(device.read(NK_COLORS_SAVED), persisted))
            throw std::runtime_error("Could not restore initial configuration");
        QTextStream(stdout) << "PASS: original RAM and saved settings restored.\n";
        return 0;
    }
    catch (const std::exception &error)
    {
        QTextStream(stderr) << error.what() << '\n';
        return 1;
    }
}
