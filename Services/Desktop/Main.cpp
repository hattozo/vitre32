// SPDX-License-Identifier: BSD-2-Clause
#include "DesktopView.h"

#include <LibVitreCore/Log.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreWayland/LayerShell.h>
#include <LibVitreWayland/ShellClient.h>

#include <QApplication>
#include <QScreen>

int main(int argc, char** argv)
{
    using namespace Vitre;
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Desktop"));
    app.setQuitOnLastWindowClosed(false);

    auto const show = [](std::unique_ptr<QWidget> view, QScreen& screen, std::function<void()> closed) -> QWidget* {
        view->resize(screen.size());
        LayerOptions options;
        options.screen = &screen;
        options.layer = LayerOptions::Layer::Background;
        // Zero, not -1: the icons must not lie behind the taskbar.
        options.exclusiveZone = qobject_cast<WallpaperView*>(view.get()) ? -1 : 0;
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
    // What shines through the taskbar of Windows Vista. The icons come above it.
    std::unique_ptr<LayerKeeper> behind;
    if (XdgPaths::IsSince("Vista"))
        behind = std::make_unique<LayerKeeper>(LayerKeeper::On::MainScreen, [&](QScreen& screen, std::function<void()> closed) { return show(std::make_unique<WallpaperView>(), screen, std::move(closed)); });
    LayerKeeper const icons(LayerKeeper::On::MainScreen,
        [&](QScreen& screen, std::function<void()> closed) { return show(std::make_unique<DesktopView>(), screen, std::move(closed)); });
    LayerKeeper const others(LayerKeeper::On::OtherScreens,
        [&](QScreen& screen, std::function<void()> closed) { return show(std::make_unique<WallpaperView>(), screen, std::move(closed)); });
    // Only the wallpaper stays while the user logs out.
    ShellClient shell;
    auto const showIcons = [](bool show) {
        for (auto* widget : QApplication::topLevelWidgets()) {
            if (auto* view = qobject_cast<DesktopView*>(widget))
                view->ShowIcons(show);
        }
    };
    QObject::connect(&shell, &ShellClient::LoggingOut, &app, [=] { showIcons(false); });
    QObject::connect(&shell, &ShellClient::Staying, &app, [=] { showIcons(true); });
    return app.exec();
}
