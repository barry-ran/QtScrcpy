#include "videoform.h"
#include "../util/keymaporientation.h"

#include <QComboBox>
#include <QApplication>
#include <QElapsedTimer>
#include <QGraphicsOpacityEffect>
#include <QTimer>
#include <QToolButton>
#include <QPropertyAnimation>
#include <QDebug>
#include <QDesktopServices>
#include <QInputDialog>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QLineEdit>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScreen>
#include <QShortcut>
#include <QSignalBlocker>



#include <QStyle>
#include <QUrl>
#include <QVBoxLayout>
#include <QVariantAnimation>
#include <functional>

#include "config.h"
#include "iconhelper.h"
#include "keymapeditor.h"
#include "keymapfiles.h"
#include "ui_videoform.h"
#include "../groupcontroller/groupcontroller.h"

namespace {
class KeyMapTransition : public QWidget
{
public:
    explicit KeyMapTransition(QWidget *parent) : QWidget(parent)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
    }
    QPixmap snapshot;
    qreal opacity = 0;

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setOpacity(opacity);
        painter.drawPixmap(rect(), snapshot);
    }
};

class KeyMapLauncher : public QPushButton
{
public:
    KeyMapLauncher(const QString &label, QWidget *parent) : QPushButton(label, parent)
    {
        m_opacity = new QGraphicsOpacityEffect(this);
        m_opacity->setOpacity(1);
        m_fade = new QPropertyAnimation(m_opacity, "opacity", this);
        setGraphicsEffect(m_opacity);
        m_fade->setDuration(180);
        m_idle.setSingleShot(true);
        m_idle.setInterval(3000);
        connect(&m_idle, &QTimer::timeout, this, [this] {
            m_fade->setStartValue(m_opacity->opacity());
            m_fade->setEndValue(0.55);
            m_fade->start();
        });
    }

    std::function<void(int)> dragFinished;
    bool dragging() const { return m_dragging; }
    void setDragBounds(int left, int right)
    {
        m_left = left;
        m_right = qMax(left, right);
    }

protected:
    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton) {
            if (auto *motion = parentWidget()->findChild<QPropertyAnimation *>(QStringLiteral("keyMapPosition"))) {
                motion->stop();
            }
            m_start = event->globalPos().x();
            m_startX = parentWidget()->x();
            m_dragTime.start();
        }
        QPushButton::mousePressEvent(event);
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (event->buttons() & Qt::LeftButton) {
            const int delta = event->globalPos().x() - m_start;
            if (m_dragging || qAbs(delta) >= QApplication::startDragDistance()) {
                m_dragging = true;
                setDown(false);
                parentWidget()->move(qBound(m_left, m_startX + delta, m_right), parentWidget()->y());
                event->accept();
                return;
            }
        }
        QPushButton::mouseMoveEvent(event);
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (m_dragging && event->button() == Qt::LeftButton) {
            m_dragging = false;
            setDown(false);
            const int delta = event->globalPos().x() - m_start;
            const bool fling = qAbs(delta) >= 40 && m_dragTime.elapsed() < 240;
            if (dragFinished) {
                dragFinished(fling ? delta : parentWidget()->x() - (m_left + m_right) / 2);
            }
            event->accept();
            return;
        }
        QPushButton::mouseReleaseEvent(event);
    }

    bool event(QEvent *event) override
    {
        switch (event->type()) {
        case QEvent::Enter:
        case QEvent::Show:
            m_idle.stop();
            m_fade->stop();
            m_opacity->setOpacity(1);
            if (event->type() == QEvent::Show && !underMouse()) {
                m_idle.start();
            }
            break;
        case QEvent::Leave:
            m_idle.start();
            break;
        case QEvent::Hide:
            m_idle.stop();
            m_fade->stop();
            break;
        default:
            break;
        }
        return QPushButton::event(event);
    }

private:
    QTimer m_idle;
    QElapsedTimer m_dragTime;
    int m_start = 0;
    int m_startX = 0;
    int m_left = 0;
    int m_right = 0;
    bool m_dragging = false;
    QGraphicsOpacityEffect *m_opacity = nullptr;
    QPropertyAnimation *m_fade = nullptr;
};
} // namespace

void VideoForm::initKeyMapUi()
{
    auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
    if (m_keyMapPane || !device || device->isCameraMode() || !videoWidget()) {
        return;
    }
    device->setCustomKeymapCursorActive(isActiveWindow());

    m_keyMapButtonGroup = new QWidget(this);
    m_keyMapButtonGroup->setLayoutDirection(Qt::LeftToRight);
    auto *groupLayout = new QHBoxLayout(m_keyMapButtonGroup);
    groupLayout->setContentsMargins(0, 0, 0, 0);
    groupLayout->setSpacing(4);
    groupLayout->setDirection(QBoxLayout::LeftToRight);
    groupLayout->setAlignment(Qt::AlignTop);
    groupLayout->setSizeConstraint(QLayout::SetFixedSize);
    auto *launcher = new KeyMapLauncher(tr("Buttons"), m_keyMapButtonGroup);
    groupLayout->addWidget(launcher);
    m_keyMapButton = launcher;
    m_keyMapButton->setObjectName(QStringLiteral("keyMapLauncher"));
    m_keyMapButton->setIcon(IconHelper::Instance()->glyphIcon(QChar(0xf11b),
                            QColor(Qt::white), 15));
    m_keyMapButton->setIconSize(QSize(16, 16));
    m_keyMapButton->setFixedHeight(28);
    m_keyMapButton->adjustSize();
    launcher->dragFinished = [this](int direction) {
        setKeyMapPanelSide(direction == 0 ? m_keyMapOnLeft : direction < 0);
    };
    m_keyMapButton->setAccessibleName(tr("Key mappings"));
    m_keyMapButton->setToolTip(tr("Edit key mappings (Ctrl+Shift+K)"));
    m_keyMapButton->setFocusPolicy(Qt::NoFocus);
    auto *typing = new KeyMapLauncher({}, m_keyMapButtonGroup);
    m_keyMapTyping = typing;
    typing->dragFinished = launcher->dragFinished;
    groupLayout->addWidget(typing);
    m_keyMapTyping->setIcon(QIcon(QStringLiteral(":/image/videoform/keyboard_off.svg")));
    m_keyMapTyping->setIconSize(QSize(18, 18));
    m_keyMapTyping->setFixedSize(30, 28);
    m_keyMapTyping->setFocusPolicy(Qt::NoFocus);
    m_keyMapTyping->setCheckable(true);
    m_keyMapTyping->setToolTip(tr("Typing disabled"));
    m_keyMapTyping->hide();
    connect(m_keyMapTyping, &QPushButton::toggled, this, [this](bool enabled) {
        m_keyMapTyping->setIcon(QIcon(enabled ? QStringLiteral(":/image/videoform/keyboard.svg")
                                              : QStringLiteral(":/image/videoform/keyboard_off.svg")));
        m_keyMapTyping->setToolTip(enabled ? tr("Typing enabled") : tr("Typing disabled"));
        if (auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial)) device->setPointerTyping(enabled);
    });

    connect(m_keyMapButton, &QPushButton::clicked, this, &VideoForm::toggleKeyMapEditor);
    m_keyMapShortcut = new QShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+K")), this);
    m_keyMapShortcut->setAutoRepeat(false);
    connect(m_keyMapShortcut, &QShortcut::activated, this, &VideoForm::toggleKeyMapEditor);

    if (layoutDirection() == Qt::RightToLeft) {
        ui->displayLayout->setDirection(QBoxLayout::RightToLeft);
    }
    m_keyMapSideSlot = new QWidget(this);
    m_keyMapSideSlot->hide();
    const int sideIndex = ui->displayLayout->indexOf(ui->keepRatioWidget) + 1;
    ui->displayLayout->insertWidget(sideIndex, m_keyMapSideSlot);
    auto *panel = new QWidget(this);
    panel->setObjectName(QStringLiteral("keyMapPane"));
    panel->setAttribute(Qt::WA_StyledBackground);
    auto *layout = new QVBoxLayout(panel);
    layout->setSizeConstraint(QLayout::SetNoConstraint);
    auto *header = new QHBoxLayout;
    header->setObjectName(QStringLiteral("keyMapHeader"));
    auto *close = new QPushButton(tr("Done"), panel);
    auto *swap = new QToolButton(panel);
    m_keyMapSideButton = swap;
    swap->setArrowType(Qt::LeftArrow);
    swap->setAccessibleName(tr("Move editor to the other side"));
    swap->setToolTip(swap->accessibleName());
    connect(swap, &QPushButton::clicked, this, [this] { setKeyMapPanelSide(!m_keyMapOnLeft); });
    m_keyMapChoice = new QComboBox(panel);
    m_keyMapChoice->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_keyMapChoice->setAccessibleName(tr("Key mappings"));
    header->addWidget(m_keyMapChoice, 1);
    header->addWidget(swap);
    header->addWidget(close);
    layout->addLayout(header);

    auto *buttons = new QHBoxLayout;
    buttons->setObjectName(QStringLiteral("keyMapActions"));
    auto *create = new QPushButton(tr("New"), panel);
    auto *folder = new QPushButton(tr("Open Keymap Directory"), panel);
    auto *refresh = new QPushButton(tr("Refresh"), panel);
    m_keyMapSave = new QPushButton(tr("Save"), panel);
    buttons->addWidget(create);
    buttons->addWidget(refresh);
    buttons->addStretch();
    buttons->addWidget(m_keyMapSave);
    layout->addLayout(buttons);
    layout->addWidget(folder);
    m_keyMapEditor = new KeyMapEditor(panel, videoWidget());
    m_keyMapLabelsOnly = Config::getInstance().keyMapLabelsOnly();
    m_keyMapEditor->setShowKeyLabelsDuringPlay(m_keyMapLabelsOnly);
    connect(m_keyMapEditor, &KeyMapEditor::showKeyLabelsDuringPlayChanged, this, [this](bool enabled) {
        m_keyMapLabelsOnly = enabled;
        Config::getInstance().setKeyMapLabelsOnly(enabled);
        syncKeyMapGeometry();
    });

    layout->addWidget(m_keyMapEditor, 1);
    m_keyMapEditor->overlay()->hide();

    m_keyMapPane = panel;
    auto *transition = new KeyMapTransition(this);
    transition->hide();
    m_keyMapTransition = transition;
    m_keyMapReveal = new QVariantAnimation(panel);
    m_keyMapReveal->setEasingCurve(QEasingCurve::InOutCubic);
    connect(m_keyMapReveal, &QVariantAnimation::valueChanged, this, [this, transition](const QVariant &value) {
        m_keyMapRevealProgress = value.toReal();
        transition->opacity = 0.35 + 0.65 * m_keyMapRevealProgress;
        transition->update();
        layoutKeyMapPanel();
    });
    connect(m_keyMapReveal, &QVariantAnimation::finished, this, [this, transition] {
        transition->hide();
        transition->snapshot = {};
        if (m_keyMapClosing) {
            finishClosingKeyMapEditor();
        } else {
            m_keyMapPane->show();
            m_keyMapChoice->setFocus(Qt::OtherFocusReason);
            syncKeyMapGeometry();
        }
    });
    m_keyMapPane->hide();

    connect(close, &QPushButton::clicked, this, [this] { leaveKeyMapEditor(); });
    connect(folder, &QPushButton::clicked, this, [] {
        KeyMapFiles::initialize();
        QDesktopServices::openUrl(QUrl::fromLocalFile(KeyMapFiles::userDirectory()));
    });
    connect(refresh, &QPushButton::clicked, this, [this] {
        KeyMapFiles::initialize();
        refreshKeyMapChoices();
    });
    connect(create, &QPushButton::clicked, this, [this] {
        if (!confirmDiscardKeyMap()) {
            return;
        }
        m_keyMapEditor->loadScript(QByteArray());
        m_newKeyMap = true;
        refreshKeyMapChoices();
        m_keyMapSave->setEnabled(true);
    });
    connect(m_keyMapSave, &QPushButton::clicked, this, &VideoForm::saveKeyMap);
    connect(m_keyMapEditor, &KeyMapEditor::modifiedChanged, this, [this](bool modified) {
        m_keyMapSave->setEnabled(m_newKeyMap || modified);
    });
    connect(m_keyMapChoice, QOverload<int>::of(&QComboBox::activated), this, [this](int index) {
        if (!m_keyMapChoice->itemData(index).isValid()) {
            return;
        }
        const QPointer<VideoForm> window(this);
        if (!confirmDiscardKeyMap()) {
            if (window && !window->m_deviceDisconnected) {
                refreshKeyMapChoices();
            }
            return;
        }
        QString error;
        const bool loaded = loadKeyMap(m_keyMapChoice->itemData(index).toString(), true, &error);
        refreshKeyMapChoices();
        if (!loaded && !error.isEmpty()) {
            QMessageBox::warning(this, tr("Key mappings"), error);
        }
    });

    videoWidget()->installEventFilter(this);
    const QString last = Config::getInstance().lastKeyMap();
    if (!loadKeyMap(last, false, nullptr)) {
        qWarning("Could not restore the last key mapping");
        loadKeyMap(QString(), false, nullptr);
    }
    refreshKeyMapChoices();
    syncKeyMapGeometry();
}

bool VideoForm::keyMapEditorOpen() const
{
    return (m_keyMapPane && !m_keyMapPane->isHidden())
        || (m_keyMapTransition && !m_keyMapTransition->isHidden());
}

bool VideoForm::confirmDiscardKeyMap()
{
    if (!m_keyMapEditor->isModified()) {
        return true;
    }
    const QPointer<VideoForm> window(this);
    QPointer<QMessageBox> dialog(new QMessageBox(QMessageBox::Question, tr("Key mappings"),
        tr("Discard unsaved changes to the key mapping?"), QMessageBox::Discard | QMessageBox::Cancel, this));
    dialog->button(QMessageBox::Discard)->setText(tr("Discard changes"));
    dialog->button(QMessageBox::Cancel)->setText(tr("Cancel"));
    dialog->setDefaultButton(QMessageBox::Cancel);
    const auto choice = dialog->exec();
    if (dialog) {
        dialog->deleteLater();
    }
    return window && !window->m_deviceDisconnected && choice == QMessageBox::Discard;
}

void VideoForm::refreshKeyMapChoices()
{
    const QSignalBlocker blocker(m_keyMapChoice);
    m_keyMapChoice->clear();
    m_keyMapChoice->addItem(tr("No mapping"), QString());
    for (const QString &name : KeyMapFiles::names()) {
        m_keyMapChoice->addItem(name.chopped(5), name);
    }
    // Keep a loaded mapping selectable when its file was removed externally.
    if (!m_keyMapName.isEmpty() && m_keyMapChoice->findData(m_keyMapName) < 0) {
        m_keyMapChoice->addItem(m_keyMapName.chopped(5), m_keyMapName);
    }
    if (m_newKeyMap) {
        m_keyMapChoice->addItem(tr("Unsaved mapping"));
        m_keyMapChoice->setCurrentIndex(m_keyMapChoice->count() - 1);
    } else {
        m_keyMapChoice->setCurrentIndex(m_keyMapChoice->findData(m_keyMapName));
    }
}

bool VideoForm::loadKeyMap(const QString &name, bool remember, QString *error)
{
    QByteArray script;
    if (!KeyMapFiles::read(name, script)) {
        if (error) {
            *error = tr("Could not read the key mapping %1.").arg(name);
        }
        return false;
    }
    if (!m_keyMapEditor->loadScript(script, error)) {
        return false;
    }
    return useKeyMap(name, script, remember);
}

bool VideoForm::useKeyMap(const QString &name, const QByteArray &script, bool remember)
{
    auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
    if (!device) {
        return false;
    }
    // A restored file is ready to use, but only the switch binding starts gameplay input.
    const bool resume = !name.isEmpty() && keyMapEditorOpen() && m_resumeKeyMap;
    const auto profile = QJsonDocument::fromJson(script).object();
    m_keyMapOrientationAllowed = keyMapSupportsOrientation(profile, m_frameSize);
    device->updateScript(m_keyMapOrientationAllowed ? QString::fromUtf8(script) : QString());
    m_controlSwitch = m_keyMapOrientationAllowed && profile.value("switchKey").toString() == "Key_Control";
    m_controlSwitchPressed = false;
    m_loadedKeyMap = script;
    m_keyMapName = name;
    m_newKeyMap = false;
    m_keyMapSave->setEnabled(false);
    m_resumeKeyMap = resume;
    m_activateKeyMap = false;
    syncKeyMapGeometry();
    if (remember) {
        Config::getInstance().setLastKeyMap(name);
    }
    return true;
}

void VideoForm::saveKeyMap()
{
    QString error;
    if (!m_keyMapEditor->validate(&error)) {
        QMessageBox::warning(this, tr("Key mappings"), error);
        return;
    }

    QString fileName = m_keyMapName;
    const bool newFile = m_newKeyMap || fileName.isEmpty();
    if (newFile) {
        const QPointer<VideoForm> window(this);
        bool accepted = false;
        QString name = QInputDialog::getText(this, tr("New key mapping"), tr("Mapping name"),
                                             QLineEdit::Normal, QString(), &accepted).trimmed();
        if (!window || window->m_deviceDisconnected || !accepted) {
            return;
        }
        if (!name.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive)) {
            name += QStringLiteral(".json");
        }
        if (!KeyMapFiles::isValidName(name)) {
            QMessageBox::warning(this, tr("Key mappings"), tr("Enter a valid file name."));
            return;
        }
        if (KeyMapFiles::names().contains(name, Qt::CaseInsensitive)) {
            QMessageBox::warning(this, tr("Key mappings"), tr("A key mapping with this name already exists."));
            return;
        }
        fileName = name;
    }
    const QByteArray script = m_keyMapEditor->scriptForSave();
    if (!KeyMapFiles::write(fileName, script, !newFile)) {
        QMessageBox::warning(this, tr("Key mappings"), tr("Could not save the key mapping %1.").arg(fileName));
        return;
    }
    if (useKeyMap(fileName, script, true)) {
        m_keyMapEditor->markSaved();
        refreshKeyMapChoices();
    }
}

void VideoForm::toggleKeyMapEditor()
{
    if (keyMapEditorOpen()) {
        leaveKeyMapEditor();
        return;
    }
    auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
    if (!device || !m_keyMapPane || !m_hasVideoFrame || m_mouseLookGrabbed) {
        return;
    }
    m_controlSwitchPressed = false;
    m_resumeKeyMap = m_activateKeyMap || device->isCurrentCustomKeymap();
    m_activateKeyMap = false;
    device->setCustomKeymapEnabled(false);
    if (isHost()) {
        GroupController::instance().suspendFollowerKeyMaps(m_serial);
    }
    m_flexResizeTimer.stop();
    m_frameSizeBeforeEditor = m_frameSize;

    for (QShortcut *shortcut : findChildren<QShortcut *>(QString(), Qt::FindDirectChildrenOnly)) {
        if (shortcut != m_keyMapShortcut) {
            shortcut->setEnabled(false);
        }
    }
    refreshKeyMapChoices();
    m_keyMapRevealProgress = 0;
    layoutKeyMapPanel(false, true);
    m_keyMapPane->layout()->activate();
    m_keyMapPane->show();
    syncKeyMapGeometry();
    revealKeyMapPanel(true);
}

bool VideoForm::leaveKeyMapEditor()
{
    if (!keyMapEditorOpen()) {
        return true;
    }
    if (m_keyMapClosing || !confirmDiscardKeyMap()) {
        return false;
    }
    m_keyMapClosing = true;
    revealKeyMapPanel(false);
    return true;
}

void VideoForm::finishClosingKeyMapEditor()
{
    m_keyMapClosing = false;
    m_keyMapPane->hide();
    m_keyMapSideSlot->hide();
    if (m_keyMapBeforeSideDock.isValid() && geometry() == m_keyMapExpandedGeometry
        && !isMaximized() && !isFullScreen()) {
        setGeometry(m_keyMapBeforeSideDock);
    }
    m_keyMapBeforeSideDock = {};
    m_keyMapExpandedGeometry = {};
    syncKeyMapGeometry();
    ui->keepRatioWidget->setFitInside(isMaximized());
    ui->keepRatioWidget->setWidthHeightRatio(m_flexDisplay || (isFullScreen() && m_widthHeightRatio > 1.0f)
                                              ? -1.0f : m_widthHeightRatio);
    if (!m_flexDisplay && !m_frameSize.isEmpty() && m_frameSize != m_frameSizeBeforeEditor) {
        const QSize latest = m_frameSize;
        m_frameSize = m_frameSizeBeforeEditor;
        updateShowSize(latest);
    } else if (m_flexDisplay) {
        ui->displayLayout->activate();
        m_pendingDisplaySize = ui->keepRatioWidget->size();
        if (!m_pendingDisplaySize.isEmpty() && m_pendingDisplaySize != m_frameSize) {
            m_flexResizeTimer.start();
        }
    }
    for (QShortcut *shortcut : findChildren<QShortcut *>(QString(), Qt::FindDirectChildrenOnly)) {
        shortcut->setEnabled(true);
    }
    setFocus(Qt::OtherFocusReason);
    if (m_newKeyMap || m_keyMapEditor->isModified()) {
        m_keyMapEditor->loadScript(m_loadedKeyMap);
        m_newKeyMap = false;
        m_keyMapSave->setEnabled(false);
    }
    m_activateKeyMap = m_resumeKeyMap;
    activatePendingKeyMap();
    syncKeyMapGeometry();
}

void VideoForm::setKeyMapPanelSide(bool left)
{
    m_keyMapOnLeft = left;
    m_keyMapSideButton->setArrowType(left ? Qt::RightArrow : Qt::LeftArrow);
    layoutKeyMapPanel(true);
}

void VideoForm::revealKeyMapPanel(bool opening)
{
    m_keyMapReveal->stop();
    auto *transition = static_cast<KeyMapTransition *>(m_keyMapTransition);
    const int animationDuration = style()->styleHint(QStyle::SH_Widget_Animation_Duration);
    if (!animationDuration || (!opening && m_keyMapRevealProgress <= 0)) {
        m_keyMapRevealProgress = opening ? 1 : 0;
        transition->hide();
        transition->snapshot = {};
        if (opening) {
            layoutKeyMapPanel();
            m_keyMapChoice->setFocus(Qt::OtherFocusReason);
        } else {
            finishClosingKeyMapEditor();
        }
        return;
    }
    if (transition->isHidden()) {
        m_keyMapPane->layout()->activate();
        transition->snapshot = m_keyMapPane->grab();
    }
    transition->opacity = 0.35 + 0.65 * m_keyMapRevealProgress;
    transition->show();
    m_keyMapPane->hide();
    layoutKeyMapPanel();
    m_keyMapReveal->setDuration(qMin(240, animationDuration));
    m_keyMapReveal->setStartValue(m_keyMapRevealProgress);
    m_keyMapReveal->setEndValue(opening ? 1.0 : 0.0);
    m_keyMapReveal->start();
}

void VideoForm::layoutKeyMapPanel(bool animate, bool preparing)
{
    auto *launcher = static_cast<KeyMapLauncher *>(m_keyMapButton);
    auto *viewport = ui->keepRatioWidget;
    const auto *video = videoWidget();
    if (!video) {
        return;
    }
    const QRect area = QRect(viewport->mapTo(this, QPoint()), viewport->size()).intersected(rect());
    QRect image = QRect(video->mapTo(this, QPoint()), video->size()).intersected(area);
    constexpr int comfortableWidth = 360;
    if (preparing && m_frameSize.height() > m_frameSize.width() && image.width() / 2 < comfortableWidth) {
        if (!isMaximized() && !isFullScreen()) {
            const QRect available = getScreenRect();
            const int frameWidth = frameGeometry().width() - width();
            QRect expanded = geometry();
            expanded.setWidth(qMax(width(), qMin(width() + comfortableWidth, available.width() - frameWidth)));
            if (expanded.width() > width()) {
                m_keyMapBeforeSideDock = geometry();
                expanded.moveLeft(qMax(available.left(), qMin(expanded.left(), available.right() - expanded.width() + 1)));
                setGeometry(expanded);
                m_keyMapExpandedGeometry = geometry();
            }
        }
        m_keyMapSideSlot->setFixedWidth(qMin(comfortableWidth, width() / 2));
        m_keyMapSideSlot->show();
        ui->displayLayout->activate();
        if (m_keyMapSideSlot->x() < viewport->x()) {
            const bool wasBeforeVideo = ui->displayLayout->indexOf(m_keyMapSideSlot) < ui->displayLayout->indexOf(viewport);
            ui->displayLayout->removeWidget(m_keyMapSideSlot);
            const int videoIndex = ui->displayLayout->indexOf(viewport);
            ui->displayLayout->insertWidget(wasBeforeVideo ? videoIndex + 1 : videoIndex, m_keyMapSideSlot);
            ui->displayLayout->activate();
        }
        const QRect newArea = QRect(viewport->mapTo(this, QPoint()), viewport->size()).intersected(rect());
        image = QRect(video->mapTo(this, QPoint()), video->size()).intersected(newArea);
    }
    const bool beside = !m_keyMapSideSlot->isHidden();
    const auto *typing = static_cast<KeyMapLauncher *>(m_keyMapTyping);
    auto *group = m_keyMapButtonGroup;
    group->layout()->activate();
    if (image.isEmpty()) {
        return;
    }
    constexpr int inset = 4;
    const int left = image.left() + inset;
    const int right = qMax(left, image.right() - inset - group->width() + 1);
    const int top = image.top() + inset;
    launcher->setDragBounds(left, right);
    static_cast<KeyMapLauncher *>(m_keyMapTyping)->setDragBounds(left, right);

    const auto position = [animate](QWidget *widget, const QPoint &target) {
        auto *motion = widget->findChild<QPropertyAnimation *>(QStringLiteral("keyMapPosition"));
        if (motion && motion->state() == QAbstractAnimation::Running && motion->endValue().toPoint() == target) {
            return;
        }
        if (motion) {
            motion->stop();
        }
        if (!animate || widget->pos() == target) {
            widget->move(target);
            return;
        }
        if (!motion) {
            motion = new QPropertyAnimation(widget, "pos", widget);
            motion->setObjectName(QStringLiteral("keyMapPosition"));
            motion->setDuration(200);
            motion->setEasingCurve(QEasingCurve::OutCubic);
        }
        motion->setStartValue(widget->pos());
        motion->setEndValue(target);
        motion->start();
    };

    int buttonX = m_keyMapOnLeft ? left : right;
    if (preparing || keyMapEditorOpen()) {
        const int maximumWidth = qMax(1, image.width() - launcher->width() - 3 * inset);
        const int minimumWidth = image.height() > image.width() ? 1 : 230;
        const int preferredWidth = qBound(minimumWidth, image.width() / 2, 360);
        const int panelWidth = beside ? m_keyMapSideSlot->width() : qMin(maximumWidth, preferredWidth);
        m_keyMapSideButton->setVisible(!beside);
        const bool narrow = panelWidth < 230;
        const auto direction = narrow ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight;
        for (const auto &name : {QStringLiteral("keyMapHeader"), QStringLiteral("keyMapActions")}) {
            if (auto *row = m_keyMapPane->findChild<QBoxLayout *>(name)) {
                if (row->direction() != direction) row->setDirection(direction);
            }
        }
        const int panelHeight = beside ? m_keyMapSideSlot->height() : image.height();
        const QSize panelSize(panelWidth, panelHeight);
        if (m_keyMapPane->size() != panelSize) {
            m_keyMapPane->resize(panelSize);
        }
        const QPoint panelPosition(beside ? image.right() + 1
            : m_keyMapOnLeft ? image.left() : image.right() - panelWidth + 1, image.top());
        const int panelX = panelPosition.x();
        const int panelY = panelPosition.y();
        const int slide = qRound(panelWidth * 0.45 * (1.0 - m_keyMapRevealProgress));
        if (!m_keyMapTransition->isHidden()) {
            m_keyMapTransition->setGeometry(panelX + (!beside && m_keyMapOnLeft ? -slide : slide), panelY,
                                           panelWidth, panelHeight);
            m_keyMapTransition->raise();
            m_keyMapPane->move(panelPosition);
        } else {
            position(m_keyMapPane, panelPosition);
            m_keyMapPane->raise();
        }
        const int panelButton = m_keyMapOnLeft ? panelX + panelWidth + inset : panelX - group->width() - inset;
        if (!beside) buttonX += qRound((panelButton - buttonX) * m_keyMapRevealProgress);
    }
    if (!launcher->dragging() && !typing->dragging()) {
        position(group, QPoint(qBound(left, buttonX, right), top));
    }
    group->raise();
}

void VideoForm::syncKeyMapGeometry()
{
    if (!m_keyMapEditor || !videoWidget()) {
        return;
    }
    m_keyMapEditor->overlay()->setGeometry(videoWidget()->rect());
    m_keyMapButton->setEnabled(m_hasVideoFrame && !m_mouseLookGrabbed);
    const bool editing = keyMapEditorOpen();
    m_keyMapEditor->setOverlayLabelsOnly(!editing);
    m_keyMapEditor->overlay()->setVisible(editing || (m_hasVideoFrame && m_keyMapLabelsOnly
        && m_keyMapOrientationAllowed && !m_keyMapName.isEmpty()));
    const bool launcherVisible = m_hasVideoFrame && !m_mouseLookGrabbed;
    m_keyMapButtonGroup->setVisible(launcherVisible);
    m_keyMapButton->setVisible(launcherVisible);
    const auto nodes = QJsonDocument::fromJson(m_loadedKeyMap).object().value("keyMapNodes").toArray();
    const bool canType = std::any_of(nodes.begin(), nodes.end(), [](const QJsonValue &entry) {
        const auto node = entry.toObject();
        return node.value("type").toString() == QStringLiteral("KMT_STEER_WHEEL")
            && node.value("activeWithPointer").toBool();
    });
    if (!canType) m_keyMapTyping->setChecked(false);
    m_keyMapTyping->setVisible(m_hasVideoFrame && !m_mouseLookGrabbed && m_keyMapOrientationAllowed && canType);
    layoutKeyMapPanel();
}

void VideoForm::activatePendingKeyMap(bool forwarded)
{
    if (!m_activateKeyMap || !m_keyMapOrientationAllowed || !m_hasVideoFrame || keyMapEditorOpen() || (!forwarded && !isActiveWindow())) {
        return;
    }
    auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
    if (device) {
        m_activateKeyMap = false;
        device->setCustomKeymapCursorActive(isActiveWindow());
        if (!device->setCustomKeymapEnabled(true)) {
            qWarning() << "Could not activate key mapping:" << m_keyMapName;
            loadKeyMap(QString(), false, nullptr);
            refreshKeyMapChoices();
        }
    }
}

void VideoForm::syncKeyMapOrientation()
{
    const auto profile = QJsonDocument::fromJson(m_loadedKeyMap).object();
    const bool allowed = keyMapSupportsOrientation(profile, m_frameSize);
    if (allowed == m_keyMapOrientationAllowed) {
        return;
    }
    if (auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial)) {
        if (!allowed) {
            suspendKeyMapInput();
        }
        m_keyMapOrientationAllowed = allowed;
        m_controlSwitchPressed = false;
        m_controlSwitch = allowed && profile.value("switchKey").toString() == "Key_Control";
        device->updateScript(allowed ? QString::fromUtf8(m_loadedKeyMap) : QString());
        syncKeyMapGeometry();
        activatePendingKeyMap();
    }
}

bool VideoForm::prepareGroupedKeyMapInput()
{
    if (keyMapEditorOpen()) {
        return false;
    }
    activatePendingKeyMap(true);
    return true;
}

void VideoForm::suspendKeyMapInput()
{
    auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
    if (device && device->isCurrentCustomKeymap()) {
        m_activateKeyMap = true;
        device->setCustomKeymapEnabled(false);
    }
}
