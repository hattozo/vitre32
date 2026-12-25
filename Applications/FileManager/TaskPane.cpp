// SPDX-License-Identifier: BSD-2-Clause
#include "TaskPane.h"

#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>

#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QSet>

namespace Vitre {

static constexpr int s_width = 209;
static constexpr int s_margin = 12;
static constexpr int s_header = 25;
static constexpr int s_gap = 15; // between groups

static Skin const* CurrentSkin()
{
    auto const* skin = ThemeWatcher::Instance().Current().GetSkin();
    return skin && skin->Has("explorerbar.normalgrouphead") ? skin : nullptr;
}

class TaskPane::Page final : public QWidget {
public:
    Page() { setMouseTracking(true); }

    void Set(QList<Group> groups)
    {
        m_groups = std::move(groups);
        m_hovered = -1;
        Arrange();
    }

protected:
    void resizeEvent(QResizeEvent*) override { Arrange(); }
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        auto const* skin = CurrentSkin();
        if (!skin)
            return;
        QtCanvas canvas(painter);
        QLinearGradient gradient(0, 0, 0, height());
        gradient.setColorAt(0, ToQColor(skin->ColorOf("explorerbar", "gradientcolor1", Color::FromRgb(0x7ba2e7))));
        gradient.setColorAt(1, ToQColor(skin->ColorOf("explorerbar", "gradientcolor2", Color::FromRgb(0x6375d6))));
        painter.fillRect(rect(), gradient);
        auto bold = font();
        bold.setBold(true);
        for (int i = 0; i < m_groups.size(); ++i) {
            auto const& group = m_groups[i];
            auto const& place = m_places[i];
            std::string const kind = group.isSpecial ? "special" : "normal";
            auto const textColor = ToQColor(skin->ColorOf("explorerbar." + kind + "grouphead", "textcolor", Color::FromRgb(0x215dc6)));
            bool const isHot = m_hovered == i * 100;
            skin->Draw(canvas, FromQRect(place.header), "explorerbar." + kind + "grouphead");
            painter.setFont(bold);
            painter.setPen(isHot && !group.isSpecial ? QColor(0x428eff) : textColor);
            // A picture that is higher than the title
            if (!group.icon.isNull())
                group.icon.paint(&painter, QRect(place.header.x(), place.header.bottom() - 31, 32, 32));
            painter.drawText(place.header.adjusted(group.icon.isNull() ? 12 : 32, 1, -25, 0), Qt::AlignVCenter | Qt::AlignLeft, painter.fontMetrics().elidedText(group.title, Qt::ElideRight, place.header.width() - 37));
            bool const isOpen = !m_closed.contains(group.title);
            skin->Draw(canvas, { place.header.right() - 23, place.header.top() + 2, 21, 21 }, "explorerbar." + kind + (isOpen ? "groupcollapse" : "groupexpand"), isHot ? 1 : 0);
            if (!isOpen)
                continue;
            skin->Draw(canvas, FromQRect(place.body), "explorerbar." + kind + "groupbackground");
            for (int k = 0; k < group.tasks.size(); ++k) {
                auto const& area = place.tasks[k];
                bool const isOver = m_hovered == i * 100 + k + 1;
                auto const& task = group.tasks[k];
                task.icon.paint(&painter, area.x(), area.y() + 1, 16, 16);
                auto underlined = font();
                underlined.setUnderline(isOver);
                painter.setFont(underlined);
                painter.setPen(isOver ? QColor(0x428eff) : QColor(0x215dc6));
                painter.drawText(area.adjusted(23, 2, 0, 0), Qt::AlignTop | Qt::AlignLeft | Qt::TextWordWrap, task.text);
            }
            int y = place.body.top() + 9;
            painter.setPen(Qt::black);
            for (int k = 0; k < group.details.size(); ++k) {
                painter.setFont(k == 0 ? bold : font());
                QRect const line(place.body.left() + 12, y, place.body.width() - 24, 1000);
                QRect used;
                painter.drawText(line, Qt::AlignTop | Qt::AlignLeft | Qt::TextWrapAnywhere | Qt::TextWordWrap, group.details[k], &used);
                y += used.height() + (k == 0 ? 0 : 6);
            }
        }
    }
    void mouseMoveEvent(QMouseEvent* event) override
    {
        int const over = At(event->position().toPoint());
        setCursor(over >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
        if (over != m_hovered) {
            m_hovered = over;
            update();
        }
    }
    void leaveEvent(QEvent*) override
    {
        m_hovered = -1;
        update();
    }
    void mouseReleaseEvent(QMouseEvent* event) override
    {
        int const over = At(event->position().toPoint());
        if (over < 0 || event->button() != Qt::LeftButton)
            return;
        auto const& group = m_groups[over / 100];
        if (over % 100) {
            // It may replace these.
            auto const action = group.tasks[over % 100 - 1].action;
            if (action)
                action();
            return;
        }
        if (!m_closed.remove(group.title))
            m_closed.insert(group.title);
        Arrange();
    }

private:
    struct Place {
        QRect header;
        QRect body;
        QList<QRect> tasks;
    };
    int At(QPoint point) const
    {
        for (int i = 0; i < m_places.size(); ++i) {
            if (m_places[i].header.contains(point))
                return i * 100;
            for (int k = 0; k < m_places[i].tasks.size(); ++k) {
                if (m_places[i].tasks[k].contains(point))
                    return i * 100 + k + 1;
            }
        }
        return -1;
    }
    void Arrange()
    {
        m_places.clear();
        int const wide = width() - 2 * s_margin;
        int y = s_margin;
        auto bold = font();
        bold.setBold(true);
        for (auto const& group : m_groups) {
            if (!group.icon.isNull())
                y += 6;
            Place place { { s_margin, y, wide, s_header }, {}, {} };
            y += s_header;
            if (!m_closed.contains(group.title)) {
                int const top = y;
                y += 9;
                for (auto const& task : group.tasks) {
                    int const height = std::max(17, fontMetrics().boundingRect(QRect(0, 0, wide - 24 - 23, 1000), Qt::TextWordWrap, task.text).height() + 3);
                    place.tasks << QRect(s_margin + 12, y, wide - 24, height);
                    y += height + 3;
                }
                for (int k = 0; k < group.details.size(); ++k)
                    y += QFontMetrics(k == 0 ? bold : font()).boundingRect(QRect(0, 0, wide - 24, 1000), int(Qt::TextWrapAnywhere) | int(Qt::TextWordWrap), group.details[k]).height() + (k == 0 ? 0 : 6);
                y += 6;
                place.body = { s_margin, top, wide, y - top };
            }
            m_places << place;
            y += s_gap;
        }
        setMinimumHeight(y);
        update();
    }

    QList<Group> m_groups;
    QList<Place> m_places;
    QSet<QString> m_closed;
    int m_hovered { -1 }; // the number of the group times 100, and that of the task
};

TaskPane::TaskPane()
    : m_page(new Page)
{
    setWidget(m_page);
    setWidgetResizable(true);
    setFrameStyle(QFrame::NoFrame);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setFixedWidth(s_width);
}

// Windows Vista has a bar with commands instead.
bool TaskPane::IsAvailable() { return CurrentSkin() && !CurrentSkin()->Has("commandmodule.modulebackground"); }

void TaskPane::SetGroups(QList<Group> groups) { m_page->Set(std::move(groups)); }

}
