// SPDX-License-Identifier: BSD-2-Clause
#include "DesktopGadget.h"

#include "GadgetBar.h"
#include "GadgetHost.h"
#include "SidebarWindow.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreWayland/LayerShell.h>

#include <QActionGroup>
#include <QContextMenuEvent>
#include <QGraphicsOpacityEffect>
#include <QKeyEvent>
#include <QMenu>
#include <QPointer>
#include <QScreen>
#include <QTimer>

#include <algorithm>
#include <utility>

namespace Vitre {

static bool IsSeven() { return XdgPaths::IsSince("7"); }
static constexpr QPoint s_inset(9, 5); // of the gadget in its window
// How far the bar is from the right edge of the gadget: over it before Windows 7
static int BarGap() { return IsSeven() ? 0 : -6; }

DesktopGadget::DesktopGadget(Gadget::Entry const& entry)
    : m_gadget(Gadget::Find(entry.kind)->make(entry.number))
    , m_bar(new GadgetBar(GadgetBar::Where::Desktop, this))
    , m_place(entry.place)
{
    setWindowTitle(Gadget::NameOf(*Gadget::Find(entry.kind)));
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_AlwaysShowToolTips);
    m_gadget->setParent(this);
    m_gadget->move(s_inset);
    // On the desktop of Vista, all are large.
    m_gadget->SetLarge(!IsSeven() || m_gadget->Option("Large") == QLatin1String("true"));
    m_gadget->installEventFilter(this);
    for (auto* child : m_gadget->findChildren<QWidget*>())
        child->installEventFilter(this);
    m_bar->raise();
    Fit();
    SetOpacity();
    connect(m_bar, &GadgetBar::CloseWanted, this, [](Gadget& gadget) { GadgetHost::Instance().Close(gadget.Number()); });
    connect(m_gadget, &Gadget::OptionsWanted, this, [this] { GadgetHost::Instance().ShowOptions(*m_gadget); }, Qt::QueuedConnection);
    connect(m_bar, &GadgetBar::OptionsWanted, this, [](Gadget& gadget) { GadgetHost::Instance().ShowOptions(gadget); });
    connect(m_bar, &GadgetBar::SizeWanted, this, [this](Gadget& gadget) {
        gadget.SetLarge(!gadget.IsLarge());
        gadget.SetOption("Large", gadget.IsLarge() ? QStringLiteral("true") : QStringLiteral("false"));
    });
    connect(m_bar, &GadgetBar::Dragged, this, [this](Gadget&, QPoint by) {
        if (!std::exchange(m_isDragging, true))
            m_from = m_place;
        Drag(by);
    });
    connect(m_bar, &GadgetBar::Dropped, this, &DesktopGadget::Drop);
    connect(&GadgetHost::Instance(), &GadgetHost::FrontChanged, this, &DesktopGadget::Apply);
}

QPoint DesktopGadget::Around(QPoint place) { return place - s_inset; }

void DesktopGadget::Fit()
{
    int const width = s_inset.x() + m_gadget->width() + std::max(0, BarGap() + GadgetBar::WidthOf(GadgetBar::Where::Desktop));
    resize(width, std::max(m_gadget->height(), 90) + s_inset.y());
    if (isVisible())
        Apply();
    // The rest lets the pointer through.
    if (m_isHovered)
        m_bar->ShowFor(*m_gadget, { m_gadget->x() + m_gadget->width() + BarGap(), s_inset.y() });
}

void DesktopGadget::Apply()
{
    bool const isAbove = IsOnTop() || GadgetHost::Instance().IsInFront();
    PlaceLayerSurface(*this, isAbove ? LayerOptions::Layer::Top : LayerOptions::Layer::Bottom, Around(m_place));
    update();
}

void DesktopGadget::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    QTimer::singleShot(0, this, &DesktopGadget::Apply);
}

void DesktopGadget::MoveTo(QPoint place)
{
    m_place = place;
    Apply();
}

// Something of it stays on the screens.
void DesktopGadget::Drag(QPoint by)
{
    auto const origin = screen()->geometry().topLeft();
    auto const all = screen()->virtualGeometry().translated(-origin);
    auto place = m_from + by;
    place.setX(std::clamp(place.x(), all.left() - m_gadget->width() + 40, all.right() - 40));
    place.setY(std::clamp(place.y(), all.top(), all.bottom() - 40));
    MoveTo(place);
}

void DesktopGadget::Drop()
{
    m_isDragging = false;
    auto& host = GadgetHost::Instance();
    // On the Sidebar, it becomes a part of that.
    if (auto* sidebar = host.Sidebar(); sidebar && sidebar->isVisible() && m_place.x() + m_gadget->width() / 2 > screen()->geometry().width() - SidebarWindow::Width) {
        QTimer::singleShot(0, &host, [number = m_gadget->Number(), y = m_place.y()] { GadgetHost::Instance().Dock(number, y); });
        return;
    }
    host.Moved(m_gadget->Number(), m_place);
}

void DesktopGadget::SetHovered(bool isHovered)
{
    if (std::exchange(m_isHovered, isHovered) == isHovered)
        return;
    m_gadget->SetHovered(isHovered);
    if (isHovered)
        m_bar->ShowFor(*m_gadget, { m_gadget->x() + m_gadget->width() + BarGap(), s_inset.y() });
    else
        m_bar->Disappear();
    SetOpacity();
}

// Below the pointer, it can be seen well.
void DesktopGadget::SetOpacity()
{
    int const percent = std::clamp(m_gadget->Option("Opacity", QStringLiteral("100")).toInt(), 20, 100);
    if (percent == 100 || m_isHovered) {
        m_gadget->setGraphicsEffect(nullptr);
        return;
    }
    auto* effect = new QGraphicsOpacityEffect;
    effect->setOpacity(percent / 100.0);
    m_gadget->setGraphicsEffect(effect); // which owns it
}

bool DesktopGadget::eventFilter(QObject* object, QEvent* event)
{
    auto const at = [&] { return static_cast<QWidget*>(object)->mapTo(m_gadget, static_cast<QMouseEvent*>(event)->position().toPoint()); };
    switch (event->type()) {
    case QEvent::Enter:
        SetHovered(true);
        break;
    case QEvent::Resize:
        if (object == m_gadget)
            Fit();
        break;
    case QEvent::MouseButtonPress:
        m_isPressed = static_cast<QMouseEvent*>(event)->button() == Qt::LeftButton && m_gadget->CanDragFrom(at());
        m_pressed = static_cast<QMouseEvent*>(event)->scenePosition().toPoint();
        break;
    case QEvent::MouseMove:
        if (!m_isPressed)
            break;
        {
            // The compositor counts from where the window was as the button was pressed.
            auto const by = static_cast<QMouseEvent*>(event)->scenePosition().toPoint() - m_pressed;
            if (!m_isDragging && by.manhattanLength() < 6)
                break;
            if (!std::exchange(m_isDragging, true))
                m_from = m_place;
            Drag(by);
            return true;
        }
    case QEvent::MouseButtonRelease:
        if (static_cast<QMouseEvent*>(event)->button() == Qt::LeftButton && std::exchange(m_isPressed, false) && m_isDragging) {
            Drop();
            return true; // and it was no click
        }
        break;
    default:
        break;
    }
    return QWidget::eventFilter(object, event);
}

void DesktopGadget::leaveEvent(QEvent*)
{
    if (!m_isDragging && !m_bar->IsDragging())
        SetHovered(false);
}

void DesktopGadget::keyPressEvent(QKeyEvent* event)
{
    // "Move" in the menu
    static constexpr int step = 10;
    if (m_movesWithKeys) {
        QPoint by;
        switch (event->key()) {
        case Qt::Key_Left: by = { -step, 0 }; break;
        case Qt::Key_Right: by = { step, 0 }; break;
        case Qt::Key_Up: by = { 0, -step }; break;
        case Qt::Key_Down: by = { 0, step }; break;
        case Qt::Key_Return:
        case Qt::Key_Enter:
        case Qt::Key_Escape:
            m_movesWithKeys = false;
            setCursor(Qt::ArrowCursor);
            Drop();
            return;
        default: break;
        }
        if (!by.isNull()) {
            m_from = m_place;
            Drag(by);
            return;
        }
    }
    QWidget::keyPressEvent(event);
}

void DesktopGadget::contextMenuEvent(QContextMenuEvent* event)
{
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    auto& host = GadgetHost::Instance();
    host.FillMenu(*menu, nullptr);
    if (host.Sidebar())
        menu->addAction(tr("Attach to &Sidebar"), &host, [number = m_gadget->Number(), y = m_place.y()] { GadgetHost::Instance().Dock(number, y); }, Qt::QueuedConnection);
    menu->addAction(tr("&Move"), this, [this] {
        m_movesWithKeys = true;
        setCursor(Qt::SizeAllCursor);
        activateWindow();
        setFocus();
    });
    menu->addSeparator();
    if (IsSeven() && m_gadget->HasSizes()) {
        auto* sizes = menu->addMenu(tr("&Size"));
        auto* group = new QActionGroup(sizes);
        for (bool const isLarge : { false, true }) {
            auto* action = sizes->addAction(isLarge ? tr("Large size") : tr("Small size"), this, [this, isLarge] {
                m_gadget->SetLarge(isLarge);
                m_gadget->SetOption("Large", isLarge ? QStringLiteral("true") : QStringLiteral("false"));
            });
            action->setCheckable(true);
            action->setChecked(m_gadget->IsLarge() == isLarge);
            group->addAction(action);
        }
    }
    auto* onTop = menu->addAction(IsSeven() ? tr("&Always on top") : tr("Always on &Top"));
    onTop->setCheckable(true);
    onTop->setChecked(IsOnTop());
    connect(onTop, &QAction::triggered, this, [this](bool on) {
        m_gadget->SetOption("OnTop", on ? QStringLiteral("true") : QStringLiteral("false"));
        Apply();
    });
    auto* opacity = menu->addMenu(tr("O&pacity"));
    auto* group = new QActionGroup(opacity);
    int const now = m_gadget->Option("Opacity", QStringLiteral("100")).toInt();
    for (int const percent : { 20, 40, 60, 80, 100 }) {
        auto* action = opacity->addAction(tr("%1%").arg(percent), this, [this, percent] {
            m_gadget->SetOption("Opacity", QString::number(percent));
            SetOpacity();
        });
        action->setCheckable(true);
        action->setChecked(percent == now);
        group->addAction(action);
    }
    menu->addSeparator();
    if (m_gadget->HasOptions())
        menu->addAction(tr("&Options"), this, [this] { GadgetHost::Instance().ShowOptions(*m_gadget); }, Qt::QueuedConnection);
    menu->addAction(IsSeven() ? tr("&Close gadget") : tr("&Close Gadget"), &host, [number = m_gadget->Number()] { GadgetHost::Instance().Close(number); }, Qt::QueuedConnection);
    menu->popup(event->globalPos());
}

}
