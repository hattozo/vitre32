// SPDX-License-Identifier: BSD-2-Clause
#include "GraphWidget.h"

#include <QPainter>

namespace Vitre {

static constexpr int s_step = 2;  // pixels for each value
static constexpr int s_grid = 12; // all measured from Windows 2000
static constexpr int s_most = 2000;
static constexpr QColor s_gridColor(0, 128, 64);
static constexpr QColor s_lit(0, 255, 0);
static constexpr QColor s_unlit(0, 128, 0);

GraphWidget::GraphWidget(QList<QColor> lines, QWidget* parent)
    : QFrame(parent)
    , m_lines(std::move(lines))
    , m_shown(m_lines.size(), true)
{
    setFrameStyle(int(QFrame::Panel) | int(QFrame::Sunken));
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

void GraphWidget::Add(QList<double> const& values)
{
    m_values.append(values);
    if (m_values.size() > s_most)
        m_values.removeFirst();
    m_offset = (m_offset + s_step) % s_grid;
    update();
}

void GraphWidget::SetShown(int line, bool shown)
{
    m_shown[line] = shown;
    update();
}

void GraphWidget::paintEvent(QPaintEvent* event)
{
    {
        QPainter painter(this);
        auto const area = contentsRect();
        painter.setClipRect(area);
        painter.fillRect(area, Qt::black);
        painter.setPen(s_gridColor);
        for (int y = area.top() + s_grid; y <= area.bottom(); y += s_grid)
            painter.drawLine(area.left(), y, area.right(), y);
        for (int x = area.right() - m_offset; x >= area.left(); x -= s_grid)
            painter.drawLine(x, area.top(), x, area.bottom());
        double const scale = m_maximum > 0 ? (area.height() - 1) / m_maximum : 0;
        // The first one is in front.
        for (qsizetype line = m_lines.size() - 1; line >= 0; --line) {
            if (!m_shown[line])
                continue;
            QPolygon points;
            for (qsizetype i = m_values.size() - 1, x = area.right(); i >= 0 && x >= area.left() - s_step; --i, x -= s_step)
                points << QPoint(int(x), area.bottom() - int(std::clamp(m_values[i][line], 0.0, m_maximum) * scale));
            painter.setPen(m_lines[line]);
            painter.drawPolyline(points);
        }
    }
    QFrame::paintEvent(event);
}

MeterWidget::MeterWidget(QWidget* parent)
    : QFrame(parent)
{
    setFrameStyle(int(QFrame::Panel) | int(QFrame::Sunken));
    setMinimumSize(72, 60);
}

void MeterWidget::SetValue(double percent, QString const& text)
{
    m_percent = std::clamp(percent, 0.0, 100.0);
    m_text = text;
    setAccessibleName(text);
    update();
}

void MeterWidget::paintEvent(QPaintEvent* event)
{
    {
        QPainter painter(this);
        auto const area = contentsRect();
        painter.fillRect(area, Qt::black);
        static constexpr int column = 16;
        int const left = area.center().x() - column;
        int const textTop = area.bottom() - 4 - fontMetrics().height();
        int const top = area.top() + 7;
        int const rows = std::max(1, (textTop - 3 - top) / 3);
        int const lit = std::clamp(int(m_percent * rows / 100 + (m_percent > 0 ? 1 : 0)), 0, rows);
        for (int row = 0; row < rows; ++row) {
            int const y = top + (rows - 1 - row) * 3;
            for (int const x : { left, left + column + 1 }) {
                if (row < lit) {
                    painter.fillRect(x, y, column, 2, s_lit);
                    continue;
                }
                painter.setPen(s_unlit);
                for (int i = 0; i < column; ++i)
                    painter.drawPoint(x + i, y + i % 2);
            }
        }
        painter.setPen(s_lit);
        painter.drawText(QRect(area.left(), textTop, area.width(), fontMetrics().height()), Qt::AlignCenter, m_text);
    }
    QFrame::paintEvent(event);
}

}
