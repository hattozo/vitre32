// SPDX-License-Identifier: BSD-2-Clause
#include "DesktopView.h"

#include <LibVitre32Core/Log.h>
#include <LibVitre32Wayland/LayerShell.h>

#include <QApplication>
#include <QScreen>

int main(int argc, char** argv)
{
    using namespace Vitre32;
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Desktop"));
    app.setQuitOnLastWindowClosed(false);

    auto const show = [](std::unique_ptr<QWidget> view, QScreen& screen, std::function<void()> closed) -> QWidget* {
        view->resize(screen.size());
        LayerOptions options;
        options.screen = &screen;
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
    };
    LayerKeeper const icons(LayerKeeper::On::MainScreen,
        [&](QScreen& screen, std::function<void()> closed) { return show(std::make_unique<DesktopView>(), screen, std::move(closed)); });
    LayerKeeper const others(LayerKeeper::On::OtherScreens,
        [&](QScreen& screen, std::function<void()> closed) { return show(std::make_unique<WallpaperView>(), screen, std::move(closed)); });
    return app.exec();
}
