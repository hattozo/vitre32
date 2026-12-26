// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QBoxLayout>
#include <QVariant>
#include <QWidget>

namespace Vitre {

// A row that goes on in the next line where a taskbar at the side of the screen ends.
// Each line is in its middle.
class RowLayout final : public QBoxLayout {
public:
    explicit RowLayout(QWidget* parent)
        : QBoxLayout(LeftToRight, parent)
    {
    }

    // Zero for a single line
    void SetWrapWidth(int width)
    {
        m_width = width;
        invalidate();
    }
    bool Wraps() const { return m_width > 0; }
    // Rows begin at the left instead of being in the middle, as in Windows 7. A widget can
    // have the property "vitreRow" then: "Own" for one that is alone in its row, and
    // "Whole" for one that is also as wide as all of it.
    void SetLeft(bool isLeft)
    {
        m_isLeft = isLeft;
        invalidate();
    }

    QSize sizeHint() const override { return Wraps() ? QSize(m_width, Place({ 0, 0, m_width, 0 }, false)) : QBoxLayout::sizeHint(); }
    QSize minimumSize() const override { return Wraps() ? sizeHint() : QBoxLayout::minimumSize(); }
    void setGeometry(QRect const& area) override
    {
        if (!Wraps()) {
            QBoxLayout::setGeometry(area);
            return;
        }
        QLayout::setGeometry(area);
        Place(area, true);
    }

private:
    // Returns the height.
    int Place(QRect const& area, bool moves) const
    {
        auto const margins = contentsMargins();
        int const left = area.x() + margins.left();
        int const width = area.width() - margins.left() - margins.right();
        int y = area.y() + margins.top();
        QList<QLayoutItem*> line;
        int used = 0;
        auto const end = [&] {
            int height = 0;
            for (auto* item : std::as_const(line))
                height = std::max(height, item->sizeHint().height());
            int x = left + (m_isLeft ? 0 : (width - used) / 2);
            for (auto* item : std::as_const(line)) {
                auto const size = item->sizeHint();
                if (moves)
                    item->setGeometry({ x, y + (height - size.height()) / 2, size.width(), size.height() });
                x += size.width() + spacing();
            }
            y += line.isEmpty() ? 0 : height + spacing();
            line.clear();
            used = 0;
        };
        for (int i = 0; i < count(); ++i) {
            auto* item = itemAt(i);
            if (item->isEmpty())
                continue;
            auto const place = m_isLeft && item->widget() ? item->widget()->property("vitreRow").toString() : QString();
            if (place == QLatin1String("Whole")) {
                end();
                int const height = item->sizeHint().height();
                if (moves)
                    item->widget()->setGeometry(area.x(), y, area.width(), height); // whatever its own size is
                y += height + spacing();
                continue;
            }
            int const wanted = item->sizeHint().width();
            if (!place.isEmpty())
                end();
            if (!line.isEmpty() && used + spacing() + wanted > width)
                end();
            used += (line.isEmpty() ? 0 : spacing()) + wanted;
            line << item;
            if (!place.isEmpty())
                end();
        }
        end();
        return y - area.y() + margins.bottom();
    }

    int m_width { 0 };
    bool m_isLeft { false };
};

}
