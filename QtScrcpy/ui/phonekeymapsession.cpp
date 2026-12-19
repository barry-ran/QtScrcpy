#include "phonekeymapsession.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaEnum>
#include "../QtScrcpyCore/include/keymapphysicalkey.h"
#include <QRegularExpression>
#include <QSettings>
#include <QTcpSocket>
#include <QUuid>

#include "config.h"
#include "keymapeditor.h"
#include "keymapfiles.h"
#include "../QtScrcpyCore/src/adb/adbprocessimpl.h"

#include <utility>

namespace {
constexpr int maxPacketBytes = 1024 * 1024;

QString revision(const QByteArray &script)
{
    return QString::fromLatin1(QCryptographicHash::hash(script, QCryptographicHash::Sha256).toHex());
}

QString tcpEndpoint(quint16 port)
{
    return QStringLiteral("tcp:%1").arg(port);
}
}

PhoneKeymapSession::PhoneKeymapSession(QString serial, QString selected, QObject *parent)
    : QObject(parent), m_serial(std::move(serial)), m_selected(std::move(selected))
{
    m_timeout.setSingleShot(true);
    connect(&m_timeout, &QTimer::timeout, this, [this] {
        emit startupFailed(tr("Phone editor startup timed out. Check the USB connection and overlay permission."));
    });
    connect(&m_adb, &qsc::AdbProcess::adbProcessResult, this, [this](auto result) {
        if (result == qsc::AdbProcess::AER_SUCCESS_START) {
            return;
        }
        if (result != qsc::AdbProcess::AER_SUCCESS_EXEC) {
            emit startupFailed(tr("Could not create the USB connection to the phone editor."));
            return;
        }
        m_reverseInstalled = true;
        runAdb(Stage::Package, {"shell", "dumpsys", "package", "org.qtscrcpy.keymapeditor"});
    });
    connect(&m_activity, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            emit startupFailed(tr("Could not start ADB for the phone editor."));
        }
    });
    connect(&m_activity, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this](int code, QProcess::ExitStatus status) {
        const QString output = QString::fromUtf8(m_activity.readAllStandardOutput()).trimmed();
        const QByteArray error = m_activity.readAllStandardError();
        if (status != QProcess::NormalExit || (code && m_stage != Stage::Permission)) {
            emit startupFailed(m_stage == Stage::Install
                ? tr("Android rejected the phone editor installation. Check the installation prompt and USB debugging settings.")
                : tr("Could not start the phone editor. Check the USB connection."));
            return;
        }
        switch (m_stage) {
        case Stage::Package: {
            static const QRegularExpression version(QStringLiteral(R"(\bversionCode=(\d+))"));
            if (version.match(output).captured(1).toInt() >= 27) {
                checkPermission();
                return;
            }
            const QString apk = QCoreApplication::applicationDirPath() + QStringLiteral("/QtScrcpyKeymapEditor.apk");
            if (!QFileInfo(apk).isFile()) {
                emit startupFailed(tr("The phone editor APK is missing from this QtScrcpy package."));
                return;
            }
            emit startupProgress(tr("Installing the phone editor. Check the phone for an installation prompt."));
            runAdb(Stage::Install, {"install", "-r", apk});
            break;
        }
        case Stage::Install:
            if (output.section(QLatin1Char('\n'), -1).trimmed() != QStringLiteral("Success")) {
                emit startupFailed(tr("Android rejected the phone editor installation. Check the installation prompt and USB debugging settings."));
                return;
            }
            checkPermission();
            break;
        case Stage::Permission: {
            static const QRegularExpression allowed(QStringLiteral(R"(SYSTEM_ALERT_WINDOW:\s*allow\b)"));
            emit startupProgress(allowed.match(output).hasMatch()
                ? tr("Opening the phone editor…")
                : tr("Opening the phone editor. Allow display over other apps if Android asks."));
            m_timeout.start(120000);
            runAdb(Stage::Launch, {"shell", "am", "start", "-n", "org.qtscrcpy.keymapeditor/.SessionActivity",
                "--es", "token", QString::fromLatin1(m_token), "--ei", "port", QString::number(m_port)});
            break;
        }
        case Stage::Launch:
            if (!m_authenticated && (output.contains(QStringLiteral("Error"), Qt::CaseInsensitive)
                    || error.contains("Error"))) {
                emit startupFailed(tr("Could not start the phone editor. Check the USB connection."));
            }
            break;
        }
    });
    connect(&m_server, &QTcpServer::newConnection, this, [this] {
        while (auto *socket = m_server.nextPendingConnection()) {
            if (m_socket) {
                socket->deleteLater();
                continue;
            }
            m_socket = socket;
            socket->setReadBufferSize(maxPacketBytes + 1);
            connect(socket, &QTcpSocket::readyRead, this, &PhoneKeymapSession::receive);
            connect(socket, &QTcpSocket::disconnected, this, [this, socket] {
                m_socket.clear();
                socket->deleteLater();
                if (m_editing) {
                    m_editing = false;
                    emit editingChanged(false);
                }
                if (m_authenticated) {
                    m_authenticated = false;
                    if (m_timeout.isActive()) {
                        emit startupFailed(tr("Could not start the phone editor. Check the USB connection."));
                    } else {
                        deleteLater();
                    }
                }
            });
            receive();
        }
    });
}

void PhoneKeymapSession::runAdb(Stage stage, const QStringList &arguments)
{
    m_stage = stage;
    m_activity.start(AdbProcessImpl::getAdbPath(), QStringList{QStringLiteral("-s"), m_serial} + arguments);
}

void PhoneKeymapSession::checkPermission()
{
    emit startupProgress(tr("Checking the phone editor overlay permission…"));
    runAdb(Stage::Permission, {"shell", "appops", "get", "org.qtscrcpy.keymapeditor", "SYSTEM_ALERT_WINDOW"});
}

PhoneKeymapSession::~PhoneKeymapSession()
{
    if (m_socket) {
        disconnect(m_socket, nullptr, this, nullptr);
        m_socket->abort();
    }
    if (m_reverseInstalled) {
        auto *cleanup = new qsc::AdbProcess(QCoreApplication::instance());
        connect(cleanup, &qsc::AdbProcess::adbProcessResult, cleanup, [cleanup](auto result) {
            if (result != qsc::AdbProcess::AER_SUCCESS_START) {
                cleanup->deleteLater();
            }
        });
        cleanup->execute(m_serial, {QStringLiteral("reverse"), QStringLiteral("--remove"), tcpEndpoint(m_port)});
    }
}

void PhoneKeymapSession::start()
{
    if (!m_server.listen(QHostAddress::LocalHost)) {
        emit startupFailed(tr("Could not create the USB connection to the phone editor."));
        return;
    }
    m_port = m_server.serverPort();
    m_token = QUuid::createUuid().toRfc4122().toHex();
    m_timeout.start(120000);
    emit startupProgress(tr("Checking the phone editor…"));
    const QString endpoint = tcpEndpoint(m_port);
    m_adb.execute(m_serial, {QStringLiteral("reverse"), QStringLiteral("--no-rebind"), endpoint, endpoint});
}

void PhoneKeymapSession::setSelected(const QString &name)
{
    if (m_selected == name) return;
    m_selected = name;
    if (m_authenticated && !m_editing) sendList();
}

void PhoneKeymapSession::drawPointer(bool visible, double x, double y)
{
    send({{"op", "drawPointer"}, {"visible", visible}, {"x", x}, {"y", y}});
}

void PhoneKeymapSession::setEditorGamePointer(bool enabled)
{
    send({{"op", "editorPointer"}, {"game", enabled}});
}
void PhoneKeymapSession::showTypingToggle(bool available, bool enabled)
{
    send({{"op", "typing"}, {"available", available}, {"enabled", enabled}});
}

void PhoneKeymapSession::setPointerVisible(bool visible)
{
    if (m_pointerVisible == visible) return;
    m_pointerVisible = visible;
    m_launcherLocked = false;
    ++m_pointerChange;
    if (m_authenticated) send({{"op", "pointer"}, {"visible", visible}, {"change", m_pointerChange}});
}

bool PhoneKeymapSession::bindKey(const QKeyEvent &event)
{
    if (!m_authenticated || !m_editing || !m_binding) {
        return false;
    }
    const auto names = QMetaEnum::fromType<Qt::Key>();
    const int logical = event.key();
    const char *name = logical == Qt::Key_unknown ? nullptr : names.valueToKey(logical);
    if (m_physicalBinding || !name) {
        const int physical = qsc::physicalKey(event);
        name = physical == Qt::Key_unknown ? nullptr : names.valueToKey(physical);
    }
    if (name) {
        m_binding = false;
        send({{"op", "bindingKey"}, {"key", QString::fromLatin1(name)}});
    }
    return true;
}

bool PhoneKeymapSession::bindMouse(Qt::MouseButton button)
{
    if (!m_authenticated || !m_editing || !m_binding) return false;
    if (button != Qt::LeftButton && button != Qt::RightButton) return false;
    m_binding = false;
    send({{"op", "bindingKey"}, {"key", button == Qt::LeftButton ? "LeftButton" : "RightButton"}});
    return true;
}

void PhoneKeymapSession::receive()
{
    const QPointer<QTcpSocket> socket = m_socket;
    while (socket && socket->canReadLine()) {
        const QByteArray line = socket->readLine(maxPacketBytes + 1);
        const auto packet = QJsonDocument::fromJson(line).object();
        if (packet.isEmpty() || !line.endsWith('\n')) {
            socket->disconnectFromHost();
            return;
        }
        handlePacket(packet);
    }
    if (socket && socket->bytesAvailable() > maxPacketBytes) {
        socket->disconnectFromHost();
    }
}

void PhoneKeymapSession::handlePacket(const QJsonObject &packet)
{
    const auto operation = packet.value("op").toString();
    if (!m_authenticated) {
        if (operation != QStringLiteral("hello") || packet.value("token").toString().toLatin1() != m_token) {
            m_socket->disconnectFromHost();
            return;
        }
        m_authenticated = true;
        m_server.close();
        sendList();
    } else if (operation == QStringLiteral("ready") && m_timeout.isActive()) {
        m_timeout.stop();
        send({{"op", "pointer"}, {"visible", m_pointerVisible}, {"change", m_pointerChange}});
        emit ready();
    } else if (operation == QStringLiteral("pointer") && !m_pointerVisible
               && packet.value("change").toInt(-1) == m_pointerChange) {
        m_launcherLocked = !packet.value("visible").toBool(true);
    } else if (operation == QStringLiteral("list")) {
        sendList();
    } else if (operation == QStringLiteral("save") && m_editing) {
        save(packet);
    } else if (operation == QStringLiteral("typing") && m_pointerVisible) {
        emit typingChanged(packet.value("enabled").toBool());
    } else if (operation == QStringLiteral("pointerSpeed") && m_editing) {
        emit pointerSpeedChanged(qBound(50, packet.value("percent").toInt(100), 300));
    } else if (operation == QStringLiteral("labels") && m_editing) {
        Config::getInstance().setKeyMapLabelsOnly(packet.value("enabled").toBool());
    } else if (operation == QStringLiteral("select") && m_editing) {
        const QString name = packet.value("name").toString();
        if (packet.value("name").isString() && (name.isEmpty() || KeyMapFiles::names().contains(name))) {
            m_selected = name;
            emit mapSelected(name);
        }
    } else if (operation == QStringLiteral("editing")) {
        m_editing = packet.value("enabled").toBool();
        m_binding = false;
        emit editingChanged(m_editing);
    } else if (operation == QStringLiteral("binding") && m_editing) {
        m_binding = packet.value("enabled").toBool();
        m_physicalBinding = packet.value("physical").toBool();
    }
}

void PhoneKeymapSession::send(const QJsonObject &packet)
{
    const QByteArray line = QJsonDocument(packet).toJson(QJsonDocument::Compact);
    if (m_socket && line.size() < maxPacketBytes) {
        m_socket->write(line + '\n');
    }
}

void PhoneKeymapSession::sendList()
{
    QJsonArray maps;
    int budget = maxPacketBytes - 1024;
    for (const QString &name : KeyMapFiles::names()) {
        QByteArray script;
        if (!KeyMapFiles::read(name, script) || script.size() > budget) {
            continue;
        }
        const auto document = QJsonDocument::fromJson(script);
        if (document.isObject()) {
            maps.append(QJsonObject{{"name", name}, {"revision", revision(script)}, {"document", document.object()}});
            budget -= script.size() + 128 + name.toUtf8().size();
        }
    }
    const QSettings settings;
    const int old = settings.value("usbPointerSpeed", 200).toInt();
    const int migrated = old <= 200 ? old / 2 : 100 + (old - 200) * 3 / 2;
    const int speed = qBound(50, settings.value("usbPointerSpeedPercent", migrated).toInt(), 300);
    send({{"op", "list"}, {"selected", m_selected}, {"labelsOnly", Config::getInstance().keyMapLabelsOnly()},
          {"pointerSpeed", speed}, {"maps", maps}});
}

void PhoneKeymapSession::save(const QJsonObject &packet)
{
    const QString name = packet.value("name").toString();
    const auto expected = packet.value("revision").toString();
    const auto document = packet.value("document").toObject();
    QByteArray prior;
    const bool exists = KeyMapFiles::read(name, prior);
    const bool matches = exists ? revision(prior) == expected : expected.isEmpty();
    const QByteArray script = QJsonDocument(document).toJson();
    QString validationError;
    const bool ok = matches && document.value("switchKey").isString()
        && document.value("keyMapNodes").isArray() && KeyMapEditor::validateDocument(document, &validationError)
        && KeyMapFiles::write(name, script, exists);
    send({{"op", "saved"}, {"ok", ok}, {"name", name}, {"revision", ok ? revision(script) : QString()},
          {"error", validationError}});
    if (ok) {
        m_selected = name;
        emit mapSelected(name);
        sendList();
    }
}
