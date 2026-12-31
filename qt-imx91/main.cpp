#include <QApplication>
#include <QEventPoint>
#include <QHash>
#include <QImage>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QScreen>
#include <QTouchEvent>
#include <QVBoxLayout>
#include <QWidget>

class TouchCanvas : public QWidget
{
public:
    explicit TouchCanvas(QLabel *status) : status(status)
    {
        setAttribute(Qt::WA_AcceptTouchEvents);
        setAttribute(Qt::WA_OpaquePaintEvent);
    }

    void clear()
    {
        ink = QImage();
        previousPositions.clear();
        status->setText(tr("Touch the panel and drag"));
        update();
    }

protected:
    bool event(QEvent *event) override
    {
        switch (event->type()) {
        case QEvent::TouchBegin:
        case QEvent::TouchUpdate:
        case QEvent::TouchEnd:
            drawTouch(static_cast<QTouchEvent *>(event));
            event->accept();
            return true;
        case QEvent::TouchCancel:
            previousPositions.clear();
            event->accept();
            return true;
        default:
            return QWidget::event(event);
        }
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.fillRect(rect(), QColor("#17202b"));
        painter.drawImage(0, 0, ink);
        painter.setPen(QColor("#63839e"));
        painter.drawRect(rect().adjusted(0, 0, -1, -1));
    }

private:
    void drawTouch(QTouchEvent *event)
    {
        QRect dirty;
        if (ink.size() != size()) {
            ink = QImage(size(), QImage::Format_ARGB32_Premultiplied);
            ink.fill(Qt::transparent);
            previousPositions.clear();
            dirty = rect();
        }

        QPainter painter(&ink);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(QColor("#63dfb4"), 6, Qt::SolidLine, Qt::RoundCap));
        for (const auto &point : event->points()) {
            const QPointF position = point.position();
            const QPointF previous = previousPositions.value(point.id(), position);
            switch (point.state()) {
            case QEventPoint::State::Pressed:
                painter.drawPoint(position);
                previousPositions.insert(point.id(), position);
                break;
            case QEventPoint::State::Updated:
                painter.drawLine(previous, position);
                previousPositions.insert(point.id(), position);
                break;
            case QEventPoint::State::Released:
                previousPositions.remove(point.id());
                break;
            default:
                continue;
            }
            dirty |= QRectF(previous, position).normalized().adjusted(-4, -4, 4, 4)
                         .toAlignedRect();
            const QPoint screenPosition = point.globalPosition().toPoint();
            status->setText(tr("LCD coordinates   %1, %2   |   Active touches   %3")
                                .arg(screenPosition.x()).arg(screenPosition.y())
                                .arg(previousPositions.size()));
        }
        update(dirty);
    }

    QLabel *status;
    QImage ink;
    QHash<int, QPointF> previousPositions;
};

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    const QScreen *screen = app.primaryScreen();
    if (!screen || screen->size().isEmpty()) {
        qCritical("No usable Qt screen");
        return 1;
    }

    QWidget window;
    window.setWindowTitle(QStringLiteral("i.MX91 LCD Touch Test"));
    window.setStyleSheet(QStringLiteral(
        "QWidget { background: #101822; color: #eef4f9; font-size: 19px; }"
        "QPushButton { background: #26384a; border: 1px solid #516981; "
        "border-radius: 5px; padding: 9px 18px; min-height: 30px; }"
        "QPushButton:pressed { background: #39566c; }"));

    auto *layout = new QVBoxLayout(&window);
    auto *toolbar = new QHBoxLayout;
    auto *status = new QLabel(QObject::tr("Touch the panel and drag"));
    auto *clear = new QPushButton(QObject::tr("Clear"));
    auto *exit = new QPushButton(QObject::tr("Exit"));
    auto *canvas = new TouchCanvas(status);
    toolbar->addWidget(status, 1);
    toolbar->addWidget(clear);
    toolbar->addWidget(exit);
    layout->addLayout(toolbar);
    layout->addWidget(canvas, 1);

    QObject::connect(clear, &QPushButton::clicked, canvas, [canvas] { canvas->clear(); });
    QObject::connect(exit, &QPushButton::clicked, &app, &QApplication::quit);
    window.showFullScreen();
    qInfo("Qt %s | %s | %dx%d", qVersion(), qPrintable(app.platformName()),
          screen->size().width(), screen->size().height());
    return app.exec();
}
