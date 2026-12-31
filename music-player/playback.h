#pragma once

#include <QByteArray>
#include <QLibrary>
#include <QObject>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>

struct _snd_pcm;

class Playback final : public QObject
{
    Q_OBJECT

public:
    static constexpr int SampleRate = 48000;
    static constexpr int FrameBytes = 4;

    Playback(QString decoder, QString probe, QString device, QObject *parent = nullptr);
    ~Playback() override;

    void load(const QString &path);
    void play();
    void pause();
    void stop();
    void seek(qint64 milliseconds);
    void setVolume(int value);

    bool isPlaying() const { return running; }

signals:
    void positionChanged(qint64 milliseconds);
    void durationChanged(qint64 milliseconds);
    void playingChanged(bool playing);
    void pcmReady(const QByteArray &samples);
    void finished();
    void failed(const QString &message);

private:
    bool openAudio();
    void closeAudio();
    void shutdown();
    void fail(const QString &message);
    void pump();
    void updatePosition();

    // libasound's public Linux ABI. Resolve it at runtime on the minimal rootfs.
    QLibrary alsa;
    _snd_pcm *pcm = nullptr;
    int (*pcmOpen)(_snd_pcm **, const char *, int, int) = nullptr;
    int (*pcmClose)(_snd_pcm *) = nullptr;
    int (*pcmSetParams)(_snd_pcm *, int, int, unsigned, unsigned, int, unsigned) = nullptr;
    long (*pcmWrite)(_snd_pcm *, const void *, unsigned long) = nullptr;
    int (*pcmState)(_snd_pcm *) = nullptr;
    int (*pcmStart)(_snd_pcm *) = nullptr;
    int (*pcmDrop)(_snd_pcm *) = nullptr;
    int (*pcmDelay)(_snd_pcm *, long *) = nullptr;
    int (*pcmRecover)(_snd_pcm *, int, int) = nullptr;
    int (*formatValue)(const char *) = nullptr;
    const char *(*errorText)(int) = nullptr;

    QString decoderProgram;
    QString probeProgram;
    QString audioDevice;
    QString source;
    QTemporaryDir fifoDirectory;
    QProcess decoder;
    QProcess probe;
    QTimer timer;
    QByteArray pending;
    int fifo = -1;
    int volume = 70;
    qint64 position = 0;
    qint64 startPosition = 0;
    qint64 framesWritten = 0;
    bool running = false;
    bool decoderDone = false;
};
