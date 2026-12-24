/*
 * Copyright (c) 2018-2020, Andreas Kling <kling@serenityos.org>
 * Copyright (c) 2022, the SerenityOS developers.
 * Copyright (c) 2026, the Serene developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */
#include "GraphWidget.h"

#include <LibVitre32QtTheme/QtCanvas.h>
#include <LibVitre32QtTheme/ThemeWatcher.h>

#include <QPainter>

namespace Vitre32 {

static constexpr int s_step = 2; // pixels for each value
static constexpr int s_most = 2000;

GraphWidget::GraphWidget(QList<Series> series, QWidget* parent)
    : QFrame(parent)
    , m_series(std::move(series))
{
    setFrameStyle(int(QFrame::StyledPanel) | int(QFrame::Sunken));
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

void GraphWidget::Add(QList<double> const& values)
{
    m_values.append(values);
    if (m_values.size() > s_most)
        m_values.removeFirst();
    update();
}

void GraphWidget::paintEvent(QPaintEvent* event)
{
    {
        QPainter painter(this);
        auto const area = contentsRect();
        auto const& theme = ThemeWatcher::Instance().Current();
        painter.setClipRect(area);
        painter.fillRect(area, ToQColor(theme[ColorRole::Base]));
        double const scale = m_maximum > 0 ? area.height() / m_maximum : 0;
        for (qsizetype series = 0; series < m_series.size() && !m_values.isEmpty(); ++series) {
            QPolygonF line;
            for (qsizetype i = m_values.size() - 1, x = area.right(); i >= 0 && x >= area.left() - s_step; --i, x -= s_step)
                line << QPointF(double(x), area.bottom() - int(m_values[i][series] * scale));
            auto const color = ToQColor(theme[m_series[series].color]);
            auto half = color;
            half.setAlpha(0x7f);
            auto below = line;
            below << QPointF(line.last().x(), area.bottom() + 1) << QPointF(line.first().x(), area.bottom() + 1);
            painter.setPen(Qt::NoPen);
            painter.setBrush(half);
            painter.drawPolygon(below);
            painter.setPen(color);
            painter.setBrush(Qt::NoBrush);
            painter.drawPolyline(line);
        }
        auto text = area.adjusted(4, 4, -4, -4);
        for (qsizetype series = 0; series < m_series.size() && !m_values.isEmpty(); ++series) {
            painter.setPen(ToQColor(theme[m_series[series].color]));
            painter.drawText(text, Qt::AlignRight | Qt::AlignTop | Qt::TextSingleLine, m_series[series].describe(m_values.last()[series]));
            text.setTop(text.top() + fontMetrics().height() + 1);
        }
    }
    QFrame::paintEvent(event);
}

}
