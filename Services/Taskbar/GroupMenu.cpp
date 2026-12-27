// SPDX-License-Identifier: BSD-2-Clause
#include "GroupMenu.h"

#include "Look.h"
#include "Thumbnail.h"

#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreTheme/StylePainter.h>

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>

#include <algorithm>

namespace Vitre {

static constexpr int s_item = 26;

GroupMenu::GroupMenu(QList<ShellWindow*> const& windows, QString const& program, QIcon const& icon, int width, Thumbnail& thumbnail, QWidget* taskbar)
    : QWidget(taskbar, Qt::Popup)
    , m_windows(windows)
    , m_program(program)
    , m_icon(icon)
    , m_thumbnail(thumbnail)
{
    setAttribute(Qt::WA_DeleteOnClose);
    setAttribute(Qt::WA_TranslucentBackground);
    setMouseTracking(true);
    SetPopupEffect(*this, PopupEffect::None);
    if (HasVistaLook())
        WhenItHasASurface(*this, [this] {
            SetGlass(*this, GlassKind::Shell, rect());
        });
    m_shown = std::min(int(windows.size()), std::max(1, (taskbar->screen()->geometry().height() - (IsVerticalBar() ? 0 : BarOnScreen(*taskbar).height())) / s_item));
    setFixedSize(std::max(width + 9, 120), m_shown * s_item + 2);
    for (auto* window : windows) {
        // One of them is gone, so the list is wrong.
        connect(window, &QObject::destroyed, this, &QWidget::close);
        connect(window, &ShellWindow::Changed, this, qOverload<>(&QWidget::update));
    }
}

void GroupMenu::ShowAbove(QWidget const& button)
{
    m_button = &button;
    move(BesideTaskbar(button, button.mapToGlobal(QPoint(0, 0)), size()));
    show();
}

QRect GroupMenu::AreaOf(int item) const { return { 1, 1 + (item - m_first) * s_item, width() - 2, s_item }; }

// Without the name of the program, which the button has already
QString GroupMenu::TitleOf(ShellWindow const& window) const
{
    auto const title = window.Title().isEmpty() ? window.AppId() : window.Title();
    auto const end = QStringLiteral(" - ") + m_program;
    return title.endsWith(end) && title.size() > end.size() ? title.chopped(end.size()) : title;
}

int GroupMenu::ItemAt(QPoint point) const
{
    if (!rect().contains(point))
        return -1;
    int const item = m_first + (point.y() - 1) / s_item;
    return item < std::min(int(m_windows.size()), m_first + m_shown) ? item : -1;
}

void GroupMenu::Select(int item)
{
    if (item == m_selected)
        return;
    m_selected = item;
    update();
    if (item < 0 || !HasVistaLook()) { // Windows XP has no pictures
        m_thumbnail.Leave();
        return;
    }
    auto const area = AreaOf(item);
    m_thumbnail.ShowFor({ m_windows[item] }, { mapToGlobal(area.topLeft()), area.size() }, true);
}

void GroupMenu::paintEvent(QPaintEvent*)
{
    auto const* skin = ThemeWatcher::Instance().Current().GetSkin();
    QPainter painter(this);
    auto const& theme = ThemeWatcher::Instance().Current();
    painter.setCompositionMode(QPainter::CompositionMode_Source);
    painter.fillRect(rect(), HasGlassLook() ? Qt::transparent : skin ? QColor(50, 53, 60) : ToQColor(theme[ColorRole::ButtonFace]));
    painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
    QtCanvas canvas(painter);
    if (skin)
        skin->Draw(canvas, FromQRect(rect()), HasGlassLook() ? "taskbandgroupmenucomposited::toolbar" : "taskbandgroupmenu::toolbar");
    else
        StylePainter::DrawButton(canvas, FromQRect(rect()), theme, ButtonStyle::Push, {});
    auto const color = skin ? QColor(Qt::white) : ToQColor(theme[ColorRole::ButtonText]);
    painter.setPen(color);
    for (int item = m_first; item < std::min(int(m_windows.size()), m_first + m_shown); ++item) {
        auto const area = AreaOf(item);
        if (item == m_selected && !skin)
            painter.fillRect(area.adjusted(1, 0, -1, 0), ToQColor(theme[ColorRole::Hilight]));
        painter.setPen(item == m_selected && !skin ? ToQColor(theme[ColorRole::HilightText]) : color);
        if (item == m_selected && skin)
            skin->Draw(canvas, FromQRect(area), HasGlassLook() ? "taskbandgroupmenucomposited::toolbar.button" : "taskbandgroupmenu::toolbar.button", 1);
        m_icon.paint(&painter, area.left() + 11, area.top() + (s_item - 16) / 2, 16, 16);
        auto const text = area.adjusted(34, 0, -8, 0);
        auto const* window = m_windows[item];
        painter.drawText(text, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine, fontMetrics().elidedText(TitleOf(*window), Qt::ElideRight, text.width()));
    }
}

void GroupMenu::mouseMoveEvent(QMouseEvent* event) { Select(ItemAt(event->position().toPoint())); }

void GroupMenu::mousePressEvent(QMouseEvent* event)
{
    if (rect().contains(event->position().toPoint()))
        return;
    setAttribute(Qt::WA_NoMouseReplay, m_button && m_button->rect().contains(m_button->mapFromGlobal(event->globalPosition().toPoint())));
    QWidget::mousePressEvent(event); // closes it
}

void GroupMenu::mouseReleaseEvent(QMouseEvent* event)
{
    int const item = ItemAt(event->position().toPoint());
    if (item < 0)
        return;
    auto* window = m_windows[item];
    auto const at = event->globalPosition().toPoint();
    if (event->button() == Qt::LeftButton)
        window->Activate();
    else if (event->button() == Qt::RightButton)
        Q_EMIT MenuRequested(window, at);
    else if (event->button() == Qt::MiddleButton)
        window->Close();
    close();
}

void GroupMenu::leaveEvent(QEvent*) { Select(-1); }
void GroupMenu::hideEvent(QHideEvent*) { m_thumbnail.Leave(); }

void GroupMenu::wheelEvent(QWheelEvent* event)
{
    int const first = std::clamp(m_first - (event->angleDelta().y() > 0 ? 1 : -1), 0, std::max(0, int(m_windows.size()) - m_shown));
    if (first == m_first)
        return;
    m_first = first;
    m_selected = -1;
    Select(ItemAt(event->position().toPoint()));
    update();
}

void GroupMenu::keyPressEvent(QKeyEvent* event)
{
    int const count = int(m_windows.size());
    if (event->key() == Qt::Key_Escape) {
        close();
    } else if (event->key() == Qt::Key_Down || event->key() == Qt::Key_Up) {
        int const next = m_selected < 0 ? (event->key() == Qt::Key_Down ? 0 : count - 1) : (m_selected + (event->key() == Qt::Key_Down ? 1 : count - 1)) % count;
        m_first = std::clamp(m_first, next - m_shown + 1, next);
        Select(next);
    } else if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && m_selected >= 0) {
        m_windows[m_selected]->Activate();
        close();
    }
}

}
