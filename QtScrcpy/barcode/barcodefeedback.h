#ifndef BARCODEFEEDBACK_H
#define BARCODEFEEDBACK_H

#include <QObject>

// 扫码声音反馈：用内存 WAV 生成提示音，无需外部音频文件
class BarcodeFeedback : public QObject
{
    Q_OBJECT
public:
    explicit BarcodeFeedback(QObject *parent = nullptr);

    void setEnabled(bool enabled);
    void playSuccess();
    void playFail();

private:
    void playTone(int freqHz, int durationMs, int repeat = 1, int gapMs = 80);

    bool m_enabled = true;
};

#endif // BARCODEFEEDBACK_H
