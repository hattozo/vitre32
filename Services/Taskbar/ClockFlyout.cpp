// SPDX-License-Identifier: BSD-2-Clause
#include "ClockFlyout.h"

#include "Look.h"

#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreShell/Banner.h>
#include <LibVitreShell/Launcher.h>
#include <LibVitreTheme/StylePainter.h>

#include <QApplication>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QTime>

namespace Vitre {

// As measured, from the corner of the content
static constexpr QSize s_size(334, 247);
static constexpr QPoint s_calendar(12, 48);
static constexpr int s_column = 24;
static constexpr int s_row = 15;
static constexpr int s_firstRow = 40; // within the calendar
static constexpr QPoint s_clock(192, 43);
static constexpr QPointF s_middle(256.6, 107.6);

// Without the visual style, it is an ordinary calendar with a dark title. There, too,
// all is measured: the title is 27 high, and a row 15.
static constexpr int s_classicColumn = 23;
static constexpr int s_title = 27;
static constexpr int s_classicFirst = 47;
static constexpr QPoint s_classicCalendar(14, 39);
static bool IsClassic() { return !HasVistaLook(); }
static QRect ArrowButton(bool isRight) { return { isRight ? 135 : 6, 5, 20, 16 }; }

MonthCalendar::MonthCalendar(QWidget* parent)
    : QWidget(parent)
{
    setMouseTracking(true);
    ShowToday();
}

void MonthCalendar::ShowToday()
{
    auto const today = QDate::currentDate();
    m_shown = QDate(today.year(), today.month(), 1);
    m_isYear = false;
    // The visual style may have changed.
    if (IsClassic())
        setFixedSize(7 * s_classicColumn, s_classicFirst + 6 * s_row);
    else
        setFixedSize(7 * s_column + 4, s_firstRow + 6 * s_row);
    update();
}

void MonthCalendar::Turn(int by)
{
    auto const next = m_isYear ? m_shown.addYears(by) : m_shown.addMonths(by);
    if (next.isValid() && next.year() > 0 && next.year() < 10000)
        m_shown = next;
    update();
}

int MonthCalendar::CellAt(QPoint point) const
{
    if (!m_isYear || IsClassic() || point.y() < 26 || point.x() < 0 || point.x() >= 4 * 42)
        return -1;
    int const cell = (point.y() - 26) / 33 * 4 + point.x() / 42;
    return cell < 12 ? cell : -1;
}

void MonthCalendar::PaintClassic(QPainter& painter)
{
    auto const& theme = ThemeWatcher::Instance().Current();
    auto const color = [&theme](ColorRole role) { return ToQColor(theme[role]); };
    QLocale const locale;
    QtCanvas canvas(painter);
    painter.fillRect(0, 0, width(), s_title, color(ColorRole::ActiveTitle));
    for (bool const isRight : { false, true }) {
        auto const button = ArrowButton(isRight);
        ButtonState state;
        state.pressed = (QApplication::mouseButtons() & Qt::LeftButton) && button.contains(m_pointer);
        StylePainter::DrawButton(canvas, FromQRect(button), theme, ButtonStyle::Scroll, state);
        StylePainter::DrawArrow(canvas, FromQRect(button), theme, isRight ? Arrow::Right : Arrow::Left, 4, state);
    }
    auto bold = font();
    bold.setBold(true);
    painter.setFont(bold);
    painter.setPen(color(ColorRole::TitleText));
    painter.drawText(QRect(26, 0, width() - 52, s_title), Qt::AlignCenter, QStringLiteral("%1, %2").arg(locale.standaloneMonthName(m_shown.month())).arg(m_shown.year()));
    painter.setFont(font());
    int const first = locale.firstDayOfWeek();
    painter.setPen(color(ColorRole::ActiveTitle));
    for (int i = 0; i < 7; ++i)
        painter.drawText(QRect(i * s_classicColumn, s_title + 1, s_classicColumn - 2, 16), Qt::AlignCenter, locale.standaloneDayName((first - 1 + i) % 7 + 1, QLocale::ShortFormat).left(2));
    painter.fillRect(4, s_classicFirst - 2, width() - 7, 1, color(ColorRole::WindowText));
    auto const today = QDate::currentDate();
    auto day = m_shown.addDays(-((m_shown.dayOfWeek() - first + 7) % 7));
    for (int i = 0; i < 42; ++i, day = day.addDays(1)) {
        QRect const cell(i % 7 * s_classicColumn, s_classicFirst + i / 7 * s_row, s_classicColumn, s_row);
        if (day == today)
            painter.fillRect(cell, color(ColorRole::Hilight));
        painter.setPen(color(day == today ? ColorRole::HilightText : day.month() == m_shown.month() ? ColorRole::WindowText : ColorRole::GrayText));
        painter.drawText(cell.adjusted(0, 0, -4, 0), Qt::AlignRight | Qt::AlignVCenter, QString::number(day.day()));
    }
}

void MonthCalendar::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    if (IsClassic()) {
        PaintClassic(painter);
        return;
    }
    QLocale const locale;
    // The arrows, and the name between them
    bool const isOnTitle = m_pointer.y() >= 0 && m_pointer.y() < 20;
    for (int i = 0; i < 4; ++i) {
        painter.fillRect(9 + i, 7 - i, 1, 2 * i + 1, isOnTitle && m_pointer.x() < 20 ? QColor(0, 102, 204) : QColor(40, 40, 40));
        painter.fillRect(162 + i, 4 + i, 1, 7 - 2 * i, isOnTitle && m_pointer.x() > 152 ? QColor(0, 102, 204) : QColor(40, 40, 40));
    }
    painter.setPen(isOnTitle && m_pointer.x() >= 20 && m_pointer.x() <= 152 ? QColor(0, 102, 204) : QColor(Qt::black));
    painter.drawText(QRect(20, 0, 132, 18), Qt::AlignCenter, m_isYear ? QString::number(m_shown.year()) : QStringLiteral("%1, %2").arg(locale.standaloneMonthName(m_shown.month())).arg(m_shown.year()));

    auto const today = QDate::currentDate();
    auto const mark = [&](QRect const& cell, bool isHovered) {
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(isHovered ? QColor(150, 200, 235) : QColor(0, 102, 204));
        painter.setBrush(QColor(225, 240, 252));
        painter.drawRoundedRect(QRectF(cell).adjusted(0.5, 0.5, -0.5, -0.5), 2, 2);
        painter.setRenderHint(QPainter::Antialiasing, false);
    };
    if (m_isYear) {
        for (int i = 0; i < 12; ++i) {
            QRect const cell(i % 4 * 42 + 2, 26 + i / 4 * 33, 40, 31);
            bool const isNow = m_shown.year() == today.year() && i + 1 == today.month();
            if (isNow || CellAt(m_pointer) == i)
                mark(cell, !isNow);
            painter.setPen(isNow ? QColor(0, 102, 204) : QColor(Qt::black));
            painter.drawText(cell, Qt::AlignCenter, locale.standaloneMonthName(i + 1, QLocale::ShortFormat));
        }
        return;
    }
    int const first = locale.firstDayOfWeek();
    painter.setPen(Qt::black);
    for (int i = 0; i < 7; ++i)
        painter.drawText(QRect(4 + i * s_column, 22, s_column - 2, 15), Qt::AlignCenter, locale.standaloneDayName((first - 1 + i) % 7 + 1, QLocale::ShortFormat).left(2));
    painter.fillRect(8, s_firstRow - 2, 7 * s_column - 8, 1, QColor(245, 245, 245));
    // Six weeks, with the ends of the months around it
    auto day = m_shown.addDays(-((m_shown.dayOfWeek() - first + 7) % 7));
    for (int i = 0; i < 42; ++i, day = day.addDays(1)) {
        QRect const cell(2 + i % 7 * s_column, s_firstRow + i / 7 * s_row, s_column, s_row);
        if (day == today)
            mark(cell, false);
        painter.setPen(day == today ? QColor(0, 102, 204) : day.month() == m_shown.month() ? QColor(Qt::black) : QColor(120, 120, 120));
        painter.drawText(cell.adjusted(0, 0, -6, 0), Qt::AlignRight | Qt::AlignVCenter, QString::number(day.day()));
    }
}

void MonthCalendar::mousePressEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton)
        return;
    auto const point = event->position().toPoint();
    if (IsClassic()) {
        if (ArrowButton(false).contains(point) || ArrowButton(true).contains(point))
            Turn(point.x() < 80 ? -1 : 1);
    } else if (point.y() < 20) {
        if (point.x() < 20 || point.x() > 152)
            Turn(point.x() < 20 ? -1 : 1);
        else
            m_isYear = !m_isYear;
    } else if (int const month = CellAt(point); month >= 0) {
        m_shown = QDate(m_shown.year(), month + 1, 1);
        m_isYear = false;
    }
    update();
}

void MonthCalendar::mouseMoveEvent(QMouseEvent* event)
{
    m_pointer = event->position().toPoint();
    update();
}

void MonthCalendar::leaveEvent(QEvent*)
{
    m_pointer = { -1, -1 };
    update();
}

void MonthCalendar::wheelEvent(QWheelEvent* event)
{
    if (event->angleDelta().y())
        Turn(event->angleDelta().y() > 0 ? -1 : 1);
}

QList<OtherClock> OtherClocks()
{
    QList<OtherClock> clocks;
    if (!XdgPaths::IsSince("7"))
        return clocks;
    auto const settings = ReadSettings();
    for (auto const* number : { "1", "2" }) {
        auto const id = settings.Get("Clock", std::string("Zone") + number).value_or("");
        QTimeZone const zone(QByteArray::fromStdString(id));
        if (!id.empty() && zone.isValid()) // Without a name, it would be that of the system.
            clocks << OtherClock { QString::fromStdString(settings.Get("Clock", std::string("Name") + number).value_or("")), zone };
    }
    return clocks;
}

static constexpr int s_otherWidth = 126;

ClockFlyout::ClockFlyout(QWidget* parent)
    : GlassPopup(parent, Qt::Popup, GlassKind::Window, 8)
    , m_calendar(new MonthCalendar(this))
    , m_date(nullptr)
    , m_settings(new GlassLink(tr("Change date and time settings..."), this))
{
    SetContentSize(s_size);
    connect(m_settings, &GlassLink::Clicked, this, [this] {
        close();
        Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/ClockSettings") });
    });
    connect(&m_timer, &QTimer::timeout, this, [this] { update(ContentArea().adjusted(s_clock.x(), 0, 0, 0)); });
}

void ClockFlyout::showEvent(QShowEvent* event)
{
    delete m_date;
    m_others = OtherClocks();
    SetContentSize(s_size + QSize(int(m_others.size()) * s_otherWidth, m_others.isEmpty() ? 0 : 20));
    m_date = new GlassLink(QLocale().toString(QDate::currentDate(), QLocale::LongFormat), this);
    connect(m_date, &GlassLink::Clicked, m_calendar, &MonthCalendar::ShowToday);
    auto const content = ContentArea();
    m_date->move(content.left() + (content.width() - m_date->width()) / 2, content.top() + 14);
    m_date->show();
    m_calendar->move(content.topLeft() + (IsClassic() ? s_classicCalendar : s_calendar));
    m_settings->move(content.left() + (content.width() - m_settings->width()) / 2, content.bottom() + 1 - (LinkAreaHeight + m_settings->height()) / 2);
    m_calendar->ShowToday();
    m_timer.start(200); // to be on time without asking often
    GlassPopup::showEvent(event);
}

void ClockFlyout::hideEvent(QHideEvent* event)
{
    m_timer.stop();
    GlassPopup::hideEvent(event);
}

void ClockFlyout::PaintContent(QPainter& painter, QRect const& content)
{
    painter.fillRect(content, IsClassic() ? ToQColor(ThemeWatcher::Instance().Current()[ColorRole::Window]) : QColor(Qt::white));
    DrawLinkArea(painter, content);
    static QPixmap const s_face = ImportedBitmap("Clock128");
    static QPixmap const s_glass = ImportedBitmap("Clock128Glass");
    static QPixmap const s_smallFace = ImportedBitmap("Clock103");
    static QPixmap const s_smallGlass = ImportedBitmap("Clock103Glass");
    // Without the time zone
    auto const format = QLocale().timeFormat(QLocale::LongFormat).remove(QLatin1Char('t')).trimmed();
    auto const text = IsClassic() ? ToQColor(ThemeWatcher::Instance().Current()[ColorRole::WindowText]) : QColor(Qt::black);
    auto const draw = [&](QPoint corner, QPointF middle, double scale, QTime now, QPixmap const& face, QPixmap const& glass) {
        painter.drawPixmap(corner, face);
        painter.setRenderHint(QPainter::Antialiasing);
        auto const hand = [&](double degrees, double length, double back, double width, QColor const& color) {
            painter.save();
            painter.translate(middle);
            painter.rotate(degrees);
            painter.setPen(QPen(color, width, Qt::SolidLine, Qt::FlatCap));
            painter.drawLine(QPointF(0, back * scale), QPointF(0, -length * scale));
            painter.restore();
        };
        hand((now.hour() % 12 + now.minute() / 60.0) * 30, 32, 0, 2, QColor(50, 50, 50));
        hand((now.minute() + now.second() / 60.0) * 6, 50, 0, 2, QColor(50, 50, 50));
        hand(now.second() * 6, 47, 10, 1, QColor(90, 90, 90));
        painter.setPen(Qt::NoPen);
        painter.setBrush(Qt::black);
        painter.drawEllipse(middle, 2, 2);
        painter.setRenderHint(QPainter::Antialiasing, false);
        painter.drawPixmap(corner, glass);
    };
    auto const now = QDateTime::currentDateTime();
    draw(content.topLeft() + s_clock, QPointF(content.topLeft()) + s_middle, 1, now.time(), s_face, s_glass);
    painter.setPen(text);
    int const below = content.top() + 174;
    painter.drawText(QRect(content.left() + s_clock.x(), below, 124, 18), Qt::AlignCenter, QLocale().toString(now.time(), format));
    if (m_others.isEmpty())
        return;
    painter.drawText(QRect(content.left() + s_clock.x(), below + 18, 124, 18), Qt::AlignCenter, tr("Local Time"));
    for (int i = 0; i < m_others.size(); ++i) {
        auto const there = now.toTimeZone(m_others[i].zone);
        QPoint const corner = content.topLeft() + QPoint(s_size.width() - 6 + i * s_otherWidth, s_clock.y() + 13);
        draw(corner, QPointF(corner) + QPointF(s_smallFace.width() / 2.0, s_smallFace.height() / 2.0), 0.8, there.time(), s_smallFace, s_smallGlass);
        painter.setPen(text);
        QRect const line(corner.x() - 10, below, s_otherWidth - 2, 18);
        painter.drawText(line, Qt::AlignCenter, QLocale().toString(there.time(), QLocale::ShortFormat));
        painter.drawText(line.translated(0, 18), Qt::AlignCenter, painter.fontMetrics().elidedText(m_others[i].name, Qt::ElideRight, line.width()));
        // Another day than here
        if (there.date() != now.date())
            painter.drawText(line.translated(0, 36), Qt::AlignCenter, QLocale().standaloneDayName(there.date().dayOfWeek()));
    }
}

}
