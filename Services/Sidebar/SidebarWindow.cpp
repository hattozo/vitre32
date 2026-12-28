// SPDX-License-Identifier: BSD-2-Clause
#include "SidebarWindow.h"

#include "GadgetBar.h"
#include "GadgetHost.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreWayland/LayerShell.h>

#include <QContextMenuEvent>
#include <QGuiApplication>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QTimer>

#include <algorithm>
#include <utility>

namespace Vitre {

// As measured
static constexpr int s_left = 11; // of the gadgets
static constexpr int s_top = 47;
static constexpr int s_gap = 10;
static constexpr QRect s_controls(60, 10, 79, 22);
static constexpr int s_divider = 91;
static constexpr int s_label = 48; // how much further the word "Gadgets" reaches
static constexpr int s_barOver = 3; // of the bar over the gadget
static constexpr int s_barBelow = 0;

SidebarWindow::SidebarWindow()
    : m_bar(new GadgetBar(GadgetBar::Where::Sidebar, this))
{
    setWindowTitle(QStringLiteral("Windows Sidebar"));
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_AlwaysShowToolTips);
    setMouseTracking(true);
    setFixedWidth(Width);
    auto& host = GadgetHost::Instance();
    host.SetSidebar(this);
    Update();
    connect(&ThemeWatcher::Instance(), &ThemeWatcher::Changed, this, &SidebarWindow::ApplyPlace);
    connect(&host, &GadgetHost::FrontChanged, this, &SidebarWindow::ApplyPlace);
    connect(m_bar, &GadgetBar::CloseWanted, &host, [&host](Gadget& gadget) { host.Close(gadget.Number()); });
    connect(m_bar, &GadgetBar::OptionsWanted, &host, &GadgetHost::ShowOptions);
    connect(m_bar, &GadgetBar::Dragged, this, &SidebarWindow::DragGadget);
    connect(m_bar, &GadgetBar::Dropped, this, &SidebarWindow::DropGadget);
    connect(m_bar, &GadgetBar::Left, this, &SidebarWindow::CheckHovered);
}

// Makes those that are new, and lets go of those that are gone.
void SidebarWindow::Update()
{
    QList<Gadget*> gadgets;
    for (auto const& entry : GadgetHost::Instance().Entries()) {
        if (!entry.isDocked)
            continue;
        auto const it = std::ranges::find(m_gadgets, entry.number, &Gadget::Number);
        if (it != m_gadgets.end()) {
            gadgets << *it;
            continue;
        }
        auto* gadget = Gadget::Find(entry.kind)->make(entry.number);
        gadget->setParent(this);
        gadget->installEventFilter(this);
        for (auto* child : gadget->findChildren<QWidget*>())
            child->installEventFilter(this);
        connect(gadget, &Gadget::OptionsWanted, this, [gadget] { GadgetHost::Instance().ShowOptions(*gadget); }, Qt::QueuedConnection);
        gadgets << gadget;
        m_page = 0;
    }
    for (auto* gadget : std::as_const(m_gadgets)) {
        if (gadgets.contains(gadget))
            continue;
        if (m_hovered == gadget && gadget != m_dragged)
            SetHovered(nullptr);
        if (gadget == m_dragged) {
            // It is on the desktop now, but a widget that is hidden would lose the pointer.
            gadget->move(-2000, gadget->y());
            m_bar->move(-2000, m_bar->y());
            continue;
        }
        gadget->hide();
        gadget->deleteLater();
    }
    m_gadgets = gadgets;
    Arrange();
}

void SidebarWindow::Insert(int number, int y)
{
    QList<int> order;
    for (auto const* gadget : std::as_const(m_gadgets)) {
        if (gadget->isVisible() && gadget->geometry().center().y() > y && !order.contains(number))
            order << number;
        order << gadget->Number();
    }
    if (!order.contains(number))
        order << number;
    GadgetHost::Instance().SaveOrder(order);
    Update();
}

void SidebarWindow::ApplyPlace()
{
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    bool const isOnTop = settings.GetBool("Sidebar", "AlwaysOnTop").value_or(false);
    // As in Windows, there it keeps its space from maximized windows.
    UpdateLayerSurface(*this, isOnTop || GadgetHost::Instance().IsInFront() ? LayerOptions::Layer::Top : LayerOptions::Layer::Bottom, isOnTop ? Width : 0, 0);
    update(); // sends it
}

void SidebarWindow::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    QTimer::singleShot(0, this, &SidebarWindow::ApplyPlace);
}

// Those that don't fit come on further pages.
void SidebarWindow::Arrange()
{
    int y = s_top;
    int page = 0;
    QHash<Gadget*, int> pages;
    for (auto* gadget : std::as_const(m_gadgets)) {
        if (y > s_top && y + gadget->height() > height()) {
            ++page;
            y = s_top;
        }
        pages.insert(gadget, page);
        if (gadget != m_dragged)
            gadget->move(s_left, y);
        y += gadget->height() + s_gap;
    }
    m_pages = page + 1;
    m_page = std::min(m_page, page);
    for (auto* gadget : std::as_const(m_gadgets))
        gadget->setVisible(pages[gadget] == m_page);
    // It has the pointer meanwhile, which it would lose if it was hidden.
    if (!m_dragged) {
        if (m_hovered && m_hovered->isVisible())
            m_bar->ShowFor(*m_hovered, BarPlace(*m_hovered));
        else
            m_bar->Disappear();
    }
    update();
}

void SidebarWindow::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    Arrange();
}

void SidebarWindow::Turn(int by)
{
    m_page = std::clamp(m_page + by, 0, m_pages - 1);
    SetHovered(nullptr);
    Arrange();
}

void SidebarWindow::SaveOrder()
{
    QList<int> order;
    for (auto const* gadget : std::as_const(m_gadgets))
        order << gadget->Number();
    GadgetHost::Instance().SaveOrder(order);
}

QPoint SidebarWindow::BarPlace(Gadget const& gadget) { return { s_left + gadget.width() - s_barOver, gadget.y() + s_barBelow }; }

void SidebarWindow::DragGadget(Gadget& gadget, QPoint by)
{
    auto& host = GadgetHost::Instance();
    if (!m_dragged) {
        m_dragged = &gadget;
        m_from = gadget.pos();
        m_isInRow = true;
        m_draggedNumber = gadget.Number();
    }
    auto const to = m_from + by;
    // Once most of it is outside, it is on the desktop, and still follows the pointer.
    if (m_isInRow && to.x() < -gadget.width() / 2) {
        m_isInRow = false;
        auto const at = mapToGlobal(to) - screen()->geometry().topLeft();
        // It is larger there, and stays below the pointer.
        host.Undock(m_draggedNumber, at);
        return;
    }
    if (!m_isInRow) {
        host.Moved(m_draggedNumber, mapToGlobal(to) - screen()->geometry().topLeft());
        return;
    }
    gadget.move(std::min(s_left, to.x()), std::clamp(to.y(), 0, std::max(0, height() - gadget.height())));
    gadget.raise();
    m_bar->move(BarPlace(gadget) + QPoint(gadget.x() - s_left, 0));
    m_bar->raise();
    // Past the middle of a neighbor, they change places.
    int const old = int(m_gadgets.indexOf(&gadget));
    int next = old;
    for (int i = 0; i < m_gadgets.size(); ++i) {
        auto const* other = m_gadgets[i];
        if (i == old || !other->isVisible())
            continue;
        int const middle = other->geometry().center().y();
        if ((i < old && gadget.y() < middle) || (i > old && gadget.geometry().bottom() > middle))
            next = i > old ? i : std::min(next, i);
    }
    if (next != old) {
        m_gadgets.move(old, next);
        Arrange();
        gadget.raise();
        m_bar->raise();
    }
}

void SidebarWindow::DropGadget()
{
    auto* gadget = m_dragged.data();
    m_dragged = nullptr;
    if (std::exchange(m_isInRow, true)) {
        SaveOrder();
    } else if (gadget) {
        SetHovered(nullptr);
        m_bar->hide();
        gadget->hide();
        gadget->deleteLater();
    }
    Arrange();
}

void SidebarWindow::SetHovered(Gadget* gadget)
{
    if (gadget == m_hovered || m_dragged)
        return;
    if (m_hovered)
        m_hovered->SetHovered(false);
    m_hovered = gadget;
    if (gadget) {
        gadget->SetHovered(true);
        m_bar->ShowFor(*gadget, BarPlace(*gadget));
    } else {
        m_bar->Disappear();
    }
}

void SidebarWindow::CheckHovered()
{
    // Once it is known where the pointer went
    QTimer::singleShot(0, this, [this] {
        if (m_hovered && !m_hovered->underMouse() && !m_bar->underMouse())
            SetHovered(nullptr);
    });
}

bool SidebarWindow::eventFilter(QObject* object, QEvent* event)
{
    auto* gadget = qobject_cast<Gadget*>(object);
    for (auto* parent = object->parent(); !gadget && parent; parent = parent->parent())
        gadget = qobject_cast<Gadget*>(parent);
    if (!gadget)
        return QWidget::eventFilter(object, event);
    auto const* mouse = static_cast<QMouseEvent*>(event);
    switch (event->type()) {
    case QEvent::Enter:
        SetHovered(gadget);
        break;
    case QEvent::Leave:
        CheckHovered();
        break;
    // Dragging works from anywhere on it, too.
    case QEvent::MouseButtonPress:
        m_isPressed = mouse->button() == Qt::LeftButton && gadget->CanDragFrom(static_cast<QWidget*>(object)->mapTo(gadget, mouse->position().toPoint()));
        m_pressedAt = mouse->scenePosition().toPoint();
        break;
    case QEvent::MouseMove:
        if (m_isPressed && (m_dragged || (mouse->scenePosition().toPoint() - m_pressedAt).manhattanLength() >= 6)) {
            DragGadget(*gadget, mouse->scenePosition().toPoint() - m_pressedAt);
            return true;
        }
        break;
    case QEvent::MouseButtonRelease:
        if (std::exchange(m_isPressed, false) && m_dragged) {
            DropGadget();
            return true;
        }
        break;
    default:
        break;
    }
    return QWidget::eventFilter(object, event);
}

void SidebarWindow::enterEvent(QEnterEvent*)
{
    m_isHovered = true;
    update();
}

void SidebarWindow::leaveEvent(QEvent*)
{
    m_isHovered = false;
    m_part = Part::None;
    CheckHovered();
    update();
}

SidebarWindow::Part SidebarWindow::PartAt(QPoint point) const
{
    if (!s_controls.contains(point))
        return Part::None;
    return point.x() < s_divider ? Part::Add : point.x() < (s_divider + s_controls.right()) / 2 ? Part::Previous : Part::Next;
}

void SidebarWindow::mouseMoveEvent(QMouseEvent* event)
{
    auto const part = PartAt(event->position().toPoint());
    if (std::exchange(m_part, part) != part)
        update();
}

void SidebarWindow::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton)
        return;
    switch (PartAt(event->position().toPoint())) {
    case Part::Add:
        GadgetHost::Instance().OpenGallery();
        break;
    case Part::Previous:
        Turn(-1);
        break;
    case Part::Next:
        Turn(1);
        break;
    case Part::None:
        break;
    }
}

void SidebarWindow::wheelEvent(QWheelEvent* event)
{
    if (event->angleDelta().y())
        Turn(event->angleDelta().y() > 0 ? -1 : 1);
}

static bool IsClassic() { return !ThemeWatcher::Instance().Current().GetSkin(); }

// Gray and opaque, with a bright edge
void SidebarWindow::PaintClassic(QPainter& painter)
{
    auto const& theme = ThemeWatcher::Instance().Current();
    painter.fillRect(rect(), ToQColor(theme[ColorRole::ButtonFace]));
    painter.fillRect(0, 0, 2, height(), ToQColor(theme[ColorRole::ButtonHilight]));
    auto const text = ToQColor(theme[ColorRole::ButtonText]);
    int const middle = s_controls.center().y();
    if (m_part == Part::Add) {
        painter.setPen(text);
        painter.drawText(QRect(8, 10, 52, 22), Qt::AlignCenter, tr("Gadgets"));
    }
    auto const plus = [&](int more, QColor const& color) {
        painter.fillRect(QRect(71, middle, 8, 2).adjusted(-more, -more, more, more), color);
        painter.fillRect(QRect(74, middle - 3, 2, 8).adjusted(-more, -more, more, more), color);
    };
    plus(1, ToQColor(theme[ColorRole::ButtonHilight]));
    plus(0, text);
    painter.fillRect(s_divider, 14, 1, 14, ToQColor(theme[ColorRole::ButtonShadow]));
    painter.setRenderHint(QPainter::Antialiasing);
    for (bool const isNext : { false, true }) {
        bool const isPossible = isNext ? m_page + 1 < m_pages : m_page > 0;
        double const x = isNext ? 126 : 106;
        double const tip = isNext ? 3 : -3;
        QPainterPath arrow({ x + tip, middle + 0.5 });
        arrow.lineTo(x - tip, middle - 4);
        arrow.lineTo(x - tip, middle + 5);
        arrow.closeSubpath();
        if (isPossible) {
            painter.fillPath(arrow, text);
            continue;
        }
        // Only an outline that looks engraved
        painter.strokePath(arrow.translated(1, 1), QPen(ToQColor(theme[ColorRole::ButtonHilight]), 1));
        painter.strokePath(arrow, QPen(ToQColor(theme[ColorRole::ButtonShadow]), 1));
    }
}

void SidebarWindow::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    if (IsClassic()) {
        PaintClassic(painter);
        return;
    }
    // It gets darker to the right, and has a light and a line at its edge below the pointer.
    auto const strip = SidebarPicture("Strip");
    if (strip.isNull()) {
        QLinearGradient shade(0, 0, width(), 0);
        shade.setColorAt(0.07, QColor(0, 0, 0, 0));
        shade.setColorAt(1, QColor(0, 0, 0, 200));
        painter.fillRect(rect(), shade);
    } else {
        painter.drawPixmap(rect(), strip);
    }
    if (m_isHovered)
        painter.drawPixmap(rect(), SidebarPicture("StripHover"));

    auto const pill = SidebarPicture("Buttons");
    if (pill.isNull()) {
        painter.fillRect(s_controls, QColor(30, 45, 75, 190));
    }
    if (m_part == Part::Add && !pill.isNull()) {
        // The word beside the button, with an end of its own
        auto const label = SidebarPicture("ButtonsLabel");
        painter.drawPixmap(s_controls.x() - s_label, s_controls.y(), label);
        DrawLine(painter, QRect(s_controls.x() - s_label + 2, s_controls.y() + 3, 50, 16), Qt::AlignHCenter, tr("Gadgets"), { 12, Qt::white });
    }
    painter.drawPixmap(s_controls.topLeft(), pill);
    // Four states below each other: at rest, below the pointer, pressed and not possible
    auto const button = [&](char const* name, Part part, int x, bool isPossible) {
        auto const picture = SidebarPicture(name);
        int const state = !isPossible ? 3 : m_part != part ? 0 : QGuiApplication::mouseButtons() & Qt::LeftButton ? 2 : 1;
        painter.drawPixmap(QPoint(x, s_controls.y()), picture, QRect(0, state * 22, picture.width(), 22));
    };
    button("Plus", Part::Add, s_controls.x(), true);
    painter.drawPixmap(s_divider, s_controls.y(), SidebarPicture("ButtonsDivider"));
    button("Previous", Part::Previous, s_divider + 1, m_page > 0);
    button("Next", Part::Next, s_divider + 25, m_page + 1 < m_pages);
}

void SidebarWindow::contextMenuEvent(QContextMenuEvent* event)
{
    Gadget* gadget = nullptr;
    for (auto* each : std::as_const(m_gadgets)) {
        if (each->isVisible() && each->geometry().contains(event->pos()))
            gadget = each;
    }
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    GadgetHost::Instance().FillMenu(*menu, gadget);
    if (!gadget) {
        auto const change = [](char const* key, char const* value) {
            auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
            settings.Set("Sidebar", key, value);
            settings.Save(XdgPaths::SettingsFile());
        };
        auto* onTop = menu->addAction(tr("Always on &Top"));
        onTop->setCheckable(true);
        onTop->setChecked(ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}).GetBool("Sidebar", "AlwaysOnTop").value_or(false));
        connect(onTop, &QAction::triggered, this, [change](bool on) { change("AlwaysOnTop", on ? "true" : "false"); });
        menu->addSeparator();
        menu->addAction(tr("&Close Sidebar"), this, [change] { change("Show", "false"); });
    }
    menu->popup(event->globalPos());
}

}
