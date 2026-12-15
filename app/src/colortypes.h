#pragma once
#include <QByteArray>
#include <QMetaType>
#include <QVector>

#include "nanokey_protocol.h"
using KeyColorMap = QVector<nk_key_colors_t>;
Q_DECLARE_METATYPE(nk_color_t)
Q_DECLARE_METATYPE(KeyColorMap)
using MacroSet = QVector<nk_macro_t>;
Q_DECLARE_METATYPE(MacroSet)
inline MacroSet emptyMacros() { return MacroSet(NK_MACRO_SLOTS); }
inline QByteArray macroBytes(const MacroSet &macros)
{
    if (macros.size() != NK_MACRO_SLOTS) return {};
    QByteArray bytes(NK_MACROS_SIZE, 0);
    nk_macros_encode(reinterpret_cast<uint8_t *>(bytes.data()), macros.constData());
    return bytes;
}
inline KeyColorMap defaultKeyColors()
{
    nk_configuration_t c;
    nk_configuration_defaults(&c);
    return KeyColorMap(c.keys, c.keys + NK_KEY_COUNT);
}

/* Restore the complete default lighting configuration, including Nanokey effects. */
inline void resetKeyColors(KeyColorMap &colors) { colors = defaultKeyColors(); }
