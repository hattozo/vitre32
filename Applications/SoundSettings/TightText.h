// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QLabel>
#include <QPainter>
#include <QTextLayout>

namespace Vitre {

// Text whose lines are 13 pixels apart, as with "Segoe UI" of 8 points in Windows,
// where Qt puts 15
class TightText final : public QLabel {
public:
    using QLabel::QLabel;

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setPen(palette().color(foregroundRole()));
        QTextLayout layout(text(), font());
        layout.beginLayout();
        for (int y = 0;; y += 13) {
            auto line = layout.createLine();
            if (!line.isValid())
                break;
            line.setLineWidth(width());
            line.setPosition({ 0, double(y) });
        }
        layout.endLayout();
        layout.draw(&painter, { 0, -1 });
    }
};

}
