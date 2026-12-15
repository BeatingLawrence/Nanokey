#pragma once
#include <QHash>
#include <QString>

#include "colortypes.h"
/* Local definitions are independent of hardware assignments. Each device UID
 * has its own persistent draft mapping for normal, Fn and Shift M1/M2/M3. */
class MacroLibrary
{
   public:
    explicit MacroLibrary(QString path = {});
    QVector<nk_macro_t> entries;
    QHash<QString, QVector<quint32>> assignments;
    bool load(QString *error);
    bool save(QString *error) const;
    bool importDevice(const QString &serial, const MacroSet &saved, QString *error);
    MacroSet assigned(const QString &serial) const;
    QString filePath() const { return path; }

   private:
    QString path;
};
