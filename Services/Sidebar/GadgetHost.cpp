// SPDX-License-Identifier: BSD-2-Clause
#include "GadgetHost.h"

#include "DesktopGadget.h"
#include "GadgetGallery.h"
#include "GadgetOptions.h"
#include "SidebarWindow.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreWayland/LayerShell.h>
#include <LibVitreWayland/ShellClient.h>

#include <QGuiApplication>
#include <QMenu>
#include <QScreen>
#include <QTimer>

#include <algorithm>
#include <utility>

namespace Vitre {

static bool IsSeven() { return XdgPaths::IsSince("7"); }

GadgetHost& GadgetHost::Instance()
{
    static auto* const s_host = new GadgetHost;
    return *s_host;
}

GadgetHost::GadgetHost()
    : m_entries(Gadget::Load())
{
}

GadgetHost::~GadgetHost() = default;

Gadget::Entry* GadgetHost::Find(int number)
{
    auto const it = std::ranges::find(m_entries, number, &Gadget::Entry::number);
    return it == m_entries.end() ? nullptr : &*it;
}

void GadgetHost::SetSidebar(SidebarWindow* sidebar) { m_sidebar = sidebar; }
SidebarWindow* GadgetHost::Sidebar() const { return m_sidebar; }

void GadgetHost::Start()
{
    m_shell = new ShellClient(this);
    // They go back below the windows as soon as one of these is used.
    connect(m_shell, &ShellClient::WindowAdded, this, [this](ShellWindow* window) {
        connect(window, &ShellWindow::Changed, this, [this, window] {
            if (window->IsActive() && std::exchange(m_isInFront, false))
                Q_EMIT FrontChanged();
        });
    });
    for (auto const& entry : std::as_const(m_entries)) {
        if (!entry.isDocked)
            Show(entry.number);
    }
}

void GadgetHost::Show(int number)
{
    // It is made anew after each change to another console and back.
    m_keepers[number] = std::make_unique<LayerKeeper>(LayerKeeper::On::MainScreen, [this, number](QScreen& screen, std::function<void()> closed) -> QWidget* {
        auto const* entry = Find(number);
        if (!entry)
            return nullptr;
        auto window = std::make_unique<DesktopGadget>(*entry);
        LayerOptions options;
        options.screen = &screen;
        options.layer = LayerOptions::Layer::Bottom;
        options.anchors = Qt::TopEdge | Qt::LeftEdge;
        options.exclusiveZone = -1;
        options.place = DesktopGadget::Around(entry->place);
        options.keyboard = LayerOptions::Keyboard::OnDemand;
        options.name = QStringLiteral("gadget");
        options.closed = std::move(closed);
        if (!MakeLayerSurface(*window, options))
            return nullptr;
        window->show();
        m_windows[number] = window.get();
        connect(window.get(), &QObject::destroyed, this, [this, number, gone = window.get()] {
            if (auto const it = m_windows.find(number); it != m_windows.end() && it->second == gone)
                m_windows.erase(it);
        });
        return window.release();
    });
}

void GadgetHost::SetVisible(bool isVisible)
{
    for (auto const& [number, window] : m_windows)
        window->setVisible(isVisible);
}

// From the upper right corner down, and then further to the left, as in Windows 7
QPoint GadgetHost::FreePlace(QSize size) const
{
    auto const* screen = QGuiApplication::primaryScreen();
    for (auto const& [number, window] : m_windows)
        screen = window->screen();
    auto const area = screen ? QRect(QPoint(), screen->size()).adjusted(0, 0, 0, -40) : QRect(0, 0, 1280, 720);
    static constexpr int step = 10;
    static constexpr int gap = 7;
    for (int x = area.right() - size.width() - 20; x > 0; x -= step) {
        for (int y = 5; y + size.height() < area.bottom(); y += step) {
            QRect const wanted(QPoint(x, y), size + QSize(20 + gap, gap));
            if (std::ranges::none_of(m_windows, [&](auto const& each) {
                    auto const* entry = std::ranges::find(m_entries, each.first, &Gadget::Entry::number).operator->();
                    return QRect(entry->place, each.second->Content().size() + QSize(20 + gap, gap)).intersects(wanted);
                }))
                return { x, y };
        }
    }
    return { 40, 40 };
}

void GadgetHost::Add(QString const& kind)
{
    auto const* found = Gadget::Find(kind);
    if (!found || m_entries.size() >= 50)
        return;
    int const number = Gadget::FreeNumber();
    // New ones come first in the Sidebar.
    Gadget::Entry entry { .number = number, .kind = kind, .isDocked = !IsSeven() };
    if (!entry.isDocked) {
        std::unique_ptr<Gadget> const gadget(found->make(number));
        entry.place = FreePlace(gadget->size());
    }
    m_entries.prepend(entry);
    Save();
    if (entry.isDocked) {
        if (m_sidebar)
            m_sidebar->Update();
    } else {
        Show(number);
    }
}

void GadgetHost::Close(int number)
{
    m_entries.removeIf([number](Gadget::Entry const& entry) { return entry.number == number; });
    m_keepers.erase(number); // which may still write something
    if (m_sidebar)
        m_sidebar->Update();
    Save();
}

void GadgetHost::SaveOrder(QList<int> const& docked)
{
    std::ranges::stable_sort(m_entries, [&](auto const& one, auto const& other) { return docked.indexOf(one.number) < docked.indexOf(other.number); });
    Save();
}

void GadgetHost::Undock(int number, QPoint place)
{
    auto* entry = Find(number);
    if (!entry || !entry->isDocked)
        return;
    entry->isDocked = false;
    entry->place = place;
    Save();
    if (m_sidebar)
        m_sidebar->Update();
    Show(number);
}

void GadgetHost::Dock(int number, int y)
{
    auto* entry = Find(number);
    if (!entry || entry->isDocked || !m_sidebar)
        return;
    entry->isDocked = true;
    m_keepers.erase(number);
    m_sidebar->Insert(number, y);
    Save();
}

void GadgetHost::Moved(int number, QPoint place)
{
    if (auto* entry = Find(number)) {
        entry->place = place;
        if (auto const it = m_windows.find(number); it != m_windows.end())
            it->second->MoveTo(place);
        Save();
    }
}

void GadgetHost::ShowOptions(Gadget& gadget)
{
    if (m_options)
        m_options->close();
    auto const* entry = Find(gadget.Number());
    auto const* kind = entry ? Gadget::Find(entry->kind) : nullptr;
    if (!kind || !gadget.HasOptions())
        return;
    auto* window = new GadgetOptions(gadget, Gadget::NameOf(*kind));
    m_options = window;
    // Over it, but all on the screen
    auto* screen = gadget.screen();
    auto const area = screen->geometry();
    auto const at = gadget.mapToGlobal(QPoint(0, 0)) - area.topLeft();
    auto const margins = window->Margins();
    LayerOptions options;
    options.screen = screen;
    options.layer = LayerOptions::Layer::Top;
    options.anchors = Qt::TopEdge | Qt::LeftEdge;
    options.exclusiveZone = -1;
    options.place = { std::clamp(at.x() + 13 - margins.x(), 0, std::max(0, area.width() - window->width())), std::clamp(at.y() + 23 - margins.y(), 0, std::max(0, area.height() - window->height() - 40)) };
    options.keyboard = LayerOptions::Keyboard::OnDemand;
    options.name = QStringLiteral("gadget-options");
    if (!MakeLayerSurface(*window, options)) {
        delete window;
        return;
    }
    window->show();
    window->activateWindow();
}

void GadgetHost::OpenGallery()
{
    if (!m_gallery) {
        m_gallery = new GadgetGallery;
        connect(m_gallery, &GadgetGallery::Chosen, this, &GadgetHost::Add);
        if (!IsSeven())
            MarkAsDialog(*m_gallery); // only with a button to close it
    }
    m_gallery->show();
    m_gallery->raise();
    m_gallery->activateWindow();
}

void GadgetHost::BringToFront()
{
    if (std::exchange(m_isInFront, true))
        return;
    Q_EMIT FrontChanged();
}

void GadgetHost::FillMenu(QMenu& menu, Gadget* gadget)
{
    if (!IsSeven())
        menu.addAction(tr("&Bring Gadgets to Front"), this, &GadgetHost::BringToFront);
    menu.addAction(IsSeven() ? tr("Add &gadgets...") : tr("&Add Gadgets..."), this, &GadgetHost::OpenGallery);
    menu.addSeparator();
    if (!gadget)
        return;
    int const number = gadget->Number();
    menu.addAction(tr("&Detach from Sidebar"), this, [this, number, at = gadget->mapToGlobal(QPoint(0, 0)) - gadget->screen()->geometry().topLeft()] { Undock(number, at - QPoint(SidebarWindow::Width + 150, 0)); }, Qt::QueuedConnection);
    menu.addSeparator();
    if (gadget->HasOptions())
        menu.addAction(tr("&Options"), gadget, [gadget] { GadgetHost::Instance().ShowOptions(*gadget); }, Qt::QueuedConnection);
    menu.addAction(tr("&Close Gadget"), this, [this, number] { Close(number); }, Qt::QueuedConnection);
}

}
