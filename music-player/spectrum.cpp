#include "spectrum.h"
#include "playback.h"

#include <QPainter>
#include <QTimer>
#include <QtEndian>

#include <algorithm>
#include <cmath>

namespace {
constexpr float Pi = 3.14159265358979323846f;
constexpr float LowHz = 40;
constexpr float HighHz = 16000;

float axisPosition(float hz)
{
    return std::log(hz / LowHz) / std::log(HighHz / LowHz);
}
}

Spectrum::Spectrum(QWidget *parent) : QWidget(parent)
{
    setMinimumHeight(190);
    setAccessibleName(tr("实时频谱"));
    for (int index = 0; index < Size; ++index)
        hann[index] = 0.5f - 0.5f * std::cos(2 * Pi * index / (Size - 1));
    for (int band = 0; band <= Bands; ++band) {
        const float hz = LowHz * std::pow(HighHz / LowHz, float(band) / Bands);
        edges[band] = int(std::ceil(hz * Size / Playback::SampleRate));
    }
    auto *timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, &Spectrum::refresh);
    timer->start(RefreshMs);
}

void Spectrum::append(const QByteArray &pcm)
{
    for (qsizetype offset = 0; offset + Playback::FrameBytes <= pcm.size(); offset += Playback::FrameBytes) {
        const char *frame = pcm.constData() + offset;
        left[cursor] = qFromLittleEndian<qint16>(frame) / 32768.0f;
        right[cursor] = qFromLittleEndian<qint16>(frame + 2) / 32768.0f;
        cursor = (cursor + 1) % Size;
    }
    fresh = true;
}

void Spectrum::clear()
{
    left.fill(0);
    right.fill(0);
    levels.fill(0);
    cursor = 0;
    fresh = false;
    update();
}

void Spectrum::transform(const AudioWindow &input, Transform &output) const
{
    for (int index = 0, reversed = 0; index < Size; ++index) {
        output[reversed] = input[(cursor + index) % Size] * hann[index];
        for (int bit = Size / 2; bit > 0; bit /= 2) {
            reversed ^= bit;
            if (reversed & bit)
                break;
        }
    }
    for (int length = 2; length <= Size; length *= 2) {
        const int half = length / 2;
        const auto step = std::polar(1.0f, -2 * Pi / length);
        for (int block = 0; block < Size; block += length) {
            std::complex<float> phase(1);
            for (int index = block; index < block + half; ++index) {
                const auto low = output[index];
                const auto high = phase * output[index + half];
                output[index] = low + high;
                output[index + half] = low - high;
                phase *= step;
            }
        }
    }
}

void Spectrum::refresh()
{
    const bool hasLevels = std::any_of(levels.begin(), levels.end(), [](float level) { return level > 0; });
    if (!fresh && !hasLevels)
        return;
    if (fresh) {
        transform(left, fftLeft);
        transform(right, fftRight);
    }
    for (int band = 0; band < Bands; ++band) {
        float target = 0;
        if (fresh) {
            float power = 0;
            for (int bin = edges[band]; bin < std::max(edges[band] + 1, edges[band + 1]); ++bin)
                power = std::max(power, (std::norm(fftLeft[bin]) + std::norm(fftRight[bin])) / 2);
            const float amplitude = std::sqrt(power) * 4 / Size;
            const float decibels = 20 * std::log10(std::max(amplitude, 0.000001f));
            target = std::clamp((decibels + 72) / 72, 0.0f, 1.0f);
        }
        levels[band] = std::max(target, levels[band] - 0.055f);
    }
    fresh = false;
    update();
}

void Spectrum::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor("#101b23"));
    painter.drawRoundedRect(rect(), 14, 14);

    const QRectF plot = QRectF(rect()).adjusted(48, 18, -24, -30);
    for (const int db : {0, -24, -48, -72}) {
        const qreal y = plot.top() - db / 72.0 * plot.height();
        painter.setPen(QColor("#2a4048"));
        painter.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
        painter.setPen(QColor("#a9bfc5"));
        painter.drawText(QRectF(6, y - 9, 35, 18), Qt::AlignRight | Qt::AlignVCenter, QString::number(db));
    }

    QLinearGradient gradient(plot.bottomLeft(), plot.topLeft());
    gradient.setColorAt(0, QColor("#168984"));
    gradient.setColorAt(0.55, QColor("#56e0ca"));
    gradient.setColorAt(1, QColor("#d9f795"));
    painter.setPen(Qt::NoPen);
    painter.setBrush(gradient);
    const qreal slot = plot.width() / Bands;
    for (int band = 0; band < Bands; ++band) {
        const qreal height = plot.height() * levels[band];
        if (height > 0)
            painter.drawRoundedRect(QRectF(plot.left() + slot * band + 1, plot.bottom() - height,
                                           slot - 2, height), 2, 2);
    }
    painter.setPen(QColor("#a9bfc5"));
    for (const int hz : {50, 100, 250, 500, 1000, 2500, 5000, 10000}) {
        const qreal x = plot.left() + plot.width() * axisPosition(hz);
        const QString label = hz < 1000 ? QString::number(hz) : QString::number(hz / 1000.0) + 'k';
        painter.drawText(QRectF(x - 19, plot.bottom() + 6, 38, 19), Qt::AlignHCenter, label);
    }
}
