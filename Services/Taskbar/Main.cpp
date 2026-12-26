// SPDX-License-Identifier: BSD-2-Clause
#include "PowerManager.h"
#include "SessionEnd.h"
#include "Look.h"
#include "TaskbarWindow.h"

#include <LibVitreCore/Log.h>
#include <LibVitreShell/StartSound.h>
#include <LibVitreWayland/LayerShell.h>

#include <QApplication>
#include <QHelpEvent>
#include <QToolTip>
#include <QWidget>
#include <QScreen>
#include <QPointer>
#include <QTimer>

namespace {

// In Windows 7, the tooltips of the taskbar lie directly above it.
class TipPlacer final : public QObject {
public:
    using QObject::QObject;
    bool eventFilter(QObject* object, QEvent* event) override
    {
        if (event->type() != QEvent::ToolTip || !object->isWidgetType())
            return false;
        auto* widget = static_cast<QWidget*>(object);
        // Some have their own way to find the text.
        if (widget->toolTip().isEmpty() || !qobject_cast<Vitre::TaskbarWindow const*>(widget->window()) || !Vitre::HasSevenLook())
            return false;
        QToolTip::showText(Vitre::TipPoint(*widget, static_cast<QHelpEvent*>(event)->globalPos(), widget->toolTip()), widget->toolTip(), widget);
        return true;
    }
};

// The icons of the tray look pressed in Windows 7. Whatever opens on the press may take
// the release for itself.
class PressPainter final : public QObject {
public:
    using QObject::QObject;
    bool eventFilter(QObject* object, QEvent* event) override
    {
        if (event->type() != QEvent::MouseButtonPress && event->type() != QEvent::MouseButtonRelease)
            return false;
        if (m_last)
            m_last->update();
        if (object->isWidgetType()) {
            m_last = static_cast<QWidget*>(object);
            m_last->update();
        }
        return false;
    }

private:
    QPointer<QWidget> m_last;
};

}

int main(int argc, char** argv)
{
    using namespace Vitre;
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Taskbar"));
    app.setDesktopFileName(QStringLiteral("org.vitre32.Taskbar"));
    app.setQuitOnLastWindowClosed(false);
    app.installEventFilter(new TipPlacer(&app));
    app.installEventFilter(new PressPainter(&app));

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
