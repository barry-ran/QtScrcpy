#include "keymapvisual.h"
#include "../QtScrcpyCore/include/keymaptouchgeometry.h"
#include "../QtScrcpyCore/include/keymapjoystickgeometry.h"

#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPixmap>
#include <QtMath>

namespace
{
using KeyMapVisual::Kind;

// Paths use a 40 by 40 logical square. The same outline is used for hit testing.
QPainterPath outline(Kind kind, qreal inset = 0)
{
    QPainterPath path;
    const QRectF bounds(-18 + inset, -18 + inset, 36 - 2 * inset, 36 - 2 * inset);
    if (kind == Kind::AndroidKey || kind == Kind::Swipe) {
        path.addRoundedRect(bounds, 9, 9);
    } else {
        path.addEllipse(bounds);
    }
    return path;
}

void text(QPainter &painter, const QRectF &rect, const QString &label, int size)
{
    QFont font = painter.font();
    font.setPixelSize(size);
    font.setWeight(QFont::DemiBold);
    painter.setFont(font);
    const QString fitted = QFontMetricsF(font).elidedText(label, Qt::ElideRight, rect.width());
    painter.drawText(rect, Qt::AlignCenter, fitted);
}

void icon(QPainter &painter, Kind kind, const QPointF &center, qreal scale)
{
    painter.save();
    painter.translate(center);
    painter.scale(scale, scale);
    painter.setBrush(Qt::NoBrush);
    switch (kind) {
    case Kind::Fire:
        painter.drawEllipse(QPointF(), 6, 6);
        painter.drawLine(QPointF(-9, 0), QPointF(9, 0));
        painter.drawLine(QPointF(0, -9), QPointF(0, 9));
        break;
    case Kind::Tap:
        painter.drawEllipse(QPointF(0, 0), 6, 6);
        painter.drawEllipse(QPointF(0, 0), 2, 2);
        break;
    case Kind::DoubleTap:
        painter.drawEllipse(QPointF(-3.6, -1.5), 4.3, 4.3);
        painter.drawEllipse(QPointF(3.6, 1.5), 4.3, 4.3);
        break;
    case Kind::TimedTap:
        painter.drawPolyline(QPolygonF() << QPointF(-7, 4) << QPointF(0, -4) << QPointF(7, 4));
        painter.setBrush(painter.pen().color());
        for (const auto &at : {QPointF(-7, 4), QPointF(0, -4), QPointF(7, 4)}) {
            painter.drawEllipse(at, 1.5, 1.5);
        }
        break;
    case Kind::Swipe:
        painter.drawLine(QPointF(0, -7), QPointF(0, 7));
        painter.drawPolyline(QPolygonF() << QPointF(-4, -3) << QPointF(0, -7) << QPointF(4, -3));
        painter.drawPolyline(QPolygonF() << QPointF(-4, 3) << QPointF(0, 7) << QPointF(4, 3));
        break;
    case Kind::WheelZoom:
    case Kind::WheelScroll: {
        const bool pinch = kind == Kind::WheelZoom;
        QPainterPath hand;
        hand.moveTo(-4, 10);
        hand.lineTo(-8, 3);
        hand.quadTo(-10, -1, -6, 0);
        hand.lineTo(-3, pinch ? 1 : 3);
        hand.lineTo(-3, -7);
        hand.quadTo(-3, -10, 0, -10);
        hand.quadTo(3, -10, 3, -7);
        hand.lineTo(3, 0);
        hand.quadTo(9, -1, 9, 4);
        hand.lineTo(7, 10);
        painter.drawPath(hand);
        if (pinch) {
            painter.drawLine(QPointF(-12, -7), QPointF(-7, -4));
            painter.drawLine(QPointF(-11, -10), QPointF(-12, -7));
            painter.drawLine(QPointF(-12, -7), QPointF(-12, -4));
        } else {
            painter.drawLine(QPointF(9, -9), QPointF(9, -2));
            painter.drawPolyline(QPolygonF() << QPointF(6, -6) << QPointF(9, -9) << QPointF(12, -6));
        }
        break;
    }
    case Kind::SwipeEnd:
        painter.drawEllipse(QPointF(0, 0), 3, 3);
        break;
    case Kind::Joystick:
        painter.drawLine(QPointF(-8, 0), QPointF(8, 0));
        painter.drawLine(QPointF(0, -8), QPointF(0, 8));
        painter.drawEllipse(QPointF(0, 0), 2, 2);
        break;
    case Kind::Sprint:
        painter.drawPolyline(QPolygonF() << QPointF(-5, 2) << QPointF(0, -4) << QPointF(5, 2));
        painter.drawPolyline(QPolygonF() << QPointF(-5, 7) << QPointF(0, 1) << QPointF(5, 7));
        break;
    case Kind::MouseLook:
        painter.drawEllipse(QPointF(0, 0), 5.5, 5.5);
        painter.drawLine(QPointF(-8, 0), QPointF(-3, 0));
        painter.drawLine(QPointF(3, 0), QPointF(8, 0));
        painter.drawLine(QPointF(0, -8), QPointF(0, -3));
        painter.drawLine(QPointF(0, 3), QPointF(0, 8));
        break;
    case Kind::FreeLook: {
        QPainterPath eye(QPointF(-8, 0));
        eye.quadTo(0, -10, 8, 0);
        eye.quadTo(0, 10, -8, 0);
        painter.drawPath(eye);
        painter.drawEllipse(QPointF(0, 0), 2, 2);
        break;
    }
    case Kind::AndroidKey:
        painter.drawRoundedRect(QRectF(-8, -5, 16, 10), 2, 2);
        painter.drawLine(QPointF(-4, 1), QPointF(4, 1));
        break;
    case Kind::Unknown:
        painter.drawEllipse(QPointF(0, 0), 4, 4);
        break;
    }
    painter.restore();
}
}

KeyMapVisual::Kind KeyMapVisual::kindForType(const QString &type)
{
    if (type == "WHEEL_SCROLL") return Kind::WheelScroll;
    if (type == "WHEEL_ZOOM") return Kind::WheelZoom;
    if (type == "FIRE") return Kind::Fire;
    if (type == "KMT_CLICK") return Kind::Tap;
    if (type == "KMT_CLICK_TWICE") return Kind::DoubleTap;
    if (type == "KMT_CLICK_MULTI") return Kind::TimedTap;
    if (type == "KMT_DRAG") return Kind::Swipe;
    if (type == "KMT_STEER_WHEEL") return Kind::Joystick;
    if (type == "KMT_MOUSE_MOVE") return Kind::MouseLook;
    if (type == "KMT_ANDROID_KEY") return Kind::AndroidKey;
    return Kind::Unknown;
}

qreal KeyMapVisual::diameter(Kind kind, const QSize &videoSize, qreal scale)
{
    if (kind == Kind::Joystick) {
        // The painted outline reaches 18 units on either side of a 40-unit visual.
        return qsc::JoystickGeometry::radius(videoSize, scale) * (40.0 / 18.0);
    }
    const qreal base = qsc::tapMarkerDiameter(videoSize);
    qreal ratio = 1;
    if (kind == Kind::Sprint) {
        // The handle stays easy to grab without growing with the joystick.
        return qsc::JoystickGeometry::handleRadius(videoSize) * (40.0 / 18.0);
    } else if (kind == Kind::SwipeEnd || kind == Kind::FreeLook) {
        ratio = qsc::freeLookMarkerRatio;
    }
    return base * ratio * scale;
}

bool KeyMapVisual::contains(Kind kind, const QPointF &center, qreal size, const QPointF &point)
{
    return size > 0 && outline(kind).contains((point - center) * (40 / size));
}

void KeyMapVisual::paint(QPainter &painter, const QPointF &center, qreal size, const Appearance &appearance,
                         const QPalette &palette, bool selected, qreal opacity)
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setOpacity(opacity);
    painter.translate(center);
    painter.scale(size / 40, size / 40);
    QColor fill = palette.color(QPalette::WindowText);
    QColor ink = palette.color(QPalette::Window);
    fill.setAlpha(selected ? 244 : 224);
    const QColor outlineColor = selected ? palette.color(QPalette::Highlight) : ink;
    painter.setBrush(fill);
    painter.setPen(QPen(outlineColor, selected ? 2.1 : 1.4));
    painter.drawPath(outline(appearance.kind));
    painter.setPen(QPen(ink, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    if (appearance.kind == Kind::Joystick && appearance.directions.size() == 4) {
        painter.setBrush(Qt::NoBrush);
        painter.drawLine(QPointF(-4, 0), QPointF(4, 0));
        painter.drawLine(QPointF(0, -4), QPointF(0, 4));
        text(painter, QRectF(-8, -15, 16, 9), appearance.directions.at(0), 5);
        text(painter, QRectF(-17, -4.5, 12, 9), appearance.directions.at(1), 5);
        text(painter, QRectF(-8, 6, 16, 9), appearance.directions.at(2), 5);
        text(painter, QRectF(5, -4.5, 12, 9), appearance.directions.at(3), 5);
    } else if (appearance.label.isEmpty()) {
        icon(painter, appearance.kind, QPointF(), 1.16);
    } else {
        icon(painter, appearance.kind, QPointF(0, -6), 0.70);
        text(painter, QRectF(-15, 1, 30, 12), appearance.label, 9);
    }
    painter.restore();
}

void KeyMapVisual::paintDropTarget(QPainter &painter, const QPointF &center, qreal size, Kind kind, const QPalette &palette)
{
    painter.save();
    painter.translate(center);
    painter.scale(size / 40, size / 40);
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(palette.color(QPalette::Highlight), 1.5, Qt::DashLine, Qt::RoundCap));
    painter.drawPath(outline(kind, -2));
    painter.restore();
}

QPixmap KeyMapVisual::pixmap(const Appearance &appearance, qreal size, qreal devicePixelRatio, const QPalette &palette,
                            const QFont &font, qreal opacity)
{
    const int pixels = qMax(1, qCeil(size * devicePixelRatio));
    QPixmap result(pixels, pixels);
    result.setDevicePixelRatio(devicePixelRatio);
    result.fill(Qt::transparent);
    QPainter painter(&result);
    painter.setFont(font);
    const qreal center = pixels / (2 * devicePixelRatio);
    paint(painter, QPointF(center, center), size, appearance, palette, false, opacity);
    return result;
}
