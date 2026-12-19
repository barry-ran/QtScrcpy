#include "keymapeditor.h"
#include <QtMath>
#include "../QtScrcpyCore/include/keymapwheelzone.h"
#include "../QtScrcpyCore/include/keymaptouchgeometry.h"
#include "../QtScrcpyCore/include/keymapjoystickgeometry.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDrag>
#include <QDoubleSpinBox>
#include <QDragEnterEvent>
#include <QFormLayout>
#include <QGridLayout>
#include <QIcon>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineF>
#include <QListWidget>
#include <QMimeData>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QScrollArea>
#include <QSet>
#include <QSignalBlocker>
#include <QStyle>
#include <QVariant>
#include <QVariantAnimation>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>

namespace
{
constexpr char paletteMime[] = "application/x-qtscrcpy-keymap-control";

QString shortBinding(const QString &binding)
{
    return binding.startsWith("Key_") ? binding.mid(4) : binding;
}

qreal markerOpacity(const QJsonObject &control)
{
    return qBound<qreal>(0.1, control.value("opacity").toDouble(1), 1);
}

QPoint mousePosition(const QMouseEvent *event)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    return event->position().toPoint();
#else
    return event->pos();
#endif
}

class PaletteButton : public QPushButton
{
public:
    using DragPreview = std::function<QPixmap(qreal)>;

    PaletteButton(const QString &label, const QString &type, const DragPreview &preview, QWidget *parent)
        : QPushButton(label, parent), m_type(type), m_preview(preview)
    {
        setObjectName(QStringLiteral("keyMapPalette_") + type);
        setIconSize(QSize(26, 26));
        const KeyMapVisual::Appearance appearance(KeyMapVisual::kindForType(type));
        setIcon(QIcon(KeyMapVisual::pixmap(appearance, 26, devicePixelRatioF(), palette(), font())));
    }

protected:
    void mousePressEvent(QMouseEvent *event) override
    {
        m_press = mousePosition(event);
        QPushButton::mousePressEvent(event);
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (!isDown() || !(event->buttons() & Qt::LeftButton)
            || (mousePosition(event) - m_press).manhattanLength() < QApplication::startDragDistance()) {
            QPushButton::mouseMoveEvent(event);
            return;
        }

        setDown(false);
        auto *drag = new QDrag(this);
        auto *data = new QMimeData();
        data->setData(paletteMime, m_type.toUtf8());
        drag->setMimeData(data);
        const auto preview = m_preview(devicePixelRatioF());
        drag->setPixmap(preview);
        const qreal divisor = 2 * preview.devicePixelRatio();
        drag->setHotSpot(QPoint(qRound(preview.width() / divisor), qRound(preview.height() / divisor)));
        drag->exec(Qt::CopyAction);
    }

private:
    QString m_type;
    DragPreview m_preview;
    QPoint m_press;
};
}

const std::array<KeyMapEditor::Direction, 4> KeyMapEditor::directions = {{
    { "upKey", "upOffset", "Key_W", QT_TRANSLATE_NOOP("KeyMapEditor", "Up") },
    { "leftKey", "leftOffset", "Key_A", QT_TRANSLATE_NOOP("KeyMapEditor", "Left") },
    { "downKey", "downOffset", "Key_S", QT_TRANSLATE_NOOP("KeyMapEditor", "Down") },
    { "rightKey", "rightOffset", "Key_D", QT_TRANSLATE_NOOP("KeyMapEditor", "Right") }
}};

QPointF KeyMapEditor::readPosition(const QJsonObject &node, const QString &field)
{
    const auto value = node.value(field).toObject();
    return { value.value("x").toDouble(), value.value("y").toDouble() };
}

void KeyMapEditor::writePosition(QJsonObject &node, const QString &field, const QPointF &position)
{
    auto value = node.value(field).toObject();
    value.insert("x", position.x());
    value.insert("y", position.y());
    node.insert(field, value);
}

qreal KeyMapEditor::markerScale(const QJsonObject &node)
{
    return qBound<qreal>(0.5, node.value("editorVisual").toObject().value("scale").toDouble(1), 2);
}

qreal KeyMapEditor::sprintGap(const QJsonObject &node, const QSize &videoSize)
{
    const auto sprint = node.value("sprint").toObject();
    return qsc::JoystickGeometry::sprintGap(
        videoSize, markerScale(node), readPosition(node, "centerPos").y(), node.value("upOffset").toDouble(),
        sprint.value("gap").toDouble(-1.0), sprint.value("radiusFraction").toDouble(-1.0), sprint.value("multiplier").toDouble(1.8));
}

class KeyMapOverlay : public QWidget
{
public:
    KeyMapOverlay(KeyMapEditor *editor, QWidget *parent) : QWidget(parent), m_editor(editor)
    {
        setAcceptDrops(true);
        setAttribute(Qt::WA_NoSystemBackground);
        setFocusPolicy(Qt::ClickFocus);
        setMouseTracking(true);
        m_placement.setStartValue(0.0);
        m_placement.setEndValue(1.0);
        m_placement.setEasingCurve(QEasingCurve::OutCubic);
        connect(&m_placement, &QVariantAnimation::valueChanged, this, [this] { update(); });
        hide();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        const auto markers = m_editor->markers();
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        if (testAttribute(Qt::WA_TransparentForMouseEvents)) {
            QFont labelFont = painter.font();
            labelFont.setBold(true);
            painter.setFont(labelFont);
            for (const auto &marker : markers) {
                const auto &appearance = marker.appearance;
                const QString label = appearance.directions.isEmpty()
                    ? appearance.label : appearance.directions.join(QStringLiteral(" "));
                if (label.isEmpty() || marker.handle == KeyMapEditor::DragEnd) {
                    continue;
                }
                const QPointF center = pixelPosition(marker.position);
                if (appearance.kind == KeyMapVisual::Kind::Joystick && appearance.directions.size() == 4) {
                    const double radius = markerSize(marker) * .45;
                    const QPointF offsets[] = {{-.52, 0}, {.52, 0}, {0, -.53}, {0, .53}};
                    const QFont previousFont = painter.font();
                    QFont directionFont = previousFont;
                    directionFont.setPixelSize(qMax(1, qRound(radius * .29)));
                    painter.setFont(directionFont);
                    painter.setOpacity(marker.opacity);
                    for (int i = 0; i < 4; ++i) {
                        const QPointF point = center + offsets[i] * radius;
                        const QRectF box(point - QPointF(radius * .35, radius * .35), QSizeF(radius * .7, radius * .7));
                        painter.setPen(Qt::black);
                        painter.drawText(box.translated(1, 1), Qt::AlignCenter, appearance.directions.at(i));
                        painter.setPen(Qt::white);
                        painter.drawText(box, Qt::AlignCenter, appearance.directions.at(i));
                    }
                    painter.setFont(previousFont);
                    continue;
                }
                const qreal halfWidth = painter.fontMetrics().horizontalAdvance(label) / 2.0 + 2;
                const qreal halfHeight = painter.fontMetrics().height() / 2.0;
                const QRectF bounds(qBound(0.0, center.x() - halfWidth, qMax(0.0, width() - 2 * halfWidth)),
                                    qBound(0.0, center.y() - halfHeight, qMax(0.0, height() - 2 * halfHeight)),
                                    2 * halfWidth, 2 * halfHeight);
                painter.setOpacity(marker.opacity);
                painter.setPen(Qt::black);
                painter.drawText(bounds.translated(1, 1), Qt::AlignCenter, label);
                painter.setPen(Qt::white);
                painter.drawText(bounds, Qt::AlignCenter, label);
            }
            return;
        }
        const QPalette colors = palette();
        const QPen lookGuide(colors.color(QPalette::Highlight), 3, Qt::DashLine);
        for (int i = 1; i < markers.size(); ++i) {
            const auto &from = markers.at(i - 1);
            const auto &to = markers.at(i);
            if (from.node == to.node && (to.handle == KeyMapEditor::DragEnd || to.handle == KeyMapEditor::MultiClick
                                        || to.handle == KeyMapEditor::FreeLook)) {
                painter.setPen(to.handle == KeyMapEditor::FreeLook
                    ? lookGuide : QPen(colors.color(QPalette::Highlight), 2, Qt::DashLine));
                painter.setOpacity(to.opacity);
                QLineF link(pixelPosition(from.position), pixelPosition(to.position));
                if (to.handle == KeyMapEditor::FreeLook) {
                    const qreal length = link.length();
                    const qreal start = markerSize(from) / 2;
                    const qreal end = markerSize(to) / 2;
                    if (length <= start + end) continue;
                    link = QLineF(link.pointAt(start / length), link.pointAt(1 - end / length));
                }
                painter.drawLine(link);
            } else if (from.node == to.node && to.handle == KeyMapEditor::SprintHandle) {
                const QPointF start = pixelPosition(from.position) - QPointF(0, markerSize(from) * (18.0 / 40));
                const QPointF end = pixelPosition(to.position) + QPointF(0, markerSize(to) * (18.0 / 40));
                if (end.y() >= start.y()) continue;
                painter.setOpacity(to.opacity);
                painter.setPen(QPen(colors.color(QPalette::Highlight), 2, Qt::SolidLine, Qt::RoundCap));
                painter.drawLine(start, end);
            }
        }
        painter.setOpacity(1);
        if (m_showDropTarget) {
            KeyMapVisual::paintDropTarget(painter, pixelPosition(m_dropTarget.position), markerSize(m_dropTarget),
                                          m_dropTarget.appearance.kind, colors);
        }
        for (int i = 0; i < markers.size(); ++i) {
            const auto &marker = markers.at(i);
            const bool selected = marker.node == m_editor->m_selectedNode;
            auto *focusedField = QApplication::focusWidget();
            const bool recording = selected && focusedField && m_editor->isAncestorOf(focusedField)
                && focusedField->property("recordingKeyMapBinding").toBool();
            if (recording) {
                const qreal radius = markerSize(marker) / 2 + 3;
                painter.save();
                painter.setPen(QPen(colors.color(QPalette::Highlight), 3));
                painter.setBrush(Qt::NoBrush);
                painter.drawEllipse(pixelPosition(marker.position), radius, radius);
                painter.restore();
            }
            if (KeyMapVisual::isArea(marker.appearance.kind)) {
                const QRectF area = mouseLookArea(marker);
                if (!area.isEmpty()) {
                    painter.save();
                    painter.setPen(lookGuide);
                    painter.setBrush(Qt::NoBrush);
                    painter.drawRect(area);
                    painter.restore();
                }
            }
            const qreal progress = m_placement.state() == QAbstractAnimation::Running && marker.node == m_placedNode
                ? m_placement.currentValue().toReal() : 1;
            KeyMapVisual::paint(painter, pixelPosition(marker.position), markerSize(marker) * (0.88 + 0.12 * progress),
                                marker.appearance, colors, selected, marker.opacity * (0.8 + 0.2 * progress));
            const QRectF button = removeButtonBounds(marker, markers);
            if (!button.isEmpty()) {
                painter.save();
                painter.setOpacity(1.0);
                painter.setPen(colors.color(QPalette::HighlightedText));
                painter.setBrush(colors.color(QPalette::Highlight));
                painter.drawEllipse(button);
                painter.setPen(QPen(colors.color(QPalette::HighlightedText), 1.5, Qt::SolidLine, Qt::RoundCap));
                const QPointF center = button.center();
                painter.drawLine(center - QPointF(3, 3), center + QPointF(3, 3));
                painter.drawLine(center + QPointF(-3, 3), center + QPointF(3, -3));
                painter.restore();
            }
        }
    }

    void dragEnterEvent(QDragEnterEvent *event) override
    {
        updateDropTarget(event);
    }

    void dragMoveEvent(QDragMoveEvent *event) override
    {
        updateDropTarget(event);
    }

    void dragLeaveEvent(QDragLeaveEvent *event) override
    {
        m_showDropTarget = false;
        update();
        event->accept();
    }

    void dropEvent(QDropEvent *event) override
    {
        m_showDropTarget = false;
        update();
        const QString type = typeFrom(event);
        if (type.isEmpty()) {
            return;
        }
        m_editor->addNode(type, normalPosition(dropPosition(event)));
        m_placedNode = m_editor->m_selectedNode;
        m_placement.stop();
        const int duration = qBound(0, style()->styleHint(QStyle::SH_Widget_Animation_Duration, nullptr, this), 160);
        if (duration) {
            m_placement.setDuration(duration);
            m_placement.start();
        }
        event->acceptProposedAction();
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        event->accept();
        if (event->button() != Qt::LeftButton) {
            return;
        }
        const auto markers = m_editor->markers();
        const QPoint pos = mousePosition(event);
        m_resizeEdges = {};
        for (auto it = markers.crbegin(); it != markers.crend(); ++it) {
            if (removeButtonBounds(*it, markers).contains(pos)) {
                m_dragging = false;
                m_editor->selectNode(it->node, it->step);
                m_editor->removeNode();
                return;
            }
        }
        const auto ordered = markersInHitOrder();
        for (auto it = ordered.crbegin(); it != ordered.crend(); ++it) {
            const QRectF area = KeyMapVisual::isArea(it->appearance.kind)
                ? mouseLookArea(*it) : QRectF();
            const auto edges = lookResizeEdges(area, pos);
            if (edges || area.contains(pos) || KeyMapVisual::contains(it->appearance.kind, pixelPosition(it->position), markerSize(*it), pos)) {
                m_resizeEdges = edges;
                m_resizeBounds = area;
                m_resizeOrigin = pos;
                if (it->handle == KeyMapEditor::SprintHandle) {
                    const QPointF center = pixelPosition(KeyMapEditor::readPosition(m_editor->node(it->node), "centerPos"));
                    if (QLineF(pos, center).length() < QLineF(pos, pixelPosition(it->position)).length()) {
                        continue;
                    }
                }
                m_marker = *it;
                m_dragOffset = pos - pixelPosition(it->position);
                m_dragging = true;
                updateLookCursor(pos);
                m_editor->selectNode(it->node, it->step);
                return;
            }
        }
        m_editor->addCanvasTap(normalPosition(pos));
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        event->accept();
        updateLookCursor(mousePosition(event));
        if (m_dragging && (event->buttons() & Qt::LeftButton)) {
            if (m_resizeEdges) {
                const QPointF delta = mousePosition(event) - m_resizeOrigin;
                QRectF bounds = m_resizeBounds;
                const double minWidth = qMin(double(width()), qsc::mouseLookMinimumSize);
                const double minHeight = qMin(double(height()), qsc::mouseLookMinimumSize);
                if (m_resizeEdges.testFlag(Qt::LeftEdge)) {
                    bounds.setLeft(qMin(bounds.right() - minWidth, qMax(0.0, bounds.left() + delta.x())));
                } else if (m_resizeEdges.testFlag(Qt::RightEdge)) {
                    bounds.setRight(qMax(bounds.left() + minWidth, qMin(double(width()), bounds.right() + delta.x())));
                }
                if (m_resizeEdges.testFlag(Qt::TopEdge)) {
                    bounds.setTop(qMin(bounds.bottom() - minHeight, qMax(0.0, bounds.top() + delta.y())));
                } else if (m_resizeEdges.testFlag(Qt::BottomEdge)) {
                    bounds.setBottom(qMax(bounds.top() + minHeight, qMin(double(height()), bounds.bottom() + delta.y())));
                }
                auto mouse = m_editor->node(m_marker.node);
                auto area = mouse.value("touchArea").toObject();
                area.insert("width", qMin(1.0, bounds.width() / width()));
                area.insert("height", qMin(1.0, bounds.height() / height()));
                KeyMapEditor::writePosition(mouse, m_marker.node == KeyMapEditor::MouseMap ? "startPos" : "pos",
                                            normalPosition(bounds.center()));
                mouse.insert("touchArea", area);
                m_editor->setNode(m_marker.node, mouse);
            } else {
                m_editor->moveMarker(m_marker, normalPosition(mousePosition(event) - m_dragOffset));
            }
        }
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        m_dragging = false;
        updateLookCursor(mousePosition(event));
        event->accept();
    }

    void leaveEvent(QEvent *event) override
    {
        if (!m_dragging) {
            unsetCursor();
        }
        QWidget::leaveEvent(event);
    }

    void mouseDoubleClickEvent(QMouseEvent *event) override
    {
        event->accept();
        if (event->button() != Qt::LeftButton) {
            return;
        }
        const auto markers = m_editor->markers();
        for (auto it = markers.crbegin(); it != markers.crend(); ++it) {
            if (KeyMapVisual::contains(it->appearance.kind, pixelPosition(it->position), markerSize(*it), mousePosition(event))) {
                m_dragging = false;
                m_editor->selectNode(it->node, it->step);
                if (auto *record = m_editor->m_primaryBindingRecord.data()) {
                    record->click();
                }
                return;
            }
        }
    }

    void wheelEvent(QWheelEvent *event) override
    {
        event->accept();
        const int delta = event->angleDelta().y();
        if (m_dragging || delta == 0) {
            return;
        }
#if QT_VERSION >= QT_VERSION_CHECK(5, 14, 0)
        const QPointF position = event->position();
#else
        const QPointF position = event->posF();
#endif
        const auto markers = m_editor->markers();
        for (auto it = markers.crbegin(); it != markers.crend(); ++it) {
            if (it->handle == KeyMapEditor::SprintHandle
                || !KeyMapVisual::contains(it->appearance.kind, pixelPosition(it->position), markerSize(*it), position)) {
                continue;
            }
            auto *field = it->handle == KeyMapEditor::FreeLook
                ? m_editor->m_freeLookSizeField.data() : m_editor->m_markerSizeField.data();
            if (field && it->node == m_editor->m_selectedNode) {
                if (m_wheelSizeField != field) {
                    m_wheelSizeField = field;
                    m_wheelRemainder = 0;
                }
                constexpr int unitsPerNotch = 120;
                constexpr int sizeStep = 5;
                m_wheelRemainder += delta;
                const int steps = m_wheelRemainder / unitsPerNotch;
                m_wheelRemainder %= unitsPerNotch;
                field->setValue(field->value() + steps * sizeStep);
            }
            return;
        }
    }

    void hideEvent(QHideEvent *event) override
    {
        m_showDropTarget = false;
        m_dragging = false;
        m_placement.stop();
        unsetCursor();
        QWidget::hideEvent(event);
    }

    void resizeEvent(QResizeEvent *event) override
    {
        QWidget::resizeEvent(event);
        m_editor->syncSprintGap();
    }

private:
    QRectF markerBounds(const KeyMapEditor::Marker &marker) const
    {
        const auto center = pixelPosition(marker.position);
        const qreal diameter = markerSize(marker);
        QRectF bounds(center - QPointF(diameter / 2, diameter / 2), QSizeF(diameter, diameter));
        return bounds.intersected(QRectF(rect()));
    }

    QRectF removeButtonBounds(const KeyMapEditor::Marker &marker, const QVector<KeyMapEditor::Marker> &markers) const
    {
        if (marker.node != m_editor->m_selectedNode
            || (marker.handle != KeyMapEditor::Position && (marker.handle != KeyMapEditor::MultiClick || marker.step != 0))) {
            return {};
        }
        const QRectF bounds = markerBounds(marker);
        if (bounds.isEmpty()) {
            return {};
        }
        constexpr qreal size = 14.0;
        constexpr qreal gap = 0.0;
        const auto center = bounds.center();
        const qreal x = qBound(0.0, center.x() - size / 2, qMax(0.0, width() - size));
        const qreal y = qBound(0.0, center.y() - size / 2, qMax(0.0, height() - size));
        const QPointF candidates[] = {
            {bounds.right() - size * 0.35, bounds.top() - size / 2},
            {bounds.right() + gap, bounds.top() - size / 2},
            {bounds.right() + gap, y},
            {bounds.left() - size * 0.65, bounds.top() - size / 2},
            {bounds.left() - gap - size, bounds.top() - size / 2},
            {bounds.left() - gap - size, y},
            {x, bounds.top() - gap - size},
            {x, bounds.bottom() + gap}
        };
        for (const auto &candidate : candidates) {
            const QRectF button(candidate, QSizeF(size, size));
            if (!QRectF(rect()).contains(button)) {
                continue;
            }
            const auto overlapsMarker = [this, &button, &marker](const KeyMapEditor::Marker &other) {
                if (&marker != &other) {
                    return markerBounds(other).intersects(button);
                }
                // At the upper corner the X can overlap the bounding square without covering the marker.
                const auto center = pixelPosition(other.position);
                const QPointF nearest(qBound(button.left(), center.x(), button.right()),
                                      qBound(button.top(), center.y(), button.bottom()));
                return KeyMapVisual::contains(other.appearance.kind, center, markerSize(other), nearest);
            };
            if (std::none_of(markers.cbegin(), markers.cend(), overlapsMarker)) {
                return button;
            }
        }
        return {}; // The properties panel still offers Remove when the canvas is crowded.
    }

    QPointF pixelPosition(const QPointF &position) const
    {
        return { position.x() * width(), position.y() * height() };
    }

    QPointF normalPosition(const QPointF &position) const
    {
        return { qBound(0.0, position.x() / qMax(width(), 1), 1.0),
                 qBound(0.0, position.y() / qMax(height(), 1), 1.0) };
    }

    static QString typeFrom(const QDropEvent *event)
    {
        const auto type = QString::fromUtf8(event->mimeData()->data(paletteMime));
        return KeyMapVisual::kindForType(type) == KeyMapVisual::Kind::Unknown ? QString() : type;
    }

    static QPointF dropPosition(const QDropEvent *event)
    {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        return event->position();
#else
        return event->posF();
#endif
    }

    void updateDropTarget(QDropEvent *event)
    {
        const QString type = typeFrom(event);
        m_showDropTarget = !type.isEmpty();
        if (m_showDropTarget) {
            m_dropTarget = m_editor->placementMarker(type);
            m_dropTarget.position = normalPosition(dropPosition(event));
            event->acceptProposedAction();
        }
        update();
    }

    static Qt::Edges lookResizeEdges(const QRectF &area, const QPointF &position)
    {
        constexpr qreal tolerance = 6;
        if (area.isEmpty() || !area.adjusted(-tolerance, -tolerance, tolerance, tolerance).contains(position)) {
            return {};
        }
        Qt::Edges edges;
        const bool left = position.x() < area.center().x();
        const bool top = position.y() < area.center().y();
        if (qAbs(position.x() - (left ? area.left() : area.right())) <= tolerance) {
            edges |= left ? Qt::LeftEdge : Qt::RightEdge;
        }
        if (qAbs(position.y() - (top ? area.top() : area.bottom())) <= tolerance) {
            edges |= top ? Qt::TopEdge : Qt::BottomEdge;
        }
        return edges;
    }

    QVector<KeyMapEditor::Marker> markersInHitOrder() const
    {
        auto markers = m_editor->markers();
        const auto priority = [this](const auto &marker) {
            if (!KeyMapVisual::isArea(marker.appearance.kind)) return 2;
            return marker.node == m_editor->m_selectedNode ? 1 : 0;
        };
        std::stable_sort(markers.begin(), markers.end(), [&](const auto &left, const auto &right) {
            return priority(left) < priority(right);
        });
        return markers;
    }

    void updateLookCursor(const QPointF &position)
    {
        Qt::Edges edges;
        bool inside = false;
        if (m_dragging) {
            if (KeyMapVisual::isArea(m_marker.appearance.kind)) {
                edges = m_resizeEdges;
                inside = true;
            }
        } else {
            const auto markers = markersInHitOrder();
            for (auto it = markers.crbegin(); it != markers.crend(); ++it) {
                if (removeButtonBounds(*it, markers).contains(position)) {
                    unsetCursor();
                    return;
                }
            }
            for (auto it = markers.crbegin(); it != markers.crend(); ++it) {
                if (KeyMapVisual::isArea(it->appearance.kind)) {
                    const auto area = mouseLookArea(*it);
                    edges = lookResizeEdges(area, position);
                    inside = area.contains(position);
                }
                if (inside || edges || KeyMapVisual::contains(it->appearance.kind, pixelPosition(it->position), markerSize(*it), position)) {
                    break;
                }
            }
        }
        const bool horizontal = bool(edges & (Qt::LeftEdge | Qt::RightEdge));
        const bool vertical = bool(edges & (Qt::TopEdge | Qt::BottomEdge));
        if (horizontal && vertical) {
            setCursor(edges.testFlag(Qt::LeftEdge) == edges.testFlag(Qt::TopEdge) ? Qt::SizeFDiagCursor : Qt::SizeBDiagCursor);
        } else if (horizontal) {
            setCursor(Qt::SizeHorCursor);
        } else if (vertical) {
            setCursor(Qt::SizeVerCursor);
        } else if (inside) {
            setCursor(Qt::SizeAllCursor);
        } else {
            unsetCursor();
        }
    }

    QRectF mouseLookArea(const KeyMapEditor::Marker &marker) const
    {
        const auto node = m_editor->node(marker.node);
        if (qsc::isWheelZone(node.value("type").toString())) {
            const auto bounds = qsc::wheelZoneBounds(node);
            return QRectF(pixelPosition(bounds.topLeft()), pixelPosition(bounds.bottomRight()));
        }
        const auto area = node.value("touchArea").toObject();
        if (area.isEmpty()) {
            return {};
        }
        const auto bounds = qsc::mouseLookTouchArea(
            marker.position, QPointF(area.value("width").toDouble(), area.value("height").toDouble()), size());
        return QRectF(pixelPosition(bounds.topLeft()), pixelPosition(bounds.bottomRight()));
    }

    Qt::Edges m_resizeEdges;
    QRectF m_resizeBounds;
    QPointF m_resizeOrigin;
    qreal markerSize(const KeyMapEditor::Marker &marker) const
    {
        using KeyMapVisual::Kind;
        const auto kind = marker.appearance.kind;
        if (kind == Kind::MouseLook && m_editor->node(KeyMapEditor::MouseMap).value("touchArea").isObject()) {
            return qsc::mouseLookIconSize;
        }
        const double reference = m_editor->m_document.value("touchReferenceShortSide").toDouble();
        if (reference > 0 && (kind == Kind::Tap || kind == Kind::DoubleTap || kind == Kind::TimedTap
                             || kind == Kind::Fire || kind == Kind::FreeLook)) {
            const double ratio = kind == Kind::FreeLook ? qsc::freeLookMarkerRatio : 1.0;
            return qsc::tapMarkerDiameter(size(), reference) * marker.scale * ratio;
        }
        return KeyMapVisual::diameter(kind, size(), marker.scale);
    }

    KeyMapEditor *m_editor;
    KeyMapEditor::Marker m_marker {};
    QPointF m_dragOffset;
    bool m_dragging = false;
    QPointer<QDoubleSpinBox> m_wheelSizeField;
    int m_wheelRemainder = 0;
    KeyMapEditor::Marker m_dropTarget {};
    bool m_showDropTarget = false;
    int m_placedNode = KeyMapEditor::NoNode;
    QVariantAnimation m_placement;
};

KeyMapEditor::KeyMapEditor(QWidget *panelParent, QWidget *overlayParent)
    : QWidget(panelParent), m_overlay(new KeyMapOverlay(this, overlayParent))
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
#ifdef Q_OS_WIN
    m_physicalKeysOption = new QCheckBox(tr("Use physical key positions"), this);
    layout->addWidget(m_physicalKeysOption);
    connect(m_physicalKeysOption, &QCheckBox::toggled, this, [this](bool enabled) {
        auto document = m_document;
        document.insert("physicalKeys", enabled);
        setDocument(document);
        refreshProperties();
    });
#endif
    m_labelsOption = new QCheckBox(tr("Show key labels during play"), this);
    m_labelsOption->setChecked(m_showKeyLabelsDuringPlay);
    layout->addWidget(m_labelsOption);
    connect(m_labelsOption, &QCheckBox::toggled, this, [this](bool enabled) {
        m_showKeyLabelsDuringPlay = enabled;
        emit showKeyLabelsDuringPlayChanged(enabled);
    });
    auto *mapOptions = new QFormLayout;
    m_orientationOption = new QComboBox(this);
    m_orientationOption->addItem(tr("Landscape and portrait"), QString());
    m_orientationOption->addItem(tr("Landscape only"), QStringLiteral("landscape"));
    m_orientationOption->addItem(tr("Portrait only"), QStringLiteral("portrait"));
    mapOptions->addRow(tr("Apply keymap in"), m_orientationOption);
    layout->addLayout(mapOptions);
    connect(m_orientationOption, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this] {
        auto document = m_document;
        const auto mode = m_orientationOption->currentData().toString();
        if (mode.isEmpty()) {
            document.remove("orientation");
        } else {
            document.insert("orientation", mode);
        }
        setDocument(document);
    });
    auto *area = new QScrollArea(this);
    area->setWidgetResizable(true);
    layout->addWidget(area);

    auto *contents = new QWidget(area);
    area->setWidget(contents);
    auto *editorLayout = new QVBoxLayout(contents);
    auto *help = new QLabel(tr("Drag a control onto the phone image. Select a marker or a list item to edit it."), contents);
    help->setWordWrap(true);
    editorLayout->addWidget(help);

    auto *paletteGrid = new QGridLayout();
    editorLayout->addLayout(paletteGrid);
    const QPair<QString, QString> types[] = {
        { "KMT_CLICK", tr("Tap") }, { "FIRE", tr("Fire") },
        { "KMT_CLICK_TWICE", tr("Double tap") },
        { "KMT_CLICK_MULTI", tr("Multiple taps") }, { "KMT_DRAG", tr("Swipe") },
        { "KMT_STEER_WHEEL", tr("Joystick") }, { "KMT_MOUSE_MOVE", tr("Mouse look") },
        { "WHEEL_SCROLL", tr("Wheel scroll zone") }, { "WHEEL_ZOOM", tr("Wheel zoom zone") },
        { "KMT_ANDROID_KEY", tr("Android key") }
    };
    for (int i = 0; i < static_cast<int>(sizeof(types) / sizeof(types[0])); ++i) {
        const auto type = types[i].first;
        auto *button = new PaletteButton(types[i].second, type, [this, type](qreal ratio) {
            const auto marker = placementMarker(type);
            const qreal size = KeyMapVisual::diameter(marker.appearance.kind, m_overlay->size(), marker.scale);
            return KeyMapVisual::pixmap(marker.appearance, size, ratio, palette(), font(), marker.opacity);
        }, contents);
        paletteGrid->addWidget(button, i / 2, i % 2);
        connect(button, &QPushButton::clicked, this, [this, type]() {
            addNode(type, QPointF(0.5, 0.5));
        });
    }

    m_nodes = new QListWidget(contents);
    m_nodes->setMaximumHeight(140);
    auto *controls = new QLabel(tr("Mapped controls"), contents);
    controls->setBuddy(m_nodes);
    editorLayout->addWidget(controls);
    editorLayout->addWidget(m_nodes);
    connect(m_nodes, &QListWidget::currentItemChanged, this, [this](QListWidgetItem *item) {
        selectNode(item ? item->data(Qt::UserRole).toInt() : NoNode);
    });

    m_properties = new QFormLayout();
    m_properties->setRowWrapPolicy(QFormLayout::WrapLongRows);
    m_properties->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    editorLayout->addLayout(m_properties);
    m_remove = new QPushButton(tr("Remove control"), contents);
    connect(m_remove, &QPushButton::clicked, this, &KeyMapEditor::removeNode);
    editorLayout->addWidget(m_remove);
    editorLayout->addStretch();
    loadScript({});
}

KeyMapEditor::~KeyMapEditor()
{
    delete m_overlay.data();
}

void KeyMapEditor::setOverlayLabelsOnly(bool enabled)
{
    m_overlay->setAttribute(Qt::WA_TransparentForMouseEvents, enabled);
    m_overlay->setAcceptDrops(!enabled);
    m_overlay->setFocusPolicy(enabled ? Qt::NoFocus : Qt::ClickFocus);
    m_overlay->update();
}

QWidget *KeyMapEditor::overlay() const
{
    return m_overlay.data();
}

bool KeyMapEditor::loadScript(const QByteArray &script, QString *error)
{
    QJsonObject document;
    if (script.isEmpty()) {
        document = { { "switchKey", "Key_Control" }, { "keyMapNodes", QJsonArray() } };
#ifdef Q_OS_WIN
        document.insert("physicalKeys", true);
#endif
    } else {
        QJsonParseError failure;
        const auto parsed = QJsonDocument::fromJson(script, &failure);
        if (!parsed.isObject()) {
            if (error) {
                *error = failure.error == QJsonParseError::NoError ? tr("A mapping must be a JSON object.") : failure.errorString();
            }
            return false;
        }
        document = parsed.object();
    }

    commitPropertyFocus();
    const bool wasModified = isModified();
    m_document = document;
    m_savedDocument = document;
    if (m_physicalKeysOption) {
        const QSignalBlocker blocker(m_physicalKeysOption);
        m_physicalKeysOption->setChecked(document.value("physicalKeys").toBool());
    }
    {
        const QSignalBlocker blocker(m_orientationOption);
        m_orientationOption->setCurrentIndex(qMax(0, m_orientationOption->findData(document.value("orientation").toString())));
    }
    m_selectedNode = NoNode;
    m_selectedStep = 0;
    refreshNodes();
    refreshProperties();
    if (m_overlay) {
        m_overlay->update();
    }
    if (wasModified) {
        emit modifiedChanged(false);
    }
    return true;
}

QByteArray KeyMapEditor::script() const
{
    return QJsonDocument(m_document).toJson();
}

QByteArray KeyMapEditor::scriptForSave() const
{
    auto document = m_document;
    // Fix the drawn size relative to the video before the editor pane closes.
    if (m_overlay && !document.contains("touchReferenceShortSide")) {
        const int shortSide = qMin(m_overlay->width(), m_overlay->height());
        if (shortSide > 0) {
            document.insert("touchReferenceShortSide", shortSide);
        }
    }
    return QJsonDocument(document).toJson();
}

void KeyMapEditor::setShowKeyLabelsDuringPlay(bool enabled)
{
    m_showKeyLabelsDuringPlay = enabled;
    const QSignalBlocker blocker(m_labelsOption);
    m_labelsOption->setChecked(enabled);
}

bool KeyMapEditor::isModified() const
{
    return m_savedDocument != m_document;
}

void KeyMapEditor::markSaved()
{
    const bool modified = isModified();
    m_savedDocument = m_document;
    if (modified) {
        emit modifiedChanged(false);
    }
}

QJsonObject KeyMapEditor::node(int index) const
{
    if (index == MouseMap) {
        return m_document.value("mouseMoveMap").toObject();
    }
    const auto nodes = m_document.value("keyMapNodes").toArray();
    return index >= 0 && index < nodes.size() ? nodes.at(index).toObject() : QJsonObject();
}

QString KeyMapEditor::nodeLabel(const QJsonObject &node) const
{
    if (node.value("fire").toBool()) return tr("Fire");
    const QString type = node.value("type").toString();
    if (type == "KMT_CLICK") {
        return tr("Tap");
    }
    if (type == "KMT_CLICK_TWICE") {
        return tr("Double tap");
    }
    if (type == "KMT_CLICK_MULTI") {
        return tr("Multiple taps");
    }
    if (type == "KMT_DRAG") {
        return tr("Swipe");
    }
    if (type == "KMT_STEER_WHEEL") {
        return tr("Joystick");
    }
    if (type == "KMT_ANDROID_KEY") {
        return tr("Android key");
    }
    return type.isEmpty() ? tr("Unknown control") : type;
}

void KeyMapEditor::setNode(int index, const QJsonObject &node)
{
    auto updated = node;
    if (qsc::isWheelZone(node.value("type").toString())) {
        const auto zones = m_document.value("keyMapNodes").toArray();
        const auto from = qsc::wheelZoneBounds(this->node(index));
        const auto to = qsc::wheelZoneBounds(node);
        const auto type = node.value("type").toString();
        double contact = 1;
        for (int i = 0; i < zones.size(); ++i) {
            const auto other = zones.at(i).toObject();
            const auto otherType = other.value("type").toString();
            if (i == index || otherType == type || !qsc::isWheelZone(otherType)) continue;
            contact = qMin(contact, qsc::wheelZoneContact(from, to, qsc::wheelZoneBounds(other)));
        }
        if (contact < 1) {
            // Keep a subpixel margin against floating-point rounding on save and reload.
            contact = qMax(0., contact - 1e-12);
            const QRectF bounds(from.topLeft() + (to.topLeft() - from.topLeft()) * contact,
                                from.bottomRight() + (to.bottomRight() - from.bottomRight()) * contact);
            writePosition(updated, "pos", bounds.center());
            auto area = updated.value("touchArea").toObject();
            area.insert("width", bounds.width());
            area.insert("height", bounds.height());
            updated.insert("touchArea", area);
        }
    }
    auto document = m_document;
    if (index == MouseMap) {
        document.insert("mouseMoveMap", node);
    } else {
        auto nodes = document.value("keyMapNodes").toArray();
        if (index < 0 || index >= nodes.size()) {
            return;
        }
        nodes.replace(index, updated);
        document.insert("keyMapNodes", nodes);
    }
    setDocument(document);
}

void KeyMapEditor::setNodeField(const QString &field, const QJsonValue &value)
{
    auto control = node(m_selectedNode);
    control.insert(field, value);
    setNode(m_selectedNode, control);
}

void KeyMapEditor::setDocument(const QJsonObject &document)
{
    const bool wasModified = isModified();
    m_document = document;
    syncSprintGap();
    if (m_overlay) {
        m_overlay->update();
    }
    if (wasModified != isModified()) {
        emit modifiedChanged(isModified());
    }
}

void KeyMapEditor::syncSprintGap()
{
    if (!m_sprintGapField || !m_overlay) return;
    const auto control = node(m_selectedNode);
    const QSize size = m_overlay->size();
    const double scale = markerScale(control);
    const double ring = qsc::JoystickGeometry::radius(size, scale);
    const double maxGap = qsc::JoystickGeometry::maxSprintGap(size, scale, readPosition(control, "centerPos").y());
    const QSignalBlocker blocker(m_sprintGapField);
    m_sprintGapField->setRange(0, maxGap * ring);
    m_sprintGapField->setValue(sprintGap(control, size) * ring);
    m_sprintGapField->setEnabled(maxGap > 0.0);
}

void KeyMapEditor::refreshNodes()
{
    const QSignalBlocker blocker(m_nodes);
    m_nodes->clear();
    const auto append = [this](const QString &label, int index, KeyMapVisual::Kind kind) {
        auto *item = new QListWidgetItem(label, m_nodes);
        item->setData(Qt::UserRole, index);
        if (kind != KeyMapVisual::Kind::Unknown) {
            const KeyMapVisual::Appearance appearance(kind);
            item->setIcon(QIcon(KeyMapVisual::pixmap(appearance, 20, m_nodes->devicePixelRatioF(),
                                                     m_nodes->palette(), m_nodes->font())));
        }
        if (index == m_selectedNode) {
            m_nodes->setCurrentItem(item);
        }
    };
    append(tr("Mapping switch key"), NoNode, KeyMapVisual::Kind::Unknown);
    if (m_document.value("mouseMoveMap").isObject()) {
        append(tr("Mouse look"), MouseMap, KeyMapVisual::Kind::MouseLook);
    }
    const auto nodes = m_document.value("keyMapNodes").toArray();
    for (int i = 0; i < nodes.size(); ++i) {
        const auto control = nodes.at(i).toObject();
        QString label = nodeLabel(control);
        const auto comment = control.value("comment").toString();
        const auto binding = shortBinding(control.value("key").toString());
        const auto detail = comment.isEmpty() ? binding : comment;
        if (!detail.isEmpty()) {
            label = tr("%1 (%2)").arg(label, detail);
        }
        const auto kind = KeyMapVisual::kindForType(control.value("fire").toBool() ? QStringLiteral("FIRE") : control.value("type").toString());
        append(label, i, kind);
    }
}

void KeyMapEditor::selectNode(int index, int step)
{
    if (m_selectedNode == index && m_selectedStep == step) {
        return;
    }
    commitPropertyFocus();
    m_selectedNode = index;
    m_selectedStep = step;
    {
        const QSignalBlocker blocker(m_nodes);
        int row = -1;
        for (int i = 0; i < m_nodes->count(); ++i) {
            if (m_nodes->item(i)->data(Qt::UserRole).toInt() == index) {
                row = i;
                break;
            }
        }
        m_nodes->setCurrentRow(row);
    }
    refreshProperties();
    if (m_overlay) {
        m_overlay->update();
    }
}

void KeyMapEditor::addCanvasTap(const QPointF &position)
{
    commitPropertyFocus();
    const auto nodes = m_document.value("keyMapNodes").toArray();
    using Kind = KeyMapVisual::Kind;
    for (int index = int(nodes.size()) - 1; index >= 0; --index) {
        const auto control = nodes.at(index).toObject();
        const auto kind = KeyMapVisual::kindForType(control.value("type").toString());
        if (kind == Kind::Unknown || kind == Kind::Joystick || KeyMapVisual::isArea(kind) || isBinding(control.value("key").toString())) {
            continue;
        }
        if (m_selectedNode != index) {
            selectNode(index);
        }
        if (m_primaryBindingRecord) {
            m_primaryBindingRecord->click();
        }
        return;
    }
    addNode(QStringLiteral("KMT_CLICK"), position);
}

void KeyMapEditor::addNode(const QString &type, const QPointF &position)
{
    commitPropertyFocus();
    auto document = m_document;
    if (type == "KMT_MOUSE_MOVE") {
        const auto mouseValue = document.value("mouseMoveMap");
        auto mouse = mouseValue.isObject() ? mouseValue.toObject() :
            QJsonObject { { "speedRatioX", 1.0 }, { "speedRatioY", 1.0 } };
        writePosition(mouse, "startPos", position);
        if (!mouseValue.isObject()) {
            mouse.insert("touchArea", QJsonObject{{"width", 0.16}, {"height", 0.16}});
        }
        document.insert("mouseMoveMap", mouse);
        m_selectedNode = MouseMap;
    } else {
        auto nodes = document.value("keyMapNodes").toArray();
        const bool fire = type == "FIRE";
        QJsonObject control { { "type", fire ? QStringLiteral("KMT_CLICK") : type } };
        if (qsc::isWheelZone(type)) {
            writePosition(control, "pos", position);
            control.insert("touchArea", QJsonObject{{"width", .24}, {"height", .24}});
            if (!qsc::placeWheelZone(nodes, control)) {
                QMessageBox::information(this, tr("Wheel zones"), tr("No space is available for this wheel zone."));
                return;
            }
        } else if (type == "KMT_STEER_WHEEL") {
            // The live converter has one steering state. Dropping another joystick moves the existing one.
            for (int i = static_cast<int>(nodes.size()) - 1; i >= 0; --i) {
                auto existing = nodes.at(i).toObject();
                if (existing.value("type").toString() == type) {
                    writePosition(existing, "centerPos", position);
                    setNode(i, existing);
                    selectNode(i);
                    return;
                }
            }
            QSet<QString> assigned;
            assigned.insert(document.value("switchKey").toString());
            assigned.insert(document.value("mouseMoveMap").toObject().value("smallEyes").toObject().value("key").toString());
            for (const auto &entry : nodes) {
                assigned.insert(entry.toObject().value("key").toString());
            }
            writePosition(control, "centerPos", position);
            control.insert("editorVisual", QJsonObject{{"followRing", true}});
            control.insert("randomTouch", true);
            for (const auto &direction : directions) {
                const QString key = QString::fromLatin1(direction.defaultKey);
                control.insert(direction.key, assigned.contains(key) ? QString() : key);
                control.insert(direction.offset, 0.1);
            }
        } else if (type == "KMT_DRAG") {
            writePosition(control, "startPos", position);
            const double step = position.y() > 0.25 ? -0.2 : 0.2;
            writePosition(control, "endPos", position + QPointF(0, step));
        } else if (type == "KMT_CLICK_MULTI") {
            QJsonObject step { { "delay", 100 } };
            writePosition(step, "pos", position);
            control.insert("clickNodes", QJsonArray { step });
            control.insert("randomTouch", true);
        } else if (fire || type == "KMT_CLICK" || type == "KMT_CLICK_TWICE") {
            control.insert("randomTouch", true);
            if (fire) {
                const QString left = QStringLiteral("LeftButton");
                bool used = document.value("switchKey").toString() == left;
                for (const auto &entry : nodes) {
                    used = used || entry.toObject().value("key").toString() == left;
                }
                control.insert("fire", true);
                control.insert("fireMotion", true);
                if (!used) control.insert("key", left);
            }
            writePosition(control, "pos", position);
            if (fire || type == "KMT_CLICK") {
                control.insert("switchMap", false);
            }
        } else if (type == "KMT_ANDROID_KEY") {
            control.insert("androidKey", 4);
            QJsonObject visual;
            writePosition(visual, "position", position);
            control.insert("editorVisual", visual);
        } else {
            return;
        }
        m_selectedNode = static_cast<int>(nodes.size());
        nodes.append(control);
        document.insert("keyMapNodes", nodes);
    }
    m_selectedStep = 0;
    setDocument(document);
    refreshNodes();
    refreshProperties();
}

void KeyMapEditor::removeNode()
{
    commitPropertyFocus();
    if (m_selectedNode == NoNode || m_removeConfirmation) {
        return;
    }
    auto *dialog = new QMessageBox(QMessageBox::Question, tr("Remove control"),
        tr("Remove the selected control from this mapping?"), QMessageBox::Yes | QMessageBox::Cancel, this);
    m_removeConfirmation = dialog;
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->button(QMessageBox::Yes)->setText(tr("Remove"));
    dialog->button(QMessageBox::Cancel)->setText(tr("Cancel"));
    dialog->setDefaultButton(QMessageBox::Cancel);
    const auto selectedNode = m_selectedNode;
    const auto document = m_document;
    connect(dialog, &QMessageBox::finished, this, [this, selectedNode, document](int choice) {
        m_removeConfirmation.clear();
        if (choice == QMessageBox::Yes && m_selectedNode == selectedNode && m_document == document) {
            removeSelectedNode();
        }
    });
    dialog->QDialog::open();
}

void KeyMapEditor::removeSelectedNode()
{
    auto document = m_document;
    if (m_selectedNode == MouseMap) {
        document.remove("mouseMoveMap");
    } else if (m_selectedNode >= 0) {
        auto nodes = document.value("keyMapNodes").toArray();
        nodes.removeAt(m_selectedNode);
        document.insert("keyMapNodes", nodes);
    } else {
        return;
    }
    m_selectedNode = NoNode;
    m_selectedStep = 0;
    setDocument(document);
    refreshNodes();
    refreshProperties();
}

QVector<KeyMapEditor::Marker> KeyMapEditor::markers() const
{
    using KeyMapVisual::Kind;
    QVector<Marker> list;
    if (m_document.value("mouseMoveMap").isObject()) {
        const auto mouse = node(MouseMap);
        const qreal scale = markerScale(mouse);
        QPointF position = readPosition(mouse, "startPos");
        const auto area = mouse.value("touchArea").toObject();
        if (!area.isEmpty() && m_overlay && !m_overlay->size().isEmpty()) {
            position = qsc::mouseLookTouchArea(position,
                QPointF(area.value("width").toDouble(), area.value("height").toDouble()), m_overlay->size()).center();
        }
        list.append({ MouseMap, Position, 0, position, { Kind::MouseLook }, scale, markerOpacity(mouse) });
        if (mouse.value("smallEyes").isObject()) {
            const auto freeLook = mouse.value("smallEyes").toObject();
            list.append({ MouseMap, FreeLook, 0, readPosition(freeLook, "pos"),
                          { Kind::FreeLook, shortBinding(freeLook.value("key").toString()) },
                          qBound(0.5, freeLook.value("editorVisual").toObject().value("scale").toDouble(scale), 2.0),
                          markerOpacity(freeLook) });
        }
    }
    const auto nodes = m_document.value("keyMapNodes").toArray();
    for (int i = 0; i < nodes.size(); ++i) {
        const auto control = nodes.at(i).toObject();
        const auto kind = KeyMapVisual::kindForType(control.value("fire").toBool() ? QStringLiteral("FIRE") : control.value("type").toString());
        const auto binding = shortBinding(control.value("key").toString());
        const qreal scale = markerScale(control);
        const qreal opacity = markerOpacity(control);
        if (kind == Kind::Swipe) {
            list.append({ i, Position, 0, readPosition(control, "startPos"), { kind, binding }, scale, opacity });
            list.append({ i, DragEnd, 0, readPosition(control, "endPos"), { Kind::SwipeEnd, tr("End") }, scale, opacity });
        } else if (kind == Kind::TimedTap) {
            const auto steps = control.value("clickNodes").toArray();
            for (int step = 0; step < steps.size(); ++step) {
                const auto label = step == 0 && !binding.isEmpty() ? tr("%1 آ· 1").arg(binding) : QString::number(step + 1);
                list.append({ i, MultiClick, step, readPosition(steps.at(step).toObject(), "pos"), { kind, label }, scale, opacity });
            }
        } else if (kind == Kind::Joystick) {
            QStringList keys;
            for (const auto &direction : directions) {
                keys.append(shortBinding(control.value(direction.key).toString()));
            }
            const QPointF center = readPosition(control, "centerPos");
            list.append({ i, Position, 0, center, { kind, QString(), keys }, scale, opacity });
            const auto sprint = control.value("sprint").toObject();
            if (sprint.value("enabled").toBool() && m_overlay && m_overlay->height() > 0) {
                const QSize video = m_overlay->size();
                const double distance = qsc::JoystickGeometry::sprintCenterDistance(video, scale, center.y(), sprintGap(control, video));
                if (distance >= qsc::JoystickGeometry::radius(video, scale) + qsc::JoystickGeometry::handleRadius(video)) {
                    const QPointF handle(center.x(), center.y() - distance / video.height());
                    const QString key = shortBinding(sprint.value("key").toString("Key_Shift"));
                    list.append({ i, SprintHandle, 0, handle, { Kind::Sprint, key }, scale, opacity });
                }
            }
        } else if (qsc::isWheelZone(control.value("type").toString())) {
            const bool zoom = control.value("type").toString() == "WHEEL_ZOOM";
            list.append({i, Position, 0, qsc::wheelZoneBounds(control).center(),
                         {zoom ? Kind::WheelZoom : Kind::WheelScroll}, scale, opacity});
        } else if (kind == Kind::Tap || kind == Kind::DoubleTap || kind == Kind::Fire) {
            list.append({ i, Position, 0, readPosition(control, "pos"), { kind, binding }, scale, opacity });
        } else if (kind == Kind::AndroidKey) {
            const auto visual = control.value("editorVisual").toObject();
            const QPointF position = visual.value("position").isObject() ? readPosition(visual, "position") : QPointF(0.5, 0.5);
            list.append({ i, Position, 0, position, { kind, binding }, scale, opacity });
        }
    }
    return list;
}

KeyMapEditor::Marker KeyMapEditor::placementMarker(const QString &type) const
{
    using KeyMapVisual::Kind;
    const auto kind = KeyMapVisual::kindForType(type);
    QStringList keys;
    if (kind == Kind::Joystick || kind == Kind::MouseLook) {
        const auto existing = markers();
        for (auto it = existing.crbegin(); it != existing.crend(); ++it) {
            if (it->appearance.kind == kind) {
                return *it;
            }
        }
        if (kind == Kind::Joystick) {
            for (const auto &direction : directions) {
                keys.append(shortBinding(QString::fromLatin1(direction.defaultKey)));
            }
        }
    }
    const QString label = kind == Kind::TimedTap ? QStringLiteral("1") : QString();
    return { NoNode, Position, 0, QPointF(), { kind, label, keys }, 1, 1 };
}

void KeyMapEditor::moveMarker(const Marker &marker, const QPointF &position)
{
    auto control = node(marker.node);
    if (marker.handle == SprintHandle) {
        if (!m_overlay || m_overlay->size().isEmpty()) {
            return;
        }
        const QSize videoSize = m_overlay->size();
        const double scale = markerScale(control);
        const double centerY = qBound(0.0, readPosition(control, "centerPos").y(), 1.0);
        const double ring = qsc::JoystickGeometry::radius(videoSize, scale);
        const double gap = qBound(0.0, ((centerY - position.y()) * videoSize.height() - ring
                                      - qsc::JoystickGeometry::handleRadius(videoSize)) / ring,
                                  qsc::JoystickGeometry::maxSprintGap(videoSize, scale, centerY));
        auto sprint = control.value("sprint").toObject();
        sprint.insert("gap", gap);
        control.insert("sprint", sprint);
    } else if (marker.handle == DragEnd) {
        writePosition(control, "endPos", position);
    } else if (marker.handle == MultiClick) {
        auto steps = control.value("clickNodes").toArray();
        if (marker.step < 0 || marker.step >= steps.size()) {
            return;
        }
        auto step = steps.at(marker.step).toObject();
        writePosition(step, "pos", position);
        steps.replace(marker.step, step);
        control.insert("clickNodes", steps);
    } else if (marker.handle == FreeLook) {
        auto freeLook = control.value("smallEyes").toObject();
        writePosition(freeLook, "pos", position);
        control.insert("smallEyes", freeLook);
    } else if (marker.appearance.kind == KeyMapVisual::Kind::AndroidKey) {
        auto visual = control.value("editorVisual").toObject();
        writePosition(visual, "position", position);
        control.insert("editorVisual", visual);
    } else {
        const auto type = control.value("type").toString();
        const char *field = "pos";
        if (marker.node == MouseMap || type == "KMT_DRAG") {
            field = "startPos";
        } else if (type == "KMT_STEER_WHEEL") {
            field = "centerPos";
        }
        writePosition(control, field, position);
    }
    setNode(marker.node, control);
}
