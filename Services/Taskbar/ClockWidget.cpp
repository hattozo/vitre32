// SPDX-License-Identifier: BSD-2-Clause
#include "ClockWidget.h"

#include <LibSereneCore/ConfigFile.h>
#include <LibSereneCore/XdgPaths.h>
#include <LibSereneQtTheme/QtCanvas.h>
#include <LibSereneQtTheme/ThemeWatcher.h>
#include <LibSereneTheme/BevelPainter.h>

#include <QCalendarWidget>
#include <QDateTime>
#include <QFrame>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QTimer>
#include <QVBoxLayout>

namespace Serene {

ClockWidget::ClockWidget(QWidget* parent)
    : QWidget(parent)
{
    // As for QDateTime::toString().
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    m_format = QString::fromStdString(settings.Get("Taskbar", "ClockFormat").value_or("HH:mm"));
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    Tick();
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

QSize ClockWidget::sizeHint() const { return { fontMetrics().horizontalAdvance(QTime(0, 0).toString(m_format)) + 20, 21 }; }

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
