#include "barcodefeedback.h"

#include <QAudio>
#include <QAudioFormat>
#include <QBuffer>
#include <QEventLoop>
#include <QTimer>
#include <QtMath>
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
#include <QAudioSink>
using AudioOutput = QAudioSink;
#else
#include <QAudioOutput>
using AudioOutput = QAudioOutput;
#endif

namespace {
// 生成 16-bit PCM 单声道音频数据
QByteArray makeTonePcm(int freqHz, int durationMs)
{
    const int sampleRate = 22050;
    const int samples = sampleRate * durationMs / 1000;
    QByteArray pcm;
    pcm.resize(samples * 2);
    qint16 *out = reinterpret_cast<qint16 *>(pcm.data());
    const int fade = qMin(samples / 8, sampleRate / 100);
    for (int i = 0; i < samples; ++i) {
        double env = 1.0;
        if (i < fade) env = double(i) / fade;
        else if (i > samples - fade) env = double(samples - i) / fade;
        double v = qSin(6.283185307179586 * freqHz * i / sampleRate) * env * 0.55;
        out[i] = qint16(v * 32767);
    }
    return pcm;
}
} // namespace

BarcodeFeedback::BarcodeFeedback(QObject *parent) : QObject(parent) {}

void BarcodeFeedback::setEnabled(bool enabled)
{
    m_enabled = enabled;
}

void BarcodeFeedback::playTone(int freqHz, int durationMs, int repeat, int gapMs)
{
    if (!m_enabled) {
        return;
    }
    QByteArray pcm = makeTonePcm(freqHz, durationMs);
    for (int i = 0; i < repeat; ++i) {
        QAudioFormat format;
        format.setSampleRate(22050);
        format.setChannelCount(1);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        format.setSampleFormat(QAudioFormat::Int16);
#else
        format.setSampleSize(16);
        format.setCodec("audio/pcm");
        format.setByteOrder(QAudioFormat::LittleEndian);
        format.setSampleType(QAudioFormat::SignedInt);
#endif

        auto *audio = new AudioOutput(format, this);
        audio->setVolume(0.8);
        auto *buffer = new QBuffer(audio);
        buffer->setData(pcm);
        buffer->open(QIODevice::ReadOnly);
        connect(audio, &AudioOutput::stateChanged, this, [audio, buffer](QAudio::State st) {
            if (st == QAudio::IdleState || st == QAudio::StoppedState) {
                audio->deleteLater();
                buffer->deleteLater();
            }
        });
        audio->start(buffer);
        if (i + 1 < repeat) {
            // 非阻塞延时，避免卡顿 UI 线程
            QEventLoop loop;
            QTimer::singleShot(durationMs + gapMs, &loop, &QEventLoop::quit);
            loop.exec();
        }
    }
}

void BarcodeFeedback::playSuccess()
{
    // 清脆高音“嘀”
    playTone(1500, 90);
}

void BarcodeFeedback::playFail()
{
    // 低沉双音“嘀嘀”
    playTone(420, 140, 2, 90);
}
