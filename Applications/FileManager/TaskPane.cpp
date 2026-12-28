// SPDX-License-Identifier: BSD-2-Clause
#include "TaskPane.h"

#include "ShellStyle.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>

#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QSet>
#include <QVariantAnimation>

#include <cmath>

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

static bool Animates() { return ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}).GetBool("Appearance", "AnimateControls").value_or(true); }

class TaskPane::Page final : public QWidget {
public:
    Page()
    {
        setMouseTracking(true);
        // As filmed
        m_unfolding.setDuration(360);
        m_unfolding.setEasingCurve(QEasingCurve::InOutSine);
        m_unfolding.setStartValue(0.0);
        m_unfolding.setEndValue(1.0);
        connect(&m_unfolding, &QVariantAnimation::valueChanged, this, [this] { Arrange(); });
        connect(&m_folding, &QVariantAnimation::valueChanged, this, [this] { Arrange(); });
        connect(&m_folding, &QVariantAnimation::finished, this, [this] {
            m_moving.clear();
            Arrange();
        });
        m_folding.setEasingCurve(QEasingCurve::InOutSine);
    }

    void Unfold()
    {
        if (!isVisible() || !Animates())
            return;
        m_folding.stop();
        m_moving.clear();
        m_unfolding.stop();
        m_unfolding.start();
        Arrange();
    }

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
        auto const& theme = ThemeWatcher::Instance().Current();
        auto const& style = ShellStyle::Current();
        QtCanvas canvas(painter);
        if (skin) {
            QLinearGradient gradient(0, 0, 0, height());
            gradient.setColorAt(0, ToQColor(skin->ColorOf("explorerbar", "gradientcolor1", Color::FromRgb(0x7ba2e7))));
            gradient.setColorAt(1, ToQColor(skin->ColorOf("explorerbar", "gradientcolor2", Color::FromRgb(0x6375d6))));
            painter.fillRect(rect(), gradient);
        } else {
            painter.fillRect(rect(), ToQColor(theme[ColorRole::Window]));
        }
        auto bold = font();
        bold.setBold(true);
        for (int i = 0; i < m_groups.size(); ++i) {
            auto const& group = m_groups[i];
            auto const& place = m_places[i];
            std::string const kind = group.isSpecial ? "special" : "normal";
            // With a classic scheme, a group is a box in the color of the title
            auto const box = ToQColor(theme[group.isSpecial ? ColorRole::ActiveTitle : ColorRole::ButtonFace]);
            auto const textColor = ToQColor(skin ? skin->ColorOf("explorerbar." + kind + "grouphead", "textcolor", Color::FromRgb(0x215dc6)) : theme[group.isSpecial ? ColorRole::TitleText : ColorRole::ButtonText]);
            bool const isHot = m_hovered == i * 100;
            painter.save();
            // What comes out of an edge is only seen below it, its lower end first.
            painter.setClipRect(place.seen);
            painter.translate(0, place.shift);
            if (skin)
                skin->Draw(canvas, FromQRect(place.header), "explorerbar." + kind + "grouphead");
            else
                painter.fillRect(place.header, box);
            painter.setFont(bold);
            painter.setPen(skin && isHot ? (group.isSpecial ? style.specialHot : style.hotLink) : textColor);
            // A picture that is higher than the title
            if (!group.icon.isNull())
                group.icon.paint(&painter, QRect(place.header.x(), place.header.bottom() - 31, 32, 32));
            painter.drawText(place.header.adjusted(group.icon.isNull() ? 12 : 32, 1, -25, 0), Qt::AlignVCenter | Qt::AlignLeft, painter.fontMetrics().elidedText(group.title, Qt::ElideRight, place.header.width() - 37));
            bool const isOpen = !m_closed.contains(group.title);
            if (skin) {
                skin->Draw(canvas, { place.header.right() - 23, place.header.top() + 2, 21, 21 }, "explorerbar." + kind + (isOpen ? "groupcollapse" : "groupexpand"), isHot ? 1 : 0);
            } else {
                // Two angles, one above the other
                int const middle = place.header.right() - 13;
                for (int angle = 0; angle < 2; ++angle) {
                    for (int step = 0; step < 4; ++step) {
                        int const y = place.header.top() + (place.header.height() - 8) / 2 + angle * 4 + (isOpen ? step : 3 - step);
                        painter.fillRect(middle - step, y, step ? 2 : 1, 1, textColor);
                        painter.fillRect(middle + step - (step ? 1 : 0), y, step ? 2 : 1, 1, textColor);
                    }
                }
            }
            if (place.body.isEmpty()) {
                painter.restore();
                continue;
            }
            painter.setClipRect(place.bodySeen, Qt::IntersectClip);
            painter.translate(0, place.bodyShift);
            painter.setOpacity(place.opacity);
            if (skin) {
                skin->Draw(canvas, FromQRect(place.body), "explorerbar." + kind + "groupbackground");
                if (!group.background.isNull())
                    painter.drawPixmap(place.body.right() - group.background.width(), place.body.bottom() - group.background.height(), group.background);
            } else {
                painter.setPen(box);
                painter.drawRect(place.body.adjusted(0, -1, -1, -1));
            }
            for (int k = 0; k < group.tasks.size(); ++k) {
                auto const& area = place.tasks[k];
                bool const isOver = m_hovered == i * 100 + k + 1;
                auto const& task = group.tasks[k];
                task.icon.paint(&painter, area.x(), area.y() + 1, 16, 16);
                auto underlined = font();
                underlined.setUnderline(isOver);
                painter.setFont(underlined);
                painter.setPen(!skin ? ToQColor(theme[ColorRole::WindowText]) : isOver ? style.hotLink : style.link);
                painter.drawText(area.adjusted(23, 2, 0, 0), Qt::AlignTop | Qt::AlignLeft | Qt::TextWordWrap, task.text);
            }
            int y = place.body.top() + 9;
            painter.setPen(ToQColor(theme[ColorRole::WindowText]));
            for (int k = 0; k < group.details.size(); ++k) {
                painter.setFont(k == 0 ? bold : font());
                QRect const line(place.body.left() + 12, y, place.body.width() - 24, 1000);
                QRect used;
                painter.drawText(line, Qt::AlignTop | Qt::AlignLeft | Qt::TextWordWrap, group.details[k], &used);
                y += used.height() + (k == 0 ? 0 : 6);
            }
            painter.restore();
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
        bool const opens = m_closed.remove(group.title);
        if (!opens)
            m_closed.insert(group.title);
        if (CurrentSkin() && Animates()) {
            m_folding.stop();
            m_moving = group.title;
            m_folding.setStartValue(opens ? 0.0 : 1.0);
            m_folding.setEndValue(opens ? 1.0 : 0.0);
            m_folding.setDuration(opens ? 320 : 270);
            m_folding.start();
        }
        Arrange();
    }

private:
    struct Place {
        QRect header;
        QRect body;
        QList<QRect> tasks;
        QRect seen; // the part of it that has come out
        int shift { 0 };
        QRect bodySeen;
        int bodyShift { 0 };
        double opacity { 1 };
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
        double const unfolded = m_unfolding.state() == QAbstractAnimation::Running ? m_unfolding.currentValue().toDouble() : 1;
        for (auto const& group : m_groups) {
            if (!group.icon.isNull())
                y += 6;
            int const above = group.icon.isNull() ? 0 : 7; // of the picture
            int const header = CurrentSkin() || group.isSpecial ? s_header : 23;
            Place place { { s_margin, y, wide, header }, {}, {}, {}, 0, {}, 0, 1 };
            int const start = y - above;
            y += header;
            bool const isMoving = !m_moving.isEmpty() && m_moving == group.title;
            if (!m_closed.contains(group.title) || isMoving) {
                int const top = y;
                y += 9;
                for (auto const& task : group.tasks) {
                    int const height = std::max(17, fontMetrics().boundingRect(QRect(0, 0, wide - 24 - 23, 1000), Qt::TextWordWrap, task.text).height() + 3);
                    place.tasks << QRect(s_margin + 12, y, wide - 24, height);
                    y += height + 3;
                }
                for (int k = 0; k < group.details.size(); ++k)
                    y += QFontMetrics(k == 0 ? bold : font()).boundingRect(QRect(0, 0, wide - 24, 1000), Qt::TextWordWrap, group.details[k]).height() + (k == 0 ? 0 : 6);
                y += CurrentSkin() ? 6 : 8;
                place.body = { s_margin, top, wide, y - top };
                place.opacity = isMoving ? m_folding.currentValue().toDouble() : 1;
                int const shown = int(std::lround(place.body.height() * place.opacity));
                place.bodySeen = { 0, top, width(), shown };
                place.bodyShift = shown - place.body.height();
                y = top + shown;
            }
            int const full = y - start;
            int const shown = int(std::lround(full * unfolded));
            int const from = int(std::lround(start * unfolded));
            place.shift = from + shown - full - start;
            place.seen = { 0, from, width(), shown };
            m_places << place;
            y += s_gap;
        }
        setMinimumHeight(y);
        update();
    }

    QList<Group> m_groups;
    QList<Place> m_places;
    QSet<QString> m_closed;
    QVariantAnimation m_unfolding;
    QVariantAnimation m_folding;
    QString m_moving; // the title of the group that folds or unfolds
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
bool TaskPane::IsAvailable() { return CurrentSkin() ? !CurrentSkin()->Has("commandmodule.modulebackground") : XdgPaths::Edition() == "XP"; }

void TaskPane::Unfold() { m_page->Unfold(); }

void TaskPane::SetGroups(QList<Group> groups) { m_page->Set(std::move(groups)); }

}
