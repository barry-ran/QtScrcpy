#ifndef KEYMAPVISUAL_H
#define KEYMAPVISUAL_H

#include <QPointF>
#include <QStringList>

class QFont;
class QPainter;
class QPalette;
class QPixmap;
class QSize;

namespace KeyMapVisual
{
enum class Kind { Tap, Fire, DoubleTap, TimedTap, Swipe, SwipeEnd, Joystick, Sprint, MouseLook, FreeLook, AndroidKey, WheelScroll, WheelZoom, Unknown };

inline bool isArea(Kind kind)
{
    return kind == Kind::MouseLook || kind == Kind::WheelScroll || kind == Kind::WheelZoom;
}

struct Appearance
{
    Appearance(Kind type = Kind::Unknown, const QString &text = QString(), const QStringList &keys = QStringList())
        : kind(type), label(text), directions(keys) {}

    Kind kind;
    QString label;
    QStringList directions;
};

Kind kindForType(const QString &type);
qreal diameter(Kind kind, const QSize &videoSize, qreal scale);
bool contains(Kind kind, const QPointF &center, qreal size, const QPointF &point);
void paint(QPainter &painter, const QPointF &center, qreal size, const Appearance &appearance,
           const QPalette &palette, bool selected, qreal opacity = 1);
void paintDropTarget(QPainter &painter, const QPointF &center, qreal size, Kind kind, const QPalette &palette);
QPixmap pixmap(const Appearance &appearance, qreal size, qreal devicePixelRatio, const QPalette &palette,
               const QFont &font, qreal opacity = 1);
}

#endif // KEYMAPVISUAL_H
