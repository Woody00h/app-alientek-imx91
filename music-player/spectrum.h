#pragma once

#include <QWidget>
#include <array>
#include <complex>

class Spectrum final : public QWidget
{
public:
    explicit Spectrum(QWidget *parent = nullptr);
    void append(const QByteArray &pcm);
    void clear();

protected:
    void paintEvent(QPaintEvent *) override;

private:
    static constexpr int Size = 4096;
    static constexpr int Bands = 42;
    static constexpr int RefreshMs = 33;

    using AudioWindow = std::array<float, Size>;
    using Transform = std::array<std::complex<float>, Size>;
    void refresh();
    void transform(const AudioWindow &input, Transform &output) const;

    AudioWindow left{}, right{}, hann{};
    Transform fftLeft{}, fftRight{};
    std::array<float, Bands> levels{};
    std::array<int, Bands + 1> edges{};
    int cursor = 0;
    bool fresh = false;
};
