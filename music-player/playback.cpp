#include "playback.h"

#include <QFile>
#include <QFileInfo>
#include <QSignalBlocker>
#include <QtEndian>

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <fcntl.h>
#include <type_traits>
#include <utility>
#include <sys/stat.h>
#include <unistd.h>

namespace {
constexpr int ChunkFrames = 480;
constexpr int PlaybackStream = 0; // SND_PCM_STREAM_PLAYBACK
constexpr int NonBlocking = 1;    // SND_PCM_NONBLOCK
constexpr int Interleaved = 3;    // SND_PCM_ACCESS_RW_INTERLEAVED
constexpr int Prepared = 2;       // SND_PCM_STATE_PREPARED

QString seconds(qint64 milliseconds)
{
    return QString::number(milliseconds / 1000.0, 'f', 3);
}
}

Playback::Playback(QString decoderPath, QString probePath, QString device, QObject *parent)
    : QObject(parent), decoderProgram(std::move(decoderPath)),
      probeProgram(std::move(probePath)), audioDevice(std::move(device))
{
    timer.setTimerType(Qt::PreciseTimer);
    timer.setInterval(5);
    connect(&timer, &QTimer::timeout, this, &Playback::pump);
    connect(&decoder, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (running && error == QProcess::FailedToStart)
            fail(tr("无法启动解码器：%1").arg(decoder.errorString()));
    });
    connect(&decoder, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        if (!running)
            return;
        if (status != QProcess::NormalExit || code != 0) {
            const QString diagnostic = QString::fromLocal8Bit(decoder.readAllStandardError()).simplified();
            fail(tr("解码失败：%1").arg(diagnostic.left(240)));
            return;
        }
        decoderDone = true;
    });
    connect(&probe, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        bool ok = false;
        const double value = probe.readAllStandardOutput().trimmed().toDouble(&ok);
        // The UI stores milliseconds in a QSlider.
        if (code == 0 && status == QProcess::NormalExit && ok &&
            std::isfinite(value) && value > 0 && value < 2147483.0)
            emit durationChanged(qRound64(value * 1000));
    });
}

Playback::~Playback()
{
    shutdown();
    if (probe.state() != QProcess::NotRunning) {
        probe.kill();
        probe.waitForFinished();
    }
}

void Playback::load(const QString &path)
{
    stop();
    if (probe.state() != QProcess::NotRunning) {
        const QSignalBlocker blocker(&probe);
        probe.kill();
        probe.waitForFinished();
    }
    source = QFileInfo(path).absoluteFilePath();
    emit durationChanged(0);
    probe.setStandardErrorFile(QProcess::nullDevice());
    probe.start(probeProgram, {"-v", "error", "-show_entries", "format=duration",
                              "-of", "default=noprint_wrappers=1:nokey=1",
                              "-protocol_whitelist", "file,pipe", source});
}

bool Playback::openAudio()
{
    if (!alsa.isLoaded()) {
        alsa.setFileNameAndVersion("asound", 2);
        if (!alsa.load()) {
            fail(tr("无法加载 ALSA：%1").arg(alsa.errorString()));
            return false;
        }
    }
    const auto resolve = [this](auto &fn, const char *name) {
        fn = reinterpret_cast<std::decay_t<decltype(fn)>>(alsa.resolve(name));
        return fn != nullptr;
    };
    if (!resolve(pcmOpen, "snd_pcm_open") || !resolve(pcmClose, "snd_pcm_close") ||
        !resolve(pcmSetParams, "snd_pcm_set_params") || !resolve(pcmWrite, "snd_pcm_writei") ||
        !resolve(pcmState, "snd_pcm_state") || !resolve(pcmStart, "snd_pcm_start") ||
        !resolve(pcmDrop, "snd_pcm_drop") || !resolve(pcmDelay, "snd_pcm_delay") || !resolve(pcmRecover, "snd_pcm_recover") ||
        !resolve(formatValue, "snd_pcm_format_value") || !resolve(errorText, "snd_strerror")) {
        fail(tr("ALSA 库缺少 PCM 接口"));
        return false;
    }

    int result = pcmOpen(&pcm, audioDevice.toLocal8Bit().constData(), PlaybackStream, NonBlocking);
    if (result >= 0)
        result = pcmSetParams(pcm, formatValue("S16_LE"), Interleaved, 2, SampleRate, 0, 60000);
    if (result < 0) {
        fail(tr("无法打开音频设备 %1：%2").arg(audioDevice, QString::fromLocal8Bit(errorText(result))));
        return false;
    }
    return true;
}

void Playback::closeAudio()
{
    if (pcm) {
        pcmDrop(pcm);
        pcmClose(pcm);
        pcm = nullptr;
    }
}

void Playback::play()
{
    if (running || source.isEmpty() || !openAudio())
        return;

    const QString fifoPath = fifoDirectory.filePath("pcm");
    const QByteArray nativePath = QFile::encodeName(fifoPath);
    if (!fifoDirectory.isValid() ||
        (::mkfifo(nativePath.constData(), 0600) != 0 && errno != EEXIST) ||
        (fifo = ::open(nativePath.constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC)) < 0) {
        fail(tr("无法创建音频缓冲管道"));
        return;
    }

    QStringList args{"-nostdin", "-hide_banner", "-loglevel", "error"};
    if (position > 0)
        args << "-ss" << seconds(position);
    args << "-threads" << "1" << "-protocol_whitelist" << "file,pipe" << "-i" << source << "-map" << "0:a:0"
         << "-vn" << "-sn" << "-dn" << "-ac" << "2" << "-ar" << QString::number(SampleRate)
         << "-c:a" << "pcm_s16le" << "-f" << "s16le" << "pipe:1";

    startPosition = position;
    framesWritten = 0;
    decoderDone = false;
    running = true;
    decoder.setStandardOutputFile(fifoPath);
    decoder.start(decoderProgram, args, QIODevice::ReadOnly);
    timer.start();
    emit playingChanged(true);
}

void Playback::shutdown()
{
    const bool wasRunning = running;
    running = false;
    timer.stop();
    if (decoder.state() != QProcess::NotRunning) {
        decoder.kill();
        decoder.waitForFinished();
    }
    if (fifo >= 0) {
        ::close(fifo);
        fifo = -1;
    }
    pending.clear();
    closeAudio();
    if (wasRunning)
        emit playingChanged(false);
}

void Playback::pause()
{
    if (running)
        updatePosition();
    shutdown();
}

void Playback::stop()
{
    shutdown();
    position = 0;
    emit positionChanged(position);
}

void Playback::seek(qint64 milliseconds)
{
    const bool resume = running;
    shutdown();
    position = std::max<qint64>(0, milliseconds);
    emit positionChanged(position);
    if (resume)
        play();
}

void Playback::setVolume(int value)
{
    volume = std::clamp(value, 0, 100);
}

void Playback::fail(const QString &message)
{
    shutdown();
    emit failed(message);
}

void Playback::updatePosition()
{
    long queued = 0;
    if (pcmDelay(pcm, &queued) < 0)
        queued = 0;
    const auto played = framesWritten - std::clamp<qint64>(queued, 0, framesWritten);
    position = std::max(position, startPosition + played * 1000 / SampleRate);
    emit positionChanged(position);
}

void Playback::pump()
{
    char input[ChunkFrames * FrameBytes];
    bool eof = false;
    if (pending.size() < FrameBytes) {
        const auto count = ::read(fifo, input, sizeof(input));
        eof = count == 0;
        if (count > 0)
            pending.append(input, count);
        else if (count < 0 && errno != EAGAIN && errno != EINTR) {
            fail(tr("无法读取解码后的音频"));
            return;
        }
    }

    const qsizetype frames = pending.size() / FrameBytes;
    if (frames > 0) {
        QByteArray scaled = pending.left(frames * FrameBytes);
        if (volume != 100) {
            for (qsizetype offset = 0; offset < scaled.size(); offset += 2) {
                const auto sample = qFromLittleEndian<qint16>(scaled.constData() + offset);
                qToLittleEndian<qint16>(sample * volume / 100, scaled.data() + offset);
            }
        }
        const long written = pcmWrite(pcm, scaled.constData(), frames);
        if (written > 0) {
            framesWritten += written;
            const auto bytes = written * FrameBytes;
            pending.remove(0, bytes);
            scaled.truncate(bytes);
            emit pcmReady(scaled);
        } else if (written < 0 && written != -EAGAIN) {
            const int result = pcmRecover(pcm, static_cast<int>(written), 1);
            if (result < 0 && result != -EAGAIN) {
                fail(tr("音频输出失败：%1").arg(QString::fromLocal8Bit(errorText(result))));
                return;
            }
        }
    }
    if (pcmState(pcm) == Prepared) {
        long queued = 0;
        if (pcmDelay(pcm, &queued) == 0 && queued > 0 && (queued >= 2 * ChunkFrames || decoderDone)) {
            const int result = pcmStart(pcm);
            if (result < 0 && result != -EAGAIN) {
                fail(tr("无法启动音频输出：%1").arg(QString::fromLocal8Bit(errorText(result))));
                return;
            }
        }
    }
    updatePosition();

    if (decoderDone && eof && frames == 0) {
        long queued = 0;
        if (pcmDelay(pcm, &queued) == 0 && queued > 0)
            return;
        if (framesWritten == 0 && startPosition == 0) {
            fail(tr("文件没有可播放的音频"));
            return;
        }
        stop();
        emit finished();
    }
}
