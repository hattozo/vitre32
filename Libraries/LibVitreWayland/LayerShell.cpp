// SPDX-License-Identifier: BSD-2-Clause
// What needs private headers of Qt is in LibVitreQtParts/Panels.cpp.
#include "LayerShell.h"

#include "Global.h"
#include "MainScreen.h"
#include "Protocols.h"

#include <LibVitreQtParts/QtParts.h>

#include <QGuiApplication>
#include <QWidget>

namespace Vitre {

// Null if nothing fits this Qt. Then there are no panels, and SessionManager offers to build it.
static PanelCalls const* Calls()
{
    static auto const* const calls = [] {
        auto* find = reinterpret_cast<PanelCalls const* (*)()>(QtParts::Find(QtParts::Panels, "VitrePanels"));
        return find ? find() : nullptr;
    }();
    return calls;
}

bool MakeLayerSurface(QWidget& widget, LayerOptions const& options)
{
    static auto* const shell = static_cast<zwlr_layer_shell_v1*>(BindGlobal(&zwlr_layer_shell_v1_interface, 4));
    return shell && Calls() && Calls()->makeLayerSurface(widget, shell, options);
}

void UpdateLayerSurface(QWidget& widget, LayerOptions::Layer layer, int exclusiveZone, int margin)
{
    if (Calls())
        Calls()->updateLayerSurface(widget, layer, exclusiveZone, margin);
}

void PlaceLayerSurface(QWidget& widget, LayerOptions::Layer layer, QPoint place)
{
    if (Calls())
        Calls()->placeLayerSurface(widget, layer, place);
}

void MoveLayerSurface(QWidget& widget, Qt::Edges anchors, QSize size)
{
    if (Calls())
        Calls()->moveLayerSurface(widget, anchors, size);
}

bool MakeLockSurface(QWidget& widget, ext_session_lock_v1* lock, QScreen& screen) { return Calls() && Calls()->makeLockSurface(widget, lock, screen); }

void SetShadowMargins(QWidget& widget, QMargins const& margins)
{
    if (Calls())
        Calls()->setShadowMargins(widget, margins);
}

wl_proxy* WaylandToplevel(QWidget const& window) { return Calls() ? Calls()->toplevel(window) : nullptr; }
wl_surface* WaylandSurface(QWidget const& widget) { return Calls() ? Calls()->surface(widget) : nullptr; }

LayerKeeper::LayerKeeper(On on, Create create)
    : m_on(on)
    , m_create(std::move(create))
{
    QObject::connect(&MainScreen::Instance(), &MainScreen::Changed, qGuiApp, [this] { Update(); });
    Update();
}

LayerKeeper::~LayerKeeper()
{
    for (auto const& [screen, widget] : m_widgets)
        delete widget;
}

void LayerKeeper::Closed(QScreen* screen)
{
    // Not from inside the event that reports it.
    QMetaObject::invokeMethod(qGuiApp, [this, screen] {
        if (auto const it = m_widgets.find(screen); it != m_widgets.end()) {
            delete it->second;
            m_widgets.erase(it);
        }
        Update(); }, Qt::QueuedConnection);
}

void LayerKeeper::Update()
{
    auto* main = MainScreen::Instance().Get();
    QList<QScreen*> wanted;
    if (m_on == On::MainScreen) {
        if (main)
            wanted << main;
    } else {
        for (auto* screen : QGuiApplication::screens()) {
            if (screen != main && MainScreen::IsReal(screen))
                wanted << screen;
        }
    }
    for (auto it = m_widgets.begin(); it != m_widgets.end();) {
        if (wanted.contains(it->first)) {
            ++it;
            continue;
        }
        delete it->second;
        it = m_widgets.erase(it);
    }
    for (auto* screen : wanted) {
        if (m_widgets.contains(screen))
            continue;
        auto* widget = m_create(*screen, [this, screen] { Closed(screen); });
        if (!widget) {
            QMetaObject::invokeMethod(qGuiApp, [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
            return;
        }
        m_widgets.emplace(screen, widget);
    }
}

}
