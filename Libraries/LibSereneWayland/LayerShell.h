// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QString>

#include <functional>

class QScreen;
class QWidget;

namespace Serene {

struct LayerOptions {
    enum class Layer { Background, Bottom, Top, Overlay } layer { Layer::Top };
    enum class Keyboard { None, Exclusive, OnDemand } keyboard { Keyboard::None };
    Qt::Edges anchors {};    // stretched between opposite edges
    int exclusiveZone { 0 }; // space that windows leave free; -1 ignores panels
    QString name;
    // The compositor closed the surface, usually because its screen is gone.
    // The widget is of no use any more, but must not be deleted from here.
    std::function<void()> closed;
};

// Makes a top-level widget a part of the desktop, such as a panel. Call it
// before the widget is shown. Returns false if the compositor can't do it.
bool MakeLayerSurface(QWidget&, LayerOptions const&);

// Keeps a part of the desktop on the primary screen. `create` makes and shows
// it. It is deleted when its screen goes away, and created again as soon as
// there is a screen, for example after switching to another console and back.
class LayerKeeper {
public:
    // `create` returns null on failure, which ends the application.
    explicit LayerKeeper(std::function<QWidget*(std::function<void()> closed)> create);
    ~LayerKeeper();
    LayerKeeper(LayerKeeper const&) = delete;
    LayerKeeper& operator=(LayerKeeper const&) = delete;

private:
    void Closed();
    void CreateIfPossible();

    std::function<QWidget*(std::function<void()>)> m_create;
    QWidget* m_widget { nullptr };
    bool m_pending { false };
};

}
