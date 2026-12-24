// SPDX-License-Identifier: BSD-2-Clause
#include "DesktopView.h"

#include <LibSereneCore/Log.h>
#include <LibSereneWayland/LayerShell.h>

#include <QApplication>
#include <QScreen>

int main(int argc, char** argv)
{
    using namespace Serene;
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Desktop"));
    app.setQuitOnLastWindowClosed(false);

    LayerKeeper const keeper([](std::function<void()> closed) -> QWidget* {
        auto view = std::make_unique<DesktopView>();
        view->resize(QGuiApplication::primaryScreen()->size());
        LayerOptions options;
        options.layer = LayerOptions::Layer::Background;
        // Zero, not -1: the icons must not lie behind the taskbar.
        options.exclusiveZone = 0;
        options.anchors = Qt::TopEdge | Qt::BottomEdge | Qt::LeftEdge | Qt::RightEdge;
        options.keyboard = LayerOptions::Keyboard::OnDemand;
        options.name = QStringLiteral("desktop");
        options.closed = std::move(closed);
        if (!MakeLayerSurface(*view, options)) {
            Log(LogLevel::Error, "Desktop", "this must run in a Wayland session with layer-shell support");
            return nullptr;
        }
        view->show();
        return view.release();
    });
    return app.exec();
}
