#include "dialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QFileInfo>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QProcess>
#include <QPushButton>
#include <QVBoxLayout>
#include <QUuid>

#include "config.h"
#include "deviceoptionstate.h"
#include "ui_dialog.h"
#include "../QtScrcpyCore/src/adb/adbprocessimpl.h"

namespace {
constexpr int reconnectPollMs = 1000;

enum class SensorAction { Check, Block, Unblock };
} // namespace

QProcess *Dialog::runDeviceOptionAdb(const QStringList &args, const AdbCompletion &completion)
{
    const auto path = AdbProcessImpl::getAdbPath();
    if (path.isEmpty()) {
        QTimer::singleShot(0, this, [this, completion] { completion(false, tr("ADB executable was not found.")); });
        return nullptr;
    }

    auto *process = new QProcess(this);
    auto *timeout = new QTimer(process);
    timeout->setSingleShot(true);
    connect(timeout, &QTimer::timeout, process, &QProcess::kill);
    const auto finish = [process, timeout, completion](bool ok) {
        timeout->stop();
        auto output = QString::fromUtf8(process->readAllStandardOutput()).trimmed();
        const auto error = QString::fromUtf8(process->readAllStandardError()).trimmed();
        if (ok && output.isEmpty()) {
            output = error;
        } else if (!ok) {
            output = error.isEmpty() ? output : error;
            if (output.isEmpty()) {
                output = process->errorString();
            }
        }
        process->deleteLater();
        completion(ok, output);
    };
    connect(process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [finish](int code, QProcess::ExitStatus status) {
        finish(status == QProcess::NormalExit && code == 0);
    });
    connect(process, &QProcess::errorOccurred, this, [finish](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            finish(false);
        }
    });
    timeout->start(5000);
    process->start(path, args);
    return process;
}

QCheckBox *Dialog::createReconnectOption(QWidget *parent)
{
    auto *enabled = new QCheckBox(tr("Restore session after connection returns"), parent);
    enabled->setChecked(Config::getInstance().reconnectUsbMirror());
    m_reconnectTimer.setInterval(reconnectPollMs);
    connect(&m_reconnectTimer, &QTimer::timeout, this, &Dialog::pollReconnect);
    connect(enabled, &QCheckBox::toggled, this, [this](bool enabled) {
        Config::getInstance().setReconnectUsbMirror(enabled);
        if (enabled && !m_recoverableConnections.isEmpty()) {
            pollReconnect();
            m_reconnectTimer.start();
        } else if (!enabled) {
            m_reconnectTimer.stop();
            for (auto it = m_recoverableConnections.begin(); it != m_recoverableConnections.end();) {
                if (it->waiting) {
                    it = m_recoverableConnections.erase(it);
                } else {
                    it->transportId.clear();
                    it->transportConfirmed = false;
                    it->sawLoss = false;
                    ++it;
                }
            }
        }
    });
    return enabled;
}

void Dialog::rememberConnection(const qsc::DeviceParams &params)
{
    if ((!params.display && !params.controlOnly) || params.serial.startsWith("emulator-")) {
        return;
    }
    RecoverableConnection mirror;
    mirror.params = params;
    mirror.wireless = DeviceOptionState::isWirelessSerial(params.serial);
    m_recoverableConnections.insert(params.serial, mirror);
    if (Config::getInstance().reconnectUsbMirror()) {
        pollReconnect();
        m_reconnectTimer.start();
    }
}

void Dialog::cancelReconnect(const QString &serial)
{
    if (serial.isEmpty()) {
        m_recoverableConnections.clear();
    } else {
        m_recoverableConnections.remove(serial);
    }
    if (m_recoverableConnections.isEmpty()) {
        m_reconnectTimer.stop();
    }
}

void Dialog::pollReconnect()
{
    for (auto it = m_recoverableConnections.begin(); it != m_recoverableConnections.end();) {
        if (it->waiting && it->reconnectDeadline.hasExpired()) {
            it = m_recoverableConnections.erase(it);
        } else {
            ++it;
        }
    }
    if (m_recoverableConnections.isEmpty()) {
        m_reconnectTimer.stop();
        return;
    }
    if (m_reconnectProcess) {
        return;
    }

    m_reconnectProcess = runDeviceOptionAdb({"devices", "-l"}, [this](bool ok, const QString &output) {
        m_reconnectProcess.clear();
        if (!ok || !output.startsWith("List of devices attached") || !Config::getInstance().reconnectUsbMirror()) {
            return;
        }
        const auto devices = DeviceOptionState::usbTransports(output);
        for (auto it = m_recoverableConnections.cbegin(); it != m_recoverableConnections.cend(); ++it) {
            const auto device = devices.value(it.key());
            if (!it->wireless && device.ready && !device.usb) {
                // Some Windows ADB builds omit the USB path in the long listing.
                m_reconnectProcess = runDeviceOptionAdb({"-d", "get-serialno"},
                    [this, output](bool usbOk, const QString &serial) {
                    m_reconnectProcess.clear();
                    updateReconnect(output, usbOk ? serial : QString());
                });
                return;
            }
        }
        updateReconnect(output, QString());
        if (m_connectionInProgress) return;
        for (auto it = m_recoverableConnections.begin(); it != m_recoverableConnections.end(); ++it) {
            const QString endpoint = it.key();
            if (!it->wireless || !it->waiting || !it->sawLoss || !it->wirelessRetry.hasExpired()
                || it->reconnectDeadline.hasExpired() || devices.value(endpoint).ready || !endpoint.contains(':')) {
                continue;
            }
            it->wirelessRetry = QDeadlineTimer(3000);
            m_reconnectProcess = runDeviceOptionAdb({"connect", endpoint}, [this](bool, const QString &) {
                m_reconnectProcess.clear();
            });
            break;
        }
    });
}

void Dialog::updateReconnect(const QString &output, const QString &singleUsbSerial)
{
    if (!Config::getInstance().reconnectUsbMirror()) {
        return;
    }
    const auto devices = DeviceOptionState::usbTransports(output);
    for (auto it = m_recoverableConnections.begin(); it != m_recoverableConnections.end(); ++it) {
        auto device = devices.value(it.key());
        device.usb = device.usb || it.key() == singleUsbSerial;
        if (!it->transportConfirmed) {
            if ((device.usb || it->wireless) && device.ready) {
                it->transportConfirmed = true;
                it->transportId = device.id;
            }
            continue;
        }

        // A stream failure alone never triggers recovery on an unchanged, ready transport.
        it->sawLoss |= !device.ready;
        if (!it->waiting || it->reconnectDeadline.hasExpired() || m_connectionInProgress
            || !DeviceOptionState::canRestoreUsbMirror(it->sawLoss, it->transportId, device, it->wireless)) {
            continue;
        }

        auto params = it->params;
        params.startApp.clear();
        m_recoverableConnections.erase(it);
        beginConnectionAttempt(params.serial, tr("Reconnecting to %1…").arg(connectionDeviceLabel(params.serial)));
        requestDeviceConnection(params);
        return;
    }
}

QWidget *Dialog::createSensorPrivacyPanel(QWidget *parent)
{
    auto *panel = new QGroupBox(tr("Sensor privacy"), parent);
    auto *layout = new QVBoxLayout(panel);
    m_sensorPrivacyDevice = new QComboBox(panel);
    m_sensorPrivacyDevice->setPlaceholderText(tr("Select a device."));
    m_sensorPrivacyDevice->setAccessibleName(tr("Select a device."));
    layout->addWidget(m_sensorPrivacyDevice);
    auto *buttons = new QWidget(panel);
    auto *row = new QHBoxLayout(buttons);
    row->setContentsMargins(0, 0, 0, 0);
    auto *disable = new QPushButton(tr("Turn sensors off"), buttons);
    auto *enable = new QPushButton(tr("Turn sensors on"), buttons);
    auto *check = new QPushButton(tr("Check status"), buttons);
    row->addWidget(disable);
    row->addWidget(enable);
    row->addWidget(check);
    auto *status = new QLabel(tr("Sensor privacy depends on the phone's Android build and permissions."), panel);
    status->setWordWrap(true);
    status->setTextFormat(Qt::PlainText);
    layout->addWidget(buttons);
    layout->addWidget(status);

    const auto run = [this, buttons, status](SensorAction action) {
        const auto serial = m_sensorPrivacyDevice->currentText().trimmed();
        if (serial.isEmpty()) {
            status->setText(tr("Select a device."));
            return;
        }
        buttons->setEnabled(false);
        m_sensorPrivacyDevice->setEnabled(false);
        const auto report = [this, buttons, status, serial](const QString &message) {
            buttons->setEnabled(true);
            m_sensorPrivacyDevice->setEnabled(true);
            status->setText(serial + QStringLiteral(": ") + message);
        };
        const QStringList shell {"-s", serial, "shell"};
        const auto showState = [this, report, action](DeviceOptionState::SensorPrivacy state, const QString &diagnostics) {
            using DeviceOptionState::SensorPrivacy;
            QString message;
            if (state == SensorPrivacy::Blocked) {
                message = tr("Sensors Off is active.");
            } else if (state == SensorPrivacy::Unblocked) {
                message = tr("Sensor access is not blocked globally.");
            } else if (state == SensorPrivacy::Mixed) {
                message = tr("Sensor privacy differs between Android users.");
            } else if (diagnostics.contains("Permission Denial", Qt::CaseInsensitive)
                       || diagnostics.contains("Permission denied", Qt::CaseInsensitive)
                       || diagnostics.contains("SecurityException", Qt::CaseInsensitive)) {
                message = tr("Android denied access to the sensor privacy status.");
            } else if (DeviceOptionState::sensorPrivacyServiceUnavailable(diagnostics)) {
                message = tr("Sensor privacy service is unavailable on this phone.");
            } else {
                message = tr("Could not read the Sensors Off state on this phone.");
            }

            if (action != SensorAction::Check) {
                if (state == SensorPrivacy::Unknown) {
                    message = tr("Command accepted. %1").arg(message);
                } else {
                    const auto expected = action == SensorAction::Block ? SensorPrivacy::Blocked : SensorPrivacy::Unblocked;
                    if (state != expected) {
                        message = tr("The reported state did not match the request. %1").arg(message);
                    }
                }
            }
            report(message);
        };

        const auto readState = [this, shell, showState] {
            runDeviceOptionAdb(shell + QStringList{"dumpsys", "sensor_privacy"},
                [this, shell, showState](bool ok, const QString &output) {
                using DeviceOptionState::SensorPrivacy;
                const auto state = ok ? DeviceOptionState::sensorPrivacyState(output) : SensorPrivacy::Unknown;
                if (state != SensorPrivacy::Unknown || DeviceOptionState::sensorPrivacyServiceUnavailable(output)) {
                    showState(state, output);
                    return;
                }
                runDeviceOptionAdb(shell + QStringList{"dumpsys", "sensorservice"},
                    [this, showState, output](bool fallbackOk, const QString &fallbackOutput) {
                    const auto fallbackState = fallbackOk
                        ? DeviceOptionState::sensorServicePrivacyState(fallbackOutput) : SensorPrivacy::Unknown;
                    showState(fallbackState, output + QLatin1Char('\n') + fallbackOutput);
                    if (!fallbackOk && !fallbackOutput.isEmpty()) {
                        outLog(fallbackOutput);
                    }
                });
            });
        };

        if (action == SensorAction::Check) {
            readState();
            return;
        }
        const auto identifyFailed = [this, report](const QString &output) {
            report(tr("Could not identify the phone's Android build."));
            if (!output.isEmpty()) {
                outLog(output);
            }
        };
        const auto useVerifiedFallback = [this, shell, report, readState, identifyFailed, action](bool denied) {
            const auto notSupported = [this, report, denied] {
                report(denied ? tr("Android denied permission to change global sensor privacy.")
                              : tr("This phone does not expose a supported global Sensors Off control."));
            };
            runDeviceOptionAdb(shell + QStringList{"getprop ro.product.device; getprop ro.build.version.sdk"},
                [this, shell, report, readState, identifyFailed, notSupported, action](bool ok, const QString &output) {
                const auto values = output.split(QLatin1Char('\n'));
                if (!ok || values.size() != 2 || values.at(0).trimmed().isEmpty() || values.at(1).trimmed().isEmpty()) {
                    identifyFailed(output);
                    return;
                }
                if (!DeviceOptionState::supportsSensorPrivacyWrite(values.at(0), values.at(1))) {
                    notSupported();
                    return;
                }
                const QString value = action == SensorAction::Block ? QStringLiteral("1") : QStringLiteral("0");
                runDeviceOptionAdb(shell + QStringList{"service", "call", "sensor_privacy", "8", "i32", value},
                    [this, report, readState](bool writeOk, const QString &result) {
                    if (writeOk && DeviceOptionState::sensorPrivacyWriteAccepted(result)) {
                        QTimer::singleShot(200, this, readState);
                        return;
                    }
                    report(tr("The phone rejected the Sensors Off command."));
                    if (!result.isEmpty()) outLog(result);
                });
            });
        };
        const QString apk = QCoreApplication::applicationDirPath() + QStringLiteral("/QtScrcpyKeymapEditor.apk");
        if (!QFileInfo::exists(apk)) {
            useVerifiedFallback(false);
            return;
        }
        const QString remote = QStringLiteral("/data/local/tmp/qtscrcpy-sensors-%1.apk")
            .arg(QUuid::createUuid().toString(QUuid::Id128));
        runDeviceOptionAdb({"-s", serial, "push", apk, remote},
            [this, shell, remote, action, showState, useVerifiedFallback](bool ok, const QString &output) {
            if (!ok) {
                runDeviceOptionAdb(shell + QStringList{"rm", "-f", remote}, [](bool, const QString &) {});
                if (!output.isEmpty()) outLog(output);
                useVerifiedFallback(false);
                return;
            }
            const QString command = QStringLiteral(
                "chmod 444 %1 && CLASSPATH=%1 app_process / org.qtscrcpy.keymapeditor.SensorPrivacyCli %2; rm -f %1")
                .arg(remote, action == SensorAction::Block ? QStringLiteral("off") : QStringLiteral("on"));
            runDeviceOptionAdb(shell + QStringList{command},
                [showState, useVerifiedFallback](bool executed, const QString &result) {
                using DeviceOptionState::SensorPrivacy;
                if (executed && result == "SENSOR_PRIVACY_BLOCKED") {
                    showState(SensorPrivacy::Blocked, {});
                } else if (executed && result == "SENSOR_PRIVACY_UNBLOCKED") {
                    showState(SensorPrivacy::Unblocked, {});
                } else {
                    useVerifiedFallback(executed && result == "SENSOR_PRIVACY_DENIED");
                }
            });
        });
    };
    connect(disable, &QPushButton::clicked, this, [run] { run(SensorAction::Block); });
    connect(enable, &QPushButton::clicked, this, [run] { run(SensorAction::Unblock); });
    connect(check, &QPushButton::clicked, this, [run] { run(SensorAction::Check); });
    return panel;
}
