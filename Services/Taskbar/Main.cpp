// SPDX-License-Identifier: BSD-2-Clause
#include "PowerManager.h"
#include "SessionEnd.h"
#include "TaskbarWindow.h"

#include <LibVitreCore/Log.h>
#include <LibVitreShell/StartSound.h>
#include <LibVitreWayland/LayerShell.h>

#include <QApplication>
#include <QScreen>
#include <QTimer>

int main(int argc, char** argv)
{
    using namespace Vitre;
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Taskbar"));
    app.setDesktopFileName(QStringLiteral("org.vitre32.Taskbar"));
    app.setQuitOnLastWindowClosed(false);

    ShellClient shell;
    PowerManager const power(shell);
    SessionService const session(shell);
    LayerKeeper const keeper(LayerKeeper::On::MainScreen, [](QScreen& screen, std::function<void()> closed) -> QWidget* {
        TaskbarWindow::LoadEdge();
        auto taskbar = std::make_unique<TaskbarWindow>();
        taskbar->resize(TaskbarWindow::SizeOn(screen.size()));
        LayerOptions options;
        options.screen = &screen;
        options.anchors = TaskbarWindow::Anchors();
        options.exclusiveZone = TaskbarWindow::Thickness();
        options.keyboard = LayerOptions::Keyboard::OnDemand;
        options.name = QStringLiteral("taskbar");
        options.closed = std::move(closed);
        if (!MakeLayerSurface(*taskbar, options)) {
            Log(LogLevel::Error, "Taskbar", "this must run in a Wayland session with layer-shell support");
            return nullptr;
        }
        taskbar->show();
        taskbar->PlaceItself();
        return taskbar.release();
    });
    // Once the sound server has found everything
    if (!qEnvironmentVariableIsSet("VITRE_NESTED"))
        QTimer::singleShot(10000, &app, &StartSound::Remember);
    return app.exec();
}
