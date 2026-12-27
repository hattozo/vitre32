// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QBasicTimer>
#include <QFrame>
#include <QImage>
#include <QList>

#include <array>
#include <vector>

namespace Vitre {

// The large black area of the player.
class Visualization final : public QFrame {
    Q_OBJECT
public:
    enum class Kind { Bars, Samples, AlbumCover };

    explicit Visualization(QWidget* parent = nullptr);

    void SetKind(Kind);
    void SetCover(QImage const&); // null for a default one
    void AddSamples(float const* mono, qsizetype count, int rate);
    void Reset();

    // What the bars show, from 0 to about 1.
    static constexpr int Bars = 64;
    static std::array<float, Bars> Spectrum(std::vector<float> const& samples); // of 512

protected:
    void paintEvent(QPaintEvent*) override;
    void timerEvent(QTimerEvent*) override;

private:
    void DrawNote(QPainter&);
    void PaintBars(QPainter&);
    void PaintSamples(QPainter&);

    Kind m_kind { Kind::Bars };
    QImage m_cover;
    std::vector<float> m_samples; // not shown yet
    std::vector<float> m_current; // the last 512
    int m_rate { 48000 };
    std::array<float, Bars> m_heights {};
    std::array<float, Bars> m_peaks {}; // from the bottom, falling
    QBasicTimer m_timer;
};

}
