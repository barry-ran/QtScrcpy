#ifndef DEVICEOPTIONSTATE_H
#define DEVICEOPTIONSTATE_H

#include <QHash>
#include <QRegularExpression>
#include <QStringList>
#include <QVector>

namespace DeviceOptionState {
inline bool isWirelessSerial(const QString &serial)
{
    return serial.contains(':') || serial.contains(QStringLiteral("_adb-tls-connect"));
}

struct UsbTransport
{
    QString id;
    bool ready = false;
    bool usb = false;
};

inline QHash<QString, UsbTransport> usbTransports(const QString &output)
{
    static const QRegularExpression entry(QStringLiteral(
        R"(^([^\s]+)\s+(device|offline|unauthorized|recovery|sideload|bootloader)(?:\s+(.*))?$)"));
    static const QRegularExpression id(QStringLiteral(R"((?:^|\s)transport_id:(\d+)(?:\s|$))"));
    static const QRegularExpression usb(QStringLiteral(R"((?:^|\s)usb:\S+)"));
    QHash<QString, UsbTransport> devices;
    for (const auto &line : output.split('\n')) {
        const auto match = entry.match(line.trimmed());
        if (match.hasMatch()) {
            UsbTransport transport;
            transport.id = id.match(match.captured(3)).captured(1);
            transport.usb = usb.match(match.captured(3)).hasMatch();
            transport.ready = match.captured(2) == "device";
            devices.insert(match.captured(1), transport);
        }
    }
    return devices;
}
inline bool canRestoreUsbMirror(bool sawLoss, const QString &previousId, const UsbTransport &transport,
                                bool wireless = false)
{
    const bool replaced = !previousId.isEmpty() && !transport.id.isEmpty() && transport.id != previousId;
    return (transport.usb || wireless) && transport.ready && (sawLoss || replaced);
}

enum class SensorPrivacy { Unknown, Unblocked, Blocked, Mixed };

inline SensorPrivacy sensorPrivacyState(const QString &output)
{
    if (!output.contains(QStringLiteral("SENSOR PRIVACY MANAGER STATE"), Qt::CaseInsensitive)) {
        return SensorPrivacy::Unknown;
    }
    // Only read is_enabled on the containing user object. Individual sensor entries can disagree.
    static const QRegularExpression token(QStringLiteral(
        R"(([{}])|\b(user_id)\s*[:=]\s*\d+\b|\bis_enabled\s*[:=]\s*(true|false)\b)"),
        QRegularExpression::CaseInsensitiveOption);
    struct Scope {
        bool user = false;
        SensorPrivacy state = SensorPrivacy::Unknown;
    };
    QVector<Scope> scopes;
    SensorPrivacy root = SensorPrivacy::Unknown;
    bool blocked = false;
    bool unblocked = false;
    bool incompleteUser = false;
    auto matches = token.globalMatch(output);
    while (matches.hasNext()) {
        const auto match = matches.next();
        if (match.captured(1) == "{") {
            scopes.append(Scope());
        } else if (match.captured(1) == "}") {
            if (scopes.isEmpty()) {
                return SensorPrivacy::Unknown;
            }
            const auto scope = scopes.takeLast();
            if (scope.user) {
                blocked |= scope.state == SensorPrivacy::Blocked;
                unblocked |= scope.state == SensorPrivacy::Unblocked;
                incompleteUser |= scope.state == SensorPrivacy::Unknown;
            } else if (scopes.isEmpty()) {
                root = scope.state;
            }
        } else if (!scopes.isEmpty()) {
            auto &scope = scopes.last();
            if (!match.captured(2).isEmpty()) {
                scope.user = true;
            } else {
                scope.state = match.captured(3).compare(QStringLiteral("true"), Qt::CaseInsensitive) == 0
                    ? SensorPrivacy::Blocked : SensorPrivacy::Unblocked;
            }
        }
    }
    if (incompleteUser || !scopes.isEmpty()) {
        return SensorPrivacy::Unknown;
    }
    if (blocked && unblocked) {
        return SensorPrivacy::Mixed;
    }
    if (blocked || unblocked) {
        return blocked ? SensorPrivacy::Blocked : SensorPrivacy::Unblocked;
    }
    return root;
}

inline bool sensorPrivacyServiceUnavailable(const QString &output)
{
    return output.contains(QStringLiteral("Can't find service: sensor_privacy"), Qt::CaseInsensitive)
        || output.contains(QStringLiteral("No such service: sensor_privacy"), Qt::CaseInsensitive);
}

inline SensorPrivacy sensorServicePrivacyState(const QString &output)
{
    // SensorService reports the global policy separately from per-sensor privacy.
    static const QRegularExpression line(QStringLiteral(
        R"(^[ \t]*Sensor Privacy:[ \t]*(enabled|disabled)[ \t]*\r?$)"),
        QRegularExpression::CaseInsensitiveOption | QRegularExpression::MultilineOption);
    auto matches = line.globalMatch(output);
    SensorPrivacy state = SensorPrivacy::Unknown;
    while (matches.hasNext()) {
        const auto reported = matches.next().captured(1).compare(QStringLiteral("enabled"), Qt::CaseInsensitive) == 0
            ? SensorPrivacy::Blocked : SensorPrivacy::Unblocked;
        if (state != SensorPrivacy::Unknown && state != reported) {
            return SensorPrivacy::Unknown;
        }
        state = reported;
    }
    return state;
}

inline bool supportsSensorPrivacyWrite(const QString &device, const QString &sdk)
{
    return device.trimmed() == QStringLiteral("curtana") && sdk.trimmed() == QStringLiteral("31");
}

inline bool sensorPrivacyWriteAccepted(const QString &output)
{
    // A void setter returns only the exception status word. A getter can return an extra word.
    static const QRegularExpression reply(QStringLiteral(
        R"(^Result:[ \t]*Parcel\([ \t]*00000000[ \t]*(?:'[^'\r\n]*')?[ \t]*\)$)"));
    return reply.match(output.trimmed()).hasMatch();
}

} // namespace DeviceOptionState

#endif // DEVICEOPTIONSTATE_H
