#include "keymapeditor.h"
#include "../QtScrcpyCore/include/keymapjoystickgeometry.h"

#include <QApplication>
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
        for (int i = 1; i < markers.size(); ++i) {
            const auto &from = markers.at(i - 1);
            const auto &to = markers.at(i);
            if (from.node == to.node && (to.handle == KeyMapEditor::DragEnd || to.handle == KeyMapEditor::MultiClick
                                        || to.handle == KeyMapEditor::FreeLook)) {
                painter.setPen(QPen(colors.color(QPalette::Highlight), 2, Qt::DashLine));
                painter.setOpacity(to.opacity);
                painter.drawLine(pixelPosition(from.position), pixelPosition(to.position));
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
            if (marker.handle == KeyMapEditor::SprintHandle && i > 0) {
                // The handle follows the joystick, so draw its tether above the joystick fill.
                painter.save();
                painter.setRenderHint(QPainter::Antialiasing);
                painter.setOpacity(marker.opacity);
                painter.setPen(QPen(colors.color(QPalette::Highlight), 2, Qt::SolidLine, Qt::RoundCap));
                painter.drawLine(pixelPosition(markers.at(i - 1).position), pixelPosition(marker.position));
                painter.restore();
            }
            const qreal progress = m_placement.state() == QAbstractAnimation::Running && marker.node == m_placedNode
                ? m_placement.currentValue().toReal() : 1;
            KeyMapVisual::paint(painter, pixelPosition(marker.position), markerSize(marker) * (0.88 + 0.12 * progress),
                                marker.appearance, colors, selected, marker.opacity * (0.8 + 0.2 * progress));
            if (marker.handle == KeyMapEditor::Position || (marker.handle == KeyMapEditor::MultiClick && marker.step == 0)) {
                const QRectF button = removeButtonBounds(marker);
                painter.save();
                painter.setOpacity(1.0);
                painter.setPen(colors.color(QPalette::HighlightedText));
                painter.setBrush(colors.color(QPalette::Highlight));
                painter.drawEllipse(button);
                painter.drawText(button, Qt::AlignCenter, QStringLiteral("×"));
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
        for (auto it = markers.crbegin(); it != markers.crend(); ++it) {
            if ((it->handle == KeyMapEditor::Position || (it->handle == KeyMapEditor::MultiClick && it->step == 0))
                && removeButtonBounds(*it).contains(pos)) {
                m_dragging = false;
                m_editor->selectNode(it->node, it->step);
                m_editor->removeNode();
                return;
            }
        }
        for (auto it = markers.crbegin(); it != markers.crend(); ++it) {
            if (KeyMapVisual::contains(it->appearance.kind, pixelPosition(it->position), markerSize(*it), pos)) {
                if (it->handle == KeyMapEditor::SprintHandle) {
                    const QPointF center = pixelPosition(KeyMapEditor::readPosition(m_editor->node(it->node), "centerPos"));
                    if (QLineF(pos, center).length() < QLineF(pos, pixelPosition(it->position)).length()) {
                        continue;
                    }
                }
                m_marker = *it;
                m_dragOffset = pos - pixelPosition(it->position);
                m_dragging = true;
                m_editor->selectNode(it->node, it->step);
                return;
            }
        }
        m_editor->addNode(QStringLiteral("KMT_CLICK"), normalPosition(pos));
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        event->accept();
        if (m_dragging && (event->buttons() & Qt::LeftButton)) {
            m_editor->moveMarker(m_marker, normalPosition(mousePosition(event) - m_dragOffset));
        }
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        m_dragging = false;
        event->accept();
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
    }

    void hideEvent(QHideEvent *event) override
    {
        m_showDropTarget = false;
        m_dragging = false;
        m_placement.stop();
        QWidget::hideEvent(event);
    }

    void resizeEvent(QResizeEvent *event) override
    {
        QWidget::resizeEvent(event);
        m_editor->syncSprintGap();
    }

private:
    QRectF removeButtonBounds(const KeyMapEditor::Marker &marker) const
    {
        const QPointF center = pixelPosition(marker.position);
        const qreal offset = markerSize(marker) * 0.5;
        constexpr qreal size = 16.0;
        return QRectF(qBound(0.0, center.x() + offset - size, qMax(0.0, width() - size)),
                      qBound(0.0, center.y() - offset, qMax(0.0, height() - size)), size, size);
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

    qreal markerSize(const KeyMapEditor::Marker &marker) const
    {
        return KeyMapVisual::diameter(marker.appearance.kind, size(), marker.scale);
    }

    KeyMapEditor *m_editor;
    KeyMapEditor::Marker m_marker {};
    QPointF m_dragOffset;
    bool m_dragging = false;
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
        { "KMT_CLICK", tr("Tap") },
        { "KMT_CLICK_TWICE", tr("Double tap") },
        { "KMT_CLICK_MULTI", tr("Multiple taps") }, { "KMT_DRAG", tr("Swipe") },
        { "KMT_STEER_WHEEL", tr("Joystick") }, { "KMT_MOUSE_MOVE", tr("Mouse look") },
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
        document = { { "switchKey", "Key_QuoteLeft" }, { "keyMapNodes", QJsonArray() } };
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
    auto document = m_document;
    if (index == MouseMap) {
        document.insert("mouseMoveMap", node);
    } else {
        auto nodes = document.value("keyMapNodes").toArray();
        if (index < 0 || index >= nodes.size()) {
            return;
        }
        nodes.replace(index, node);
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
        const auto kind = KeyMapVisual::kindForType(control.value("type").toString());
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

void KeyMapEditor::addNode(const QString &type, const QPointF &position)
{
    commitPropertyFocus();
    auto document = m_document;
    if (type == "KMT_MOUSE_MOVE") {
        const auto mouseValue = document.value("mouseMoveMap");
        auto mouse = mouseValue.isObject() ? mouseValue.toObject() :
            QJsonObject { { "speedRatioX", 1.0 }, { "speedRatioY", 1.0 } };
        writePosition(mouse, "startPos", position);
        document.insert("mouseMoveMap", mouse);
        m_selectedNode = MouseMap;
    } else {
        auto nodes = document.value("keyMapNodes").toArray();
        QJsonObject control { { "type", type } };
        if (type == "KMT_STEER_WHEEL") {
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
        } else if (type == "KMT_CLICK" || type == "KMT_CLICK_TWICE") {
            writePosition(control, "pos", position);
            if (type == "KMT_CLICK") {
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
        list.append({ MouseMap, Position, 0, readPosition(mouse, "startPos"),
                      { Kind::MouseLook }, scale, markerOpacity(mouse) });
        if (mouse.value("smallEyes").isObject()) {
            const auto freeLook = mouse.value("smallEyes").toObject();
            list.append({ MouseMap, FreeLook, 0, readPosition(freeLook, "pos"),
                          { Kind::FreeLook, shortBinding(freeLook.value("key").toString()) },
                          scale, markerOpacity(freeLook) });
        }
    }
    const auto nodes = m_document.value("keyMapNodes").toArray();
    for (int i = 0; i < nodes.size(); ++i) {
        const auto control = nodes.at(i).toObject();
        const auto kind = KeyMapVisual::kindForType(control.value("type").toString());
        const auto binding = shortBinding(control.value("key").toString());
        const qreal scale = markerScale(control);
        const qreal opacity = markerOpacity(control);
        if (kind == Kind::Swipe) {
            list.append({ i, Position, 0, readPosition(control, "startPos"), { kind, binding }, scale, opacity });
            list.append({ i, DragEnd, 0, readPosition(control, "endPos"), { Kind::SwipeEnd, tr("End") }, scale, opacity });
        } else if (kind == Kind::TimedTap) {
            const auto steps = control.value("clickNodes").toArray();
            for (int step = 0; step < steps.size(); ++step) {
                const auto label = step == 0 && !binding.isEmpty() ? tr("%1 · 1").arg(binding) : QString::number(step + 1);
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
        } else if (kind == Kind::Tap || kind == Kind::DoubleTap) {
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
