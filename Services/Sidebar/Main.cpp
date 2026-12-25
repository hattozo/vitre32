// SPDX-License-Identifier: BSD-2-Clause
//   Sidebar [--show]
//
// SessionManager keeps it running in Windows Vista, and [Sidebar] Show says whether
// it can be seen. With --show, it only turns that on.
#include "SidebarWindow.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/Log.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreWayland/LayerShell.h>
#include <LibVitreWayland/ShellClient.h>

#include <QApplication>
#include <QScreen>

static bool IsWanted() { return Vitre::ConfigFile::Load(Vitre::XdgPaths::SettingsFile()).value_or(Vitre::ConfigFile {}).GetBool("Sidebar", "Show").value_or(true); }

int main(int argc, char** argv)
{
    using namespace Vitre;
    if (argc > 1 && std::string_view(argv[1]) == "--show") {
        auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
        settings.Set("Sidebar", "Show", "true");
        return settings.Save(XdgPaths::SettingsFile()) ? 0 : 1;
    }
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Sidebar"));
    app.setDesktopFileName(QStringLiteral("org.vitre32.Sidebar"));
    app.setQuitOnLastWindowClosed(false);

    std::unique_ptr<LayerKeeper> keeper;
    auto const update = [&] {
        if (!IsWanted()) {
            keeper.reset();
            return;
        }
        if (keeper)
            return;
        keeper = std::make_unique<LayerKeeper>(LayerKeeper::On::MainScreen, [](QScreen& screen, std::function<void()> closed) -> QWidget* {
            auto sidebar = std::make_unique<SidebarWindow>();
            sidebar->resize(SidebarWindow::Width, screen.size().height());
            LayerOptions options;
            options.screen = &screen;
            options.layer = LayerOptions::Layer::Bottom;
            options.anchors = Qt::TopEdge | Qt::BottomEdge | Qt::RightEdge;
            options.keyboard = LayerOptions::Keyboard::OnDemand; // for notes
            options.name = QStringLiteral("sidebar");
            options.closed = std::move(closed);
            if (!MakeLayerSurface(*sidebar, options)) {
                Log(LogLevel::Error, "Sidebar", "this must run in a Wayland session with layer-shell support");
                return nullptr;
            }
            sidebar->show();
            return sidebar.release();
        });
    };
    QObject::connect(&ThemeWatcher::Instance(), &ThemeWatcher::Changed, &app, update, Qt::QueuedConnection);
    update();
    // Only the wallpaper stays while the user logs off.
    ShellClient shell;
    auto const showAll = [](bool show) {
        for (auto* widget : QApplication::topLevelWidgets()) {
            if (auto* sidebar = qobject_cast<SidebarWindow*>(widget))
                sidebar->setVisible(show);
        }
    };
    QObject::connect(&shell, &ShellClient::LoggingOut, &app, [=] { showAll(false); });
    QObject::connect(&shell, &ShellClient::Staying, &app, [=] { showAll(true); });
    int const result = app.exec();
    keeper.reset();
    return result;
}
