// SPDX-License-Identifier: BSD-2-Clause
#include "ThumbnailBar.h"

#include "Look.h"
#include "Thumbnail.h"

#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/SoftText.h>

#include <QEasingCurve>
#include <QGuiApplication>
#include <QMouseEvent>
#include <QPainter>
#include <QToolTip>

#include <algorithm>

namespace Vitre {

// All measures are those of the original, within the glass.
static constexpr int s_border = 9;
static constexpr QSize s_picture(200, 144); // with its frame
static constexpr int s_itemWidth = 217;
static constexpr int s_itemHeight = 38; // without the picture
static constexpr int s_pictureTop = 30;
static constexpr int s_gap = 9; // to the taskbar
static constexpr int s_rowHeight = 30; // of a title without a picture
static constexpr int s_rowWidth = 220;
static constexpr int s_delay = 400;
static constexpr int s_leave = 350;
static constexpr int s_rest = 500;
// From one program to the next, as filmed: the pointer has to stay there for a
// moment, and then the frame glides over while one picture fades into the other.
static constexpr int s_nextDelay = 150;
static constexpr int s_glide = 420;
static constexpr int s_fade = 300;

static double Eased(double progress)
{
    static QEasingCurve const s_curve = [] {
        QEasingCurve curve(QEasingCurve::BezierSpline);
        curve.addCubicBezierSegment({ 0.25, 0.1 }, { 0.25, 1 }, { 1, 1 });
        return curve;
    }();
    return s_curve.valueForProgress(std::clamp(progress, 0.0, 1.0));
}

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
    m_glide.setStartValue(0.0);
    m_glide.setEndValue(1.0);
    m_glide.setDuration(s_glide);
    connect(&m_glide, &QVariantAnimation::valueChanged, this, &ThumbnailBar::Glide);
    connect(&m_glide, &QVariantAnimation::finished, this, [this] {
        m_leaving.clear();
        Glide();
    });
    WhenItHasASurface(*this, [this] { ShowPictures(); });
}

double ThumbnailBar::Faded() const { return m_glide.state() == QAbstractAnimation::Running ? Eased(double(m_glide.currentTime()) / s_fade) : 1; }

void ThumbnailBar::ShowPictures()
{
    QList<Shown> pictures;
    double const faded = Faded();
    for (auto const& old : std::as_const(m_leaving)) {
        if (faded < 1)
            pictures << Shown { old.window, old.area.translated(ContentArea().center()), old.opacity * (1 - faded) };
    }
    for (int i = 0; m_hasPictures && i < m_now.windows.size(); ++i)
        pictures << Shown { m_now.windows[i], PictureOf(i).adjusted(1, 1, -1, -1), faded };
    ShowThumbnails(*this, pictures);
}

void ThumbnailBar::HearFrom(ShellWindow* window)
{
    disconnect(window, nullptr, this, nullptr);
    connect(window, &ShellWindow::SizeKnown, this, [this, window](QSize size) {
        m_sizes.insert(window, size);
        if (m_appears.isActive())
            return;
        auto const areKnown = [this](QList<ShellWindow*> const& windows) { return std::ranges::all_of(windows, [this](auto* each) { return m_sizes.contains(each); }); };
        if (m_next && areKnown(m_next->windows))
            TakeNext();
        else if (!isVisible() && areKnown(m_now.windows))
            Arrange();
    });
    connect(window, &QObject::destroyed, this, [this, window] {
        m_leaving.removeIf([window](Leaving const& old) { return old.window == window; });
        if (m_next)
            m_next->windows.removeAll(window);
        bool const isMine = m_now.windows.removeAll(window) > 0;
        if (m_peeked == window)
            Look(-1); // or all others would stay glass
        m_sizes.remove(window);
        if (!isVisible() || !isMine)
            return;
        hide();
        if (!m_now.windows.isEmpty())
            Arrange();
    });
    connect(window, &ShellWindow::Changed, this, qOverload<>(&QWidget::update));
}

void ThumbnailBar::ShowFor(QList<ShellWindow*> const& windows, QString const& program, QIcon const& icon, QRect const& button, bool atOnce)
{
    m_leaves.stop();
    m_next.reset();
    if (isVisible() && windows == m_now.windows && button == m_now.button)
        return;
    Group const group { windows, program, icon, button };
    if (isVisible() && m_hasPictures && !windows.isEmpty()) {
        // The one that is there stays until all is known about the next.
        m_next = group;
        for (auto* window : windows)
            HearFrom(window);
        m_appears.start(atOnce ? 0 : s_nextDelay);
        return;
    }
    bool const wasOpen = isVisible();
    if (wasOpen)
        hide();
    for (auto* window : std::as_const(m_now.windows))
        disconnect(window, nullptr, this, nullptr);
    QToolTip::hideText();
    m_now = group;
    m_sizes.clear();
    m_leaving.clear();
    m_glide.stop();
    m_hovered = -1;
    for (auto* window : windows)
        HearFrom(window);
    m_appears.start(atOnce || wasOpen ? 0 : s_delay);
}

void ThumbnailBar::TakeNext()
{
    double const faded = Faded();
    auto const middle = ContentArea().center();
    QList<Leaving> leaving;
    for (auto old : std::as_const(m_leaving)) {
        old.opacity *= 1 - faded;
        if (old.opacity > 0.02)
            leaving << old;
    }
    for (int i = 0; i < m_now.windows.size(); ++i)
        leaving << Leaving { m_now.windows[i], PictureOf(i).adjusted(1, 1, -1, -1).translated(-middle), faded };
    m_glide.stop();
    m_leaving = leaving;
    m_now = *std::exchange(m_next, std::nullopt);
    m_hovered = -1;
    Arrange();
}

// The frame, and what is in it, on the way to the next program
void ThumbnailBar::Glide()
{
    double const progress = m_glide.state() == QAbstractAnimation::Running ? Eased(m_glide.currentValue().toDouble()) : 1;
    auto const between = [&](int from, int to) { return qRound(from + (to - from) * progress); };
    int const left = between(m_from.left(), m_to.left());
    int const top = between(m_from.top(), m_to.top());
    m_frame = QRect(QPoint(left, top), QPoint(between(m_from.right(), m_to.right()), between(m_from.bottom(), m_to.bottom())));
    MoveFrame(m_frame);
    if (!m_now.windows.isEmpty())
        m_itemWidth = ContentArea().width() / int(m_now.windows.size());
    ShowPictures();
}

void ThumbnailBar::Leave()
{
    m_appears.stop();
    m_next.reset();
    QToolTip::hideText();
    if (isVisible())
        m_leaves.start(s_leave);
}

void ThumbnailBar::Look(int item)
{
    auto* window = item >= 0 && item < m_now.windows.size() && m_hasPictures ? m_now.windows[item] : nullptr;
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
    m_next.reset();
    m_hovered = -1;
    hide();
    m_glide.stop();
    m_leaving.clear();
    for (auto* window : std::as_const(m_now.windows))
        disconnect(window, nullptr, this, nullptr);
    m_now.windows.clear();
}

void ThumbnailBar::Appear()
{
    if (m_next) {
        for (auto* window : std::as_const(m_next->windows))
            window->AskForSize();
        return;
    }
    if (m_now.windows.isEmpty()) {
        int const width = QFontMetrics(QToolTip::font()).horizontalAdvance(m_now.program) + 12;
        QToolTip::showText({ m_now.button.center().x() - width / 2 - 2, m_now.button.top() - 24 - 16 }, m_now.program, &m_taskbar);
        return;
    }
    m_hasPictures = Thumbnail::ArePossible();
    if (!m_hasPictures) {
        Arrange();
        return;
    }
    for (auto* window : std::as_const(m_now.windows))
        window->AskForSize();
}

void ThumbnailBar::Arrange()
{
    if (m_now.windows.isEmpty())
        return;
    auto const screen = m_taskbar.screen()->geometry();
    // They become narrower if there are too many, and then only titles.
    int const room = screen.width() - 2 * s_border;
    m_hasPictures = Thumbnail::ArePossible() && int(m_now.windows.size()) * 100 <= room;
    QSize size;
    if (m_hasPictures) {
        m_itemWidth = std::min(s_itemWidth, room / int(m_now.windows.size()));
        // Only as high as the highest picture
        m_pictureHeight = 0;
        for (auto* window : std::as_const(m_now.windows))
            m_pictureHeight = std::max(m_pictureHeight, PictureSizeOf(window).height());
        size = QSize(int(m_now.windows.size()) * m_itemWidth, s_itemHeight + m_pictureHeight) + QSize(2 * Border(), 2 * Border());
    } else {
        m_itemWidth = s_rowWidth;
        SetContentSize({ s_rowWidth, std::min(int(m_now.windows.size()) * s_rowHeight, screen.height() - 100) });
        size = FrameSize();
    }
    auto corner = BesideTaskbar(m_taskbar, m_now.button.center() + QPoint(1 - size.width() / 2, 1 - size.height() / 2), size);
    corner += BarEdge == Qt::BottomEdge ? QPoint(0, -s_gap) : BarEdge == Qt::TopEdge ? QPoint(0, s_gap) : BarEdge == Qt::LeftEdge ? QPoint(s_gap, 0) : QPoint(-s_gap, 0);
    corner.setX(std::clamp(corner.x(), screen.left(), std::max(screen.left(), screen.right() + 1 - size.width())));
    corner.setY(std::max(corner.y(), screen.top()));
    if (!m_hasPictures) {
        m_leaving.clear();
        hide();
        ShowAt(corner);
        return;
    }
    QRect const goal(corner, size);
    int const highest = s_itemHeight + s_picture.height() + 2 * Border(); // room for the next program
    QRect const stage = IsVerticalBar() ? QRect(corner.x(), screen.top(), size.width(), screen.height())
        : BarEdge == Qt::TopEdge                       ? QRect(screen.left(), corner.y(), screen.width(), highest)
                                                       : QRect(screen.left(), corner.y() + size.height() - highest, screen.width(), highest);
    bool const glides = isVisible() && !m_leaving.isEmpty() && stage == m_stage && m_glide.state() == QAbstractAnimation::Stopped;
    m_from = glides ? m_frame : goal;
    m_to = goal;
    if (glides) {
        m_glide.start();
        return;
    }
    m_leaving.clear();
    hide();
    m_stage = stage;
    m_frame = goal;
    ShowOnStage(stage, goal);
}

QRect ThumbnailBar::AreaOf(int item) const
{
    auto const content = ContentArea();
    return m_hasPictures ? QRect(content.x() + item * m_itemWidth, content.y(), m_itemWidth, content.height()) : QRect(content.x(), content.y() + item * s_rowHeight, content.width(), s_rowHeight);
}

// With its frame
QSize ThumbnailBar::PictureSizeOf(ShellWindow* shown) const
{
    QSize const most(std::min(s_picture.width(), m_itemWidth - 17), s_picture.height());
    auto const window = m_sizes.value(shown);
    if (window.isEmpty())
        return most;
    double const scale = std::min({ 1.0, double(most.width() - 2) / window.width(), double(most.height() - 2) / window.height() });
    return { std::max(8, qRound(window.width() * scale)) + 2, std::max(8, qRound(window.height() * scale)) + 2 };
}

// In the middle of the place for it
QRect ThumbnailBar::PictureOf(int item) const
{
    auto const area = AreaOf(item);
    QRect const place(area.x() + 8, area.y() + s_pictureTop, std::min(s_picture.width(), m_itemWidth - 17), m_pictureHeight);
    auto const size = PictureSizeOf(m_now.windows[item]);
    return { place.x() + (place.width() - size.width()) / 2, place.y() + (place.height() - size.height()) / 2, size.width(), size.height() };
}

QRect ThumbnailBar::CrossOf(int item) const
{
    auto const area = AreaOf(item);
    return { area.right() - 8 - 13, area.y() + 10, 13, 13 };
}

int ThumbnailBar::ItemAt(QPoint point) const
{
    for (int i = 0; i < m_now.windows.size(); ++i) {
        if (AreaOf(i).contains(point))
            return i;
    }
    return -1;
}

void ThumbnailBar::PaintGlass(QPainter& painter, QRect const& frame)
{
    auto const* skin = ThemeWatcher::Instance().Current().GetSkin();
    if (!skin || !skin->Has("taskbandextendedui.background")) {
        GlassPopup::PaintGlass(painter, frame);
        return;
    }
    QtCanvas canvas(painter);
    skin->Draw(canvas, FromQRect(frame.adjusted(-13, -12, 18, 18)), "taskbandextendedui.shadow");
    skin->Draw(canvas, FromQRect(frame), IsVerticalBar() ? "vertical::taskbandextendedui.background" : "taskbandextendedui.background");
}

void ThumbnailBar::PaintContent(QPainter& painter, QRect const&)
{
    auto const* skin = ThemeWatcher::Instance().Current().GetSkin();
    if (!skin)
        return;
    QtCanvas canvas(painter);
    painter.setClipping(false);
    for (int i = 0; i < m_now.windows.size(); ++i) {
        auto const* window = m_now.windows[i];
        auto const area = AreaOf(i);
        bool const isHot = i == m_hovered;
        bool const isActive = window->IsActive() && !window->IsMinimized();
        if (isHot || isActive)
            skin->Draw(canvas, FromQRect(m_hasPictures ? area.adjusted(1, 0, 0, 0) : area), "taskbandextendedui.item", isHot ? (m_isPressed ? 2 : isActive ? 3 : 1) : 0);
        int const middle = m_hasPictures ? area.y() + 17 : area.center().y() + 1;
        m_now.icon.paint(&painter, area.x() + 9, middle - 8, 16, 16);
        QRect const text(area.x() + 31, middle - 10, area.right() - (isHot ? 26 : 9) - area.x() - 31, 20);
        painter.setPen(Qt::white);
        auto const title = window->Title().isEmpty() ? window->AppId() : window->Title();
        DrawTextOnGlass(painter, text, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine, painter.fontMetrics().elidedText(title, Qt::ElideRight, text.width()));
        if (isHot) {
            auto const cross = m_hasPictures ? CrossOf(i) : QRect(area.right() - 20, middle - 7, 13, 13);
            bool const isOver = cross.contains(mapFromGlobal(QCursor::pos()));
            skin->Draw(canvas, FromQRect(cross), "taskbandextendedui.closebutton", isOver ? (m_isPressed ? 2 : 1) : 0);
        }
        if (m_hasPictures) {
            auto const picture = PictureOf(i);
            double const faded = Faded();
            painter.setOpacity(faded);
            if (skin->Has("taskbandextendedui.thumbnailframe")) {
                skin->Draw(canvas, FromQRect(picture.adjusted(0, -1, 1, 1)), "taskbandextendedui.thumbnailframe");
            } else {
                painter.setPen(QColor(0, 0, 0, 160));
                painter.setBrush(QColor(255, 255, 255, 60));
                painter.drawRect(picture.adjusted(0, 0, -1, -1));
                painter.setBrush(Qt::NoBrush);
            }
            painter.setOpacity(1);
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
    auto* window = m_now.windows[item];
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
