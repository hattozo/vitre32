/*
 * Copyright (c) 2021, Cesar Torres <shortanemoia@protonmail.com>
 * Copyright (c) 2022, the SerenityOS developers.
 * Copyright (c) 2018-2020, Andreas Kling <kling@serenityos.org>
 * Copyright (c) 2026, the Vitre32 developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * The bars and samples look like those of SerenityOS's Sound Player.
 */
#include "Visualization.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/Banner.h>

#include <QIcon>
#include <QPainter>
#include <QTimerEvent>

#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>

namespace Vitre {

static constexpr int s_size = 512; // of the Fourier transform
static constexpr int s_refresh = 30; // milliseconds

Visualization::Visualization(QWidget* parent)
    : QFrame(parent)
    , m_current(s_size)
{
    setFrameStyle(int(QFrame::StyledPanel) | int(QFrame::Sunken));
    setMinimumSize(100, 60);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

void Visualization::SetKind(Kind kind)
{
    m_kind = kind;
    update();
}

void Visualization::SetCover(QImage const& cover)
{
    m_cover = cover;
    if (m_cover.isNull()) {
        if (auto const path = XdgPaths::FindResource("Wallpapers/Sunset Retro.png"))
            m_cover = QImage(QString::fromStdString(path->string()));
    }
    update();
}

void Visualization::AddSamples(float const* mono, qsizetype count, int rate)
{
    m_rate = rate;
    // Never far behind what is heard.
    if (m_samples.size() > std::size_t(rate / 4))
        m_samples.erase(m_samples.begin(), m_samples.end() - rate / 8);
    m_samples.insert(m_samples.end(), mono, mono + count);
    if (!m_timer.isActive())
        m_timer.start(s_refresh, this);
}

void Visualization::Reset()
{
    m_samples.clear();
    m_current.assign(s_size, 0);
    m_heights = {};
    m_peaks = {};
    m_timer.stop();
    update();
}

void Visualization::timerEvent(QTimerEvent* event)
{
    if (event->timerId() != m_timer.timerId())
        return;
    auto const count = std::min(m_samples.size(), std::size_t(m_rate * s_refresh / 1000));
    if (count) {
        m_current.insert(m_current.end(), m_samples.begin(), m_samples.begin() + qsizetype(count));
        m_current.erase(m_current.begin(), m_current.end() - s_size);
        m_samples.erase(m_samples.begin(), m_samples.begin() + qsizetype(count));
        m_heights = Spectrum(m_current);
    } else {
        // Paused: everything sinks to the bottom.
        std::fill(m_current.begin(), m_current.end(), 0.f);
        bool still = true;
        for (auto& height : m_heights) {
            height = height < 0.01f ? 0 : height * 0.8f;
            still = still && height == 0;
        }
        if (still && std::all_of(m_peaks.begin(), m_peaks.end(), [](float peak) { return peak <= 0; }))
            m_timer.stop();
    }
    for (int i = 0; i < Bars; ++i)
        m_peaks[i] = std::max(m_heights[i], m_peaks[i] - 0.012f);
    if (m_kind != Kind::AlbumCover && isVisible())
        update();
}

std::array<float, Visualization::Bars> Visualization::Spectrum(std::vector<float> const& samples)
{
    std::array<std::complex<float>, s_size> values;
    for (int i = 0; i < s_size; ++i) {
        float const window = 0.5f * (1 - std::cos(2 * std::numbers::pi_v<float> * i / (s_size - 1))); // Hann
        // In the order that the transform below needs: with reversed bits.
        int reversed = 0;
        for (int bit = 0; bit < 9; ++bit)
            reversed |= (i >> bit & 1) << (8 - bit);
        values[reversed] = samples[i] * window;
    }
    for (int length = 2; length <= s_size; length *= 2) {
        auto const step = std::polar(1.f, -2 * std::numbers::pi_v<float> / length);
        for (int start = 0; start < s_size; start += length) {
            std::complex<float> factor = 1;
            for (int i = 0; i < length / 2; ++i) {
                auto const even = values[start + i];
                auto const odd = values[start + i + length / 2] * factor;
                values[start + i] = even + odd;
                values[start + i + length / 2] = even - odd;
                factor *= step;
            }
        }
    }

    // Deep tones get more room. Only the first half has information.
    std::array<float, Bars> bars {};
    float const largest = std::sqrt(float(s_size * 2));
    for (int i = 0; i < Bars; ++i) {
        float const perOctave = float(Bars) / 8; // of 256 values
        int const first = std::min(s_size / 2 - 1, i == 0 ? 0 : int(std::pow(2.f, i / perOctave)));
        int const last = std::clamp(int(std::pow(2.f, (i + 1) / perOctave)), first + 1, s_size / 2);
        float sum = 0;
        for (int k = first; k < last; ++k)
            sum += std::abs(values[k]);
        float height = std::log(sum / float(last - first) + 1) / std::log(largest);
        // High tones have less energy.
        height *= 1 + 2.f * (float(i) - Bars / 3.f) / Bars;
        bars[i] = std::clamp(height * 0.8f, 0.f, 1.f);
    }
    return bars;
}

// Versions before have a plain icon.
void Visualization::DrawNote(QPainter& painter)
{
    int const side = std::min({ 128, contentsRect().width() - 8, contentsRect().height() - 8 });
    QRect place(0, 0, side, side);
    place.moveCenter(contentsRect().center());
    if (side >= 16)
        QIcon::fromTheme(QStringLiteral("audio-x-generic")).paint(&painter, place);
}

void Visualization::paintEvent(QPaintEvent* event)
{
    {
        QPainter painter(this);
        painter.setClipRect(contentsRect());
        painter.fillRect(contentsRect(), Qt::black);
        if (m_kind == Kind::Bars) {
            PaintBars(painter);
        } else if (m_kind == Kind::Samples) {
            PaintSamples(painter);
        } else if (m_cover.isNull()) {
            // What Windows Media Player 12 shows for music without one: a pane of glass
            // with a note that fills the window like a cover
            static auto const s_pane = ImportedBitmap("NowPlaying/NoCover");
            static auto const s_back = ImportedBitmap("NowPlaying/NoCoverBack");
            if (!s_pane.isNull() && !s_back.isNull()) {
                painter.setRenderHint(QPainter::SmoothPixmapTransform);
                painter.drawPixmap(contentsRect(), s_back);
                QRect pane(QPoint(), s_pane.size().scaled(contentsRect().size(), Qt::KeepAspectRatio));
                pane.moveCenter(contentsRect().center());
                painter.drawPixmap(pane, s_pane);
            } else {
                DrawNote(painter);
            }
        } else {
            auto const size = m_cover.size().scaled(contentsRect().size(), Qt::KeepAspectRatio);
            QRect target(QPoint(), size);
            target.moveCenter(contentsRect().center());
            painter.setRenderHint(QPainter::SmoothPixmapTransform);
            painter.drawImage(target, m_cover);
        }
    }
    QFrame::paintEvent(event);
}

void Visualization::PaintBars(QPainter& painter)
{
    auto const area = contentsRect();
    int const margin = area.width() > 200 ? 30 : 4;
    int const gap = area.width() > 350 ? 2 : 1;
    int const width = std::max(1, (area.width() - 2 * margin - gap * (Bars - 1)) / Bars);
    int const most = std::max(0, area.height() - 15);
    int x = area.left() + (area.width() - Bars * width - (Bars - 1) * gap) / 2;
    int const bottom = area.top() + most;
    bool const silent = !m_timer.isActive();
    for (int i = 0; i < Bars && !silent; ++i) {
        int const height = int(m_heights[i] * float(most));
        painter.fillRect(x, bottom - height, width, height, QColor(0x95, 0xd4, 0x37));
        painter.fillRect(x, bottom - int(m_peaks[i] * float(most)), width, 2, Qt::white);
        x += width + gap;
    }
}

void Visualization::PaintSamples(QPainter& painter)
{
    auto const area = contentsRect();
    int const middle = area.center().y();
    float const perPixel = float(m_current.size()) / float(std::max(1, area.width()));
    painter.setPen(QColor(0, 128, 0));
    for (int x = 0; x < area.width(); ++x) {
        auto const first = std::min(m_current.size() - 1, std::size_t(float(x) * perPixel));
        auto const last = std::clamp(std::size_t(float(x + 1) * perPixel), first + 1, m_current.size());
        float loudest = 0;
        for (auto i = first; i < last; ++i)
            loudest = std::max(loudest, std::abs(m_current[i]));
        int const height = int(std::min(loudest, 1.f) * float(area.height()) / 2);
        painter.drawLine(area.left() + x, middle - height, area.left() + x, middle + height);
    }
}

}
