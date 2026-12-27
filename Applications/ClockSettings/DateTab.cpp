// SPDX-License-Identifier: BSD-2-Clause
#include "DateTab.h"
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreCore/XdgPaths.h>

#include "TimeService.h"

#include <QComboBox>
#include <QDateTime>
#include <QGroupBox>
#include <QLabel>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QSpinBox>
#include <QTimeEdit>
#include <QTimeZone>
#include <QTimer>

#include <cmath>
#include <functional>

namespace Vitre {

static bool IsXp() { return XdgPaths::Edition() == "XP"; }

// The days of one month.
class MonthGrid final : public QFrame {
public:
    explicit MonthGrid(QWidget* parent)
        : QFrame(parent)
    {
        setFrameStyle(int(QFrame::Panel) | int(QFrame::Sunken));
        setLineWidth(2);
        setFocusPolicy(Qt::StrongFocus);
        setAccessibleName(tr("Day"));
    }

    void SetDate(QDate date)
    {
        m_date = date;
        update();
    }
    QDate Date() const { return m_date; }
    std::function<void(QDate)> chosen;

protected:
    void paintEvent(QPaintEvent* event) override
    {
        QFrame::paintEvent(event);
        QPainter painter(this);
        auto const area = contentsRect();
        painter.fillRect(area, palette().base());
        auto const& theme = ThemeWatcher::Instance().Current();
        painter.fillRect(QRect(area.topLeft(), QSize(area.width(), s_row)), IsXp() ? ToQColor(theme[ColorRole::InactiveTitle]) : palette().color(QPalette::Dark));
        painter.setPen(IsXp() ? ToQColor(theme[ColorRole::InactiveTitleText]) : palette().color(QPalette::Button));
        QLocale const locale;
        for (int column = 0; column < 7; ++column)
            painter.drawText(Cell(column, 0), Qt::AlignCenter, locale.dayName(Day(column), QLocale::NarrowFormat));
        int const before = Before();
        for (int day = 1; day <= m_date.daysInMonth(); ++day) {
            auto const cell = Cell((before + day - 1) % 7, 1 + (before + day - 1) / 7);
            auto const text = QString::number(day);
            painter.setPen(palette().color(QPalette::Text));
            if (day == m_date.day()) {
                QRect box(0, 0, fontMetrics().horizontalAdvance(text) + 1, fontMetrics().height());
                box.moveCenter(cell.center());
                painter.fillRect(box, palette().highlight());
                painter.setPen(palette().color(QPalette::HighlightedText));
            }
            painter.drawText(cell, Qt::AlignCenter, text);
        }
    }

    void mousePressEvent(QMouseEvent* event) override
    {
        for (int day = 1; day <= m_date.daysInMonth(); ++day) {
            int const place = Before() + day - 1;
            if (Cell(place % 7, 1 + place / 7).contains(event->position().toPoint()))
                Choose(QDate(m_date.year(), m_date.month(), day));
        }
    }

    void keyPressEvent(QKeyEvent* event) override
    {
        int const days = event->key() == Qt::Key_Left ? -1 : event->key() == Qt::Key_Right ? 1 : event->key() == Qt::Key_Up ? -7 : event->key() == Qt::Key_Down ? 7 : 0;
        if (days == 0)
            QFrame::keyPressEvent(event);
        else if (auto const date = m_date.addDays(days); date.month() == m_date.month())
            Choose(date);
    }

private:
    static constexpr int s_row = 18;

    static int Day(int column) { return (int(QLocale().firstDayOfWeek()) - 1 + column) % 7 + 1; }
    int Before() const { return (QDate(m_date.year(), m_date.month(), 1).dayOfWeek() - Day(0) + 7) % 7; }
    QRect Cell(int column, int row) const
    {
        auto const area = contentsRect();
        int const left = area.width() * column / 7;
        return { area.left() + left, area.top() + row * s_row, area.width() * (column + 1) / 7 - left, s_row };
    }
    void Choose(QDate date)
    {
        SetDate(date);
        if (chosen)
            chosen(date);
    }

    QDate m_date { QDate::currentDate() };
};

namespace {

// Measured from Windows 2000: hands with a light and a dark edge, and a dot of
// two colors for each hour.
class AnalogClock final : public QWidget {
public:
    using QWidget::QWidget;
    std::function<QTime()> time;

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        QPoint const center(width() / 2, height() / 2);
        auto const at = [&](double degrees, double radius) {
            double const angle = degrees * 3.14159265358979 / 180;
            return center + QPoint(int(std::lround(std::sin(angle) * radius)), -int(std::lround(std::cos(angle) * radius)));
        };
        // Windows XP has larger ones, and a small one for each minute.
        for (int minute = 0; minute < 60 && IsXp(); ++minute) {
            auto const dot = at(6 * minute, 61);
            if (minute % 5) {
                painter.fillRect(dot.x(), dot.y(), 2, 2, Qt::white);
                painter.fillRect(dot.x(), dot.y(), 2, 1, palette().color(QPalette::Dark));
                painter.fillRect(dot.x(), dot.y() + 1, 1, 1, palette().color(QPalette::Dark));
                continue;
            }
            painter.fillRect(dot.x() - 1, dot.y() - 1, 4, 4, Qt::black);
            painter.fillRect(dot.x() - 1, dot.y() - 1, 3, 3, Qt::cyan);
            painter.fillRect(dot.x(), dot.y(), 2, 2, QColor(0, 128, 128));
        }
        for (int hour = 0; hour < 12 && !IsXp(); ++hour) {
            auto const dot = at(30 * hour, 62);
            painter.fillRect(dot.x() - 1, dot.y(), 1, 2, Qt::cyan);
            painter.fillRect(dot.x(), dot.y(), 1, 2, Qt::black);
        }
        auto const now = time();
        auto const hand = [&](double degrees, double length) {
            auto const tip = at(degrees, length);
            auto const tail = at(degrees + 180, 5);
            auto left = at(degrees - 90, 4);
            auto right = at(degrees + 90, 4);
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor(0, 128, 128));
            painter.drawPolygon(QPolygon({ tip, right, tail, left }));
            // The light comes from the upper left.
            if (left.x() - left.y() > right.x() - right.y() || left.x() + left.y() > right.x() + right.y())
                std::swap(left, right);
            painter.setPen(Qt::white);
            painter.drawPolyline(QPolygon({ tip, left, tail }));
            painter.setPen(QColor(128, 128, 128));
            painter.drawPolyline(QPolygon({ tip, right, tail }));
        };
        hand(30 * (now.hour() % 12) + now.minute() / 2.0, 40);
        hand(6 * now.minute() + now.second() / 10.0, 50);
        painter.setPen(palette().color(QPalette::WindowText));
        painter.drawLine(center, at(6 * now.second(), 49));
    }
};

}

DateTab::DateTab()
{
    // The measures are those of Windows 2000.
    auto* date = new QGroupBox(tr("&Date"), this);
    date->setGeometry(8, 6, 182, 203);
    auto* time = new QGroupBox(tr("&Time"), this);
    time->setGeometry(200, 6, 170, 203);
    m_month = new QComboBox(this);
    m_month->setGeometry(19, 31, 75, 21);
    m_month->setAccessibleName(tr("Month"));
    for (int month = 1; month <= 12; ++month)
        m_month->addItem(QLocale().standaloneMonthName(month));
    m_year = new QSpinBox(this);
    m_year->setGeometry(104, 31, 80, 21);
    m_year->setRange(1980, 2099);
    m_year->setAccessibleName(tr("Year"));
    m_days = new MonthGrid(this);
    m_days->setGeometry(19, 63, 163, 130);
    auto* clock = new AnalogClock(this);
    clock->setGeometry(217, 28, 134, 134);
    clock->time = [this] { return m_time->time(); };
    m_clock = clock;
    m_time = new QTimeEdit(this);
    m_time->setDisplayFormat(QLocale().timeFormat(QLocale::LongFormat).contains(QLatin1String("AP"), Qt::CaseInsensitive) ? QStringLiteral("h:mm:ss AP") : QStringLiteral("HH:mm:ss"));
    m_time->setGeometry(241, 173, 103, 21);
    m_time->setAccessibleName(tr("Time"));
    auto* zone = new QLabel(tr("Current time zone:  %1").arg(QTimeZone::systemTimeZone().displayName(QTimeZone::StandardTime, QTimeZone::LongName)), this);
    zone->setGeometry(8, 222, 360, 16);

    auto const pick = [this] {
        QDate const first(m_year->value(), m_month->currentIndex() + 1, 1);
        ShowDate(first.addDays(std::min(m_days->Date().day(), first.daysInMonth()) - 1));
        Changed();
    };
    connect(m_month, &QComboBox::activated, this, pick);
    connect(m_year, &QSpinBox::valueChanged, this, [this, pick] {
        if (!m_updating)
            pick();
    });
    m_days->chosen = [this](QDate) { Changed(); };
    connect(m_time, &QTimeEdit::timeChanged, this, [this] {
        m_clock->update();
        if (!m_updating)
            Changed();
    });
    auto* timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, [this] {
        if (!m_changed)
            Load({});
    });
    timer->start(1000);
    Load({});
}

void DateTab::Changed()
{
    m_changed = true;
    Q_EMIT Modified();
}

void DateTab::ShowDate(QDate date)
{
    m_updating = true;
    m_month->setCurrentIndex(date.month() - 1);
    m_year->setValue(date.year());
    m_days->SetDate(date);
    m_updating = false;
}

void DateTab::Load(ConfigFile const&)
{
    auto const now = QDateTime::currentDateTime();
    m_changed = false;
    if (m_days->Date() != now.date() || m_month->currentIndex() != now.date().month() - 1 || m_year->value() != now.date().year())
        ShowDate(now.date());
    m_updating = true;
    m_time->setTime(now.time());
    m_updating = false;
}

bool DateTab::Confirm()
{
    if (!m_changed)
        return true;
    auto const wanted = QDateTime(m_days->Date(), m_time->time());
    if (!AskTimeService(this, QStringLiteral("SetTime"), { qlonglong(wanted.toMSecsSinceEpoch()) * 1000, false, true }))
        return false;
    m_changed = false;
    return true;
}

}
