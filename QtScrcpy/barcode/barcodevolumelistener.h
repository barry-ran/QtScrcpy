#ifndef BARCODEVOLUMELISTENER_H
#define BARCODEVOLUMELISTENER_H

#include <QObject>
#include <QProcess>
#include <QString>

// 通过 adb shell getevent -l 监听手机按键/触摸屏事件
// 1=KEY_VOLUMEUP, 2=KEY_VOLUMEDOWN, 3=触摸按下(BTN_TOUCH DOWN)
class BarcodeDeviceInputListener : public QObject
{
    Q_OBJECT
public:
    explicit BarcodeDeviceInputListener(QObject *parent = nullptr);
    ~BarcodeDeviceInputListener();

    void start(const QString &serial, const QString &adbPath, bool watchTouch);
    void stop();
    bool isRunning() const;
    bool watchTouch() const { return m_watchTouch; }

signals:
    void deviceInput(int eventType);

private slots:
    void onReadyRead();
    void onProcessError();

private:
    QProcess *m_process = nullptr;
    bool m_watchTouch = false;
    qint64 m_lastTouchTime = 0;
};

#endif // BARCODEVOLUMELISTENER_H
