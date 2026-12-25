// SPDX-License-Identifier: BSD-2-Clause
#include "Gadget.h"

#include <QDate>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QTimer>

namespace Vitre {

namespace {

class CalendarGadget final : public Gadget {
public:
    explicit CalendarGadget(int number)
        : Gadget(number, { 130, 141 })
        , m_isMonth(Option("Month") == QLatin1String("true"))
    {
        // Until midnight, or the end of standby
        connect(&m_timer, &QTimer::timeout, this, [this] {
            if (std::exchange(m_today, QDate::currentDate()) != m_today) {
                m_shown = m_today;
                update();
            }
        });
        m_timer.start(20000);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        QLocale const locale;
        bool const isToday = m_shown == m_today;
        painter.drawPixmap(0, 0, GadgetPicture(!m_isMonth && isToday ? QStringLiteral("Calendar/calendar_single_orange.png") : QStringLiteral("Calendar/calendar_single.png")));
        auto letters = font();
        if (!m_isMonth) {
            painter.setPen(isToday ? Qt::white : QColor(60, 60, 60));
            letters.setPixelSize(13);
            letters.setBold(true);
            painter.setFont(letters);
            painter.drawText(QRect(4, 20, 122, 18), Qt::AlignCenter, QStringLiteral("%1 %2").arg(locale.standaloneMonthName(m_shown.month())).arg(m_shown.year()));
            painter.drawText(QRect(4, 111, 122, 18), Qt::AlignCenter, locale.standaloneDayName(m_shown.dayOfWeek()));
            letters.setPixelSize(76);
            letters.setBold(false);
            painter.setFont(letters);
            painter.drawText(QRect(4, 30, 122, 90), Qt::AlignCenter, QString::number(m_shown.day()));
            return;
        }
        letters.setPixelSize(11);
        painter.setFont(letters);
        painter.setPen(Qt::black);
        painter.drawText(QRect(20, 19, 86, 16), Qt::AlignCenter, m_shown.year() % 100 < 10 ? QStringLiteral("%1 0%2").arg(locale.standaloneMonthName(m_shown.month(), QLocale::ShortFormat)).arg(m_shown.year() % 100)
                                                                                         : QStringLiteral("%1 %2").arg(locale.standaloneMonthName(m_shown.month(), QLocale::ShortFormat)).arg(m_shown.year() % 100));
        painter.drawPixmap(8, 19, GadgetPicture(m_pointer.y() >= 18 && m_pointer.y() < 36 && m_pointer.x() < 26 && m_pointer.x() >= 0 ? QStringLiteral("Calendar/bPrev-hot.png") : QStringLiteral("Calendar/bPrev.png")));
        painter.drawPixmap(108, 19, GadgetPicture(m_pointer.y() >= 18 && m_pointer.y() < 36 && m_pointer.x() > 104 ? QStringLiteral("Calendar/bNext-hot.png") : QStringLiteral("Calendar/bNext.png")));
        int const first = locale.firstDayOfWeek();
        bool const isThisMonth = m_shown.year() == m_today.year() && m_shown.month() == m_today.month();
        letters.setBold(true);
        painter.setFont(letters);
        for (int i = 0; i < 7; ++i) {
            int const day = (first - 1 + i) % 7 + 1;
            painter.setPen(isThisMonth && day == m_today.dayOfWeek() ? QColor(255, 100, 0) : QColor(150, 150, 150));
            painter.drawText(QRect(5 + i * 17, 37, 17, 14), Qt::AlignCenter, locale.standaloneDayName(day, QLocale::NarrowFormat));
        }
        letters.setBold(false);
        painter.setFont(letters);
        auto const begin = FirstShown();
        for (int i = 0; i < 42; ++i) {
            auto const day = begin.addDays(i);
            QRect const cell(5 + i % 7 * 17, 51 + i / 7 * 13, 17, 13);
            if (day == m_today)
                painter.fillRect(cell.adjusted(1, 0, -1, 0), QColor(243, 108, 18));
            painter.setPen(day == m_today ? QColor(Qt::white) : day.month() == m_shown.month() ? QColor(Qt::black) : QColor(190, 190, 190));
            painter.drawText(cell.adjusted(0, 0, -2, 0), Qt::AlignRight | Qt::AlignVCenter, QString::number(day.day()));
        }
    }

    void mouseReleaseEvent(QMouseEvent* event) override
    {
        auto const point = event->position().toPoint();
        if (event->button() != Qt::LeftButton || !rect().contains(point))
            return;
        if (!m_isMonth) {
            m_isMonth = true;
        } else if (point.y() < 36) {
            if (point.x() < 26 || point.x() > 104)
                m_shown = m_shown.addMonths(point.x() < 26 ? -1 : 1);
            else
                m_shown = m_today;
        } else if (point.y() >= 51 && point.x() >= 5 && point.x() < 5 + 7 * 17 && point.y() < 51 + 6 * 13) {
            m_shown = FirstShown().addDays((point.y() - 51) / 13 * 7 + (point.x() - 5) / 17);
            m_isMonth = false;
        }
        SetOption("Month", m_isMonth ? QStringLiteral("true") : QStringLiteral("false"));
        update();
    }

    void mouseMoveEvent(QMouseEvent* event) override
    {
        m_pointer = event->position().toPoint();
        update();
    }

    void wheelEvent(QWheelEvent* event) override
    {
        if (int const by = event->angleDelta().y() > 0 ? -1 : 1; event->angleDelta().y())
            m_shown = m_isMonth ? m_shown.addMonths(by) : m_shown.addDays(by);
        update();
        event->accept();
    }

    void SetHovered(bool isHovered) override
    {
        setMouseTracking(true);
        if (!isHovered)
            m_pointer = { -1, -1 };
        update();
    }

private:
    QDate FirstShown() const
    {
        QDate const month(m_shown.year(), m_shown.month(), 1);
        return month.addDays(-((month.dayOfWeek() - QLocale().firstDayOfWeek() + 7) % 7));
    }

    QTimer m_timer;
    QDate m_today { QDate::currentDate() };
    QDate m_shown { m_today };
    bool m_isMonth;
    QPoint m_pointer { -1, -1 };
};

}

Gadget* MakeCalendarGadget(int number) { return new CalendarGadget(number); }

}
