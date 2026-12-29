// SPDX-License-Identifier: BSD-2-Clause
#include "ClockWidget.h"

#include "ClockFlyout.h"
#include "Look.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreQtTheme/LanguageTexts.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/SoftText.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreShell/Launcher.h>

#include <QCoreApplication>
#include <QDateTime>
#include <QLocale>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QSocketNotifier>
#include <QTimer>

#include <ctime>
#ifdef __linux__
#    include <sys/timerfd.h>
#    include <unistd.h>
#endif

namespace Vitre {

// Of the user's language, but always with all of the year
static QString ShortDate(QDate date)
{
    auto format = QLocale().dateFormat(QLocale::ShortFormat);
    if (!format.contains(QLatin1String("yyyy")))
        format.replace(QLatin1String("yy"), QLatin1String("yyyy"));
    return QLocale().toString(date, format);
}

ClockWidget::ClockWidget(QWidget* parent)
    : QWidget(parent)
{
    setProperty(TrayIconProperty, true);
    LoadFormat();
    connect(&ThemeWatcher::Instance(), &ThemeWatcher::Changed, this, &ClockWidget::LoadFormat);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    m_second.setSingleShot(true);
    m_second.setTimerType(Qt::PreciseTimer);
    connect(&m_second, &QTimer::timeout, this, &ClockWidget::Tick);
    Tick();
}

void ClockWidget::LoadFormat()
{
    // As for QDateTime::toString().
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    m_format = QString::fromStdString(settings.Get("Taskbar", "ClockFormat").value_or(UsualClockFormat().toStdString()));
    m_time = QDateTime::currentDateTime().toString(m_format);
    Wait(QTime::currentTime()); // it may have seconds now
    setVisible(settings.GetBool("Taskbar", "ShowClock").value_or(true));
    updateGeometry();
    update();
}

ClockWidget::~ClockWidget()
{
#ifdef __linux__
    if (m_alarm >= 0)
        ::close(m_alarm);
#endif
}

void ClockWidget::Tick()
{
    auto const now = QDateTime::currentDateTime();
    m_time = now.toString(m_format);
    auto tip = QLocale().toString(now.date(), QLocale::LongFormat);
    if (auto const others = OtherClocks(); !others.isEmpty()) {
        auto const add = [&tip](QString const& name, QDateTime const& time) { tip += QStringLiteral("\n\n%1\n%2 %3").arg(name, QLocale().standaloneDayName(time.date().dayOfWeek()), QLocale().toString(time.time(), QLocale::ShortFormat)); };
        add(tr("Local Time"), now);
        for (auto const& other : others)
            add(other.name, now.toTimeZone(other.zone));
    }
    setToolTip(tip);
    update();
    Wait(now.time());
}

// Until the time looks different. The kernel also tells when it was set, and after a suspend.
void ClockWidget::Wait(QTime now)
{
#ifdef __linux__
    if (!m_format.contains(QLatin1Char('s'))) {
        if (m_alarm < 0) {
            m_alarm = ::timerfd_create(CLOCK_REALTIME, TFD_NONBLOCK | TFD_CLOEXEC);
            if (m_alarm >= 0) {
                auto* notifier = new QSocketNotifier(m_alarm, QSocketNotifier::Read, this);
                connect(notifier, &QSocketNotifier::activated, this, [this] {
                    std::uint64_t count = 0;
                    [[maybe_unused]] auto const size = ::read(m_alarm, &count, sizeof count); // fails if the time was set
                    Tick();
                });
            }
        }
        itimerspec next {};
        next.it_value.tv_sec = (std::time(nullptr) / 60 + 1) * 60;
        if (m_alarm >= 0 && ::timerfd_settime(m_alarm, TFD_TIMER_ABSTIME | TFD_TIMER_CANCEL_ON_SET, &next, nullptr) == 0)
            return;
    }
#endif
    // Every second even without seconds shown, to be right after a suspend.
    m_second.start(1000 - now.msec());
}

// At the side of the screen, there is room for the day, too.
bool ClockWidget::HasDate() { return IsVerticalBar() && ThemeWatcher::Instance().Current().GetSkin(); }

QSize ClockWidget::sizeHint() const
{
    // A day with long names, in the morning and in the evening.
    int text = 0;
    for (int const hour : { 0, 20 })
        text = std::max(text, fontMetrics().horizontalAdvance(QDateTime(QDate(2026, 9, 30), QTime(hour, 48)).toString(m_format)));
    if (HasSevenLook() && !IsVerticalBar())
        return HasSmallButtons() ? QSize(text + 16, 30) : QSize(std::max(text, fontMetrics().horizontalAdvance(ShortDate(QDate(2026, 12, 30)))) + 16, 40);
    if (HasSevenLook() && IsVerticalBar())
        return { text + 4, 35 };
    if (HasDate())
        return { text + 4, 3 * fontMetrics().height() + 2 };
    return { text + (IsVerticalBar() ? 4 : 25), 20 }; // as measured
}

void ClockWidget::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    if (HasSevenLook())
        PaintTrayCell(painter, *this, IsPressed(*this));
    auto const& theme = ThemeWatcher::Instance().Current();
    painter.setPen(ToQColor(theme.GetSkin() ? theme.GetSkin()->ColorOf("traynotify::clock", "textcolor", theme[ColorRole::ButtonText]) : theme[ColorRole::ButtonText]));
    if (HasSevenLook() && !IsVerticalBar() && height() >= 40) {
        DrawTextOnGlass(painter, QRect(0, 3, width(), 17), Qt::AlignCenter, m_time);
        DrawTextOnGlass(painter, QRect(0, 20, width(), 17), Qt::AlignCenter, ShortDate(QDate::currentDate()));
        return;
    }
    if (HasSevenLook() && IsVerticalBar()) {
        DrawTextOnGlass(painter, QRect(0, 0, width(), 18), Qt::AlignCenter, m_time);
        DrawTextOnGlass(painter, QRect(0, 18, width(), 17), Qt::AlignCenter, ShortDate(QDate::currentDate()));
        return;
    }
    if (HasDate()) {
        auto const today = QDate::currentDate();
        painter.drawText(rect(), Qt::AlignCenter, m_time + QLatin1Char('\n') + QLocale().dayName(today.dayOfWeek(), fontMetrics().horizontalAdvance(QLocale().dayName(today.dayOfWeek())) > width() ? QLocale::ShortFormat : QLocale::LongFormat) + QLatin1Char('\n') + QLocale().toString(today, QLocale::ShortFormat));
        return;
    }
    painter.drawText(rect().adjusted(0, theme.GetSkin() ? -1 : 1, 0, theme.GetSkin() ? -1 : 1), Qt::AlignCenter, m_time);
}

void ClockWidget::mousePressEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton || !XdgPaths::IsSince("Vista")) {
        QWidget::mousePressEvent(event);
        return;
    }
    if (!m_flyout)
        m_flyout = new ClockFlyout(this);
    m_flyout->ShowInCorner(*this);
}

void ClockWidget::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (!XdgPaths::IsSince("Vista") && event->button() == Qt::LeftButton)
        Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/ClockSettings") });
}

}
