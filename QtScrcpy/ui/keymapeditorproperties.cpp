#include "keymapeditor.h"
#include "../QtScrcpyCore/include/keymapwheelzone.h"
#include "../QtScrcpyCore/include/keymapjoystickgeometry.h"
#include "../QtScrcpyCore/include/keymapphysicalkey.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCompleter>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMetaEnum>
#include <QPushButton>
#include <QSlider>
#include <QStringList>

#include <cmath>
#include <limits>

namespace
{
constexpr int maxMultiClickSteps = 50;
constexpr int maxDelay = std::numeric_limits<int>::max();

int opacityPercent(const QJsonObject &control)
{
    return qRound(qBound<qreal>(0.1, control.value("opacity").toDouble(1.0), 1.0) * 100);
}

const QMetaEnum keyNames = QMetaEnum::fromType<Qt::Key>();
const QMetaEnum buttonNames = QMetaEnum::fromType<Qt::MouseButtons>();

int keyValue(const QString &binding)
{
    return keyNames.keyToValue(binding.toLatin1().constData());
}

class BindingField : public QLineEdit
{
public:
    BindingField(const QString &value, bool physical, QWidget *parent) : QLineEdit(value, parent), m_physical(physical)
    {
        QStringList names;
        for (int i = 0; i < keyNames.keyCount(); ++i) {
            names.append(QString::fromLatin1(keyNames.key(i)));
        }
        for (int i = 0; i < buttonNames.keyCount(); ++i) {
            if (buttonNames.value(i) > 0) {
                names.append(QString::fromLatin1(buttonNames.key(i)));
            }
        }
        names.sort();
        auto *completion = new QCompleter(names, this);
        completion->setCaseSensitivity(Qt::CaseInsensitive);
        setCompleter(completion);
    }

    void record()
    {
        m_recording = true;
        setFocus();
        selectAll();
    }

protected:
    bool event(QEvent *event) override
    {
        if (m_recording && event->type() == QEvent::ShortcutOverride) {
            event->accept();
            return true;
        }
        if (m_recording && event->type() == QEvent::KeyPress) {
            auto *key = static_cast<QKeyEvent *>(event);
            if (!key->isAutoRepeat() && key->key() != Qt::Key_Escape) {
                const char *name = keyNames.valueToKey(m_physical ? qsc::physicalKey(*key) : key->key());
                if (name) {
                    setText(QString::fromLatin1(name));
                }
            }
            finishRecording();
            return true;
        }
        return QLineEdit::event(event);
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (!m_recording) {
            QLineEdit::mousePressEvent(event);
            return;
        }

        const char *name = buttonNames.valueToKey(event->button());
        if (name) {
            setText(QString::fromLatin1(name));
        }
        finishRecording();
    }

    void focusOutEvent(QFocusEvent *event) override
    {
        m_recording = false;
        QLineEdit::focusOutEvent(event);
    }

private:
    void finishRecording()
    {
        m_recording = false;
        deselect();
        emit editingFinished();
    }

    bool m_physical;
    bool m_recording = false;
};
}

bool KeyMapEditor::isBinding(const QString &binding)
{
    if (binding.isEmpty()) {
        return false;
    }
    const int key = keyValue(binding);
    return (key != -1 && key != Qt::Key_unknown)
           || buttonNames.keyToValue(binding.toLatin1().constData()) > 0;
}

void KeyMapEditor::commitPropertyFocus()
{
    auto *field = QApplication::focusWidget();
    if (field && isAncestorOf(field) && (qobject_cast<QLineEdit *>(field) || qobject_cast<QDoubleSpinBox *>(field))) {
        field->clearFocus();
    }
}

void KeyMapEditor::refreshProperties()
{
    m_primaryBindingRecord = nullptr;
    m_sprintGapField.clear();
    m_markerSizeField.clear();
    m_freeLookSizeField.clear();
    while (m_properties->rowCount() > 0) {
        const auto row = m_properties->takeRow(0);
        for (auto *item : { row.labelItem, row.fieldItem }) {
            if (!item) {
                continue;
            }
            if (auto *widget = item->widget()) {
                disconnect(widget, nullptr, this, nullptr);
                for (auto *child : widget->findChildren<QObject *>()) {
                    disconnect(child, nullptr, this, nullptr);
                }
                widget->hide();
                widget->deleteLater();
            }
            delete item;
        }
    }

    m_remove->setEnabled(m_selectedNode != NoNode);
    if (m_selectedNode == NoNode) {
        addKeyField(tr("Mapping switch key"), m_document.value("switchKey").toString(), [this](const QJsonValue &value) {
            auto document = m_document;
            document.insert("switchKey", value);
            setDocument(document);
        });
        return;
    }

    const auto control = node(m_selectedNode);
    if (qsc::isWheelZone(control.value("type").toString())) {
        auto *strength = new QSlider(Qt::Horizontal, this);
        strength->setRange(5, 80);
        strength->setValue(control.value("strength").toInt(25));
        m_properties->addRow(tr("Wheel gesture distance (%)"), strength);
        connect(strength, &QSlider::valueChanged, this, [this](int value) { setNodeField("strength", value); });
        return;
    }
    if (m_selectedNode == MouseMap || KeyMapVisual::kindForType(control.value("type").toString()) != KeyMapVisual::Kind::Unknown) {
        if (m_selectedNode != MouseMap || !control.value("touchArea").isObject()) {
            m_markerSizeField = addMarkerSizeField(tr("Marker size (%)"), markerScale(control), "keyMapMarkerSize",
                [this](const QJsonValue &value) {
                    auto control = node(m_selectedNode);
                    auto eye = control.value("smallEyes").toObject();
                    auto eyeVisual = eye.value("editorVisual").toObject();
                    if (m_selectedNode == MouseMap && !eye.isEmpty() && !eyeVisual.value("scale").isDouble()) {
                        // Keep the legacy eye radius when the mouse marker is resized independently.
                        eyeVisual.insert("scale", markerScale(control));
                        eye.insert("editorVisual", eyeVisual);
                        control.insert("smallEyes", eye);
                    }
                    auto visual = control.value("editorVisual").toObject();
                    visual.insert("scale", value);
                    control.insert("editorVisual", visual);
                    setNode(m_selectedNode, control);
                });
        }
        addNumberField(tr("Marker opacity (%)"), opacityPercent(control), 10, 100, 0,
                       [this](const QJsonValue &value) {
                           setNodeField("opacity", value.toDouble() / 100);
                       }, "keyMapMarkerOpacity");
    }
    if (m_selectedNode == MouseMap) {
        addMouseFields(control);
        return;
    }

    auto *comment = new QLineEdit(control.value("comment").toString(), this);
    m_properties->addRow(tr("Comment"), comment);
    connect(comment, &QLineEdit::textEdited, this, [this](const QString &value) {
        setNodeField("comment", value);
        refreshNodes();
    });

    const auto type = control.value("type").toString();
    if (type == "KMT_STEER_WHEEL") {
        addJoystickFields(control);
        return;
    }

    if (type != "KMT_CLICK" && type != "KMT_CLICK_TWICE" && type != "KMT_CLICK_MULTI"
        && type != "KMT_DRAG" && type != "KMT_ANDROID_KEY") {
        return;
    }

    addKeyField(tr("Binding"), control.value("key").toString(), [this](const QJsonValue &value) {
        setNodeField("key", value);
        refreshNodes();
    });

    if (type == "KMT_CLICK" || type == "KMT_CLICK_TWICE" || type == "KMT_CLICK_MULTI") {
        addCheckField(tr("Random touch inside marker"), control.value("randomTouch").toBool(), [this](const QJsonValue &value) {
            setNodeField("randomTouch", value);
        });
        auto *hint = new QLabel(tr("Place the entire marker over the game button. Random touches in an overlapping area may activate adjacent controls."), this);
        hint->setWordWrap(true);
        m_properties->addRow(hint);
    }
    if (control.value("fire").toBool()) {
        addCheckField(tr("Move touch while firing"), control.value("fireMotion").toBool(), [this](const QJsonValue &value) {
            setNodeField("fireMotion", value);
        });
        auto *hint = new QLabel(tr("Touch movement may change aim or drag the game button. Turn it off to hold the initial touch position."), this);
        hint->setWordWrap(true);
        m_properties->addRow(hint);
    }
    if (type == "KMT_CLICK") {
        addCheckField(tr("Toggle mouse look"), control.value("switchMap").toBool(), [this](const QJsonValue &value) {
            setNodeField("switchMap", value);
        });
    }
    if (type == "KMT_CLICK" || type == "KMT_CLICK_TWICE" || type == "KMT_ANDROID_KEY") {
        addNumberField(tr("Android key code"), control.value("androidKey").toDouble(), 0, maxDelay, 0, [this](const QJsonValue &value) {
            setNodeField("androidKey", value);
        });
    } else if (type == "KMT_DRAG") {
        addNumberField(tr("Swipe speed"), control.value("dragSpeed").toDouble(1.0), 0, 1, 3, [this](const QJsonValue &value) {
            setNodeField("dragSpeed", value);
        });
        addNumberField(tr("Start delay (ms)"), control.value("startDelay").toDouble(), 0, maxDelay, 0, [this](const QJsonValue &value) {
            setNodeField("startDelay", value);
        });
    } else if (type == "KMT_CLICK_MULTI") {
        addMultiClickFields(control.value("clickNodes").toArray());
    }
}

void KeyMapEditor::addKeyField(const QString &label, const QString &value, const FieldChange &changed)
{
    auto *field = new BindingField(value, m_document.value("physicalKeys").toBool(), this);
    field->setAccessibleName(label);
    auto *record = new QPushButton(tr("Record"), this);
    record->setAccessibleName(tr("Record %1").arg(label));
    if (label == tr("Binding")) {
        record->setObjectName(QStringLiteral("keyMapPrimaryBindingRecord"));
        m_primaryBindingRecord = record;
        connect(record, &QPushButton::clicked, this, [this, field] {
            field->setProperty("recordingKeyMapBinding", true);
            overlay()->update();
        });
        connect(field, &QLineEdit::editingFinished, this, [this, field] {
            field->setProperty("recordingKeyMapBinding", false);
            overlay()->update();
        });
    }
    record->setToolTip(tr("Press a key, or click the binding field with a mouse button."));
    connect(record, &QPushButton::clicked, field, &BindingField::record);
    QString lastValue = value;
    connect(field, &QLineEdit::textChanged, this, [changed, lastValue](const QString &value) mutable {
        const auto binding = value.trimmed();
        if (binding != lastValue) {
            lastValue = binding;
            changed(binding);
        }
    });
    auto *row = new QWidget(this);
    auto *layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(field, 1);
    layout->addWidget(record);
    m_properties->addRow(label, row);
}

void KeyMapEditor::addNumberField(const QString &label, double value, double minimum, double maximum, int decimals,
                                 const FieldChange &changed, const char *objectName)
{
    auto *field = new QDoubleSpinBox(this);
    if (objectName) {
        field->setObjectName(QString::fromLatin1(objectName));
    }
    field->setDecimals(decimals);
    field->setRange(minimum, maximum);
    field->setSingleStep(decimals == 0 ? 1.0 : decimals == 2 ? 0.1 : 0.01);
    field->setValue(value);
    connect(field, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [changed](double value) {
        changed(value);
    });
    m_properties->addRow(label, field);
}

QDoubleSpinBox *KeyMapEditor::addMarkerSizeField(const QString &label, double scale, const char *objectName,
                                                 const FieldChange &changed)
{
    auto *row = new QWidget(this);
    auto *layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    auto *slider = new QSlider(Qt::Horizontal, row);
    auto *field = new QDoubleSpinBox(row);
    slider->setAccessibleName(label);
    field->setObjectName(QString::fromLatin1(objectName));
    slider->setObjectName(field->objectName() + QStringLiteral("Slider"));
    field->setDecimals(0);
    field->setRange(50, 200);
    field->setValue(qRound(scale * 100));
    slider->setRange(int(field->minimum()), int(field->maximum()));
    slider->setPageStep(5);
    slider->setValue(qRound(field->value()));
    layout->addWidget(slider, 1);
    layout->addWidget(field);
    m_properties->addRow(label, row);

    connect(slider, &QSlider::valueChanged, field, &QDoubleSpinBox::setValue);
    connect(field, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [slider, changed](double value) {
        slider->setValue(qRound(value));
        changed(value / 100);
    });
    return field;
}

void KeyMapEditor::addCheckField(const QString &label, bool value, const FieldChange &changed)
{
    auto *field = new QCheckBox(label, this);
    field->setChecked(value);
    connect(field, &QCheckBox::toggled, this, [changed](bool checked) {
        changed(checked);
    });
    m_properties->addRow(field);
}

void KeyMapEditor::addMultiClickFields(const QJsonArray &steps)
{
    auto *list = new QComboBox(this);
    for (int i = 0; i < steps.size(); ++i) {
        list->addItem(tr("Tap %1").arg(i + 1));
    }
    list->setCurrentIndex(steps.isEmpty() ? -1 : m_selectedStep);
    m_properties->addRow(tr("Selected tap"), list);
    connect(list, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int index) {
        if (index >= 0) {
            selectNode(m_selectedNode, index);
        }
    });

    if (!steps.isEmpty() && m_selectedStep < steps.size()) {
        const auto step = steps.at(m_selectedStep).toObject();
        addNumberField(tr("Tap delay (ms)"), step.value("delay").toDouble(), 0, maxDelay, 0, [this](const QJsonValue &value) {
            auto current = node(m_selectedNode).value("clickNodes").toArray();
            auto step = current.at(m_selectedStep).toObject();
            step.insert("delay", value);
            current.replace(m_selectedStep, step);
            setNodeField("clickNodes", current);
        });
    }

    auto *add = new QPushButton(tr("Add tap"), this);
    add->setEnabled(steps.size() < maxMultiClickSteps);
    m_properties->addRow(add);
    connect(add, &QPushButton::clicked, this, [this]() {
        auto updated = node(m_selectedNode).value("clickNodes").toArray();
        const QPointF previous = updated.isEmpty() ? QPointF(0.5, 0.5) : readPosition(updated.last().toObject(), "pos");
        QJsonObject next { { "delay", 100 } };
        const double offset = previous.x() > 0.92 ? -0.08 : 0.08;
        writePosition(next, "pos", QPointF(previous.x() + offset, previous.y()));
        updated.append(next);
        setNodeField("clickNodes", updated);
        selectNode(m_selectedNode, static_cast<int>(updated.size()) - 1);
    });

    auto *remove = new QPushButton(tr("Remove tap"), this);
    remove->setEnabled(steps.size() > 1);
    m_properties->addRow(remove);
    connect(remove, &QPushButton::clicked, this, [this]() {
        auto updated = node(m_selectedNode).value("clickNodes").toArray();
        updated.removeAt(m_selectedStep);
        m_selectedStep = qMin(m_selectedStep, static_cast<int>(updated.size()) - 1);
        setNodeField("clickNodes", updated);
        refreshProperties();
    });
}

void KeyMapEditor::addMouseFields(const QJsonObject &control)
{
    addCheckField(tr("Random mouse-look start area"), control.value("touchArea").isObject(), [this](const QJsonValue &value) {
        auto mouse = node(MouseMap);
        if (value.toBool()) {
            mouse.insert("touchArea", QJsonObject{{"width", 0.16}, {"height", 0.16}});
        } else {
            mouse.remove("touchArea");
        }
        setNode(MouseMap, mouse);
        refreshProperties();
    });
    auto *hint = new QLabel(tr("Drag the rectangle edges to resize the touch start area."), this);
    hint->setWordWrap(true);
    m_properties->addRow(hint);
    const auto legacy = control.value("speedRatio");
    addNumberField(tr("Horizontal speed ratio"), control.value("speedRatioX").toDouble(legacy.toDouble(1.0)), 0.001, maxDelay, 3,
                   [this](const QJsonValue &value) { setNodeField("speedRatioX", value); });
    addNumberField(tr("Vertical speed ratio"), control.value("speedRatioY").toDouble(legacy.isDouble() ? legacy.toDouble() / 2.25 : 1.0), 0.001, maxDelay, 3,
                   [this](const QJsonValue &value) { setNodeField("speedRatioY", value); });

    const auto freeLook = control.value("smallEyes").toObject();
    addCheckField(tr("Enable free look"), control.value("smallEyes").isObject(), [this](const QJsonValue &value) {
        auto mouse = node(MouseMap);
        if (value.toBool()) {
            QJsonObject freeLook { { "type", "KMT_CLICK" }, { "key", "Key_Alt" }, { "switchMap", false }, { "randomTouch", true } };
            const QPointF start = readPosition(mouse, "startPos");
            const double offset = start.x() > 0.84 ? -0.16 : 0.16;
            writePosition(freeLook, "pos", start + QPointF(offset, 0));
            freeLook.insert("editorVisual", QJsonObject{{"scale", 1.0}});
            mouse.insert("smallEyes", freeLook);
        } else {
            mouse.remove("smallEyes");
        }
        setNode(MouseMap, mouse);
        refreshProperties();
    });

    if (control.value("smallEyes").isObject()) {
        const double scale = freeLook.value("editorVisual").toObject().value("scale").toDouble(markerScale(control));
        m_freeLookSizeField = addMarkerSizeField(tr("Free look size (%)"), scale, "keyMapFreeLookSize",
            [this](const QJsonValue &value) {
                auto eye = node(MouseMap).value("smallEyes").toObject();
                auto visual = eye.value("editorVisual").toObject();
                visual.insert("scale", value);
                eye.insert("editorVisual", visual);
                setNodeField("smallEyes", eye);
            });
        addCheckField(tr("Random free-look start"), freeLook.value("randomTouch").toBool(), [this](const QJsonValue &value) {
            auto updated = node(MouseMap).value("smallEyes").toObject();
            updated.insert("randomTouch", value);
            setNodeField("smallEyes", updated);
        });
        addKeyField(tr("Free look binding"), freeLook.value("key").toString(), [this](const QJsonValue &value) {
            auto freeLook = node(MouseMap).value("smallEyes").toObject();
            freeLook.insert("key", value);
            setNodeField("smallEyes", freeLook);
        });
        addNumberField(tr("Free look opacity (%)"), opacityPercent(freeLook), 10, 100, 0,
                       [this](const QJsonValue &value) {
                           auto freeLook = node(MouseMap).value("smallEyes").toObject();
                           freeLook.insert("opacity", value.toDouble() / 100);
                           setNodeField("smallEyes", freeLook);
                       }, "keyMapFreeLookOpacity");
    }
}

void KeyMapEditor::addJoystickFields(const QJsonObject &control)
{
    addCheckField(tr("Move and sprint while the pointer is visible"),
                  control.value("activeWithPointer").toBool(), [this](const QJsonValue &value) {
        setNodeField("activeWithPointer", value);
    });
    const auto sprint = control.value("sprint").toObject();
    const bool enabled = sprint.value("enabled").toBool();
    const bool randomTouch = control.value("randomTouch").toBool();
    const bool followRing = randomTouch || control.value("editorVisual").toObject().value("followRing").toBool();
    addCheckField(tr("Vary joystick touch path"), randomTouch, [this](const QJsonValue &value) {
        setNodeField("randomTouch", value);
        refreshProperties();
    });
    if (!enabled && !randomTouch) {
        addCheckField(tr("Walk to joystick edge"), followRing, [this](const QJsonValue &value) {
            auto visual = node(m_selectedNode).value("editorVisual").toObject();
            visual.insert("followRing", value);
            setNodeField("editorVisual", visual);
            refreshProperties();
        });
    }
    for (const auto &direction : directions) {
        const QString key = QString::fromLatin1(direction.key);
        const QString offset = QString::fromLatin1(direction.offset);
        const auto label = tr(direction.label);
        addKeyField(tr("%1 binding").arg(label), control.value(key).toString(),
                    [this, key](const QJsonValue &value) { setNodeField(key, value); });
        if (!enabled && !followRing) {
            addNumberField(tr("%1 distance").arg(label), control.value(offset).toDouble(), 0, 1, 5,
                           [this, offset](const QJsonValue &value) { setNodeField(offset, value); });
        }
    }

    addCheckField(tr("Hold to sprint"), enabled, [this](const QJsonValue &value) {
        auto sprint = node(m_selectedNode).value("sprint").toObject();
        sprint.insert("enabled", value);
        if (value.toBool()) {
            if (!sprint.contains("key")) {
                sprint.insert("key", "Key_Shift");
            }
            if (!sprint.contains("gap") && !sprint.contains("multiplier") && !sprint.contains("radiusFraction")) {
                sprint.insert("gap", 0.5);
            }
        }
        setNodeField("sprint", sprint);
        refreshProperties();
    });

    if (enabled) {
        addKeyField(tr("Sprint binding"), sprint.value("key").toString("Key_Shift"), [this](const QJsonValue &value) {
            auto updated = node(m_selectedNode).value("sprint").toObject();
            updated.insert("key", value);
            setNodeField("sprint", updated);
        });
        auto *gap = new QDoubleSpinBox(this);
        gap->setObjectName(QStringLiteral("keyMapSprintGap"));
        gap->setDecimals(1);
        gap->setSingleStep(1.0);
        m_properties->addRow(tr("Sprint gap (px)"), gap);
        m_sprintGapField = gap;
        syncSprintGap();
        connect(gap, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this](double pixels) {
            if (!overlay()) return;
            const auto control = node(m_selectedNode);
            const double ring = qsc::JoystickGeometry::radius(overlay()->size(), markerScale(control));
            if (ring <= 0.0) return;
            auto updated = control.value("sprint").toObject();
            updated.insert("gap", pixels / ring);
            setNodeField("sprint", updated);
        });
        auto *hint = new QLabel(tr("Drag the sprint handle or enter the gap in preview pixels."), this);
        hint->setWordWrap(true);
        m_properties->addRow(hint);
    }
}

bool KeyMapEditor::validate(QString *error) const
{
    return validateDocument(m_document, error);
}

bool KeyMapEditor::validateDocument(const QJsonObject &document, QString *error)
{
    const auto fail = [error](const QString &message) {
        if (error) {
            *error = message;
        }
        return false;
    };
    const auto switchKey = document.value("switchKey").toString();
    if (!isBinding(switchKey)) {
        return fail(tr("Set a valid mapping switch key."));
    }

    const auto mouse = document.value("mouseMoveMap").toObject();
    if (mouse.value("smallEyes").isObject() && !isBinding(mouse.value("smallEyes").toObject().value("key").toString())) {
        return fail(tr("Set a valid free look binding."));
    }

    const auto nodes = document.value("keyMapNodes").toArray();
    for (int i = 0; i < nodes.size(); ++i) {
        const auto control = nodes.at(i).toObject();
        const auto type = control.value("type").toString();
        if (qsc::isWheelZone(type)) {
            if (qsc::wheelZoneConflict(nodes, control, i)) return fail(tr("Scroll and zoom zones cannot overlap."));
            continue;
        }
        if (type == "KMT_STEER_WHEEL") {
            const auto sprint = control.value("sprint").toObject();
            const bool sprintEnabled = sprint.value("enabled").toBool();
            const auto sprintKey = sprint.value("key").toString("Key_Shift");
            const int sprintValue = keyValue(sprintKey);
            for (const auto &direction : directions) {
                const auto key = control.value(direction.key).toString();
                if (!isBinding(key)) {
                    return fail(tr("Set a valid %1 binding on joystick %2.").arg(tr(direction.label)).arg(i + 1));
                }
                if (sprintEnabled && sprintValue == keyValue(key)) {
                    return fail(tr("The sprint key must differ from the joystick direction keys."));
                }
            }
            if (sprintEnabled) {
                if ((sprint.contains("key") && !sprint.value("key").isString())
                    || sprintValue == -1 || sprintValue == Qt::Key_unknown || sprintValue == keyValue(switchKey)) {
                    return fail(tr("Set a sprint keyboard binding that differs from the mapping switch key."));
                }
                if (sprint.contains("gap")) {
                    const double gap = sprint.value("gap").toDouble(-1.0);
                    if (!std::isfinite(gap) || gap < 0.0) {
                        return fail(tr("The sprint gap must be zero or greater."));
                    }
                } else if (sprint.contains("radiusFraction")) {
                    const double fraction = sprint.value("radiusFraction").toDouble(-1.0);
                    if (!std::isfinite(fraction) || fraction < 0.0 || fraction > 1.0) {
                        return fail(tr("The sprint handle must be within the joystick radius."));
                    }
                } else {
                    const double multiplier = sprint.value("multiplier").toDouble(1.8);
                    if ((sprint.contains("multiplier") && !sprint.value("multiplier").isDouble())
                        || !std::isfinite(multiplier) || multiplier <= 1) {
                        return fail(tr("The sprint distance multiplier must be greater than 1."));
                    }
                }
            }
        } else if (type == "KMT_CLICK" || type == "KMT_CLICK_TWICE" || type == "KMT_CLICK_MULTI"
                   || type == "KMT_DRAG" || type == "KMT_ANDROID_KEY") {
            if (!isBinding(control.value("key").toString())) {
                return fail(tr("Set a valid binding on control %1.").arg(i + 1));
            }
            if (type == "KMT_CLICK_MULTI" && control.value("clickNodes").toArray().isEmpty()) {
                return fail(tr("Add at least one tap to control %1.").arg(i + 1));
            }
        }
    }
    return true;
}
