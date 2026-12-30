#ifndef BARCODEINJECTOR_H
#define BARCODEINJECTOR_H

#include <QObject>
#include <QString>

struct BarcodeConfig;

// 将识别到的条码内容以“PC 扫码枪”方式注入到当前光标位置（Windows SendInput）。
class BarcodeInjector : public QObject
{
    Q_OBJECT
public:
    explicit BarcodeInjector(QObject *parent = nullptr);

    // 记录需要接收扫码输入的 PC 目标窗口（通常是打开 QtScrcpy 之前的前台窗口）
    void setTargetWindow(void *hwnd);
    void *targetWindow() const;
    // 若尚未记录，则捕获当前前台窗口（避免 QtScrcpy 抢焦点后无法找回）
    void captureTargetWindow();

    void inject(const QString &text, const BarcodeConfig &config);

private:
    void sendUnicodeText(const QString &text) const;
    void sendVirtualKey(unsigned short vk) const;

    void *m_targetHwnd = nullptr;
};

#endif // BARCODEINJECTOR_H
