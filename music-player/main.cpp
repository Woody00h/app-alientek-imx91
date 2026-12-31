#include "playback.h"
#include "spectrum.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QProxyStyle>
#include <QScroller>
#include <QSettings>
#include <QShortcut>
#include <QSlider>
#include <QStandardPaths>
#include <QVBoxLayout>

#include <algorithm>

namespace {
QString clockText(qint64 milliseconds)
{
    const qint64 totalSeconds = milliseconds / 1000;
    return QStringLiteral("%1:%2").arg(totalSeconds / 60, 2, 10, QLatin1Char('0'))
                                 .arg(totalSeconds % 60, 2, 10, QLatin1Char('0'));
}

QString findProgram(const QString &name)
{
    const QString bundled = QDir(QCoreApplication::applicationDirPath()).filePath(name);
    return QFileInfo(bundled).isExecutable() ? bundled : name;
}

void loadBoardFont(QApplication &app)
{
    const QString directory = qEnvironmentVariable("QT_QPA_FONTDIR");
    if (directory.isEmpty())
        return;
    const QString file = QDir(directory).filePath("NotoSansCJK-Regular.ttc");
    if (!QFileInfo(file).isReadable())
        return;

    const int id = QFontDatabase::addApplicationFont(file);
    const auto families = QFontDatabase::applicationFontFamilies(id);
    if (families.isEmpty()) {
        qWarning("Could not load Qt font: %s", qPrintable(file));
        return;
    }
    const QString simplifiedChinese = QStringLiteral("Noto Sans CJK SC");
    auto font = app.font();
    font.setFamily(families.contains(simplifiedChinese) ? simplifiedChinese : families.constFirst());
    app.setFont(font);
}

QString defaultDevice()
{
    if (QFileInfo::exists("/proc/asound/ATKES8390/pcm0p"))
        return "hw:ATKES8390,0";
    QDir proc("/proc/asound");
    for (const auto &name : proc.entryList({"card*"}, QDir::Dirs)) {
        QFile id(proc.filePath(name + "/id"));
        if (id.open(QIODevice::ReadOnly) && id.readAll().trimmed() == "ATKES8390" &&
            QFileInfo::exists(proc.filePath(name + "/pcm0p")))
            return "hw:" + name.mid(4) + ",0";
    }
    return "default";
}

QLabel *label(const QString &text, const char *style = "")
{
    auto *result = new QLabel(text);
    result->setTextFormat(Qt::PlainText);
    result->setObjectName(QString::fromLatin1(style));
    return result;
}

class TouchStyle final : public QProxyStyle
{
public:
    TouchStyle() : QProxyStyle("Fusion") {}

    int styleHint(StyleHint hint, const QStyleOption *option, const QWidget *widget,
                  QStyleHintReturn *data) const override
    {
        if (hint == SH_Slider_AbsoluteSetButtons)
            return Qt::LeftButton;
        return QProxyStyle::styleHint(hint, option, widget, data);
    }
};

class PlayerWindow final : public QWidget
{
public:
    PlayerWindow(const QString &decoder, const QString &probe, const QString &device)
        : engine(decoder, probe, device)
    {
        setWindowTitle(tr("音乐播放器"));
        setMinimumSize(760, 480);
        resize(1024, 600);

        const auto makeButton = [](const QString &text) { return new QPushButton(text); };
        auto *add = makeButton(tr("添加音乐"));
        add->setObjectName("primary");
        auto *exit = makeButton(tr("退出"));
        auto *previous = makeButton(tr("上一首"));
        auto *next = makeButton(tr("下一首"));
        auto *stop = makeButton(tr("停止"));
        auto *play = makeButton(tr("播放"));
        play->setObjectName("primary");
        auto *volume = new QSlider(Qt::Horizontal);
        volume->setAccessibleName(tr("音量"));
        volume->setRange(0, 100);
        volume->setValue(std::clamp(settings.value("volume", 70).toInt(), 0, 100));
        auto *volumeValue = label(QString::number(volume->value()) + '%', "muted");
        volumeValue->setFixedWidth(47);
        engine.setVolume(volume->value());

        auto *header = new QHBoxLayout;
        header->addWidget(label(tr("音乐播放器"), "heading"));
        header->addStretch();
        header->addWidget(add);
        header->addWidget(exit);

        playlist = new QListWidget;
        playlist->setAccessibleName(tr("播放列表"));
        QScroller::grabGesture(playlist->viewport(), QScroller::TouchGesture);
        playlist->setTextElideMode(Qt::ElideRight);
        playlist->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        count = label(tr("0 首"), "muted");
        auto *queueHeader = new QHBoxLayout;
        queueHeader->addWidget(label(tr("播放列表"), "section"));
        queueHeader->addStretch();
        queueHeader->addWidget(count);
        auto *queue = new QVBoxLayout;
        queue->addLayout(queueHeader);
        queue->addWidget(playlist, 1);

        title = label(tr("未选择曲目"), "track");
        title->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        status = label(tr("添加本地音频开始播放"), "muted");
        status->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        status->setWordWrap(true);
        status->setMinimumHeight(42);
        spectrum = new Spectrum;
        progress = new QSlider(Qt::Horizontal);
        progress->setAccessibleName(tr("播放进度"));
        progress->setTracking(false);
        progress->setEnabled(false);

        elapsed = label("00:00", "muted");
        total = label("--:--", "muted");
        auto *times = new QHBoxLayout;
        times->addWidget(elapsed);
        times->addStretch();
        times->addWidget(total);

        auto *details = new QVBoxLayout;
        details->setSpacing(5);
        details->addWidget(title);
        details->addWidget(status);
        auto *spectrumHeader = new QHBoxLayout;
        spectrumHeader->addWidget(label(tr("实时频谱"), "section"));
        spectrumHeader->addStretch();
        spectrumHeader->addWidget(label("dBFS  /  Hz", "muted"));
        details->addLayout(spectrumHeader);
        details->addWidget(spectrum, 1);
        details->addWidget(progress);
        details->addLayout(times);

        auto *body = new QHBoxLayout;
        body->setSpacing(22);
        body->addLayout(queue, 29);
        body->addLayout(details, 71);

        auto *controls = new QHBoxLayout;
        controls->addWidget(previous);
        controls->addWidget(play);
        controls->addWidget(stop);
        controls->addWidget(next);
        controls->addStretch(2);
        controls->addWidget(label(tr("音量"), "section"));
        controls->addWidget(volume, 1);
        controls->addWidget(volumeValue);

        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(24, 18, 24, 18);
        layout->setSpacing(14);
        layout->addLayout(header);
        layout->addLayout(body, 1);
        layout->addLayout(controls);

        setStyleSheet(QStringLiteral(R"(
            QWidget { background: #122129; color: #f1f8f7; font-size: 16px; }
            QLabel#heading { font-size: 26px; font-weight: 700; }
            QLabel#track { font-size: 25px; font-weight: 700; }
            QLabel#section { font-weight: 600; }
            QLabel#muted { color: #a9bfc5; font-size: 14px; }
            QPushButton { background: #253b43; border: 1px solid #3b555d; border-radius: 9px;
                          padding: 0 15px; min-height: 46px; }
            QPushButton:pressed { background: #365660; }
            QPushButton#primary { background: #7ae5cf; color: #102b29; border: 1px solid #7ae5cf;
                                  font-weight: 700; }
            QPushButton#primary:pressed { background: #55c8b3; }
            QPushButton:focus, QListWidget:focus { border: 1px solid #7ae5cf; }
            QListWidget { background: #101b23; border: 1px solid #314950; border-radius: 11px;
                          outline: 0; padding: 5px; }
            QListWidget::item { min-height: 44px; padding: 0 9px; border-radius: 6px; }
            QListWidget::item:selected { background: #28534f; color: #f1f8f7; }
            QScrollBar:vertical { width: 16px; }
            QSlider { min-height: 32px; }
            QSlider::groove:horizontal { height: 5px; background: #37535c; border-radius: 2px; }
            QSlider::sub-page:horizontal { background: #7ae5cf; border-radius: 2px; }
            QSlider::handle:horizontal { width: 23px; margin: -9px 0; background: #7ae5cf;
                                         border-radius: 11px; }
            QSlider::handle:horizontal:disabled { background: #587079; }
        )"));

        connect(add, &QPushButton::clicked, this, [this] {
            const auto files = QFileDialog::getOpenFileNames(this, tr("添加本地音频"), lastDirectory,
                tr("音频文件 (*.mp3 *.wav *.flac *.ogg *.opus *.m4a *.aac);;所有文件 (*)"));
            addFiles(files);
        });
        connect(exit, &QPushButton::clicked, this, &QWidget::close);
        connect(play, &QPushButton::clicked, this, [this] { toggle(); });
        connect(stop, &QPushButton::clicked, this, [this] {
            engine.stop();
            if (activeRow >= 0)
                showStatus(tr("已停止"));
        });
        connect(previous, &QPushButton::clicked, this, [this] { step(-1); });
        connect(next, &QPushButton::clicked, this, [this] { step(1); });
        const auto selectTrack = [this](QListWidgetItem *item) {
            const int row = playlist->row(item);
            if (row != activeRow || !engine.isPlaying())
                startTrack(row);
        };
        connect(playlist, &QListWidget::itemClicked, this, selectTrack);
        connect(playlist, &QListWidget::itemActivated, this, selectTrack);

        connect(volume, &QSlider::valueChanged, this, [this, volumeValue](int value) {
            engine.setVolume(value);
            settings.setValue("volume", value);
            volumeValue->setText(QString::number(value) + '%');
        });
        connect(progress, &QSlider::sliderMoved, this,
                [this](int value) { elapsed->setText(clockText(value)); });
        connect(progress, &QSlider::valueChanged, this, [this](int value) {
            if (!updatingProgress)
                seek(value);
        });

        connect(&engine, &Playback::positionChanged, this, [this](qint64 position) {
            if (progress->isSliderDown())
                return;
            updatingProgress = true;
            progress->setValue(static_cast<int>(std::min<qint64>(position, progress->maximum())));
            updatingProgress = false;
            elapsed->setText(clockText(position));
        });
        connect(&engine, &Playback::durationChanged, this, [this](qint64 duration) {
            updatingProgress = true;
            progress->setRange(0, static_cast<int>(duration));
            progress->setEnabled(duration > 0);
            updatingProgress = false;
            total->setText(duration > 0 ? clockText(duration) : "--:--");
        });
        connect(&engine, &Playback::playingChanged, this, [this, play](bool playing) {
            play->setText(playing ? tr("暂停") : tr("播放"));
            if (playing)
                showStatus(tr("正在播放"));
            else
                spectrum->clear();
        });
        connect(&engine, &Playback::pcmReady, spectrum, &Spectrum::append);
        connect(&engine, &Playback::failed, this, [this](const QString &message) { showStatus(message); });
        connect(&engine, &Playback::finished, this, [this] {
            if (activeRow + 1 < playlist->count())
                startTrack(activeRow + 1);
            else
                showStatus(tr("播放完毕"));
        });

        auto *escape = new QShortcut(QKeySequence(Qt::Key_Escape), this);
        connect(escape, &QShortcut::activated, this, &QWidget::close);
        lastDirectory = settings.value("directory", QStandardPaths::writableLocation(
                                           QStandardPaths::MusicLocation)).toString();
        if (!QDir(lastDirectory).exists())
            lastDirectory = QDir::homePath();
    }

    void addFiles(const QStringList &files)
    {
        if (files.isEmpty())
            return;
        const int firstNew = playlist->count();
        for (const auto &file : files) {
            const QFileInfo info(file);
            const QString path = info.canonicalFilePath();
            if (!info.isFile() || !info.isReadable() || path.isEmpty())
                continue;
            auto *item = new QListWidgetItem(info.fileName(), playlist);
            item->setData(Qt::UserRole, path);
            item->setToolTip(path);
        }
        if (playlist->count() == firstNew) {
            showStatus(tr("没有可读取的音频文件"));
            return;
        }
        lastDirectory = QFileInfo(files.constFirst()).absolutePath();
        settings.setValue("directory", lastDirectory);
        count->setText(tr("%1 首").arg(playlist->count()));
        if (activeRow == -1)
            startTrack(firstNew);
    }

private:
    void showStatus(const QString &message)
    {
        status->setText(message);
        status->setToolTip(message);
    }

    void startTrack(int row)
    {
        auto *item = playlist->item(row);
        if (!item)
            return;
        activeRow = row;
        playlist->setCurrentRow(row);
        const auto filename = item->data(Qt::UserRole).toString();
        title->setToolTip(item->text());
        title->setText(title->fontMetrics().elidedText(item->text(), Qt::ElideRight, title->width()));
        engine.load(filename);
        engine.play();
    }

    void toggle()
    {
        if (engine.isPlaying()) {
            engine.pause();
            showStatus(tr("已暂停"));
        } else if (playlist->currentRow() != activeRow || activeRow == -1) {
            startTrack(std::max(0, playlist->currentRow()));
        } else {
            engine.play();
        }
    }

    void seek(int value)
    {
        spectrum->clear();
        engine.seek(value);
    }

    void step(int direction)
    {
        const int size = playlist->count();
        if (size)
            startTrack((activeRow + direction + size) % size);
    }

    Playback engine;
    QSettings settings;
    QListWidget *playlist = nullptr;
    QLabel *count = nullptr;
    QLabel *title = nullptr;
    QLabel *status = nullptr;
    QLabel *elapsed = nullptr;
    QLabel *total = nullptr;
    QSlider *progress = nullptr;
    Spectrum *spectrum = nullptr;
    QString lastDirectory;
    int activeRow = -1;
    bool updatingProgress = false;
};
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setStyle(new TouchStyle);
    loadBoardFont(app);
    QCoreApplication::setOrganizationName("ALIENTEK");
    QCoreApplication::setApplicationName("Imx91Music");

    QCommandLineParser parser;
    parser.setApplicationDescription(QObject::tr("i.MX91 本地音乐播放器"));
    parser.addHelpOption();
    const QCommandLineOption fullscreen("fullscreen", QObject::tr("全屏运行"));
    const QCommandLineOption device("device", QObject::tr("指定 ALSA PCM 设备"), "name", defaultDevice());
    const QCommandLineOption decoder("decoder", QObject::tr("指定 FFmpeg 程序"), "path", findProgram("ffmpeg"));
    const QCommandLineOption probe("probe", QObject::tr("指定 FFprobe 程序"), "path", findProgram("ffprobe"));
    parser.addOptions({fullscreen, device, decoder, probe});
    parser.addPositionalArgument("files", QObject::tr("要加入播放列表的本地音频"), "[files...]");
    parser.process(app);

    PlayerWindow window(parser.value(decoder), parser.value(probe), parser.value(device));
    if (parser.isSet(fullscreen))
        window.showFullScreen();
    else
        window.show();
    window.addFiles(parser.positionalArguments());
    return app.exec();
}
