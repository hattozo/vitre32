// SPDX-License-Identifier: BSD-2-Clause
#include "Gadget.h"

#include <LibVitreCore/XdgPaths.h>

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
        : Gadget(number, { 130, 141 }, { 129, 264 })
        , m_isMonth(Option("Month") == QLatin1String("true"))
    {
        // Until midnight, or the end of standby
        connect(&m_timer, &QTimer::timeout, this, [this] {
            if (std::exchange(m_today, QDate::currentDate()) != m_today) {
                m_shown = m_month = m_today;
                update();
            }
        });
        m_timer.start(20000);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        bool const isToday = m_shown == m_today;
        auto const picture = [](char const* name) { return GadgetPicture(QStringLiteral("Calendar/") + QLatin1String(name) + QStringLiteral(".png")); };
        if (IsLarge()) {
            painter.drawPixmap(0, 0, picture(isToday ? "calendar_double_orange" : "calendar_double"));
            // The month and the day have pictures of their own over that.
            painter.drawPixmap(4, 4, picture("calendar_double_bkg"), 0, 0, 120, 118);
            painter.drawPixmap(4, 134, picture(isToday ? "calendar_single_bkg_orange" : "calendar_single_bkg"), 1, 1, 121, 125);
            PaintMonth(painter);
            PaintDay(painter, { 1, s_below });
            if (!isToday)
                painter.drawPixmap(CurlArea().bottomLeft() - QPoint(0, picture("curl").height() - 1), picture(m_isOnCurl ? "curl-hot" : "curl"));
            return;
        }
        painter.drawPixmap(0, 0, picture(!m_isMonth && isToday ? "calendar_single_orange" : "calendar_single"));
        if (m_isMonth) {
            PaintMonth(painter);
            return;
        }
        PaintDay(painter, {});
        if (!isToday)
            painter.drawPixmap(CurlArea().bottomLeft() - QPoint(0, picture("curl").height() - 1), picture(m_isOnCurl ? "curl-hot" : "curl"));
    }

    void PaintDay(QPainter& painter, QPoint by)
    {
        QLocale const locale;
        bool const isSeven = XdgPaths::IsSince("7");
        QColor const color = m_shown == m_today ? Qt::white : Qt::black;
        auto const month = QStringLiteral("%1 %2").arg(locale.standaloneMonthName(m_shown.month())).arg(m_shown.year());
        auto const day = locale.standaloneDayName(m_shown.dayOfWeek());
        GadgetFont const small { 13, color };
        int const more = isSeven && !IsLarge() ? 1 : 0;
        DrawLine(painter, QRect(by + QPoint(isSeven ? 7 : 6, 19 + more), QSize(115, 18)), Qt::AlignHCenter, isSeven ? day : month, small);
        DrawLine(painter, QRect(by + QPoint(isSeven ? 10 : 9, 111 + more), QSize(115, 18)), Qt::AlignHCenter, isSeven ? month : day, small);
        DrawLine(painter, QRect(by + QPoint(4, IsLarge() ? 21 : 22), QSize(121, 100)), Qt::AlignHCenter, QString::number(m_shown.day()), { 75, color });
    }

    void PaintMonth(QPainter& painter)
    {
        QLocale const locale;
        int const up = IsLarge() ? s_above : 0;
        auto const picture = [](char const* name) { return GadgetPicture(QStringLiteral("Calendar/") + QLatin1String(name) + QStringLiteral(".png")); };
        auto const month = locale.standaloneMonthName(m_month.month(), QLocale::ShortFormat);
        auto const title = m_isYear ? QString::number(m_month.year()) : QStringLiteral("%1 %2").arg(month).arg(m_month.year() % 100, 2, 10, QLatin1Char('0'));
        bool const isOnTitle = QRect(26, 18 - up, 78, 18).contains(m_pointer);
        DrawLine(painter, QRect(XdgPaths::IsSince("7") ? 20 : 19, 20 - up, 86, 14), Qt::AlignHCenter, title, { 10, isOnTitle ? QColor(0xff, 0x64, 0) : Qt::black });
        painter.drawPixmap(6, 20 - up, picture(QRect(0, 18 - up, 26, 18).contains(m_pointer) ? "bPrev-hot" : "bPrev"));
        painter.drawPixmap(107, 20 - up, picture(QRect(104, 18 - up, 26, 18).contains(m_pointer) ? "bNext-hot" : "bNext"));
        if (m_isYear) {
            // The months, from which one is chosen
            for (int i = 0; i < 12; ++i) {
                QRect const cell(MonthCell(i));
                painter.drawPixmap(cell.topLeft(), picture("month"));
                DrawLine(painter, cell.adjusted(0, 9, 0, 0), Qt::AlignHCenter, locale.standaloneMonthName(i + 1, QLocale::ShortFormat), { 10, cell.contains(m_pointer) ? QColor(0xff, 0x64, 0) : Qt::black });
            }
            return;
        }
        int const first = locale.firstDayOfWeek();
        bool const isThisMonth = m_month.year() == m_today.year() && m_month.month() == m_today.month();
        static constexpr QColor orange(0xff, 0x64, 0);
        for (int i = 0; i < 7; ++i) {
            int const day = (first - 1 + i) % 7 + 1;
            QRect const cell(2 + i * 17, 38 - up, 15, 13);
            DrawLine(painter, cell, Qt::AlignRight, locale.standaloneDayName(day, QLocale::NarrowFormat), { 10, isThisMonth && day == m_today.dayOfWeek() ? orange : QColor(128, 128, 128), true });
        }
        auto const begin = FirstShown();
        for (int i = 0; i < 42; ++i) {
            auto const day = begin.addDays(i);
            QRect const cell(4 + i % 7 * 17, 51 - up + i / 7 * 13, 17, 13);
            if (i % 7)
                painter.fillRect(cell.x() - 1, cell.y(), 1, 13, QColor(0xde, 0xdf, 0xde));
            bool const isToday = day == m_today && isThisMonth;
            if (isToday)
                painter.fillRect(cell.adjusted(0, 0, -2, 0), orange);
            bool const isOther = day.month() != m_month.month();
            DrawLine(painter, cell.adjusted(-2, 0, -4, 0), Qt::AlignRight, QString::number(day.day()), { 10, isToday ? QColor(Qt::white) : cell.contains(m_pointer) && !isOther ? orange : isOther ? QColor(0xc0, 0xc0, 0xc0) : QColor(Qt::black) });
        }
    }

    void mouseReleaseEvent(QMouseEvent* event) override
    {
        auto const point = event->position().toPoint();
        if (event->button() != Qt::LeftButton || !rect().contains(point))
            return;
        int const up = IsLarge() ? s_above : 0;
        bool const isOnMonth = IsLarge() ? point.y() < s_below : m_isMonth;
        if ((IsLarge() || !m_isMonth) && m_shown != m_today && CurlArea().contains(point)) {
            Show(m_today);
        } else if (!isOnMonth) {
            if (!IsLarge())
                m_isMonth = true;
            m_month = m_shown;
        } else if (point.y() < 36 - up) {
            if (point.x() < 26 || point.x() > 104) {
                int const by = point.x() < 26 ? -1 : 1;
                m_month = m_isYear ? m_month.addYears(by) : m_month.addMonths(by);
            } else {
                m_isYear = !m_isYear;
            }
        } else if (m_isYear) {
            for (int i = 0; i < 12; ++i) {
                if (MonthCell(i).contains(point)) {
                    m_month = QDate(m_month.year(), i + 1, 1);
                    m_isYear = false;
                    break;
                }
            }
        } else if (point.y() >= 50 - up && point.x() >= 5 && point.x() < 5 + 7 * 17 && point.y() < 50 - up + 6 * 13) {
            Show(FirstShown().addDays((point.y() - 50 + up) / 13 * 7 + (point.x() - 5) / 17));
            if (!IsLarge())
                m_isMonth = false;
        }
        SetOption("Month", m_isMonth ? QStringLiteral("true") : QStringLiteral("false"));
        update();
    }

    void mouseMoveEvent(QMouseEvent* event) override
    {
        m_pointer = event->position().toPoint();
        m_isOnCurl = CurlArea().contains(m_pointer);
        update();
    }

    void leaveEvent(QEvent*) override
    {
        m_pointer = { -1, -1 };
        m_isOnCurl = false;
        update();
    }

private:
    static constexpr int s_above = 11;  // how much higher the month begins in the large one
    static constexpr int s_below = 124; // where its day is

    QRect CurlArea() const { return IsLarge() ? QRect(2, 234, 27, 27) : QRect(4, 111, 27, 27); }
    QRect MonthCell(int i) const { return { 9 + i % 4 * 28, 37 - (IsLarge() ? s_above : 0) + i / 4 * 28, 28, 28 }; }
    void Show(QDate day)
    {
        m_shown = day;
        m_month = day;
        update();
    }

    QDate FirstShown() const
    {
        QDate const first(m_month.year(), m_month.month(), 1);
        return first.addDays(-((first.dayOfWeek() - QLocale().firstDayOfWeek() + 7) % 7));
    }

    QTimer m_timer;
    QDate m_today { QDate::currentDate() };
    QDate m_shown { m_today };
    QDate m_month { m_today }; // the one whose days are listed
    bool m_isMonth;
    bool m_isYear { false }; // the months instead of the days
    bool m_isOnCurl { false };
    QPoint m_pointer { -1, -1 };
};

}

Gadget* MakeCalendarGadget(int number) { return new CalendarGadget(number); }

}
