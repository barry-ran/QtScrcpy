#include "videoform.h"

#include <QCheckBox>
#include <QComboBox>
#include <QPropertyAnimation>
#include <QDebug>
#include <QDesktopServices>
#include <QInputDialog>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QScreen>
#include <QShortcut>
#include <QSignalBlocker>



#include <QStyle>
#include <QUrl>
#include <QVBoxLayout>

#include "config.h"
#include "iconhelper.h"
#include "keymapeditor.h"
#include "keymapfiles.h"
#include "ui_videoform.h"
#include "../groupcontroller/groupcontroller.h"

void VideoForm::initKeyMapUi()
{
    auto device = qsc::IDeviceManage::getInstance().getDevice(m_serial);
    if (m_keyMapPane || !device || device->isCameraMode() || !videoWidget()) {
        return;
    }
    device->setCustomKeymapCursorActive(isActiveWindow());

    m_keyMapButton = new QPushButton(tr("Key mappings"), this);
    m_keyMapButton->setObjectName(QStringLiteral("keyMapLauncher"));
    m_keyMapButton->setIcon(IconHelper::Instance()->glyphIcon(QChar(0xf11b),
                            QColor(Qt::white), 18));
    m_keyMapButton->adjustSize();
    m_keyMapButton->setAccessibleName(tr("Key mappings"));
    m_keyMapButton->setToolTip(tr("Edit key mappings (Ctrl+Shift+K)"));
    m_keyMapButton->setFocusPolicy(Qt::NoFocus);

    connect(m_keyMapButton, &QPushButton::clicked, this, &VideoForm::toggleKeyMapEditor);
    m_keyMapShortcut = new QShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+K")), this);
    m_keyMapShortcut->setAutoRepeat(false);
    connect(m_keyMapShortcut, &QShortcut::activated, this, &VideoForm::toggleKeyMapEditor);

    if (layoutDirection() == Qt::RightToLeft) {
        ui->displayLayout->setDirection(QBoxLayout::RightToLeft);
    }
    auto *panel = new QWidget(this);
    panel->setObjectName(QStringLiteral("keyMapPane"));
    auto *layout = new QVBoxLayout(panel);
    auto *header = new QHBoxLayout;
    auto *close = new QPushButton(tr("Done"), panel);
    m_keyMapChoice = new QComboBox(panel);
    m_keyMapChoice->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_keyMapChoice->setAccessibleName(tr("Key mappings"));
    header->addWidget(m_keyMapChoice, 1);
    header->addWidget(close);
    layout->addLayout(header);

    auto *buttons = new QHBoxLayout;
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
    auto *labelsOnly = new QCheckBox(tr("Show key labels during play"), panel);
    m_keyMapLabelsOnly = Config::getInstance().keyMapLabelsOnly();
    labelsOnly->setChecked(m_keyMapLabelsOnly);
    layout->addWidget(labelsOnly);
    connect(labelsOnly, &QCheckBox::toggled, this, [this](bool enabled) {
        m_keyMapLabelsOnly = enabled;
        Config::getInstance().setKeyMapLabelsOnly(enabled);
        syncKeyMapGeometry();
    });

    m_keyMapEditor = new KeyMapEditor(panel, videoWidget());
    layout->addWidget(m_keyMapEditor, 1);
    m_keyMapEditor->overlay()->hide();

    m_keyMapPane = panel;
    m_keyMapPane->hide();
    ui->displayLayout->addWidget(m_keyMapPane);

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
    return m_keyMapPane && !m_keyMapPane->isHidden();
}

bool VideoForm::confirmDiscardKeyMap()
{
    if (!m_keyMapEditor->isModified()) {
        return true;
    }
    const QPointer<VideoForm> window(this);
    const auto choice = QMessageBox::question(this, tr("Key mappings"),
        tr("Discard unsaved changes to the key mapping?"), QMessageBox::Discard | QMessageBox::Cancel,
        QMessageBox::Cancel);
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
    device->updateScript(QString::fromUtf8(script));
    m_loadedKeyMap = script;
    m_keyMapName = name;
    m_newKeyMap = false;
    m_keyMapSave->setEnabled(false);
    m_resumeKeyMap = !name.isEmpty();
    m_activateKeyMap = m_resumeKeyMap && !keyMapEditorOpen();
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
    const QByteArray script = m_keyMapEditor->script();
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
    if (!device || !m_keyMapPane || !m_hasVideoFrame) {
        return;
    }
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
    const int available = getScreenRect().width();
    const int panelWidth = qBound(180, available / 3, 340);
    m_keyMapPane->setMaximumWidth(0);
    m_keyMapPane->show();
    m_keyMapButton->hide();
    if (!m_frameSize.isEmpty()) {
        ui->keepRatioWidget->setWidthHeightRatio(float(m_frameSize.width()) / m_frameSize.height());
    }
    ui->keepRatioWidget->setFitInside(true);
    if (!isFullScreen() && !isMaximized()) {
        m_keyMapAddedWidth = qBound(0, available - width(), panelWidth);
        resize(width() + m_keyMapAddedWidth, height());
        ensureOnScreen();
    }
    syncKeyMapGeometry();
    animateKeyMapPane(panelWidth);
    m_keyMapChoice->setFocus(Qt::OtherFocusReason);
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
    animateKeyMapPane(0);
    return true;
}

void VideoForm::finishClosingKeyMapEditor()
{
    m_keyMapClosing = false;
    m_keyMapPane->hide();
    syncKeyMapGeometry();
    ui->keepRatioWidget->setFitInside(false);
    ui->keepRatioWidget->setWidthHeightRatio(m_flexDisplay || (isFullScreen() && m_widthHeightRatio > 1.0f)
                                              ? -1.0f : m_widthHeightRatio);
    if (m_keyMapAddedWidth && !isMaximized() && !isFullScreen()) {
        resize(qMax(1, width() - m_keyMapAddedWidth), height());
    }
    m_keyMapAddedWidth = 0;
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

void VideoForm::animateKeyMapPane(int targetWidth)
{
    for (auto *animation : m_keyMapPane->findChildren<QPropertyAnimation *>(QString(), Qt::FindDirectChildrenOnly)) {
        animation->stop();
        animation->deleteLater();
    }
    const int duration = qBound(0, style()->styleHint(QStyle::SH_Widget_Animation_Duration), 180);
    if (!duration) {
        m_keyMapPane->setMaximumWidth(targetWidth);
        if (!targetWidth) {
            finishClosingKeyMapEditor();
        }
        return;
    }
    auto *animation = new QPropertyAnimation(m_keyMapPane, "maximumWidth", m_keyMapPane);
    animation->setDuration(duration);
    animation->setStartValue(m_keyMapPane->maximumWidth());
    animation->setEndValue(targetWidth);
    animation->setEasingCurve(QEasingCurve::InOutCubic);
    if (!targetWidth) {
        connect(animation, &QPropertyAnimation::finished, this, &VideoForm::finishClosingKeyMapEditor);
    }
    animation->start(QAbstractAnimation::DeleteWhenStopped);
}

void VideoForm::syncKeyMapGeometry()
{
    if (!m_keyMapEditor || !videoWidget()) {
        return;
    }
    m_keyMapEditor->overlay()->setGeometry(videoWidget()->rect());
    m_keyMapButton->setEnabled(m_hasVideoFrame);
    const bool editing = keyMapEditorOpen();
    m_keyMapEditor->setOverlayLabelsOnly(!editing);
    m_keyMapEditor->overlay()->setVisible(editing || (m_hasVideoFrame && m_keyMapLabelsOnly && !m_keyMapName.isEmpty()));
    const int toolbarWidth = m_toolBarContainer && !m_toolBarContainer->isHidden() ? m_toolBarContainer->width() : 0;
    m_keyMapButton->move(qMax(0, width() - toolbarWidth - m_keyMapButton->width() - 8), 8);
    m_keyMapButton->setVisible(!editing);
    m_keyMapButton->raise();
}

void VideoForm::activatePendingKeyMap(bool forwarded)
{
    if (!m_activateKeyMap || !m_hasVideoFrame || keyMapEditorOpen() || (!forwarded && !isActiveWindow())) {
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
