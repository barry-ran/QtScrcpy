#pragma once

#include <QCoreApplication>
#include <QEvent>
#include <QPointer>
#include <QSet>
#include <QTimer>
#include <QWidget>
#include "QtScrcpyCore.h"
#include <QProcess>
#include <QElapsedTimer>

class QLabel;
class QComboBox;
class QPushButton;
class QSlider;
class PhoneKeymapSession;

class ControlOnlyWindow final : public QWidget
{
    Q_OBJECT
public:
    explicit ControlOnlyWindow(qsc::IDevice *device, QWidget *parent);
    void deviceDisconnected();

signals:
    void manualDisconnect();

private:
    bool event(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
    void closeEvent(QCloseEvent *event) override;
#ifdef Q_OS_WIN32
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    using NativeResult = qintptr;
#else
    using NativeResult = long;
#endif
    bool nativeEvent(const QByteArray &type, void *message, NativeResult *result) override;
#endif
    void capture();
    void releaseInput();
    void toggleMode();
    void applyPointerJoystick(bool leavingGame = false);
    bool loadControlMap();
    void refreshDisplay();
    void updateStatus();
    void editOnPhone();
    QSize controlSize() const;

    QPointer<qsc::IDevice> m_device;
    QProcess m_displayQuery;
    QElapsedTimer m_displayQueryStarted;
    QTimer m_displayTimer;
    QSize m_displaySize;
    int m_rotation = -1;
    QLabel *m_status = nullptr;
    QWidget *m_phoneProgress = nullptr;
    QLabel *m_phoneStatus = nullptr;
    QPushButton *m_capture = nullptr;
    QString m_selectedMap;
    QPointer<PhoneKeymapSession> m_phoneSession;
    bool m_phoneEditing = false;
    bool m_phoneReady = false;
    bool m_softwarePointer = false;
    bool m_browsingPointer = false;
    bool m_typingEnabled = false;
    QString m_loadedControlMap;
    QPointF m_softwarePosition{.5, .5};
    double m_pointerSpeed = 1.;
    QSlider *m_speedSlider = nullptr;
    void sendSoftwareTouch(QEvent::Type type, Qt::MouseButton button);
    QSet<int> m_phoneBindingKeys;
    Qt::MouseButtons m_mouseButtons;
    int m_wheel = 0;
    QTimer m_pointerFlush;
    QPoint m_pointerDelta;
    void flushPointerMotion();
    bool m_captured = false;
    bool m_game = false;
    bool m_ctrlPressed = false;
};
