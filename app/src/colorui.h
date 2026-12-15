#pragma once
#include <QColor>

#include "colortypes.h"
inline QColor displayColor(nk_color_t c, int index = 0, int layer = 0)
{
    if (c.flags & NK_COLOR_RAINBOW) return QColor::fromHsv((index * 23) % 360, 240, 240);
    return c.flags & NK_COLOR_RANDOM ? QColor::fromHsv((index * 47 + layer * 113) % 360, 210, 235)
                                     : QColor(c.r, c.g, c.b);
}
