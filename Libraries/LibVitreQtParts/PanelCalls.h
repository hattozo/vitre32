// SPDX-License-Identifier: BSD-2-Clause
// What the part `Panels` can do. Raise QtParts::Interface after a change.
#pragma once

#include <QMargins>
#include <QPoint>
#include <QPointer>
#include <QScreen>
#include <QString>

#include <functional>

class QWidget;
struct ext_session_lock_v1;
struct wl_proxy;
struct wl_surface;
struct zwlr_layer_shell_v1;

namespace Vitre {

struct LayerOptions {
    enum class Layer { Background, Bottom, Top, Overlay } layer { Layer::Top };
    enum class Keyboard { None, Exclusive, OnDemand } keyboard { Keyboard::None };
    Qt::Edges anchors {};    // stretched between opposite edges
    int exclusiveZone { 0 }; // space that windows leave free; -1 ignores panels
    QPoint place;            // on its screen, if the anchors are the top and the left edge
    QPointer<QScreen> screen; // null: the compositor chooses
    QString name;
    // The compositor closed the surface, usually because its screen is gone.
    // The widget is of no use any more, but must not be deleted from here.
    std::function<void()> closed;
};

// What they do is in LibVitreWayland/LayerShell.h.
struct PanelCalls {
    bool (*makeLayerSurface)(QWidget&, zwlr_layer_shell_v1*, LayerOptions const&);
    void (*updateLayerSurface)(QWidget&, LayerOptions::Layer, int exclusiveZone, int margin);
    void (*placeLayerSurface)(QWidget&, LayerOptions::Layer, QPoint place);
    void (*moveLayerSurface)(QWidget&, Qt::Edges anchors, QSize);
    bool (*makeLockSurface)(QWidget&, ext_session_lock_v1*, QScreen&);
    void (*setShadowMargins)(QWidget&, QMargins const&);
    wl_proxy* (*toplevel)(QWidget const&);
    wl_surface* (*surface)(QWidget const&);
};

}

// extern "C" Vitre::PanelCalls const* VitrePanels();
