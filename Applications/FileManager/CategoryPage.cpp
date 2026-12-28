// SPDX-License-Identifier: BSD-2-Clause
#include "CategoryPage.h"

#include "ShellStyle.h"

#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>

#include <QHelpEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QStyleOptionFocusRect>
#include <QToolTip>

namespace Vitre {

// Measured from Windows XP
static constexpr int s_banner = 35;
static constexpr int s_firstTask = 107;
static constexpr int s_task = 30;
static constexpr int s_program = 46;

CategoryPage::CategoryPage()
{
    setFrameStyle(QFrame::NoFrame);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    viewport()->setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
}

static QFont Bold(QWidget const& widget)
{
    auto font = widget.font();
    font.setBold(true);
    return font;
}

void CategoryPage::Show(QString const& name, QIcon const& icon, QList<Link> tasks, QList<Link> programs)
{
    m_name = name;
    m_icon = icon;
    m_tasks = int(tasks.size());
    m_links = std::move(tasks);
    m_links += programs;
    m_hovered = m_focused = -1;
    verticalScrollBar()->setValue(0);
    Arrange();
}

void CategoryPage::Arrange()
{
    m_places.clear();
    QFontMetrics const metrics(Bold(*this));
    int y = m_tasks ? s_firstTask : 61;
    int widest = 0;
    for (int i = 0; i < m_links.size(); ++i) {
        int const wide = metrics.horizontalAdvance(m_links[i].text);
        if (i < m_tasks) {
            m_places << QRect(21, y, std::min(wide + 25, viewport()->width() - 30), 18);
            y += s_task;
        } else {
            widest = std::max(widest, wide);
        }
    }
    m_secondTitle = m_tasks ? y + 19 : 61;
    int const pitch = widest + 53;
    int const columns = std::clamp((viewport()->width() - 20) / std::max(1, pitch), 1, 2);
    y = m_secondTitle + 46;
    int const top = y;
    for (int i = m_tasks; i < m_links.size(); ++i) {
        int const number = i - m_tasks;
        m_places << QRect(21 + number % columns * pitch, top + number / columns * s_program, 40 + metrics.horizontalAdvance(m_links[i].text), 34);
        y = m_places.last().bottom();
    }
    verticalScrollBar()->setRange(0, std::max(0, y + 20 - viewport()->height()));
    verticalScrollBar()->setPageStep(viewport()->height());
    verticalScrollBar()->setSingleStep(20);
    viewport()->update();
}

int CategoryPage::At(QPoint point) const
{
    for (int i = 0; i < m_places.size(); ++i) {
        if (m_places[i].translated(0, -verticalScrollBar()->value()).contains(point))
            return i;
    }
    return -1;
}

void CategoryPage::paintEvent(QPaintEvent*)
{
    QPainter painter(viewport());
    auto const& theme = ThemeWatcher::Instance().Current();
    auto const& style = ShellStyle::Current();
    bool const isClassic = !theme.GetSkin();
    auto const area = viewport()->rect();
    painter.fillRect(area, isClassic ? ToQColor(theme[ColorRole::Window]) : style.page);
    if (!isClassic) {
        auto const picture = ShellStyle::Get(ShellStyle::Control);
        painter.drawPixmap(area.width() - picture.width(), area.height() - 1 - picture.height(), picture);
        painter.fillRect(0, area.height() - 1, area.width(), 1, Qt::white);
        QLinearGradient edge(0, 0, 0, area.height());
        edge.setColorAt(0, style.edge);
        edge.setColorAt(1, style.page);
        painter.fillRect(0, 0, 1, area.height(), edge);
    }
    painter.translate(0, -verticalScrollBar()->value());

    QRect const banner(1, 0, area.width() - 1, s_banner);
    if (isClassic) {
        painter.fillRect(banner, ToQColor(theme[ColorRole::ButtonFace]));
    } else {
        QLinearGradient gradient(banner.topLeft(), banner.topRight());
        gradient.setColorAt(0, style.banner);
        gradient.setColorAt(1, style.page);
        painter.fillRect(banner, gradient);
    }
    m_icon.paint(&painter, 11, 7, 32, 32);
    auto const textColor = isClassic ? ToQColor(theme[ColorRole::WindowText]) : QColor(Qt::white);
    auto const bold = Bold(*this);
    painter.setFont(bold);
    painter.setPen(textColor);
    painter.drawText(52, 22, m_name);

    QFont large(QStringLiteral("Franklin Gothic Medium"));
    large.setPixelSize(28);
    large.setBold(true);
    large.setStyleStrategy(QFont::PreferAntialias);
    painter.setFont(large);
    painter.setPen(isClassic ? textColor : style.title);
    if (m_tasks)
        painter.drawText(QRect(25, 61, area.width(), 40), Qt::AlignLeft | Qt::AlignTop, tr("Pick a task..."));
    if (m_links.size() > m_tasks)
        painter.drawText(QRect(25, m_secondTitle, area.width(), 40), Qt::AlignLeft | Qt::AlignTop, m_tasks ? tr("or pick a Control Panel icon") : tr("Pick a Control Panel icon"));

    auto const arrow = QIcon::fromTheme(QStringLiteral("task-arrow"), QIcon::fromTheme(QStringLiteral("go-next")));
    for (int i = 0; i < m_links.size(); ++i) {
        auto const& place = m_places[i];
        auto font = bold;
        font.setUnderline(i == m_hovered);
        painter.setFont(font);
        painter.setPen(textColor);
        bool const isTask = i < m_tasks;
        int const size = isTask ? 16 : 32;
        (isTask ? arrow : m_links[i].icon).paint(&painter, place.x() + 1, place.y() + 1, size, size);
        QRect const text(place.x() + size + 7, place.y() - (isTask ? 2 : 0), place.width() - size - 7, place.height());
        painter.drawText(text, Qt::AlignLeft | Qt::AlignVCenter, painter.fontMetrics().elidedText(m_links[i].text, Qt::ElideRight, text.width()));
        if (i == m_focused && hasFocus()) {
            QStyleOptionFocusRect focus;
            focus.initFrom(this);
            focus.rect = place;
            focus.backgroundColor = isClassic ? ToQColor(theme[ColorRole::Window]) : style.page;
            this->style()->drawPrimitive(QStyle::PE_FrameFocusRect, &focus, &painter, this);
        }
    }
}

void CategoryPage::mouseMoveEvent(QMouseEvent* event)
{
    int const over = At(event->position().toPoint());
    if (over == m_hovered)
        return;
    m_hovered = over;
    viewport()->setCursor(over >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
    viewport()->update();
}

void CategoryPage::leaveEvent(QEvent* event)
{
    m_hovered = -1;
    viewport()->update();
    QAbstractScrollArea::leaveEvent(event);
}

void CategoryPage::mouseReleaseEvent(QMouseEvent* event)
{
    int const over = At(event->position().toPoint());
    if (over < 0 || event->button() != Qt::LeftButton)
        return;
    m_focused = over;
    auto const action = m_links[over].action; // it may replace all of these
    if (action)
        action();
}

void CategoryPage::keyPressEvent(QKeyEvent* event)
{
    int const count = int(m_links.size());
    if (!count) {
        QAbstractScrollArea::keyPressEvent(event);
        return;
    }
    switch (event->key()) {
    case Qt::Key_Down:
    case Qt::Key_Right:
        m_focused = std::min(count - 1, m_focused + 1);
        break;
    case Qt::Key_Up:
    case Qt::Key_Left:
        m_focused = std::max(0, m_focused - 1);
        break;
    case Qt::Key_Return:
    case Qt::Key_Enter:
    case Qt::Key_Space:
        if (m_focused >= 0) {
            auto const action = m_links[m_focused].action;
            if (action)
                action();
        }
        return;
    default:
        QAbstractScrollArea::keyPressEvent(event);
        return;
    }
    auto const& place = m_places[m_focused];
    int const top = verticalScrollBar()->value();
    if (place.top() < top)
        verticalScrollBar()->setValue(place.top());
    else if (place.bottom() > top + viewport()->height())
        verticalScrollBar()->setValue(place.bottom() - viewport()->height());
    viewport()->update();
}

bool CategoryPage::viewportEvent(QEvent* event)
{
    if (event->type() == QEvent::ToolTip) {
        auto const* help = static_cast<QHelpEvent*>(event);
        int const over = At(help->pos());
        QToolTip::showText(help->globalPos(), over >= 0 ? m_links[over].explanation : QString(), viewport());
        return true;
    }
    return QAbstractScrollArea::viewportEvent(event);
}

}
