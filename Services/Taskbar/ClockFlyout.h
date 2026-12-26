// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "GlassPopup.h"

#include <QDate>
#include <QPixmap>
#include <QTimeZone>
#include <QTimer>

namespace Vitre {

// A month to look at. A click on its name shows the whole year.
class MonthCalendar final : public QWidget {
    Q_OBJECT
public:
    explicit MonthCalendar(QWidget* parent);
    void ShowToday();

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void leaveEvent(QEvent*) override;
    void wheelEvent(QWheelEvent*) override;

private:
    void Turn(int by);
    int CellAt(QPoint) const;
    void PaintClassic(QPainter&);

    QDate m_shown; // the first of the month
    bool m_isYear { false };
    QPoint m_pointer { -1, -1 };
};

// What the clock in the taskbar of Windows Vista opens: the month, and a clock
// with hands.
// Up to two for other time zones, since Windows 7
struct OtherClock {
    QString name;
    QTimeZone zone;
};
QList<OtherClock> OtherClocks();

class ClockFlyout final : public GlassPopup {
    Q_OBJECT
public:
    explicit ClockFlyout(QWidget* parent);

protected:
    void PaintContent(QPainter&, QRect const&) override;
    void showEvent(QShowEvent*) override;
    void hideEvent(QHideEvent*) override;

private:
    MonthCalendar* m_calendar;
    GlassLink* m_date;
    QList<OtherClock> m_others;
    GlassLink* m_settings;
    QTimer m_timer;
};

}
