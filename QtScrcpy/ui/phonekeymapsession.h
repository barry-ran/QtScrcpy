#pragma once

#include <QObject>
#include <QTcpServer>
#include <QPointer>
#include <QProcess>
#include <QTimer>
#include "adbprocess.h"

class QJsonObject;
class QKeyEvent;
class QTcpSocket;

class PhoneKeymapSession final : public QObject
{
    Q_OBJECT
public:
    explicit PhoneKeymapSession(QString serial, QString selected, QObject *parent);
    ~PhoneKeymapSession() override;
    void start();
    void setSelected(const QString &name);
    void setPointerVisible(bool visible);
    void drawPointer(bool visible, double x, double y);
    void setEditorGamePointer(bool enabled);
    void showTypingToggle(bool available, bool enabled);
    bool gameplayClickReady() const { return !m_authenticated || m_launcherLocked; }
    bool bindKey(const QKeyEvent &event);
    bool bindMouse(Qt::MouseButton button);
    bool isBinding() const { return m_authenticated && m_editing && m_binding; }

signals:
    void editingChanged(bool active);
    void mapSelected(const QString &name);
    void startupFailed(const QString &message);
    void startupProgress(const QString &message);
    void pointerSpeedChanged(int percent);
    void typingChanged(bool enabled);
    void ready();

private:
    enum class Stage { Package, Install, Permission, Launch };
    void runAdb(Stage stage, const QStringList &arguments);
    void checkPermission();
    void receive();
    void send(const QJsonObject &packet);
    void sendList();
    void handlePacket(const QJsonObject &packet);
    void save(const QJsonObject &packet);

    QString m_serial;
    QString m_selected;
    QByteArray m_token;
    QTcpServer m_server;
    qsc::AdbProcess m_adb;
    QPointer<QTcpSocket> m_socket;
    QTimer m_timeout;
    quint16 m_port = 0;
    bool m_reverseInstalled = false;
    QProcess m_activity;
    Stage m_stage = Stage::Package;
    bool m_authenticated = false;
    bool m_editing = false;
    bool m_binding = false;
    bool m_pointerVisible = true;
    bool m_launcherLocked = false;
    int m_pointerChange = 0;
    bool m_physicalBinding = false;
};
