#include "barcodeinjector.h"

#include "barcodeconfig.h"

#if defined(Q_OS_WIN32)
#include <Windows.h>
#endif

BarcodeInjector::BarcodeInjector(QObject *parent) : QObject(parent) {}

void BarcodeInjector::setTargetWindow(void *hwnd)
{
    m_targetHwnd = hwnd;
}

void *BarcodeInjector::targetWindow() const
{
    return m_targetHwnd;
}

void BarcodeInjector::captureTargetWindow()
{
#if defined(Q_OS_WIN32)
    HWND hwnd = GetForegroundWindow();
    if (!hwnd || hwnd == GetDesktopWindow()) {
        return;
    }
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    // 忽略 QtScrcpy 自身窗口，避免把扫码结果输入回 QtScrcpy
    if (pid == GetCurrentProcessId()) {
        return;
    }
    m_targetHwnd = reinterpret_cast<void *>(hwnd);
#endif
}

void BarcodeInjector::inject(const QString &text, const BarcodeConfig &config)
{
    if (text.isEmpty()) {
        return;
    }
#if defined(Q_OS_WIN32)
    // SendInput 直接投递到系统输入队列，目标窗口由 Windows 焦点决定，等价于真实扫码枪 HID 输入。
    // 若配置了恢复焦点，则先切回记录的目标窗口（例如打开 QtScrcpy 前的业务系统窗口）。
    if (config.restoreFocus) {
        HWND target = reinterpret_cast<HWND>(m_targetHwnd);
        if (target && IsWindow(target)) {
            if (IsIconic(target)) {
                ShowWindow(target, SW_RESTORE);
            }
            SetForegroundWindow(target);
        }
    }
    sendUnicodeText(text);
    if (config.appendEnter) {
        sendVirtualKey(VK_RETURN);
    }
#else
    Q_UNUSED(config);
#endif
}

void BarcodeInjector::sendUnicodeText(const QString &text) const
{
#if defined(Q_OS_WIN32)
    // 将 UTF-16 字符串拆成不超过 64K 的批次（SendInput 单次上限受输入队列限制）
    const int step = 256;
    for (int start = 0; start < text.size(); start += step) {
        QString chunk = text.mid(start, step);
        QVector<INPUT> inputs(chunk.size() * 2);
        for (int i = 0; i < chunk.size(); ++i) {
            ushort ch = chunk.at(i).unicode();
            INPUT &down = inputs[i * 2];
            INPUT &up = inputs[i * 2 + 1];
            ZeroMemory(&down, sizeof(INPUT));
            ZeroMemory(&up, sizeof(INPUT));
            down.type = INPUT_KEYBOARD;
            down.ki.dwFlags = KEYEVENTF_UNICODE;
            down.ki.wScan = ch;
            up.type = INPUT_KEYBOARD;
            up.ki.dwFlags = KEYEVENTF_UNICODE | KEYEVENTF_KEYUP;
            up.ki.wScan = ch;
        }
        UINT sent = SendInput(static_cast<UINT>(inputs.size()), inputs.data(), sizeof(INPUT));
        if (sent != static_cast<UINT>(inputs.size())) {
            // 输入队列满时短暂重试，避免丢字符
            for (UINT k = sent; k < static_cast<UINT>(inputs.size()); ++k) {
                SendInput(1, &inputs[k], sizeof(INPUT));
            }
        }
    }
#else
    Q_UNUSED(text);
#endif
}

void BarcodeInjector::sendVirtualKey(unsigned short vk) const
{
#if defined(Q_OS_WIN32)
    INPUT inputs[2];
    ZeroMemory(inputs, sizeof(inputs));
    inputs[0].type = INPUT_KEYBOARD;
    inputs[0].ki.wVk = vk;
    inputs[1].type = INPUT_KEYBOARD;
    inputs[1].ki.wVk = vk;
    inputs[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(2, inputs, sizeof(INPUT));
#else
    Q_UNUSED(vk);
#endif
}
