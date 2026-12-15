#include "macrolibrary.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <cstring>
MacroLibrary::MacroLibrary(QString file)
    : path(std::move(file))
{
    if (path.isEmpty())
        path = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) +
               QStringLiteral("/macros.json");
}
static bool integer(const QJsonValue &v, quint32 maximum, quint32 *out)
{
    double n = v.toDouble(-1);
    if (n < 0 || n > maximum || n != quint32(n)) return false;
    *out = quint32(n);
    return true;
}
bool MacroLibrary::load(QString *error)
{
    QFile file(path);
    if (!file.exists()) return true;
    if (!file.open(QIODevice::ReadOnly))
    {
        *error = file.errorString();
        return false;
    }
    QJsonParseError parse;
    auto doc  = QJsonDocument::fromJson(file.readAll(), &parse);
    auto fail = [&]
    {
        *error = QStringLiteral("Invalid macro library: %1. The file was left unchanged.").arg(path);
        return false;
    };
    if (parse.error || !doc.isObject()) return fail();
    auto root = doc.object();
    if ((root.value("version").toInt() != 1 && root.value("version").toInt() != 2) ||
        !root.value("macros").isArray() || !root.value("devices").isObject())
        return fail();
    QVector<nk_macro_t> loaded;
    QSet<quint32> ids;
    for (auto value : root.value("macros").toArray())
    {
        if (!value.isObject()) return fail();
        auto object = value.toObject();
        nk_macro_t m{};
        quint32 n;
        if (!integer(object.value("id"), UINT32_MAX, &n) || !n || ids.contains(n)) return fail();
        m.id = n;
        ids.insert(n);
        QString name     = object.value("name").toString();
        QByteArray bytes = name.toLatin1();
        if (bytes.size() > NK_MACRO_NAME_SIZE || QString::fromLatin1(bytes) != name) return fail();
        memcpy(m.name, bytes.constData(), bytes.size());
        if (!integer(object.value("mode"), NK_MACRO_CONTINUOUS, &n)) return fail();
        m.mode = n;
        if (!object.value("blocks").isArray()) return fail();
        auto blocks = object.value("blocks").toArray();
        if (blocks.size() > NK_MACRO_MAX_STEPS) return fail();
        m.count = blocks.size();
        for (int i = 0; i < blocks.size(); ++i)
        {
            if (!blocks[i].isObject()) return fail();
            auto block = blocks[i].toObject();
            if (!integer(block.value("action"), NK_MACRO_CONSUMER_RELEASE, &n)) return fail();
            m.steps[i].action = n;
            if (!integer(block.value("key"), 0xff, &n)) return fail();
            m.steps[i].key = n;
            if (!integer(block.value("time"), 65535, &n)) return fail();
            m.steps[i].time_ms = n;
        }
        nk_macro_t check = m;
        if (!check.count)
        {
            check.count    = 1;
            check.steps[0] = {NK_MACRO_PRESS, 4, 0};
        }
        if (!nk_macro_valid(&check, true)) return fail();
        loaded.push_back(m);
    }
    QHash<QString, QVector<quint32>> mappings;
    auto devices = root.value("devices").toObject();
    for (auto it = devices.begin(); it != devices.end(); ++it)
    {
        auto a = it.value().toArray();
        if (!it.value().isArray() || (a.size() != NK_MACRO_SLOTS && !(root.value("version").toInt() == 1 &&
                                                                      a.size() == NK_MACRO_LEGACY_SLOTS)))
            return fail();
        QVector<quint32> map;
        QSet<quint32> used;
        for (auto v : a)
        {
            quint32 id;
            if (!integer(v, UINT32_MAX, &id) || (id && (!ids.contains(id) || used.contains(id))))
                return fail();
            map.push_back(id);
            if (id) used.insert(id);
        }
        map.resize(NK_MACRO_SLOTS);
        mappings.insert(it.key(), map);
    }
    entries     = loaded;
    assignments = mappings;
    return true;
}
bool MacroLibrary::save(QString *error) const
{
    QJsonArray macros;
    for (const auto &m : entries)
    {
        QJsonArray blocks;
        for (unsigned i = 0; i < m.count; ++i)
        {
            const auto &b = m.steps[i];
            blocks.append(QJsonObject{{"action", b.action}, {"key", b.key}, {"time", b.time_ms}});
        }
        macros.append(QJsonObject{{"id", double(m.id)},
                                  {"name", QString::fromLatin1(m.name, strnlen(m.name, NK_MACRO_NAME_SIZE))},
                                  {"mode", m.mode},
                                  {"blocks", blocks}});
    }
    QJsonObject devices;
    for (auto it = assignments.begin(); it != assignments.end(); ++it)
    {
        QJsonArray a;
        for (unsigned i = 0; i < NK_MACRO_SLOTS; ++i) a.append(double(it.value().value(i)));
        devices.insert(it.key(), a);
    }
    if (!QDir().mkpath(QFileInfo(path).absolutePath()))
    {
        *error = QStringLiteral("Cannot create the macro library directory.");
        return false;
    }
    QSaveFile file(path);
    auto data = QJsonDocument(QJsonObject{{"version", 2}, {"macros", macros}, {"devices", devices}}).toJson();
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit())
    {
        *error = file.errorString();
        return false;
    }
    return true;
}
bool MacroLibrary::importDevice(const QString &serial, const MacroSet &saved, QString *error)
{
    bool changed = false;
    for (auto macro : saved)
    {
        if (!macro.id) continue;
        bool found = false;
        for (const auto &local : entries)
            if (local.id == macro.id) found = true;
        if (!found)
        {
            macro.trigger = NK_MACRO_DISABLED;
            entries.push_back(macro);
            changed = true;
        }
    }
    if (!assignments.contains(serial))
    {
        QVector<quint32> map(NK_MACRO_SLOTS);
        for (const auto &m : saved)
            if (m.id && m.trigger >= 1 && m.trigger <= NK_MACRO_SLOTS) map[m.trigger - 1] = m.id;
        assignments.insert(serial, map);
        changed = true;
    }
    return !changed || save(error);
}
MacroSet MacroLibrary::assigned(const QString &serial) const
{
    MacroSet result = emptyMacros();
    auto mapping    = assignments.value(serial, QVector<quint32>(NK_MACRO_SLOTS));
    for (unsigned i = 0; i < NK_MACRO_SLOTS; ++i)
        for (const auto &m : entries)
            if (mapping.value(i) && m.id == mapping.value(i))
            {
                result[i]         = m;
                result[i].trigger = i + 1;
                break;
            }
    return result;
}
