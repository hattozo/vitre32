// SPDX-License-Identifier: BSD-2-Clause
#include "ThumbnailBar.h"

#include "Look.h"
#include "Thumbnail.h"

#include <LibVitreQtTheme/QtCanvas.h>

#include <QGuiApplication>
#include <QMouseEvent>
#include <QPainter>
#include <QToolTip>

#include <algorithm>

namespace Vitre {

// All measures are those of the original, within the glass.
static constexpr int s_border = 8;
static constexpr QSize s_picture(200, 144); // with its frame
static constexpr int s_itemWidth = 217;
static constexpr int s_itemHeight = 182;
static constexpr int s_pictureTop = 29;
static constexpr int s_gap = 9; // to the taskbar
static constexpr int s_rowHeight = 30; // of a title without a picture
static constexpr int s_rowWidth = 220;
static constexpr int s_delay = 400;
static constexpr int s_leave = 350;
static constexpr int s_rest = 500;

ThumbnailBar::ThumbnailBar(ShellClient& shell, QWidget& taskbar)
    : GlassPopup(&taskbar, Qt::ToolTip, GlassKind::Shell, s_border)
    , m_shell(shell)
    , m_taskbar(taskbar)
{
    SetPopupEffect(*this, PopupEffect::Rise);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setMouseTracking(true);
    m_appears.setSingleShot(true);
    connect(&m_appears, &QTimer::timeout, this, &ThumbnailBar::Appear);
    m_rests.setSingleShot(true);
    m_rests.setInterval(s_rest);
    connect(&m_rests, &QTimer::timeout, this, [this] { Look(m_hovered); });
    m_leaves.setSingleShot(true);
    connect(&m_leaves, &QTimer::timeout, this, &ThumbnailBar::Close);
    WhenItHasASurface(*this, [this] {
        QList<std::pair<ShellWindow const*, QRect>> pictures;
        for (int i = 0; m_hasPictures && i < m_windows.size(); ++i)
            pictures << std::pair { m_windows[i], PictureOf(i).adjusted(1, 1, -1, -1) };
        ShowThumbnails(*this, pictures);
    });
}

void ThumbnailBar::ShowFor(QList<ShellWindow*> const& windows, QString const& program, QIcon const& icon, QRect const& button, bool atOnce)
{
    m_leaves.stop();
    if (isVisible() && windows == m_windows && button == m_button)
        return;
    bool const wasOpen = isVisible();
    if (wasOpen)
        hide();
    for (auto* window : std::as_const(m_windows))
        disconnect(window, nullptr, this, nullptr);
    QToolTip::hideText();
    m_windows = windows;
    m_sizes.clear();
    m_program = program;
    m_icon = icon;
    m_button = button;
    m_hovered = -1;
    for (auto* window : windows) {
        connect(window, &ShellWindow::SizeKnown, this, [this, window](QSize size) {
            m_sizes.insert(window, size);
            if (m_sizes.size() == m_windows.size() && !m_appears.isActive() && !isVisible())
                Arrange();
        });
        connect(window, &QObject::destroyed, this, [this, window] {
            m_windows.removeAll(window);
            if (m_peeked == window)
                m_peeked = nullptr;
            m_sizes.remove(window);
            if (!isVisible())
                return;
            hide();
            if (!m_windows.isEmpty())
                Arrange();
        });
        connect(window, &ShellWindow::Changed, this, qOverload<>(&QWidget::update));
    }
    m_appears.start(atOnce || wasOpen ? 0 : s_delay);
}

void ThumbnailBar::Leave()
{
    m_appears.stop();
    QToolTip::hideText();
    if (isVisible())
        m_leaves.start(s_leave);
}

void ThumbnailBar::Look(int item)
{
    auto* window = item >= 0 && item < m_windows.size() && m_hasPictures ? m_windows[item] : nullptr;
    if (window == m_peeked)
        return;
    m_peeked = window;
    if (window)
        m_shell.StartPeek(window);
    else
        m_shell.StopPeek();
}

void ThumbnailBar::Close()
{
    m_rests.stop();
    Look(-1);
    m_appears.stop();
    m_hovered = -1;
    hide();
    for (auto* window : std::as_const(m_windows))
        disconnect(window, nullptr, this, nullptr);
    m_windows.clear();
}

void ThumbnailBar::Appear()
{
    if (m_windows.isEmpty()) {
        int const width = QFontMetrics(QToolTip::font()).horizontalAdvance(m_program) + 12;
        QToolTip::showText({ m_button.center().x() - width / 2 - 2, m_button.top() - 24 - 16 }, m_program, &m_taskbar);
        return;
    }
    m_hasPictures = Thumbnail::ArePossible();
    if (!m_hasPictures) {
        Arrange();
        return;
    }
    for (auto* window : std::as_const(m_windows))
        window->AskForSize();
}

void ThumbnailBar::Arrange()
{
    if (m_windows.isEmpty())
        return;
    auto const screen = m_taskbar.screen()->geometry();
    // They become narrower if there are too many, and then only titles.
    int const room = screen.width() - 2 * s_border;
    m_hasPictures = Thumbnail::ArePossible() && int(m_windows.size()) * 100 <= room;
    if (m_hasPictures) {
        m_itemWidth = std::min(s_itemWidth, room / int(m_windows.size()));
        SetContentSize({ int(m_windows.size()) * m_itemWidth, s_itemHeight });
    } else {
        m_itemWidth = s_rowWidth;
        SetContentSize({ s_rowWidth, std::min(int(m_windows.size()) * s_rowHeight, screen.height() - 100) });
    }
    auto const size = FrameSize();
    auto corner = BesideTaskbar(m_taskbar, m_button.center() + QPoint(1 - size.width() / 2, 1 - size.height() / 2), size);
    corner += BarEdge == Qt::BottomEdge ? QPoint(0, -s_gap) : BarEdge == Qt::TopEdge ? QPoint(0, s_gap) : BarEdge == Qt::LeftEdge ? QPoint(s_gap, 0) : QPoint(-s_gap, 0);
    corner.setX(std::clamp(corner.x(), screen.left(), std::max(screen.left(), screen.right() + 1 - size.width())));
    corner.setY(std::max(corner.y(), screen.top()));
    ShowAt(corner);
}

QRect ThumbnailBar::AreaOf(int item) const
{
    auto const content = ContentArea();
    return m_hasPictures ? QRect(content.x() + item * m_itemWidth, content.y(), m_itemWidth, content.height()) : QRect(content.x(), content.y() + item * s_rowHeight, content.width(), s_rowHeight);
}

// With its frame, in the middle of the place for it
QRect ThumbnailBar::PictureOf(int item) const
{
    auto const area = AreaOf(item);
    QRect const place(area.x() + 9, area.y() + s_pictureTop, std::min(s_picture.width(), m_itemWidth - 17), s_picture.height());
    auto const window = m_sizes.value(m_windows[item]);
    if (window.isEmpty())
        return place;
    QSize const inside = place.size() - QSize(2, 2);
    double const scale = std::min({ 1.0, double(inside.width()) / window.width(), double(inside.height()) / window.height() });
    QSize const size(std::max(8, qRound(window.width() * scale)) + 2, std::max(8, qRound(window.height() * scale)) + 2);
    return { place.x() + (place.width() - size.width()) / 2, place.y() + (place.height() - size.height()) / 2, size.width(), size.height() };
}

QRect ThumbnailBar::CrossOf(int item) const
{
    auto const area = AreaOf(item);
    return { area.right() - 8 - 13, area.y() + 10, 13, 13 };
}

int ThumbnailBar::ItemAt(QPoint point) const
{
    for (int i = 0; i < m_windows.size(); ++i) {
        if (AreaOf(i).contains(point))
            return i;
    }
    return -1;
}

void ThumbnailBar::PaintContent(QPainter& painter, QRect const&)
{
    auto const* skin = ThemeWatcher::Instance().Current().GetSkin();
    if (!skin)
        return;
    QtCanvas canvas(painter);
    painter.setClipping(false);
    for (int i = 0; i < m_windows.size(); ++i) {
        auto const* window = m_windows[i];
        auto const area = AreaOf(i);
        bool const isHot = i == m_hovered;
        bool const isActive = window->IsActive() && !window->IsMinimized();
        if (isHot || isActive)
            skin->Draw(canvas, FromQRect(m_hasPictures ? area.adjusted(1, 0, 0, 0) : area), "taskbandextendedui.item", isHot ? (m_isPressed ? 2 : isActive ? 3 : 1) : 0);
        int const middle = m_hasPictures ? area.y() + 17 : area.center().y() + 1;
        m_icon.paint(&painter, area.x() + 9, middle - 8, 16, 16);
        QRect const text(area.x() + 31, middle - 10, area.right() - (isHot ? 26 : 9) - area.x() - 31, 20);
        painter.setPen(Qt::white);
        auto const title = window->Title().isEmpty() ? window->AppId() : window->Title();
        painter.drawText(text, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine, painter.fontMetrics().elidedText(title, Qt::ElideRight, text.width()));
        if (isHot) {
            auto const cross = m_hasPictures ? CrossOf(i) : QRect(area.right() - 20, middle - 7, 13, 13);
            bool const isOver = cross.contains(mapFromGlobal(QCursor::pos()));
            skin->Draw(canvas, FromQRect(cross), "taskbandextendedui.closebutton", isOver ? (m_isPressed ? 2 : 1) : 0);
        }
        if (m_hasPictures) {
            auto const picture = PictureOf(i);
            painter.setPen(QColor(0, 0, 0, 160));
            painter.setBrush(QColor(255, 255, 255, 60));
            painter.drawRect(picture.adjusted(0, 0, -1, -1));
            painter.setBrush(Qt::NoBrush);
        }
    }
}

void ThumbnailBar::enterEvent(QEnterEvent* event)
{
    m_leaves.stop();
    QWidget::enterEvent(event);
}

void ThumbnailBar::leaveEvent(QEvent* event)
{
    m_hovered = -1;
    m_isPressed = false;
    m_rests.stop();
    Look(-1);
    update();
    Leave();
    QWidget::leaveEvent(event);
}

void ThumbnailBar::mouseMoveEvent(QMouseEvent* event)
{
    m_leaves.stop();
    int const item = ItemAt(event->position().toPoint());
    if (item != std::exchange(m_hovered, item)) {
        // Once it looks through the windows, it goes on with the next one at once.
        if (m_peeked && item >= 0)
            Look(item);
        else
            item >= 0 ? m_rests.start() : m_rests.stop();
    }
    update();
}

void ThumbnailBar::mousePressEvent(QMouseEvent* event)
{
    m_isPressed = event->button() == Qt::LeftButton && ItemAt(event->position().toPoint()) >= 0;
    update();
}

void ThumbnailBar::mouseReleaseEvent(QMouseEvent* event)
{
    m_isPressed = false;
    auto const point = event->position().toPoint();
    int const item = ItemAt(point);
    if (item < 0)
        return;
    auto* window = m_windows[item];
    auto const area = AreaOf(item);
    auto const cross = m_hasPictures ? CrossOf(item) : QRect(area.right() - 20, area.center().y() - 6, 13, 13);
    if (event->button() == Qt::MiddleButton || (event->button() == Qt::LeftButton && cross.contains(point))) {
        window->Close();
        return;
    }
    auto const at = event->globalPosition().toPoint();
    Close();
    if (event->button() == Qt::LeftButton)
        window->Activate();
    else if (event->button() == Qt::RightButton)
        Q_EMIT MenuRequested(window, at);
}

}
