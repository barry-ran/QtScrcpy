#pragma once

#include <QJsonObject>
#include <QSize>

inline bool keyMapSupportsOrientation(const QJsonObject &map, const QSize &size)
{
    const auto mode = map.value(QStringLiteral("orientation")).toString();
    if (mode != QStringLiteral("landscape") && mode != QStringLiteral("portrait")) {
        return true;
    }
    return !size.isEmpty() && (size.width() > size.height()) == (mode == QStringLiteral("landscape"));
}
