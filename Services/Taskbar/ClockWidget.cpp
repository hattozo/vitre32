// SPDX-License-Identifier: BSD-2-Clause
#include "ClockWidget.h"

#include <LibVitre32Core/ConfigFile.h>
#include <LibVitre32Core/XdgPaths.h>
#include <LibVitre32QtTheme/QtCanvas.h>
#include <LibVitre32QtTheme/ThemeWatcher.h>
#include <LibVitre32Shell/Launcher.h>
#include <LibVitre32Theme/BevelPainter.h>

#include <QCalendarWidget>
#include <QCoreApplication>
#include <QDateTime>
#include <QFrame>
#include <QLocale>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QTimer>
#include <QVBoxLayout>

namespace Vitre32 {

ClockWidget::ClockWidget(QWidget* parent)
    : QWidget(parent)
{
    LoadFormat();
    connect(&ThemeWatcher::Instance(), &ThemeWatcher::Changed, this, &ClockWidget::LoadFormat);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    Tick();
}

void ClockWidget::LoadFormat()
{
    // As for QDateTime::toString().
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    m_format = QString::fromStdString(settings.Get("Taskbar", "ClockFormat").value_or("HH:mm"));
    m_time = QDateTime::currentDateTime().toString(m_format);
    updateGeometry();
    update();
}

void ClockWidget::contextMenuEvent(QContextMenuEvent*)
{
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->addAction(QIcon::fromTheme(QStringLiteral("preferences-system-time")), tr("Clock &Settings"), this,
        [] { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/ClockSettings") }); });
    auto const size = menu->sizeHint();
    menu->popup(window()->mapToGlobal(QPoint(mapTo(window(), QPoint(width(), 0)).x() - size.width(), -size.height())));
}

void ClockWidget::Tick()
{
    auto const now = QDateTime::currentDateTime();
    m_time = now.toString(m_format);
    setToolTip(QLocale().toString(now.date(), QLocale::LongFormat));
    update();
    // Every second even without seconds shown, to be right after a suspend.
    QTimer::singleShot(1000 - now.time().msec(), Qt::PreciseTimer, this, &ClockWidget::Tick);
}

QSize ClockWidget::sizeHint() const
{
    // A day with long names, in the morning and in the evening.
    int text = 0;
    for (int const hour : { 0, 20 })
        text = std::max(text, fontMetrics().horizontalAdvance(QDateTime(QDate(2026, 9, 30), QTime(hour, 0)).toString(m_format)));
    return { text + 20, 21 };
}

void ClockWidget::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    QtCanvas canvas(painter);
    auto const& theme = ThemeWatcher::Instance().Current();
    BevelPainter::DrawFrame(canvas, FromQRect(rect()), theme, FrameStyle::SunkenPanel);
    painter.setPen(ToQColor(theme[ColorRole::WindowText]));
    painter.drawText(rect(), Qt::AlignCenter, m_time);
}

void ClockWidget::mousePressEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton)
        return;
    auto* popup = new QFrame(this, Qt::Popup);
    popup->setAttribute(Qt::WA_DeleteOnClose);
    popup->setFrameStyle(int(QFrame::StyledPanel) | int(QFrame::Raised));
    auto* layout = new QVBoxLayout(popup);
    layout->setContentsMargins(4, 4, 4, 4);
    auto* calendar = new QCalendarWidget;
    calendar->setVerticalHeaderFormat(QCalendarWidget::NoVerticalHeader);
    layout->addWidget(calendar);
    popup->adjustSize();
    auto const corner = window()->mapToGlobal(QPoint(window()->width(), 0));
    popup->move(corner - QPoint(popup->width(), popup->height()));
    popup->show();
}

}
