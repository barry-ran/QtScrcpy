#ifndef KEYMAPEDITOR_H
#define KEYMAPEDITOR_H

#include <QJsonObject>
#include <QPointF>
#include <QPointer>
#include <QVector>
#include <QWidget>

#include <array>
#include <functional>

#include "keymapvisual.h"

class QDoubleSpinBox;
class QFormLayout;
class QListWidget;
class QPushButton;
class KeyMapOverlay;

class KeyMapEditor : public QWidget
{
    Q_OBJECT

public:
    KeyMapEditor(QWidget *panelParent, QWidget *overlayParent);
    ~KeyMapEditor() override;

    QWidget *overlay() const;
    void setOverlayLabelsOnly(bool enabled);
    bool loadScript(const QByteArray &script, QString *error = nullptr);
    QByteArray script() const;
    bool validate(QString *error = nullptr) const;
    bool isModified() const;
    void markSaved();

signals:
    void modifiedChanged(bool modified);

private:
    friend class KeyMapOverlay;

    enum NodeIndex { NoNode = -2, MouseMap = -1 };
    enum Handle { Position, DragEnd, MultiClick, FreeLook, SprintHandle };

    struct Marker
    {
        int node;
        Handle handle;
        int step;
        QPointF position;
        KeyMapVisual::Appearance appearance;
        qreal scale;
        qreal opacity;
    };

    struct Direction
    {
        const char *key;
        const char *offset;
        const char *defaultKey;
        const char *label;
    };

    static const std::array<Direction, 4> directions;
    static QPointF readPosition(const QJsonObject &node, const QString &field);
    static void writePosition(QJsonObject &node, const QString &field, const QPointF &position);
    static qreal markerScale(const QJsonObject &node);
    static qreal sprintGap(const QJsonObject &node, const QSize &videoSize);

    using FieldChange = std::function<void(const QJsonValue &)>;

    QJsonObject node(int index) const;
    QString nodeLabel(const QJsonObject &node) const;
    void setNode(int index, const QJsonObject &node);
    void setNodeField(const QString &field, const QJsonValue &value);
    void setDocument(const QJsonObject &document);
    void refreshNodes();
    void refreshProperties();
    void commitPropertyFocus();
    void selectNode(int index, int step = 0);
    void addNode(const QString &type, const QPointF &position);
    void removeNode();
    QVector<Marker> markers() const;
    Marker placementMarker(const QString &type) const;
    void syncSprintGap();
    void moveMarker(const Marker &marker, const QPointF &position);

    void addKeyField(const QString &label, const QString &value, const FieldChange &changed);
    void addNumberField(const QString &label, double value, double minimum, double maximum, int decimals,
                        const FieldChange &changed, const char *objectName = nullptr);
    void addCheckField(const QString &label, bool value, const FieldChange &changed);
    void addMultiClickFields(const QJsonArray &steps);
    void addMouseFields(const QJsonObject &node);
    void addJoystickFields(const QJsonObject &node);

    QJsonObject m_document;
    QJsonObject m_savedDocument;
    QPointer<KeyMapOverlay> m_overlay;
    QListWidget *m_nodes;
    QFormLayout *m_properties;
    QPushButton *m_remove;
    QPointer<QPushButton> m_primaryBindingRecord;
    QPointer<QDoubleSpinBox> m_sprintGapField;
    int m_selectedNode = NoNode;
    int m_selectedStep = 0;
};

#endif // KEYMAPEDITOR_H
