#include "controlonlywindow.h"

#include <QApplication>
#include <QCloseEvent>
#include <QComboBox>
#include <QCursor>
#include "../QtScrcpyCore/src/adb/adbprocessimpl.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QSlider>
#include <QVBoxLayout>

#include "config.h"
#include "keymapfiles.h"
#include "phonekeymapsession.h"
#include "../util/keymaporientation.h"
#include "../QtScrcpyCore/include/keymapwheelzone.h"

#ifdef Q_OS_WIN32
#include <Windows.h>
#endif

namespace {
class PhoneProgress final : public QWidget
{
public:
    explicit PhoneProgress(QWidget *parent) : QWidget(parent)
    {
        setFixedSize(22, 22);
        connect(&m_timer, &QTimer::timeout, this, [this] {
            m_angle = (m_angle + 24) % 360;
            update();
        });
    }

protected:
    void showEvent(QShowEvent *) override { m_timer.start(40); }
    void hideEvent(QHideEvent *) override { m_timer.stop(); }
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(palette().highlight().color(), 2, Qt::SolidLine, Qt::RoundCap));
        painter.drawArc(rect().adjusted(3, 3, -3, -3), -16 * m_angle, 16 * 250);
    }

private:
    QTimer m_timer;
    int m_angle = 0;
};
}

ControlOnlyWindow::ControlOnlyWindow(qsc::IDevice *device, QWidget *parent)
    : QWidget(parent, Qt::Window), m_device(device)
{
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle(tr("Control only"));
    setFocusPolicy(Qt::StrongFocus);
    qApp->installEventFilter(this);
    auto *layout = new QVBoxLayout(this);
    auto *speed = new QSlider(Qt::Horizontal, this);
    m_speedSlider = speed;
    speed->setRange(50, 300);
    QSettings settings;
    const int previous = settings.value("usbPointerSpeed", 200).toInt();
    const int migrated = previous <= 200 ? previous / 2 : 100 + (previous - 200) * 3 / 2;
    speed->setValue(settings.value("usbPointerSpeedPercent", migrated).toInt());
    auto *speedLabel = new QLabel(this);
    const auto updateSpeed = [this, speedLabel](int value) {
        m_pointerSpeed = .9 * (value <= 100 ? value / 50. : 2. + (value - 100) / 150.);
        speedLabel->setText(tr("Pointer speed (%1%)").arg(locale().toString(value)));
    };
    updateSpeed(speed->value());
    layout->addWidget(speedLabel);
    layout->addWidget(speed);
    auto *pointerMode = new QComboBox(this);
    pointerMode->addItem(tr("Game pointer"));
    pointerMode->addItem(tr("Android browsing pointer"));
    m_browsingPointer = settings.value("usbBrowsingPointer", false).toBool();
    pointerMode->setCurrentIndex(m_browsingPointer ? 1 : 0);
    layout->addWidget(pointerMode);
    connect(pointerMode, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int index) {
        m_browsingPointer = index == 1;
        QSettings().setValue("usbBrowsingPointer", m_browsingPointer);
        applyPointerJoystick();
    });
    connect(speed, &QSlider::valueChanged, this, [updateSpeed](int value) {
        updateSpeed(value);
        QSettings().setValue("usbPointerSpeedPercent", value);
    });
    m_status = new QLabel(this);
    m_status->setWordWrap(true);
    layout->addWidget(m_status);
    m_selectedMap = settings.value("controlOnlyKeymap", Config::getInstance().lastKeyMap()).toString();
    if (!KeyMapFiles::names().contains(m_selectedMap)) m_selectedMap.clear();
    m_capture = new QPushButton(tr("Capture mouse and keyboard"), this);
    auto *stop = new QPushButton(tr("Disconnect"), this);
    layout->addWidget(m_capture);
    auto *phoneFeedback = new QHBoxLayout;
    m_phoneProgress = new PhoneProgress(this);
    m_phoneStatus = new QLabel(this);
    m_phoneStatus->setWordWrap(true);
    m_phoneProgress->hide();
    m_phoneStatus->hide();
    phoneFeedback->addWidget(m_phoneProgress);
    phoneFeedback->addWidget(m_phoneStatus, 1);
    layout->addLayout(phoneFeedback);
    layout->addWidget(stop);
    connect(m_capture, &QPushButton::clicked, this, [this] {
        if (m_phoneReady) capture();
        else if (!m_phoneSession) editOnPhone();
    });
    m_pointerFlush.setSingleShot(true);
    m_pointerFlush.setInterval(4);
    m_pointerFlush.setTimerType(Qt::PreciseTimer);
    connect(&m_pointerFlush, &QTimer::timeout, this, &ControlOnlyWindow::flushPointerMotion);
    connect(stop, &QPushButton::clicked, this, &QWidget::close);
    connect(&m_displayTimer, &QTimer::timeout, this, &ControlOnlyWindow::refreshDisplay);
    connect(&m_displayQuery, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this](int code, QProcess::ExitStatus status) {
        const auto output = QString::fromUtf8(m_displayQuery.readAllStandardOutput());
        m_displayQuery.readAllStandardError();
        if (code != 0 || status != QProcess::NormalExit) return;
        static const QRegularExpression viewport(
            QStringLiteral(R"(displayId\s*=\s*0\s*,[^\r\n]*?orientation\s*=\s*([0-3])[^\r\n]*?logicalFrame\s*=\s*(?:\[|Rect\()\s*0\s*,\s*0\s*[,-]\s*(\d+)\s*,\s*(\d+)\s*[\])])"));
        const auto match = viewport.match(output);
        if (!match.hasMatch()) return;
        const QSize next(match.captured(2).toInt(), match.captured(3).toInt());
        if (next.isEmpty()) return;
        const int rotation = match.captured(1).toInt();
        const bool changed = next != m_displaySize || rotation != m_rotation;
        m_displaySize = next;
        m_rotation = rotation;
        if (changed) {
            if (m_game) toggleMode();
            else applyPointerJoystick();
        }
    });
    m_displayTimer.start(500);
    refreshDisplay();
    updateStatus();
}

void ControlOnlyWindow::refreshDisplay()
{
    if (!m_device) return;
    if (m_displayQuery.state() != QProcess::NotRunning) {
        if (m_displayQueryStarted.hasExpired(2000)) m_displayQuery.kill();
        return;
    }
    const auto adb = AdbProcessImpl::getAdbPath();
    if (adb.isEmpty()) return;
    // Let grep consume the full dump. The desktop reads the first matching viewport.
    m_displayQueryStarted.start();
    m_displayQuery.start(adb, {"-s", m_device->getSerial(), "shell",
        QStringLiteral("dumpsys input | grep 'displayId=0.*logicalFrame'")});

}

QSize ControlOnlyWindow::controlSize() const
{
    return m_displaySize.scaled(QSize(960, 960), Qt::KeepAspectRatio);
}

void ControlOnlyWindow::updateStatus()
{
    if (m_phoneSession) m_phoneSession->setPointerVisible(!m_game);
    m_capture->setEnabled(!m_captured && (!m_phoneSession || m_phoneReady));
    const QString mode = !m_captured ? tr("Control released.")
        : m_game ? tr("Game mapping active. Ctrl switches to the phone pointer. Esc releases control.")
                 : tr("Phone pointer active. Ctrl switches to the game mapping. Esc releases control.");
    m_status->setText(m_device ? m_device->getSerial() + QStringLiteral(" · ") + mode : mode);
}

void ControlOnlyWindow::editOnPhone()
{
    if (!m_device || m_phoneSession) {
        return;
    }
    auto *session = new PhoneKeymapSession(m_device->getSerial(), m_selectedMap, this);
    m_phoneSession = session;
    connect(session, &PhoneKeymapSession::typingChanged, this, [this](bool enabled) {
        if (!m_captured || m_game || !m_device || m_typingEnabled == enabled) return;
        m_typingEnabled = enabled;
        m_device->setPointerTyping(m_phoneEditing || enabled);
        m_phoneSession->showTypingToggle(true, enabled);
    });
    connect(session, &PhoneKeymapSession::pointerSpeedChanged, m_speedSlider, &QSlider::setValue);
    connect(session, &PhoneKeymapSession::editingChanged, this, [this](bool editing) {
        m_phoneEditing = editing;
        if (editing && m_game) {
            toggleMode();
        } else {
            applyPointerJoystick();
        }
        m_ctrlPressed = false;
    });
    connect(session, &PhoneKeymapSession::mapSelected, this, [this](const QString &name) {
        m_selectedMap = name;
        QSettings().setValue("controlOnlyKeymap", name);
        applyPointerJoystick();
    });
    connect(session, &PhoneKeymapSession::startupProgress, this, [this](const QString &message) {
        m_phoneStatus->setText(message);
        m_phoneStatus->show();
        m_phoneProgress->show();
    });
    connect(session, &PhoneKeymapSession::ready, this, [this] {
        m_phoneReady = true;
        m_phoneProgress->hide();
        m_phoneStatus->hide();
        updateStatus();
        capture();
    });
    connect(session, &PhoneKeymapSession::startupFailed, this, [this, session](const QString &message) {
        m_phoneProgress->hide();
        m_phoneStatus->setText(message);
        m_phoneStatus->show();
        session->deleteLater();
    });
    connect(session, &QObject::destroyed, this, [this] {
        m_phoneReady = false;
        m_phoneEditing = false;
        releaseInput();
        updateStatus();
    });
    updateStatus();
    session->start();
}

void ControlOnlyWindow::capture()
{
#ifdef Q_OS_WIN32
    if (!m_device || !m_phoneReady || m_captured || !isActiveWindow()) {
        return;
    }
    if (!m_browsingPointer && m_displaySize.isEmpty()) {
        m_status->setText(tr("Could not start the phone pointer."));
        return;
    }
    const auto hwnd = reinterpret_cast<HWND>(winId());
    RAWINPUTDEVICE mouse{0x01, 0x02, RIDEV_NOLEGACY, hwnd};
    if (!RegisterRawInputDevices(&mouse, 1, sizeof(mouse))) {
        m_status->setText(tr("Could not capture the mouse."));
        return;
    }
    const QPoint center = mapToGlobal(rect().center());
    QCursor::setPos(center);
    POINT point{};
    GetCursorPos(&point);
    const RECT limit{point.x, point.y, point.x + 1, point.y + 1};
    m_captured = true;
    if (!ClipCursor(&limit)) {
        releaseInput();
        m_status->setText(tr("Could not start the phone pointer."));
        return;
    }
    setCursor(Qt::BlankCursor);
    setFocus();
    applyPointerJoystick();
    updateStatus();
#endif
}

bool ControlOnlyWindow::loadControlMap()
{
    QByteArray script;
    if (!KeyMapFiles::read(m_selectedMap, script)) return false;
    auto profile = QJsonDocument::fromJson(script).object();
    if (profile.isEmpty() || m_displaySize.isEmpty() || !keyMapSupportsOrientation(profile, m_displaySize)) return false;
    profile.remove("pointerJoystickOnly");
    profile.insert("controlOnlyInput", true);
    profile.insert("switchKey", QStringLiteral("Key_Escape"));
    auto nodes = profile.value("keyMapNodes").toArray();
    for (int index = 0; index < nodes.size(); ++index) {
        auto node = nodes.at(index).toObject();
        if (node.value("switchMap").toBool()) {
            node.insert("switchMap", false);
            nodes.replace(index, node);
        }
    }
    profile.insert("keyMapNodes", nodes);
    const QString normalized = QString::fromUtf8(QJsonDocument(profile).toJson(QJsonDocument::Compact));
    if (normalized != m_loadedControlMap) {
        m_device->updateScript(normalized);
        m_loadedControlMap = normalized;
    }
    return true;
}

void ControlOnlyWindow::applyPointerJoystick(bool leavingGame)
{
    if (!m_device || !m_captured || m_game) return;
    if (m_softwarePointer && m_mouseButtons.testFlag(Qt::LeftButton)) {
        sendSoftwareTouch(QEvent::MouseButtonRelease, Qt::LeftButton);
    }
    m_softwarePointer = !m_browsingPointer && m_phoneReady && !m_displaySize.isEmpty();
    m_mouseButtons = {};
    m_pointerDelta = {};
    m_pointerFlush.stop();
    const bool nativePointer = m_browsingPointer;
    if (!m_device->setControlOnlyMouse(nativePointer)) {
        releaseInput();
        return;
    }
    if (m_phoneReady && m_phoneSession) {
        m_phoneSession->setEditorGamePointer(!m_browsingPointer);
        m_phoneSession->drawPointer(m_softwarePointer, m_softwarePosition.x(), m_softwarePosition.y());
    }
    if (m_softwarePointer) {
        // A software pointer click travels through the same touch allocator as steering.
        if (m_phoneEditing || !loadControlMap()) {
            const QString pointerMap = QStringLiteral(R"({"switchKey":"Key_Escape","keyMapNodes":[],"controlOnlyInput":true})");
            if (m_loadedControlMap != pointerMap) {
                m_device->updateScript(pointerMap);
                m_loadedControlMap = pointerMap;
            }
        }
        if (leavingGame) m_device->setCustomKeymapEnabled(false, true);
        m_device->setPointerTyping(m_phoneEditing || m_typingEnabled);
    } else if (!m_loadedControlMap.isEmpty()) {
        m_device->updateScript({});
        m_loadedControlMap.clear();
    }
    if (m_phoneSession) m_phoneSession->showTypingToggle(true, m_typingEnabled);
}

void ControlOnlyWindow::releaseInput()
{
    if (!m_captured) {
        return;
    }
    m_captured = false;
    m_typingEnabled = false;
    m_softwarePointer = false;
    if (m_phoneReady && m_phoneSession) {
        m_phoneSession->drawPointer(false, 0, 0);
        m_phoneSession->showTypingToggle(true, false);
    }
    m_pointerFlush.stop();
    m_pointerDelta = {};
    m_ctrlPressed = false;
    m_phoneBindingKeys.clear();
    m_mouseButtons = {};
    m_wheel = 0;
    if (m_device) {
        m_device->setCustomKeymapEnabled(false);
        m_device->setCustomKeymapCursorActive(false);
        m_device->setPointerTyping(false);
        m_device->setControlOnlyMouse(false);
    }
    m_game = false;
#ifdef Q_OS_WIN32
    const RAWINPUTDEVICE mouse{0x01, 0x02, RIDEV_REMOVE, nullptr};
    RegisterRawInputDevices(&mouse, 1, sizeof(mouse));
    ClipCursor(nullptr);
#endif
    unsetCursor();
    updateStatus();
}

void ControlOnlyWindow::toggleMode()
{
    if (!m_device || !m_captured) {
        return;
    }
    m_pointerFlush.stop();
    m_pointerDelta = {};
    if (m_game) {
        m_game = false;
        applyPointerJoystick(true);
        updateStatus();
        return;
    }
    if (m_selectedMap.isEmpty()) return;
    if (!loadControlMap()) {
        m_status->setText(tr("Select a game keymap for the current phone orientation. Esc releases control."));
        return;
    }
    if (!m_device->setCustomKeymapEnabled(true, m_softwarePointer)) {
        m_status->setText(tr("Could not load the game keymap. Esc releases control."));
        return;
    }
    m_game = true;
    m_softwarePointer = false;
    if (m_phoneReady && m_phoneSession) m_phoneSession->drawPointer(false, 0, 0);
    m_mouseButtons = {};
    m_wheel = 0;
    if (!m_device->setControlOnlyMouse(false)) {
        releaseInput();
    }
    updateStatus();
}

void ControlOnlyWindow::flushPointerMotion()
{
    m_pointerFlush.stop();
    const QPoint delta = m_pointerDelta;
    m_pointerDelta = {};
    if (m_device && m_captured && !m_game && !delta.isNull()) {
        if (m_softwarePointer) {
            m_softwarePosition.rx() = qBound(0.0, m_softwarePosition.x() + m_pointerSpeed * delta.x() / m_displaySize.width(), .999);
            m_softwarePosition.ry() = qBound(0.0, m_softwarePosition.y() + m_pointerSpeed * delta.y() / m_displaySize.height(), .999);
            m_phoneSession->drawPointer(true, m_softwarePosition.x(), m_softwarePosition.y());
            if (m_mouseButtons.testFlag(Qt::LeftButton)) sendSoftwareTouch(QEvent::MouseMove, Qt::NoButton);
        } else {
            m_device->sendControlOnlyMouse(delta.x(), delta.y(), quint8(int(m_mouseButtons) & 7), 0);
        }
    }
}

void ControlOnlyWindow::sendSoftwareTouch(QEvent::Type type, Qt::MouseButton button)
{
    const QPointF point(m_softwarePosition.x() * m_displaySize.width(), m_softwarePosition.y() * m_displaySize.height());
    QMouseEvent event(type, point, point, point, button, m_mouseButtons, Qt::NoModifier);
    m_device->mouseEvent(&event, m_displaySize, m_displaySize);
}

bool ControlOnlyWindow::event(QEvent *event)
{
    if (event->type() == QEvent::WindowDeactivate || event->type() == QEvent::Hide) {
        releaseInput();
    }
    return QWidget::event(event);
}

bool ControlOnlyWindow::eventFilter(QObject *watched, QEvent *event)
{
    const auto type = event->type();
    if (type != QEvent::KeyPress && type != QEvent::KeyRelease && type != QEvent::ShortcutOverride) {
        return false;
    }
    auto *widget = qobject_cast<QWidget *>(watched);
    if (!widget || widget->window() != this || !isActiveWindow()) {
        return false;
    }
    const bool binding = m_phoneSession && m_phoneSession->isBinding();
    if (m_captured || binding || !m_phoneBindingKeys.isEmpty()) {
        auto *key = static_cast<QKeyEvent *>(event);
        if (type == QEvent::ShortcutOverride) {
            key->accept();
            return true;
        }
        const bool down = type == QEvent::KeyPress;
        if (m_phoneBindingKeys.contains(key->key())) {
            if (!down && !key->isAutoRepeat()) m_phoneBindingKeys.remove(key->key());
            return true;
        }
        if (down && !key->isAutoRepeat() && key->key() != Qt::Key_Escape
                && binding && m_phoneSession->bindKey(*key)) {
            m_phoneBindingKeys.insert(key->key());
            return true;
        }
        if (!m_captured) return false;
        if (key->key() == Qt::Key_Escape) {
            if (down) {
                releaseInput();
            }
        } else if (m_device && (m_phoneEditing || (!m_game && m_typingEnabled && key->key() != Qt::Key_Control))) {
            if (down) m_ctrlPressed = false;
            m_device->keyEvent(key, m_displaySize, controlSize());
        } else if (key->key() == Qt::Key_Control) {
            if (!key->isAutoRepeat()) {
                if (!down && m_ctrlPressed) {
                    toggleMode();
                }
                const auto otherModifiers = Qt::AltModifier | Qt::MetaModifier;
                m_ctrlPressed = down && !(key->modifiers() & otherModifiers);
            }
        } else {
            if (down && !key->isAutoRepeat()) m_ctrlPressed = false;
            if (m_game && m_device && m_device->isCurrentCustomKeymap()) {
                m_device->keyEvent(key, m_displaySize, controlSize());
                if (!m_device->isCurrentCustomKeymap()) {
                    toggleMode();
                }
            } else if (!m_game && m_device && m_softwarePointer) {
                m_device->keyEvent(key, m_displaySize, controlSize());
            }
        }
        return true;
    }
    return false;
}

void ControlOnlyWindow::closeEvent(QCloseEvent *event)
{
    m_displayTimer.stop();
    if (m_displayQuery.state() != QProcess::NotRunning) {
        m_displayQuery.kill();
        m_displayQuery.waitForFinished(200);
    }
    if (m_device) emit manualDisconnect();
    releaseInput();
    const QPointer<qsc::IDevice> device = m_device;
    if (device) {
        QTimer::singleShot(0, device, [device] {
            if (device) {
                device->disconnectDevice();
            }
        });
    }
    QWidget::closeEvent(event);
}

void ControlOnlyWindow::deviceDisconnected()
{
    releaseInput();
    m_device.clear();
    close();
}

#ifdef Q_OS_WIN32
bool ControlOnlyWindow::nativeEvent(const QByteArray &type, void *message, NativeResult *result)
{
    auto *msg = static_cast<MSG *>(message);
    if (!m_captured || !m_device || msg->message != WM_INPUT || msg->hwnd != GetForegroundWindow()) {
        return QWidget::nativeEvent(type, message, result);
    }
    RAWINPUT input{};
    UINT size = sizeof(input);
    if (GetRawInputData(reinterpret_cast<HRAWINPUT>(msg->lParam), RID_INPUT, &input, &size, sizeof(RAWINPUTHEADER)) == sizeof(input)
        && input.header.dwType == RIM_TYPEMOUSE) {
        const RAWMOUSE &mouse = input.data.mouse;
        const int dx = mouse.usFlags & MOUSE_MOVE_ABSOLUTE ? 0 : qBound(-4096, int(mouse.lLastX), 4096);
        const int dy = mouse.usFlags & MOUSE_MOVE_ABSOLUTE ? 0 : qBound(-4096, int(mouse.lLastY), 4096);
        const auto button = [this](Qt::MouseButton key, bool down) {
            if (down && m_phoneEditing && m_softwarePointer && m_phoneSession && m_phoneSession->bindMouse(key)) return;
            if (m_game && m_phoneSession && !m_phoneSession->gameplayClickReady()) return;
            if (m_mouseButtons.testFlag(key) == down) {
                return;
            }
            if (!m_game) flushPointerMotion();
            m_mouseButtons.setFlag(key, down);
            if (m_game) {
                if (!m_device->isCurrentCustomKeymap()) {
                    toggleMode();
                    return;
                }
                const QSize extent = controlSize();
                const QPointF center(extent.width() / 2.0, extent.height() / 2.0);
                QMouseEvent event(down ? QEvent::MouseButtonPress : QEvent::MouseButtonRelease,
                                  center, center, center, key, m_mouseButtons, Qt::NoModifier);
                m_device->mouseEvent(&event, m_displaySize, extent);
            } else if (m_softwarePointer) {
                if (key == Qt::LeftButton) {
                    sendSoftwareTouch(down ? QEvent::MouseButtonPress : QEvent::MouseButtonRelease, key);
                }
            } else {
                m_device->sendControlOnlyMouse(0, 0, quint8(int(m_mouseButtons) & 7), 0);
            }
        };
        if (mouse.usButtonFlags & RI_MOUSE_LEFT_BUTTON_DOWN) button(Qt::LeftButton, true);
        if (mouse.usButtonFlags & RI_MOUSE_LEFT_BUTTON_UP) button(Qt::LeftButton, false);
        if (mouse.usButtonFlags & RI_MOUSE_RIGHT_BUTTON_DOWN) button(Qt::RightButton, true);
        if (mouse.usButtonFlags & RI_MOUSE_RIGHT_BUTTON_UP) button(Qt::RightButton, false);
        if (mouse.usButtonFlags & RI_MOUSE_MIDDLE_BUTTON_DOWN) button(Qt::MiddleButton, true);
        if (mouse.usButtonFlags & RI_MOUSE_MIDDLE_BUTTON_UP) button(Qt::MiddleButton, false);

        if (m_game) {
            if (!m_phoneSession || m_phoneSession->gameplayClickReady()) {
                m_device->mouseLookDelta(QPointF(dx, dy), m_displaySize, controlSize());
            }
        } else {
            if (mouse.usButtonFlags & RI_MOUSE_WHEEL) {
                m_wheel += qint16(mouse.usButtonData);
            }
            const int wheel = m_wheel / WHEEL_DELTA;
            m_wheel %= WHEEL_DELTA;
            m_pointerDelta += QPoint(dx, dy);
            if (wheel) {
                flushPointerMotion();
                if (!m_softwarePointer) m_device->sendControlOnlyMouse(0, 0, quint8(int(m_mouseButtons) & 7), wheel);
                else {
                    const QPointF point(m_softwarePosition.x() * m_displaySize.width(), m_softwarePosition.y() * m_displaySize.height());
                    QWheelEvent event(point, point, {}, QPoint(0, wheel * 120), m_mouseButtons,
                                      Qt::NoModifier, Qt::NoScrollPhase, false);
                    m_device->wheelEvent(&event, m_displaySize, m_displaySize);
                }
            } else if (!m_pointerDelta.isNull() && !m_pointerFlush.isActive()) {
                m_pointerFlush.start();
            }
        }
    }
    DefWindowProcW(msg->hwnd, msg->message, msg->wParam, msg->lParam);
    if (result) {
        *result = 0;
    }
    return true;
}
#endif
