#include "barcodevolumelistener.h"

#include <QDateTime>
#include <QDebug>

BarcodeDeviceInputListener::BarcodeDeviceInputListener(QObject *parent) : QObject(parent) {}

BarcodeDeviceInputListener::~BarcodeDeviceInputListener()
{
    stop();
}

void BarcodeDeviceInputListener::start(const QString &serial, const QString &adbPath, bool watchTouch)
{
    stop();
    if (serial.isEmpty() || adbPath.isEmpty()) {
        return;
    }
    m_watchTouch = watchTouch;

    m_process = new QProcess(this);
    connect(m_process, &QProcess::readyReadStandardOutput, this, &BarcodeDeviceInputListener::onReadyRead);
    connect(m_process, &QProcess::errorOccurred, this, &BarcodeDeviceInputListener::onProcessError);

    QStringList args;
    // shell -tt 强制分配远程 PTY，确保 getevent 输出不被缓冲，按键/触摸实时到达
    args << "-s" << serial << "shell" << "-tt" << "getevent -l";
    m_process->start(adbPath, args, QIODevice::ReadOnly | QIODevice::Text);
    qInfo() << "[Barcode] device input listener started:" << serial << "watchTouch:" << watchTouch;
}

void BarcodeDeviceInputListener::stop()
{
    if (!m_process) {
        return;
    }
    QProcess *p = m_process;
    m_process = nullptr;
    disconnect(p, nullptr, this, nullptr);
    if (p->state() != QProcess::NotRunning) {
        p->terminate();
        p->kill();
        p->waitForFinished(500);
    }
    p->deleteLater();
}

bool BarcodeDeviceInputListener::isRunning() const
{
    return m_process && m_process->state() == QProcess::Running;
}

void BarcodeDeviceInputListener::onProcessError()
{
    if (!m_process) {
        return;
    }
    qWarning() << "[Barcode] device input listener error:" << m_process->errorString();
}

void BarcodeDeviceInputListener::onReadyRead()
{
    if (!m_process) {
        return;
    }
    while (m_process->canReadLine()) {
        QByteArray line = m_process->readLine().trimmed();
        int eventType = 0;

        // getevent -l 输出:
        //   /dev/input/event0: EV_KEY KEY_VOLUMEUP DOWN
        //   /dev/input/event5: EV_KEY BTN_TOUCH DOWN
        if (line.contains("EV_KEY") && line.contains(" DOWN")) {
            if (line.contains("KEY_VOLUMEUP")) {
                eventType = 1;
            } else if (line.contains("KEY_VOLUMEDOWN")) {
                eventType = 2;
            } else if (line.contains("BTN_TOUCH") && m_watchTouch) {
                // 一次触摸会产生连续多个坐标事件，BTN_TOUCH DOWN 只出现一次；
                // 再做 200ms 去重防止多指/重复上报
                qint64 now = QDateTime::currentMSecsSinceEpoch();
                if (now - m_lastTouchTime >= 200) {
                    m_lastTouchTime = now;
                    eventType = 3;
                }
            }
        }
        if (eventType) {
            qInfo() << "[Barcode] device input event:" << eventType;
            emit deviceInput(eventType);
        }
    }
}
