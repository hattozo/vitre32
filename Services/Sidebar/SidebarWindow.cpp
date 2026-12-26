// SPDX-License-Identifier: BSD-2-Clause
#include "SidebarWindow.h"

#include "GadgetGallery.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreWayland/LayerShell.h>

#include <QContextMenuEvent>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QTimer>

#include <algorithm>

namespace Vitre {

// As measured
static constexpr int s_left = 11; // of the gadgets
static constexpr int s_top = 47;
static constexpr int s_gap = 10;
static constexpr QRect s_controls(60, 10, 79, 22);
static constexpr int s_divider = 91;
static constexpr QColor s_strip(24, 34, 58, 200);

// What appears beside a gadget: to close it, for its options, and to drag it
class GadgetBar final : public QWidget {
public:
    static constexpr int Width = 12;

    explicit GadgetBar(SidebarWindow& sidebar)
        : QWidget(&sidebar)
        , m_sidebar(sidebar)
    {
        setMouseTracking(true);
        hide();
    }

    void ShowFor(Gadget& gadget)
    {
        m_gadget = &gadget;
        setFixedSize(Width, gadget.HasOptions() ? 47 : 33);
        move(s_left + gadget.width() - 3, gadget.y());
        show();
        raise();
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(QColor(255, 255, 255, 40), 1));
        painter.setBrush(s_strip);
        painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 5.5, 5.5);
        auto const color = [this](int part) { return m_part == part ? QColor(Qt::white) : QColor(225, 225, 230); };
        painter.setPen(QPen(color(0), 2));
        painter.drawLine(QPointF(3.5, 5), QPointF(8.5, 10));
        painter.drawLine(QPointF(8.5, 5), QPointF(3.5, 10));
        int y = 14;
        if (m_gadget && m_gadget->HasOptions()) {
            // A wrench
            painter.setPen(QPen(color(1), 2.2, Qt::SolidLine, Qt::RoundCap));
            painter.drawLine(QPointF(6, 21), QPointF(3.5, 24));
            painter.setPen(QPen(color(1), 1.8));
            painter.drawArc(QRectF(4.5, 16, 5, 5), 95 * 16, 260 * 16);
            y += 14;
        }
        painter.setRenderHint(QPainter::Antialiasing, false);
        for (int row = 0; row < 4; ++row) {
            for (int column = 0; column < 3; ++column)
                painter.fillRect(2 + column * 3, y + 3 + row * 3, 2, 2, QColor(255, 255, 255, m_part == 2 ? 170 : 90));
        }
    }

    void mouseMoveEvent(QMouseEvent* event) override
    {
        if (event->buttons() & Qt::LeftButton && m_pressed == 2 && m_gadget) {
            m_sidebar.DragGadget(*m_gadget, m_sidebar.mapFromGlobal(event->globalPosition().toPoint()).y() - m_grip);
            return;
        }
        m_part = PartAt(event->position().toPoint());
        setToolTip(m_part == 0 ? tr("Close") : m_part == 1 ? tr("Options") : tr("Drag gadget"));
        update();
    }

    void mousePressEvent(QMouseEvent* event) override
    {
        m_pressed = event->button() == Qt::LeftButton ? PartAt(event->position().toPoint()) : -1;
        if (m_gadget)
            m_grip = m_sidebar.mapFromGlobal(event->globalPosition().toPoint()).y() - m_gadget->y();
    }

    void mouseReleaseEvent(QMouseEvent* event) override
    {
        int const pressed = std::exchange(m_pressed, -1);
        if (pressed == 2) {
            m_sidebar.DropGadget();
            return;
        }
        if (!m_gadget || pressed < 0 || pressed != PartAt(event->position().toPoint()) || !rect().contains(event->position().toPoint()))
            return;
        // Later, as this widget goes away with the gadget.
        QTimer::singleShot(0, m_gadget, [this, pressed, gadget = m_gadget.data()] { pressed == 0 ? m_sidebar.CloseGadget(*gadget) : gadget->ShowOptions(); });
    }

    void leaveEvent(QEvent*) override
    {
        m_part = -1;
        update();
        m_sidebar.SetBarHovered(false);
    }

private:
    int PartAt(QPoint point) const
    {
        if (point.y() < 14)
            return 0;
        return m_gadget && m_gadget->HasOptions() && point.y() < 28 ? 1 : 2;
    }

    SidebarWindow& m_sidebar;
    QPointer<Gadget> m_gadget;
    int m_part { -1 };
    int m_pressed { -1 };
    int m_grip { 0 };
};

SidebarWindow::SidebarWindow()
    : m_bar(new GadgetBar(*this))
{
    setWindowTitle(QStringLiteral("Windows Sidebar"));
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_AlwaysShowToolTips);
    setMouseTracking(true);
    setFixedWidth(Width);
    for (auto const& entry : Gadget::Load())
        m_gadgets << Make(entry);
    Arrange();
    connect(&ThemeWatcher::Instance(), &ThemeWatcher::Changed, this, &SidebarWindow::ApplyPlace);
}

Gadget* SidebarWindow::Make(Gadget::Entry const& entry)
{
    auto* gadget = Gadget::Find(entry.kind)->make(entry.number);
    gadget->setParent(this);
    gadget->installEventFilter(this);
    m_kinds.insert(gadget, entry.kind);
    return gadget;
}

void SidebarWindow::ApplyPlace()
{
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    bool const isOnTop = settings.GetBool("Sidebar", "AlwaysOnTop").value_or(false);
    // As in Windows, there it keeps its space from maximized windows.
    UpdateLayerSurface(*this, isOnTop || m_isInFront ? LayerOptions::Layer::Top : LayerOptions::Layer::Bottom, isOnTop ? Width : 0, 0);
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
            m_bar->ShowFor(*m_hovered);
        else
            m_bar->hide();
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
    QList<Gadget::Entry> entries;
    for (auto* gadget : std::as_const(m_gadgets))
        entries << Gadget::Entry { gadget->Number(), m_kinds[gadget] };
    Gadget::Save(entries);
}

void SidebarWindow::Add(QString const& kind)
{
    if (!Gadget::Find(kind))
        return;
    int number = 1;
    while (std::ranges::any_of(m_gadgets, [&](auto const* gadget) { return gadget->Number() == number; }))
        ++number;
    // New ones come first.
    m_gadgets.prepend(Make({ number, kind }));
    m_page = 0;
    SaveOrder();
    Arrange();
}

void SidebarWindow::CloseGadget(Gadget& gadget)
{
    SetHovered(nullptr);
    m_gadgets.removeAll(&gadget);
    m_kinds.remove(&gadget);
    delete &gadget; // which may still write something
    SaveOrder();
    Arrange();
}

void SidebarWindow::DragGadget(Gadget& gadget, int y)
{
    m_dragged = &gadget;
    gadget.move(s_left, std::clamp(y, 0, height() - gadget.height()));
    gadget.raise();
    m_bar->move(m_bar->x(), gadget.y());
    // Past the middle of a neighbor, they change places.
    int const from = int(m_gadgets.indexOf(&gadget));
    int to = from;
    for (int i = 0; i < m_gadgets.size(); ++i) {
        auto const* other = m_gadgets[i];
        if (i == from || !other->isVisible())
            continue;
        int const middle = other->geometry().center().y();
        if ((i < from && gadget.y() < middle) || (i > from && gadget.geometry().bottom() > middle))
            to = i > from ? i : std::min(to, i);
    }
    if (to != from) {
        m_gadgets.move(from, to);
        Arrange();
        gadget.raise();
        m_bar->raise();
    }
}

void SidebarWindow::DropGadget()
{
    m_dragged = nullptr;
    SaveOrder();
    Arrange();
}

void SidebarWindow::OpenGallery()
{
    if (!m_gallery) {
        m_gallery = new GadgetGallery;
        connect(m_gallery, &GadgetGallery::Chosen, this, &SidebarWindow::Add);
    }
    m_gallery->show();
    m_gallery->raise();
    m_gallery->activateWindow();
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
        m_bar->ShowFor(*gadget);
    } else {
        m_bar->hide();
    }
}

void SidebarWindow::SetBarHovered(bool isHovered)
{
    if (!isHovered && m_hovered && !m_hovered->underMouse())
        QTimer::singleShot(0, this, [this] {
            if (m_hovered && !m_hovered->underMouse() && !m_bar->underMouse())
                SetHovered(nullptr);
        });
}

bool SidebarWindow::eventFilter(QObject* object, QEvent* event)
{
    if (event->type() == QEvent::Enter)
        SetHovered(static_cast<Gadget*>(object));
    else if (event->type() == QEvent::Leave)
        SetBarHovered(false);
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
    SetBarHovered(false);
    if (std::exchange(m_isInFront, false))
        ApplyPlace();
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
        OpenGallery();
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
    // Darker to the right
    QLinearGradient shade(0, 0, width(), 0);
    static constexpr std::pair<double, double> steps[] = { { 0, 0 }, { 0.07, 0 }, { 0.2, 0.06 }, { 0.33, 0.18 }, { 0.47, 0.33 }, { 0.6, 0.46 }, { 0.73, 0.6 }, { 0.87, 0.71 }, { 1, 0.78 } };
    for (auto const& [at, strength] : steps)
        shade.setColorAt(at, QColor::fromRgbF(0, 0, 0, float(strength)));
    painter.setCompositionMode(QPainter::CompositionMode_Source);
    painter.fillRect(rect(), shade);
    painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
    if (m_isHovered) {
        painter.fillRect(0, 0, 1, height(), QColor(0, 0, 0, 26));
        painter.fillRect(1, 0, 1, height(), QColor(255, 255, 255, 18));
        painter.fillRect(1, 0, width() - 1, height(), QColor(255, 255, 255, 2));
    }

    // The buttons above the gadgets
    painter.setRenderHint(QPainter::Antialiasing);
    auto const pill = [&](QRectF const& area) {
        painter.setPen(QPen(QColor(255, 255, 255, 80), 1));
        painter.setBrush(QColor(30, 45, 75, 190));
        painter.drawRoundedRect(area.adjusted(0.5, 0.5, -0.5, -0.5), 10.5, 10.5);
    };
    if (m_part == Part::Add) {
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(30, 45, 75, 150));
        painter.drawRoundedRect(QRectF(12, 10, 66, 22), 10.5, 10.5);
        painter.setPen(Qt::white);
        painter.drawText(QRect(12, 10, 48, 22), Qt::AlignCenter, tr("Gadgets"));
    }
    pill(s_controls);
    double const middle = s_controls.center().y() + 0.5;
    auto const light = [&](double x) {
        QRadialGradient glow(QPointF(x, middle), 11);
        glow.setColorAt(0, QColor(255, 255, 255, 150));
        glow.setColorAt(1, QColor(255, 255, 255, 0));
        painter.setPen(Qt::NoPen);
        painter.setBrush(glow);
        painter.drawEllipse(QPointF(x, middle), 10, 10);
    };
    if (m_part == Part::Add)
        light(75);
    painter.setPen(QPen(QColor(230, 235, 240, m_part == Part::Add ? 255 : 190), 2.2));
    painter.drawLine(QPointF(71, middle), QPointF(79, middle));
    painter.drawLine(QPointF(75, middle - 4), QPointF(75, middle + 4));
    painter.fillRect(QRectF(s_divider, 14, 1, 14), QColor(255, 255, 255, 60));
    for (bool const isNext : { false, true }) {
        bool const isPossible = isNext ? m_page + 1 < m_pages : m_page > 0;
        double const x = isNext ? 126 : 106;
        if (isPossible && m_part == (isNext ? Part::Next : Part::Previous))
            light(x);
        double const tip = isNext ? 3 : -3;
        QPainterPath arrow({ x + tip, middle });
        arrow.lineTo(x - tip, middle - 4);
        arrow.lineTo(x - tip, middle + 4);
        painter.fillPath(arrow, QColor(230, 235, 240, isPossible ? 200 : 60));
    }
}

void SidebarWindow::FillMenu(QMenu& menu, Gadget* gadget)
{
    menu.addAction(tr("&Add Gadgets..."), this, &SidebarWindow::OpenGallery);
    menu.addSeparator();
    if (gadget) {
        // Those of the gadget itself
        auto* options = menu.addAction(tr("&Options"), gadget, [gadget] { gadget->ShowOptions(); }, Qt::QueuedConnection);
        options->setEnabled(gadget->HasOptions());
        menu.addAction(tr("&Close Gadget"), this, [this, gadget = QPointer<Gadget>(gadget)] {
            if (gadget)
                CloseGadget(*gadget);
        }, Qt::QueuedConnection);
        return;
    }
    auto const change = [](char const* key, char const* value) {
        auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
        settings.Set("Sidebar", key, value);
        settings.Save(XdgPaths::SettingsFile());
    };
    menu.addAction(tr("&Bring Gadgets to Front"), this, [this] {
        m_isInFront = true;
        ApplyPlace();
    });
    auto* onTop = menu.addAction(tr("Always on &Top"));
    onTop->setCheckable(true);
    onTop->setChecked(ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}).GetBool("Sidebar", "AlwaysOnTop").value_or(false));
    connect(onTop, &QAction::triggered, this, [change](bool on) { change("AlwaysOnTop", on ? "true" : "false"); });
    menu.addSeparator();
    menu.addAction(tr("&Close Sidebar"), this, [change] { change("Show", "false"); });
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
    FillMenu(*menu, gadget);
    menu->popup(event->globalPos());
}

}
