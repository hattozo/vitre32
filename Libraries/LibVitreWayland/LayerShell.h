// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreQtParts/PanelCalls.h>

#include <map>

namespace Vitre {

// Makes a top-level widget a part of the desktop, such as a panel. Call it
// before the widget is shown. Returns false if the compositor can't do it.
bool MakeLayerSurface(QWidget&, LayerOptions const&);

// Changes one that is shown: its layer, the space that windows leave free, and
// how far it is from the edge that it sticks to, which may be negative.
void UpdateLayerSurface(QWidget&, LayerOptions::Layer, int exclusiveZone, int margin);
// Moves one that is at a place of its own, and gives it the size that the widget has now.
void PlaceLayerSurface(QWidget&, LayerOptions::Layer, QPoint place);
// Takes it to other edges, where it has another size.
void MoveLayerSurface(QWidget&, Qt::Edges anchors, QSize);

// For SessionLocker: makes a widget cover its screen while that is locked.
bool MakeLockSurface(QWidget&, ext_session_lock_v1*, QScreen&);

// How much of a popup is only its shadow, which may be beyond the screen. Before it
// is shown.
void SetShadowMargins(QWidget&, QMargins const&);

// Null until the widget is shown.
wl_proxy* WaylandToplevel(QWidget const&); // of an ordinary window
wl_surface* WaylandSurface(QWidget const&);

// Keeps a part of the desktop on the main screen or on all others. `create`
// makes and shows it for a screen. It is deleted when its screen goes away or
// another one becomes the main screen, and created again as soon as there is a
// screen, for example after switching to another console and back.
class LayerKeeper {
public:
    enum class On { MainScreen, OtherScreens };
    using Create = std::function<QWidget*(QScreen&, std::function<void()> closed)>;

    // `create` returns null on failure, which ends the application.
    LayerKeeper(On, Create);
    ~LayerKeeper();
    LayerKeeper(LayerKeeper const&) = delete;
    LayerKeeper& operator=(LayerKeeper const&) = delete;

private:
    void Closed(QScreen*);
    void Update();

    On m_on;
    Create m_create;
    std::map<QScreen*, QWidget*> m_widgets;
};

}
