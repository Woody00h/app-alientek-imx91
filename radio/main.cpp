#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFrame>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QProcess>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QShortcut>
#include <QSlider>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <cmath>

struct Station {
    QString name;
    QString genre;
    QString url;
};

static QList<Station> loadStations(const QString &path, QString &error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        error = file.errorString();
        return {};
    }
    QJsonParseError parseError;
    const auto document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (!document.isArray() || document.array().isEmpty()) {
        error = parseError.error == QJsonParseError::NoError
            ? QStringLiteral("Expected a non-empty array of stations.") : parseError.errorString();
        return {};
    }

    QList<Station> stations;
    for (const auto &value : document.array()) {
        const auto object = value.toObject();
        const auto name = object.value("name").toString().trimmed();
        const QUrl url(object.value("url").toString(), QUrl::StrictMode);
        if (name.isEmpty() || !url.isValid() || url.host().isEmpty() ||
            (url.scheme() != "http" && url.scheme() != "https")) {
            error = QStringLiteral("Station %1 needs a name and an HTTP(S) stream URL.")
                        .arg(stations.size() + 1);
            return {};
        }
        stations.append({name, object.value("genre").toString(), url.toEncoded()});
    }
    return stations;
}

static QString findEs8390Playback(const QDir &cards, const QDir &devices)
{
    for (const auto &entry : cards.entryList({"card*"}, QDir::Dirs)) {
        bool isNumber = false;
        const auto number = entry.mid(4).toUInt(&isNumber);
        if (!isNumber)
            continue;
        QFile id(cards.filePath(entry + "/id"));
        if (!id.open(QIODevice::ReadOnly) ||
            !id.readLine().toLower().contains("es8390"))
            continue;
        const auto path = devices.filePath(QString("pcmC%1D0p").arg(number));
        if (QFile::exists(path))
            return QString("hw:%1,0").arg(number);
    }
    return {};
}

static void loadStationFont()
{
    const auto fontDir = qEnvironmentVariable("QT_QPA_FONTDIR");
    if (fontDir.isEmpty())
        return;
    for (const auto &file : QDir(fontDir).entryList({"*.ttc", "*.otf", "*.ttf"}, QDir::Files)) {
        const auto path = QDir(fontDir).filePath(file);
        if (QFontDatabase::addApplicationFont(path) < 0)
            qWarning().noquote() << "Cannot load station font:" << path;
    }
    if (QFontDatabase::hasFamily("Noto Sans CJK SC"))
        qInfo("Station font loaded: Noto Sans CJK SC");
}

class Radio final : public QWidget {
public:
    Radio(QList<Station> stations, QString decoder, QString pcm, QString device)
        : stations_(std::move(stations)), decoder_(std::move(decoder)),
          pcm_(std::move(pcm)), device_(std::move(device))
    {
        setWindowTitle("i.MX91 Radio");
        resize(1024, 600);
        setObjectName("radio");
        setStyleSheet(R"(
            QWidget#radio { background: #111820; }
            QLabel { color: #eaf2f1; font-size: 17px; }
            QLabel#heading { font-size: 30px; font-weight: bold; }
            QLabel#caption, QLabel#genre { color: #aabbbd; }
            QLabel#name { font-size: 40px; font-weight: bold; }
            QLabel#status { color: #8de4d1; font-weight: bold; }
            QFrame#tuner { background: #1a2833; border: 1px solid #354a54; border-radius: 16px; }
            QListWidget { background: #18232d; color: #eaf2f1; border: 1px solid #354a54;
                          border-radius: 12px; padding: 6px; outline: 0; font-size: 19px; }
            QListWidget::item { padding: 12px; border-radius: 8px; }
            QListWidget::item:selected { background: #28524f; color: white; }
            QListWidget QScrollBar:vertical { width: 32px; background: #263642;
                                              border-radius: 8px; }
            QListWidget QScrollBar::handle:vertical { min-height: 48px; background: #8ab7b3;
                                                      border-radius: 8px; }
            QListWidget QScrollBar::handle:vertical:pressed { background: #8de4d1; }
            QListWidget QScrollBar::add-line:vertical,
            QListWidget QScrollBar::sub-line:vertical { height: 0; }
            QListWidget QScrollBar::add-page:vertical,
            QListWidget QScrollBar::sub-page:vertical { background: transparent; }
            QPushButton { background: #273842; color: #eaf2f1; border: 1px solid #465b65;
                          border-radius: 9px; padding: 9px 14px; min-height: 32px; font-size: 17px; }
            QPushButton#play { background: #8de4d1; color: #122723; font-weight: bold; }
            QPushButton:focus { border: 2px solid #e0faf4; }
            QPushButton:pressed { background: #46736e; }
            QSlider::groove:horizontal { height: 8px; background: #354a54; border-radius: 4px; }
            QSlider::sub-page:horizontal { background: #8de4d1; border-radius: 4px; }
            QSlider::handle:horizontal { width: 28px; margin: -10px 0;
                                         background: #eaf2f1; border-radius: 14px; }
        )");
        // Some CJK fallback fonts have no ASCII digits. Keep mixed station
        // names and FM frequencies in a single font when it is available.
        if (QFontDatabase::hasFamily("Noto Sans CJK SC"))
            setStyleSheet(styleSheet() +
                "\nQListWidget, QLabel#name, QLabel#genre { font-family: \"Noto Sans CJK SC\"; }");

        auto *outer = new QVBoxLayout(this);
        outer->setContentsMargins(32, 28, 32, 28);
        outer->setSpacing(20);
        auto *header = new QHBoxLayout;
        header->addWidget(label("Internet Radio", "heading"));
        header->addStretch();
        auto *exit = new QPushButton("Exit");
        header->addWidget(exit);
        outer->addLayout(header);

        auto *body = new QHBoxLayout;
        body->setSpacing(20);
        outer->addLayout(body, 1);
        auto *tuner = new QFrame;
        tuner->setObjectName("tuner");
        body->addWidget(tuner, 3);
        auto *panel = new QVBoxLayout(tuner);
        panel->setContentsMargins(28, 26, 28, 26);
        panel->setSpacing(12);
        panel->addWidget(label("CURRENT STATION", "caption"));
        panel->addStretch();
        name_ = label("", "name");
        name_->setWordWrap(true);
        panel->addWidget(name_);
        genre_ = label("", "genre");
        panel->addWidget(genre_);
        status_ = label("Ready", "status");
        status_->setWordWrap(true);
        panel->addWidget(status_);
        panel->addStretch();

        auto *volumeControls = new QHBoxLayout;
        volumeControls->addWidget(label("Volume", "caption"));
        volume_ = new QSlider(Qt::Horizontal);
        volume_->setObjectName("volume");
        volume_->setAccessibleName("Volume");
        volume_->setMinimumHeight(44);
        volume_->setRange(0, 100);
        volume_->setValue(settings_.value("volume", 40).toInt());
        volumeControls->addWidget(volume_, 1);
        volumeValue_ = label(QString("%1%").arg(volume_->value()), "volumeValue");
        volumeValue_->setMinimumWidth(52);
        volumeValue_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        volumeControls->addWidget(volumeValue_);
        panel->addLayout(volumeControls);

        auto *controls = new QHBoxLayout;
        auto *previous = new QPushButton("Previous");
        auto *next = new QPushButton("Next");
        play_ = new QPushButton("Play");
        play_->setObjectName("play");
        controls->addWidget(previous);
        controls->addWidget(play_, 1);
        controls->addWidget(next);
        panel->addLayout(controls);

        auto *channelPanel = new QVBoxLayout;
        channelPanel->addWidget(label("STATIONS", "caption"));
        list_ = new QListWidget;
        list_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        for (const auto &station : stations_) {
            auto *item = new QListWidgetItem(station.name, list_);
            item->setSizeHint(QSize(0, 64));
        }
        channelPanel->addWidget(list_, 1);
        body->addLayout(channelPanel, 2);
        showStation(0);

        connect(exit, &QPushButton::clicked, this, &QWidget::close);
        connect(previous, &QPushButton::clicked, this, [this] { step(-1); });
        connect(next, &QPushButton::clicked, this, [this] { step(1); });
        connect(play_, &QPushButton::clicked, this, [this] { toggle(); });
        connect(list_, &QListWidget::itemClicked, this,
                [this](QListWidgetItem *item) { tune(list_->row(item)); });
        connect(list_, &QListWidget::itemActivated, this,
                [this](QListWidgetItem *item) { tune(list_->row(item)); });
        auto *left = new QShortcut(QKeySequence(Qt::Key_Left), this, [this] { step(-1); });
        auto *right = new QShortcut(QKeySequence(Qt::Key_Right), this, [this] { step(1); });
        connect(qApp, &QApplication::focusChanged, this, [this, left, right](QWidget *, QWidget *now) {
            left->setEnabled(now != volume_);
            right->setEnabled(now != volume_);
        });
        new QShortcut(QKeySequence(Qt::Key_Escape), this, [this] { close(); });

        volumeTimer_.setSingleShot(true);
        volumeTimer_.setInterval(60);
        connect(volume_, &QSlider::valueChanged, this, [this](int percent) {
            settings_.setValue("volume", percent);
            volumeValue_->setText(QString("%1%").arg(percent));
            if (active_ && !volumeTimer_.isActive())
                volumeTimer_.start();
            if (pending_)
                scheduleUpdate();
        });
        connect(&volumeTimer_, &QTimer::timeout, this, [this] {
            if (active_)
                applyVolume(playingDevice_);
        });
        connect(&mixer_, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
            volumeFinished(status == QProcess::NormalExit && code == 0);
        });
        connect(&mixer_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) {
                qWarning().noquote() << mixer_.errorString();
                volumeFinished(false);
            }
        });
        mixer_.setStandardOutputFile(QProcess::nullDevice());

        decode_.setStandardOutputProcess(&output_);
        output_.setStandardOutputFile(QProcess::nullDevice());
        connect(&decode_, &QProcess::finished, this, [this] {
            readDecoder();
            if (!active_)
                return;
            if (lastTime_ > 0 || transientReadError_)
                reconnect("Stream disconnected.");
            else
                fail("Stream ended. Tap Play to retry.");
        });
        connect(&output_, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
            if (active_ && (status != QProcess::NormalExit || code != 0))
                fail("Audio output failed. Tap Play to retry.");
        });
        for (auto *process : {&decode_, &output_}) {
            connect(process, &QProcess::errorOccurred, this, [this, process](auto error) {
                if (error == QProcess::FailedToStart && active_) {
                    qWarning() << process->program() << process->errorString();
                    fail(process == &decode_ ? "Cannot start audio decoder." : "Cannot start audio output.");
                }
                scheduleUpdate();
            });
            connect(process, &QProcess::stateChanged, this, [this](auto state) {
                if (state == QProcess::NotRunning)
                    scheduleUpdate();
            });
        }
        connect(&decode_, &QProcess::readyReadStandardError, this, [this] { readDecoder(); });
        connect(&output_, &QProcess::readyReadStandardError, this, [this] {
            const auto message = output_.readAllStandardError().trimmed();
            if (!message.isEmpty())
                qWarning().noquote() << message;
        });
        watchdog_.setSingleShot(true);
        connect(&watchdog_, &QTimer::timeout, this, [this] {
            reconnect("Stream timed out.");
        });
        retryTimer_.setSingleShot(true);
        connect(&retryTimer_, &QTimer::timeout, this, [this] {
            pending_ = true;
            scheduleUpdate();
        });
    }

    ~Radio() override
    {
        decode_.disconnect(this);
        output_.disconnect(this);
        mixer_.disconnect(this);
        stopProcesses();
        if (mixer_.state() != QProcess::NotRunning) {
            mixer_.kill();
            mixer_.waitForFinished(1000);
        }
        if (decode_.state() != QProcess::NotRunning)
            decode_.waitForFinished(1000);
        if (output_.state() != QProcess::NotRunning)
            output_.waitForFinished(1000);
    }

private:
    static QLabel *label(const QString &text, const QString &id)
    {
        auto *result = new QLabel(text);
        result->setObjectName(id);
        result->setTextFormat(Qt::PlainText);
        return result;
    }

    void showStation(int row)
    {
        selected_ = row;
        list_->setCurrentRow(row);
        list_->scrollToItem(list_->currentItem());
        name_->setText(stations_[row].name);
        genre_->setText(stations_[row].genre);
    }

    void step(int delta)
    {
        tune((selected_ + delta + stations_.size()) % stations_.size());
    }

    void tune(int row)
    {
        if (row == selected_ && (active_ || pending_ || retryTimer_.isActive()))
            return;
        showStation(row);
        stopProcesses();
        retryCount_ = 0;
        requestedVolume_ = -1;
        pending_ = true;
        status_->setText("Connecting…");
        play_->setText("Stop");
        scheduleUpdate();
    }

    void toggle()
    {
        if (active_ || pending_ || retryTimer_.isActive()) {
            stopProcesses();
            status_->setText("Stopped");
            play_->setText("Play");
        } else {
            tune(selected_);
        }
    }

    void stopProcesses()
    {
        active_ = false;
        pending_ = false;
        watchdog_.stop();
        retryTimer_.stop();
        volumeTimer_.stop();
        decode_.kill();
        output_.kill();
    }

    void fail(const QString &message)
    {
        stopProcesses();
        status_->setText(message);
        play_->setText("Play");
    }

    void reconnect(const QString &reason)
    {
        constexpr int maxRetries = 3;
        if (retryCount_ >= maxRetries) {
            fail(reason + " Tap Play to retry.");
            return;
        }
        stopProcesses();
        const int delay = 1000 << retryCount_++;
        status_->setText(QString("Reconnecting… (%1/%2)").arg(retryCount_).arg(maxRetries));
        retryTimer_.start(delay);
    }

    bool applyVolume(const QString &device)
    {
        static const QRegularExpression pcmName(R"(^(?:hw|plughw):(?:CARD=)?([0-9]+|ATKES8390)(?:,|$))");
        const auto match = pcmName.match(device);
        if (!match.hasMatch())
            return true;
        if (mixer_.state() != QProcess::NotRunning)
            return false;
        const int percent = volume_->value();
        if (requestedVolume_ == percent && requestedDevice_ == device)
            return true;
        requestedVolume_ = percent;
        requestedDevice_ = device;
        // ES8390 DACL/DACR gain starts at -95.5 dB and rises by 0.5 dB per step.
        // Limit the upper end of the slider to unity gain (register value 191).
        const int gain = percent == 0 ? 0 : qRound(191 + 40 * std::log10(percent / 100.0));
        mixer_.start(QCoreApplication::applicationDirPath() + "/radio-mixer",
                     {match.captured(1), QString::number(gain)});
        return false;
    }

    void volumeFinished(bool success)
    {
        if (!success) {
            qWarning().noquote() << "Volume control:" << mixer_.readAllStandardError().trimmed();
            volumeValue_->setToolTip("ALSA volume update failed");
            if (requestedVolume_ == volume_->value())
                volumeValue_->setText(QString("%1% !").arg(requestedVolume_));
        } else {
            volumeValue_->setToolTip({});
            volumeValue_->setText(QString("%1%").arg(volume_->value()));
        }
        if (pending_)
            scheduleUpdate();
        else if (active_ && requestedVolume_ != volume_->value())
            volumeTimer_.start();
    }

    void scheduleUpdate()
    {
        QTimer::singleShot(0, this, [this] {
            if (!pending_ || decode_.state() != QProcess::NotRunning ||
                output_.state() != QProcess::NotRunning)
                return;
            QString device = device_;
            if (device.isEmpty())
                device = findEs8390Playback(QDir("/proc/asound"), QDir("/dev/snd"));
            if (device.isEmpty() && QGuiApplication::platformName() != "linuxfb")
                device = "default";
            if (device.isEmpty()) {
                qWarning("No ES8390 playback device. Check aplay -l and /dev/snd.");
                fail("ES8390 playback device unavailable.");
                return;
            }
            if (!applyVolume(device))
                return;
            pending_ = false;
            active_ = true;
            playingDevice_ = device;
            const auto &url = stations_[selected_].url;
            segmentedStream_ = QUrl(url).path().endsWith(".m3u8", Qt::CaseInsensitive);
            progress_.clear();
            lastTime_ = 0;
            transientReadError_ = false;
            watchdog_.start(segmentedStream_ ? 35000 : 18000);
            output_.start(pcm_, {"play", device, "-"});
            if (active_) {
                decode_.start(decoder_, {
                    "-nostdin", "-hide_banner", "-loglevel", "error", "-nostats",
                    "-stats_period", "0.5", "-progress", "pipe:2",
                    "-rw_timeout", segmentedStream_ ? "15000000" : "10000000",
                    "-probesize", "32768",
                    "-analyzeduration", "500000",
                    "-protocol_whitelist", "http,https,tcp,tls", "-i", url,
                    "-map", "0:a:0", "-ac", "2", "-ar", "48000", "-c:a", "pcm_s16le",
                    "-f", "s16le", "pipe:1"
                });
            }
        });
    }

    void readDecoder()
    {
        progress_ += decode_.readAllStandardError();
        qsizetype end;
        while ((end = progress_.indexOf('\n')) >= 0) {
            const QByteArray line = progress_.left(end).trimmed();
            progress_.remove(0, end + 1);
            if (line.startsWith("out_time_us=")) {
                const auto timestamp = line.mid(12).toLongLong();
                if (active_ && timestamp > lastTime_) {
                    lastTime_ = timestamp;
                    if (lastTime_ >= 30000000)
                        retryCount_ = 0;
                    status_->setText("Playing");
                    watchdog_.start(segmentedStream_ ? 35000 : 15000);
                }
            } else if (!line.isEmpty() && (!line.contains('=') || line.startsWith('['))) {
                transientReadError_ |= line.contains("Connection timed out") ||
                                       line.contains("Connection reset by peer");
                qWarning().noquote() << line;
            }
        }
    }

    QList<Station> stations_;
    QString decoder_, pcm_, device_;
    QProcess decode_, output_, mixer_;
    QSettings settings_{"ALIENTEK", "Imx91Radio"};
    QTimer watchdog_, volumeTimer_, retryTimer_;
    QString playingDevice_, requestedDevice_;
    int requestedVolume_ = -1;
    QByteArray progress_;
    qint64 lastTime_ = 0;
    int selected_ = 0;
    int retryCount_ = 0;
    bool active_ = false;
    bool pending_ = false;
    bool transientReadError_ = false;
    bool segmentedStream_ = false;
    QListWidget *list_;
    QLabel *name_, *genre_, *status_;
    QLabel *volumeValue_;
    QSlider *volume_;
    QPushButton *play_;
};

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    loadStationFont();
    QCommandLineParser parser;
    parser.setApplicationDescription("ALIENTEK i.MX91 Internet Radio");
    parser.addHelpOption();
    const auto base = QCoreApplication::applicationDirPath();
    const QString bundledDecoder = base + "/ffmpeg";
    const QCommandLineOption stations("stations", "Station list JSON.", "path", base + "/stations.json");
    const QCommandLineOption decoder("decoder", "FFmpeg executable.", "path",
                                     QFile::exists(bundledDecoder) ? bundledDecoder : QString("ffmpeg"));
    const QCommandLineOption pcm("pcm", "PCM output executable.", "path", base + "/radio-pcm");
    const QCommandLineOption device("device", "Override the ALSA PCM name (e.g. hw:ATKES8390,0).", "name");
    const QCommandLineOption fullscreen("fullscreen", "Show the application full screen.");
    parser.addOptions({stations, decoder, pcm, device, fullscreen});
    parser.process(app);

    QString error;
    const auto channels = loadStations(parser.value(stations), error);
    if (channels.isEmpty()) {
        qCritical().noquote() << parser.value(stations) << error;
        QMessageBox::critical(nullptr, "Station list", error);
        return 1;
    }

    Radio radio(channels, parser.value(decoder), parser.value(pcm), parser.value(device));
    if (parser.isSet(fullscreen))
        radio.showFullScreen();
    else
        radio.show();
    return app.exec();
}
