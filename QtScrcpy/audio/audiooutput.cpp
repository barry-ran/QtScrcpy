#include "audiooutput.h"
#include "../QtScrcpyCore/src/adb/adbprocessimpl.h"

#include <QAudioOutput>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QHostAddress>
#include <QProcessEnvironment>
#include <QRegularExpression>

#if (QT_VERSION >= QT_VERSION_CHECK(6, 0, 0))
#include <QAudioDevice>
#include <QAudioSink>
#include <QMediaDevices>
#endif

namespace {
constexpr int sampleRate = 48000;
constexpr int channels = 2;
constexpr int bytesPerSample = 2;
constexpr int bytesPerFrame = channels * bytesPerSample;
constexpr int bytesPerMs = sampleRate * bytesPerFrame / 1000;
constexpr int maxQueuedBytes = bytesPerMs * 100;
constexpr int helperTimeoutMs = 45000;
constexpr int startupTimeoutMs = 8000;
constexpr int retryIntervalMs = 200;
constexpr int pumpIntervalMs = 5;
constexpr int phoneVolumeTimeoutMs = 3000;
constexpr int quitRestoreBudgetMs = 2500;

struct MediaVolume {
    int value = -1;
    int minimum = -1;
    int maximum = -1;
};

MediaVolume readMediaVolume(const QByteArray &output)
{
    static const QRegularExpression pattern(QStringLiteral(
        R"(\bvolume is\s+(\d+)\s+in range\s*\[(\d+)\s*\.\.\s*(\d+)\])"),
        QRegularExpression::CaseInsensitiveOption);
    const auto match = pattern.match(QString::fromUtf8(output));
    if (!match.hasMatch()) {
        return {};
    }
    bool valueOk = false;
    bool minOk = false;
    bool maxOk = false;
    MediaVolume result;
    result.value = match.captured(1).toInt(&valueOk);
    result.minimum = match.captured(2).toInt(&minOk);
    result.maximum = match.captured(3).toInt(&maxOk);
    return valueOk && minOk && maxOk && result.minimum <= result.value && result.value <= result.maximum
        ? result : MediaVolume();
}
}

AudioOutput::AudioOutput(QObject *parent) : QObject(parent)
{
    m_helperTimeout.setSingleShot(true);
    m_phoneVolumeTimeout.setSingleShot(true);
    m_phoneVolumeTimeout.setInterval(phoneVolumeTimeoutMs);
    connect(&m_phoneVolumeTimeout, &QTimer::timeout, this, [this] {
        qWarning() << "AudioOutput::phone media volume command timed out for" << m_phoneVolumeSerial;
        m_phoneVolume.kill();
    });
    connect(&m_phoneVolume, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            finishPhoneVolumeCommand(false);
        }
    });
    connect(&m_phoneVolume, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this](int exitCode, QProcess::ExitStatus status) {
        finishPhoneVolumeCommand(status == QProcess::NormalExit && exitCode == 0);
    });
    m_startupTimeout.setSingleShot(true);
    m_retry.setSingleShot(true);
    m_pump.setInterval(pumpIntervalMs);
    m_pump.setTimerType(Qt::PreciseTimer);

    connect(&m_sndcpy, &QProcess::readyReadStandardOutput, this, [this] {
        qInfo() << "AudioOutput::" << QString::fromUtf8(m_sndcpy.readAllStandardOutput());
    });
    connect(&m_sndcpy, &QProcess::readyReadStandardError, this, [this] {
        qInfo() << "AudioOutput::" << QString::fromUtf8(m_sndcpy.readAllStandardError());
    });
    connect(&m_sndcpy, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            m_helperTimeout.stop();
            const auto action = m_helperAction;
            m_helperAction = HelperAction::None;
            qWarning() << "AudioOutput::could not start sndcpy:" << m_sndcpy.errorString();
            if (action == HelperAction::Play) {
                stopPlayback();
            }
        }
    });
    connect(&m_sndcpy, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this](int exitCode, QProcess::ExitStatus exitStatus) {
        m_helperTimeout.stop();
        const auto action = m_helperAction;
        m_helperAction = HelperAction::None;
        if (action == HelperAction::None) {
            return;
        }
        if (exitStatus != QProcess::NormalExit || exitCode != 0) {
            qWarning() << "AudioOutput::sndcpy exited unsuccessfully:" << exitCode;
            if (action == HelperAction::Play) {
                stopPlayback();
            }
            return;
        }
        if (action == HelperAction::Play) {
            if (startAudioOutput()) {
                m_playbackRequested = true;
                m_startupTimeout.start(startupTimeoutMs);
                connectAudioSocket();
            } else {
                stopPlayback();
            }
        }
    });
    connect(&m_helperTimeout, &QTimer::timeout, this, [this] {
        qWarning() << "AudioOutput::sndcpy setup timed out";
        const auto action = m_helperAction;
        m_helperAction = HelperAction::None;
        m_sndcpy.kill();
        if (action == HelperAction::Play) {
            stopPlayback();
        }
    });
    connect(&m_startupTimeout, &QTimer::timeout, this, [this] {
        qWarning() << "AudioOutput::no PCM received before audio startup timed out";
        failPlayback();
    });
    connect(&m_retry, &QTimer::timeout, this, &AudioOutput::connectAudioSocket);
    connect(&m_pump, &QTimer::timeout, this, &AudioOutput::playPendingAudio);

    connect(&m_socket, &QTcpSocket::readyRead, this, &AudioOutput::receiveAudio);
    connect(&m_socket, &QTcpSocket::stateChanged, this, [this](QAbstractSocket::SocketState state) {
        if (!m_playbackRequested || state != QAbstractSocket::UnconnectedState) {
            return;
        }
        if (m_streamStarted) {
            qWarning() << "AudioOutput::audio stream disconnected";
            stopPlayback();
        } else if (m_startupTimeout.isActive()) {
            // ADB can accept the local TCP connection before the phone helper listens.
            m_pendingPcm.clear();
            m_retry.start(retryIntervalMs);
        }
    });
}

AudioOutput::~AudioOutput()
{
    stop();
    restorePhoneVolumesOnQuit();
}

bool AudioOutput::start(const QString &serial, int port, bool mutePhone, int bufferMs)
{
    if (m_sndcpy.state() != QProcess::NotRunning) {
        return false;
    }
    stopPlayback();
    m_targetSerial = serial;
    m_mutePhone = mutePhone;
    m_bufferMs = qBound(80, bufferMs, 150);
    if (!runSndcpyProcess(serial, port, HelperAction::Play)) {
        stopPlayback();
        return false;
    }
    return true;
}

bool AudioOutput::startNative(const QString &serial, int bufferMs)
{
    if (serial.isEmpty() || !m_targetSerial.isEmpty() || m_sndcpy.state() != QProcess::NotRunning) {
        return false;
    }
    m_targetSerial = serial;
    m_nativePlayback = true;
    m_bufferMs = qBound(80, bufferMs, 150);
    if (!startAudioOutput()) {
        stopPlayback();
        return false;
    }
    m_playbackRequested = true;
    return true;
}

void AudioOutput::pushNativePcm(const QString &serial, const QByteArray &pcm)
{
    if (m_nativePlayback && m_playbackRequested && serial == m_targetSerial) {
        queuePcm(pcm);
    }
}

void AudioOutput::stop()
{
    m_helperTimeout.stop();
    m_helperAction = HelperAction::None;
    if (m_sndcpy.state() != QProcess::NotRunning) {
        m_sndcpy.kill();
    }
    stopPlayback();
}

void AudioOutput::installonly(const QString &serial, int port)
{
    runSndcpyProcess(serial, port, HelperAction::Install);
}

bool AudioOutput::runSndcpyProcess(const QString &serial, int port, HelperAction action)
{
    if (m_sndcpy.state() != QProcess::NotRunning) {
        return false;
    }

    const QString applicationDir = QCoreApplication::applicationDirPath();
#ifdef Q_OS_WIN32
    if (!QFileInfo(applicationDir + QStringLiteral("/sndcpy.bat")).isFile()) {
        qWarning() << "AudioOutput::sndcpy.bat is missing from" << applicationDir;
        return false;
    }

    // cmd.exe does not use Windows argv quoting. Allow ADB serial characters
    // that are safe in both the command line and the batch file's expansions.
    static const QRegularExpression adbSerial(QStringLiteral(R"(\A[A-Za-z0-9_.:\[\]-]+\z)"));
    if (!adbSerial.match(serial).hasMatch()) {
        qWarning() << "AudioOutput::select a device with a valid ADB serial first";
        return false;
    }

    const QString systemRoot = qEnvironmentVariable("SystemRoot");
    if (systemRoot.isEmpty()) {
        qWarning() << "AudioOutput::could not locate the Windows command interpreter";
        return false;
    }

    // Resolve the helper in our working directory without interpolating its path into cmd.exe.
    const QString program = systemRoot + QStringLiteral("/System32/cmd.exe");
    const QStringList arguments;
    QString commandLine = QStringLiteral("/d /v:off /c .\\sndcpy.bat %1 %2").arg(serial).arg(port);
    if (action == HelperAction::Install) {
        commandLine += QStringLiteral(" --install-only");
    }
    m_sndcpy.setNativeArguments(commandLine);
#else
    const QString program = QStringLiteral("bash");
    QStringList arguments{"sndcpy.sh", serial, QString::number(port)};
    if (action == HelperAction::Install) {
        arguments.append(QStringLiteral("--install-only"));
    }
#endif

    if (action == HelperAction::Play) {
        m_port = port;
    }
    auto environment = QProcessEnvironment::systemEnvironment();
    const auto adbPath = AdbProcessImpl::getAdbPath();
    if (adbPath.isEmpty()) {
        environment.remove(QStringLiteral("QTSCRCPY_SNDCPY_ADB"));
    } else {
        environment.insert(QStringLiteral("QTSCRCPY_SNDCPY_ADB"), QFileInfo(adbPath).absoluteFilePath());
    }
    m_sndcpy.setProcessEnvironment(environment);
    m_helperAction = action;
    m_sndcpy.setWorkingDirectory(applicationDir);
    m_helperTimeout.start(helperTimeoutMs);
    m_sndcpy.start(program, arguments);
    return true;
}

bool AudioOutput::startAudioOutput()
{
    QAudioFormat format;
    format.setSampleRate(sampleRate);
    format.setChannelCount(channels);
#if (QT_VERSION < QT_VERSION_CHECK(6, 0, 0))
    format.setSampleSize(bytesPerSample * 8);
    format.setCodec("audio/pcm");
    format.setByteOrder(QAudioFormat::LittleEndian);
    format.setSampleType(QAudioFormat::SignedInt);
    const auto device = QAudioDeviceInfo::defaultOutputDevice();
#else
    format.setSampleFormat(QAudioFormat::Int16);
    const auto device = QMediaDevices::defaultAudioOutput();
#endif
    if (!device.isFormatSupported(format)) {
        qWarning() << "AudioOutput::audio format not supported by the output device";
        return false;
    }

#if (QT_VERSION < QT_VERSION_CHECK(6, 0, 0))
    m_audioOutput = new QAudioOutput(device, format, this);
#else
    m_audioOutput = new QAudioSink(device, format, this);
#endif
    const auto generation = m_playbackGeneration;
#if (QT_VERSION < QT_VERSION_CHECK(6, 0, 0))
    using AudioDeviceOutput = QAudioOutput;
#else
    using AudioDeviceOutput = QAudioSink;
#endif
    connect(m_audioOutput, &AudioDeviceOutput::stateChanged, this,
            [this, generation](QAudio::State state) {
        if (generation == m_playbackGeneration && m_playbackRequested && m_audioOutput
            && state == QAudio::StoppedState && m_audioOutput->error() != QAudio::NoError) {
            qWarning() << "AudioOutput::playback device stopped with an error" << m_audioOutput->error();
            failPlayback();
        }
    }, Qt::QueuedConnection);
    m_audioOutput->setBufferSize(bytesPerMs * m_bufferMs);
    m_outputDevice = m_audioOutput->start();
    if (!m_outputDevice) {
        qWarning() << "AudioOutput::could not start the playback device";
        return false;
    }
#if defined(Q_OS_WIN) && QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    // The Windows waveOut backend uses a whole slot even for a short write.
    const int periodBytes = m_audioOutput->periodSize();
    if (periodBytes > 0 && periodBytes % bytesPerFrame == 0
        && periodBytes <= qMin(maxQueuedBytes, m_audioOutput->bufferSize()) / 2) {
        m_outputPeriodBytes = periodBytes;
    }
#endif
    qInfo() << "AudioOutput::actual playback buffer:" << m_audioOutput->bufferSize() << "bytes";
    return true;
}

void AudioOutput::stopPlayback()
{
    const QString stoppedSerial = m_targetSerial;
    m_targetSerial.clear();
    ++m_playbackGeneration;
    m_nativePlayback = false;
    m_mutePhone = false;
    m_phoneMuteAttempted = false;
    m_audioWritten = false;
    m_playbackRequested = false;
    m_streamStarted = false;
    m_startupTimeout.stop();
    m_retry.stop();
    m_pump.stop();
    m_socket.abort();
    m_pendingPcm.clear();
    m_frameOffset = 0;
    m_outputPeriodBytes = 0;
    m_outputDevice = nullptr;
    if (m_audioOutput) {
        m_audioOutput->reset();
        delete m_audioOutput;
        m_audioOutput = nullptr;
    }
    retryPhoneVolumeRestore(stoppedSerial);
}

void AudioOutput::failPlayback()
{
    const QString serial = m_nativePlayback ? m_targetSerial : QString();
    stopPlayback();
    if (!serial.isEmpty()) {
        emit nativeOutputFailed(serial);
    }
}

void AudioOutput::connectAudioSocket()
{
    if (m_playbackRequested && m_startupTimeout.isActive()) {
        m_socket.connectToHost(QHostAddress::LocalHost, m_port);
    }
}

void AudioOutput::receiveAudio()
{
    if (m_playbackRequested && !m_nativePlayback) {
        queuePcm(m_socket.readAll());
    }
}

void AudioOutput::queuePcm(const QByteArray &pcm)
{
    m_pendingPcm += pcm;
    if (!m_streamStarted && m_pendingPcm.size() >= bytesPerFrame) {
        m_streamStarted = true;
        m_startupTimeout.stop();
        m_retry.stop();
        m_pump.start();
        qInfo() << "AudioOutput::received first PCM frame";
    }

    playPendingAudio();
    // Cap only the backlog the output could not accept, preserving any partial frame.
    const auto excess = m_pendingPcm.size() - maxQueuedBytes;
    if (excess >= bytesPerFrame) {
        const int partialTail = (bytesPerFrame - m_frameOffset) % bytesPerFrame;
        m_pendingPcm.remove(partialTail, excess - excess % bytesPerFrame);
    }
}

void AudioOutput::playPendingAudio()
{
    if (!m_outputDevice || m_pendingPcm.isEmpty()) {
        return;
    }
    if (m_outputPeriodBytes > 0 && m_audioOutput->state() == QAudio::IdleState
        && m_pendingPcm.size() < 2 * m_outputPeriodBytes) {
        return;
    }
    const int writeBlockBytes = m_outputPeriodBytes > 0 ? m_outputPeriodBytes : bytesPerFrame;
    const auto freeBytes = qMin<qint64>(m_audioOutput->bytesFree(), m_pendingPcm.size());
    const qint64 framedBytes = (freeBytes + m_frameOffset) / writeBlockBytes * writeBlockBytes - m_frameOffset;
    if (framedBytes <= 0) {
        return;
    }
    const qint64 written = m_outputDevice->write(m_pendingPcm.constData(), framedBytes);
    if (written > 0) {
        m_pendingPcm.remove(0, int(written));
        m_frameOffset = int((m_frameOffset + written) % bytesPerFrame);
        if (!m_audioWritten) {
            m_audioWritten = true;
            processPhoneVolume();
        }
    } else if (written < 0) {
        qWarning() << "AudioOutput::could not write PCM to the playback device";
        failPlayback();
    }
}

bool AudioOutput::shouldMutePhone(const QString &serial) const
{
    return !serial.isEmpty() && serial == m_targetSerial && m_mutePhone && m_audioWritten;
}

void AudioOutput::retryPhoneVolumeRestore(const QString &serial)
{
    if (!m_savedPhoneVolumes.contains(serial) || shouldMutePhone(serial)) {
        return;
    }
    if (!m_phoneVolumeRestoreQueue.contains(serial)) {
        m_phoneVolumeRestoreQueue.append(serial);
    }
    processPhoneVolume();
}

void AudioOutput::processPhoneVolume()
{
    if (m_phoneVolumeStep != PhoneVolumeStep::None || m_phoneVolume.state() != QProcess::NotRunning) {
        return;
    }
    while (!m_phoneVolumeRestoreQueue.isEmpty()) {
        const QString serial = m_phoneVolumeRestoreQueue.takeFirst();
        if (m_savedPhoneVolumes.contains(serial) && !shouldMutePhone(serial)
            && runPhoneVolumeCommand(PhoneVolumeStep::ReadRestore, serial)) {
            return;
        }
    }
    if (shouldMutePhone(m_targetSerial) && !m_phoneMuteAttempted) {
        m_phoneMuteAttempted = true;
        runPhoneVolumeCommand(PhoneVolumeStep::ReadMute, m_targetSerial);
    }
}

bool AudioOutput::runPhoneVolumeCommand(PhoneVolumeStep step, const QString &serial, int volume)
{
    const auto adbPath = AdbProcessImpl::getAdbPath();
    if (adbPath.isEmpty()) {
        qWarning() << "AudioOutput::ADB is unavailable for phone media volume control";
        return false;
    }
    QStringList arguments{"-s", serial, "shell", "cmd", "media_session", "volume", "--stream", "3"};
    if (volume >= 0) {
        arguments << "--set" << QString::number(volume);
    }
    arguments << "--get";

    m_phoneVolumeSerial = serial;
    m_phoneVolumeStep = step;
    m_phoneVolumeGeneration = m_playbackGeneration;
    m_phoneVolumeTimeout.start();
    m_phoneVolume.start(QFileInfo(adbPath).absoluteFilePath(), arguments);
    return true;
}

void AudioOutput::finishPhoneVolumeCommand(bool success)
{
    m_phoneVolumeTimeout.stop();
    const auto step = m_phoneVolumeStep;
    m_phoneVolumeStep = PhoneVolumeStep::None;
    const QString serial = m_phoneVolumeSerial;
    m_phoneVolumeSerial.clear();
    const auto output = m_phoneVolume.readAllStandardOutput();
    const auto error = m_phoneVolume.readAllStandardError();
    const MediaVolume reading = success ? readMediaVolume(output) : MediaVolume();

    if (step != PhoneVolumeStep::None && reading.value < 0) {
        const QString detail = QString::fromUtf8(error.isEmpty() ? output : error).trimmed();
        qWarning() << "AudioOutput::could not verify phone media volume for" << serial
                   << (detail.isEmpty() ? m_phoneVolume.errorString() : detail);
    }

    switch (step) {
    case PhoneVolumeStep::ReadMute:
        if (m_phoneVolumeGeneration == m_playbackGeneration && shouldMutePhone(serial) && reading.value > 0) {
            if (reading.minimum == 0) {
                // Keep rollback even if the reply is lost after Android has applied the mute.
                m_savedPhoneVolumes.insert(serial, reading.value);
                if (runPhoneVolumeCommand(PhoneVolumeStep::WriteMute, serial, 0)) {
                    return;
                }
            } else {
                qWarning() << "AudioOutput::phone media stream does not support volume zero for" << serial;
            }
        }
        break;
    case PhoneVolumeStep::WriteMute:
        if (reading.value == 0) {
            qInfo() << "AudioOutput::phone media volume muted for" << serial;
        } else if (reading.value > 0) {
            m_savedPhoneVolumes.remove(serial);
            qWarning() << "AudioOutput::phone media volume did not reach zero for" << serial;
        }
        break;
    case PhoneVolumeStep::ReadRestore:
        if (reading.value > 0) {
            // The user or Android has already changed the volume. Leave that value alone.
            m_savedPhoneVolumes.remove(serial);
        } else if (reading.value == 0 && !shouldMutePhone(serial) && m_savedPhoneVolumes.contains(serial)) {
            const int original = m_savedPhoneVolumes.value(serial);
            if (original <= reading.maximum && runPhoneVolumeCommand(PhoneVolumeStep::WriteRestore, serial, original)) {
                return;
            }
        }
        break;
    case PhoneVolumeStep::WriteRestore:
        if (reading.value > 0) {
            const int original = m_savedPhoneVolumes.take(serial);
            if (reading.value == original) {
                qInfo() << "AudioOutput::phone media volume restored for" << serial;
            }
        }
        break;
    case PhoneVolumeStep::None:
        break;
    }
    processPhoneVolume();
}

void AudioOutput::restorePhoneVolumesOnQuit()
{
    for (const auto &serial : m_savedPhoneVolumes.keys()) {
        retryPhoneVolumeRestore(serial);
    }
    QElapsedTimer budget;
    budget.start();
    while (m_phoneVolume.state() != QProcess::NotRunning) {
        const auto remaining = quitRestoreBudgetMs - budget.elapsed();
        if (remaining <= 0 || !m_phoneVolume.waitForFinished(int(remaining))) {
            break;
        }
    }
    if (m_phoneVolume.state() != QProcess::NotRunning) {
        m_phoneVolume.disconnect(this);
        m_phoneVolume.kill();
    }
}
