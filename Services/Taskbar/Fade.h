// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreCore/ConfigFile.h>

#include <QElapsedTimer>
#include <QPainter>
#include <QTimer>
#include <QWidget>

#include <algorithm>
#include <functional>

namespace Vitre {

// In Windows Vista, buttons go slowly from one look to another.
class Fade {
public:
    static constexpr int Duration = 225; // milliseconds, as the visual style has it

    explicit Fade(QWidget& widget)
        : m_widget(widget)
    {
        m_timer.setInterval(16);
        QObject::connect(&m_timer, &QTimer::timeout, &widget, qOverload<>(&QWidget::update));
    }

    // `draw` paints one look onto something empty as large as the area.
    void Paint(QPainter& painter, QRect const& area, int look, std::function<void(QPainter&, int)> const& draw)
    {
        if (look != m_to) {
            m_from = m_to < 0 ? look : m_to;
            m_to = look;
            m_clock.start();
            if (m_from != m_to)
                m_timer.start();
        }
        double const part = m_from == m_to || !m_clock.isValid() ? 1 : std::min(1.0, double(m_clock.elapsed()) / Duration);
        if (part >= 1) {
            m_from = m_to;
            m_timer.stop();
        }
        double const scale = m_widget.devicePixelRatioF();
        auto const picture = [&](int which) {
            QImage image(area.size() * scale, QImage::Format_ARGB32_Premultiplied);
            image.setDevicePixelRatio(scale);
            image.fill(0);
            QPainter inside(&image);
            draw(inside, which);
            return image;
        };
        auto shown = picture(m_to);
        if (part < 1) {
            auto const before = picture(m_from);
            QImage mixed(shown.size(), QImage::Format_ARGB32_Premultiplied);
            mixed.setDevicePixelRatio(scale);
            mixed.fill(0);
            QPainter mixer(&mixed);
            mixer.setOpacity(1 - part);
            mixer.drawImage(0, 0, before);
            mixer.setCompositionMode(QPainter::CompositionMode_Plus);
            mixer.setOpacity(part);
            mixer.drawImage(0, 0, shown);
            mixer.end();
            shown = mixed;
        }
        painter.drawImage(area.topLeft(), shown);
    }

private:
    QWidget& m_widget;
    QTimer m_timer;
    QElapsedTimer m_clock;
    int m_from { -1 };
    int m_to { -1 };
};

}
