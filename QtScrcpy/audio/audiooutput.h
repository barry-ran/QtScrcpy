#ifndef AUDIOOUTPUT_H
#define AUDIOOUTPUT_H

#include <QByteArray>
#include <QHash>
#include <QStringList>
#include <QProcess>
#include <QTcpSocket>
#include <QTimer>

class QAudioSink;
class QAudioOutput;
class QIODevice;

class AudioOutput : public QObject
{
    Q_OBJECT
public:
    explicit AudioOutput(QObject *parent = nullptr);
    ~AudioOutput() override;

    bool start(const QString &serial, int port, bool mutePhone = false, int bufferMs = 150);
    bool startNative(const QString &serial, int bufferMs);
    bool isNative() const { return m_nativePlayback; }
    void pushNativePcm(const QString &serial, const QByteArray &pcm);
    QString targetSerial() const { return m_targetSerial; }
    void retryPhoneVolumeRestore(const QString &serial);
    void stop();
    void installonly(const QString &serial, int port);

signals:
    void nativeOutputFailed(const QString &serial);

private:
    enum class HelperAction { None, Install, Play };
    enum class PhoneVolumeStep { None, ReadMute, WriteMute, ReadRestore, WriteRestore };
    bool runSndcpyProcess(const QString &serial, int port, HelperAction action);
    void stopPlayback();
    void failPlayback();
    bool startAudioOutput();
    void connectAudioSocket();
    void receiveAudio();
    void queuePcm(const QByteArray &pcm);
    void playPendingAudio();
    bool shouldMutePhone(const QString &serial) const;
    void processPhoneVolume();
    bool runPhoneVolumeCommand(PhoneVolumeStep step, const QString &serial, int volume = -1);
    void finishPhoneVolumeCommand(bool success);
    void restorePhoneVolumesOnQuit();

    QProcess m_sndcpy;
    QProcess m_phoneVolume;
    QTimer m_phoneVolumeTimeout;
    QHash<QString, int> m_savedPhoneVolumes;
    QStringList m_phoneVolumeRestoreQueue;
    QString m_targetSerial;
    QString m_phoneVolumeSerial;
    PhoneVolumeStep m_phoneVolumeStep = PhoneVolumeStep::None;
    quint64 m_playbackGeneration = 0;
    quint64 m_phoneVolumeGeneration = 0;
    QTcpSocket m_socket;
    QTimer m_helperTimeout;
    QTimer m_startupTimeout;
    QTimer m_retry;
    QTimer m_pump;
    QByteArray m_pendingPcm;
    QIODevice *m_outputDevice = nullptr;
    HelperAction m_helperAction = HelperAction::None;
    int m_port = 0;
    int m_frameOffset = 0;
    int m_outputPeriodBytes = 0;
    int m_bufferMs = 150;
    bool m_playbackRequested = false;
    bool m_streamStarted = false;
    bool m_mutePhone = false;
    bool m_phoneMuteAttempted = false;
    bool m_audioWritten = false;
    bool m_nativePlayback = false;
#if (QT_VERSION < QT_VERSION_CHECK(6, 0, 0))
    QAudioOutput *m_audioOutput = nullptr;
#else
    QAudioSink *m_audioOutput = nullptr;
#endif
};

#endif // AUDIOOUTPUT_H
