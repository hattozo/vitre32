// SPDX-License-Identifier: BSD-2-Clause
#include "Thumbnail.h"

#include "Look.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreTheme/GlassFrame.h>
#include <LibVitreWayland/LayerShell.h>

#include <QPainter>
#include <QPainterPath>
#include <QScreen>
#include <QToolTip>
#include <QWindow>

#include <algorithm>

namespace Vitre {

static constexpr int s_largest = 160; // of a picture, in both directions
static constexpr int s_border = 7;
static constexpr int s_gap = 3; // to the taskbar
static constexpr int s_delay = 400; // milliseconds

Thumbnail::Thumbnail(QWidget& taskbar)
    : GlassPopup(&taskbar, Qt::ToolTip, GlassKind::InactiveWindow, s_border)
    , m_taskbar(taskbar)
{
    setWindowFlag(Qt::WindowTransparentForInput);
    setAttribute(Qt::WA_ShowWithoutActivating);
    m_delay.setSingleShot(true);
    m_delay.setInterval(s_delay);
    connect(&m_delay, &QTimer::timeout, this, &Thumbnail::Appear);
    WhenItHasASurface(*this, [this] { ShowThumbnail(*this, m_window, ContentArea()); });
}

bool Thumbnail::ArePossible()
{
    return HasVistaLook() && HasGlassLook() && CanHaveThumbnails() && ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}).GetBool("Taskbar", "Thumbnails").value_or(true);
}

void Thumbnail::ShowFor(QList<ShellWindow*> const& windows, QRect const& place, bool beside)
{
    if (windows.isEmpty() || !ArePossible())
        return;
    if (m_window)
        disconnect(m_window, nullptr, this, nullptr);
    m_window = windows.first();
    m_count = int(windows.size());
    m_place = place;
    m_isBeside = beside;
    if (isVisible())
        Appear();
    else
        m_delay.start();
}

void Thumbnail::Leave()
{
    m_delay.stop();
    if (m_window)
        disconnect(m_window, nullptr, this, nullptr);
    m_window = nullptr;
    if (isVisible())
        QToolTip::hideText();
    hide();
}

void Thumbnail::Appear()
{
    if (!m_window)
        return;
    connect(m_window, &ShellWindow::SizeKnown, this, &Thumbnail::Place, Qt::UniqueConnection);
    connect(m_window, &QObject::destroyed, this, &Thumbnail::Leave, Qt::UniqueConnection);
    m_window->AskForSize();
}

void Thumbnail::Place(QSize window)
{
    if (window.isEmpty())
        return;
    double const scale = std::min({ 1.0, double(s_largest) / window.width(), double(s_largest) / window.height() });
    hide(); // a popup keeps its place otherwise
    SetContentSize({ std::max(16, int(window.width() * scale + 0.5)), std::max(16, int(window.height() * scale + 0.5)) });
    auto const size = FrameSize();
    auto const screen = m_taskbar.screen()->geometry();
    auto corner = BesideTaskbar(m_taskbar, m_place.center() + QPoint(1 - size.width() / 2, 1 - size.height() / 2), size);
    corner += BarEdge == Qt::BottomEdge ? QPoint(0, -s_gap) : BarEdge == Qt::TopEdge ? QPoint(0, s_gap) : BarEdge == Qt::LeftEdge ? QPoint(s_gap, 0) : QPoint(-s_gap, 0);
    if (m_isBeside)
        corner = { m_place.right() + 5, m_place.bottom() + 1 - size.height() };
    corner.setX(std::clamp(corner.x(), screen.left(), std::max(screen.left(), screen.right() + 1 - size.width())));
    corner.setY(std::max(corner.y(), screen.top()));
    ShowAt(corner);
    if (m_isBeside)
        return;
    // Qt puts it below the pointer, and this belongs above the picture.
    auto const text = m_window->Title().isEmpty() ? m_window->AppId() : m_window->Title();
    int const width = QFontMetrics(QToolTip::font()).horizontalAdvance(text) + 12;
    QToolTip::showText({ corner.x() + (size.width() - width) / 2 - 2, BarEdge == Qt::TopEdge ? corner.y() + size.height() + 4 - 16 : corner.y() - 24 - 16 }, text, &m_taskbar);
}

void Thumbnail::paintEvent(QPaintEvent* event)
{
    GlassPopup::paintEvent(event);
    if (m_count < 2)
        return;
    // The edges of those behind it
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    auto const frame = ContentArea().adjusted(-s_border, -s_border, s_border, s_border);
    QPainterPath front;
    front.addRoundedRect(QRectF(frame), 7, 7);
    for (int i = 1; i < std::min(m_count, 6); ++i) {
        QPainterPath behind;
        behind.addRoundedRect(QRectF(frame).translated(-2 * i, -2 * i).adjusted(0.5, 0.5, -0.5, -0.5), 7, 7);
        painter.setClipPath(QPainterPath(behind).subtracted(front));
        painter.setPen(QColor(24, 28, 32, 235));
        painter.setBrush(QColor(150, 160, 166, 200));
        painter.drawPath(behind);
        front = front.united(behind);
    }
}

}
