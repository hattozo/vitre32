// SPDX-License-Identifier: BSD-2-Clause
#include "AwakeService.h"
#include "PowerManager.h"
#include "SessionEnd.h"
#include "FolderService.h"
#include "Look.h"
#include "NetworkAgent.h"
#include "NetworkApplet.h"
#include "TaskbarWindow.h"
#include "TrayWidget.h"

#include <LibVitreCore/Log.h>
#include <LibVitreShell/Account.h>
#include <LibVitreShell/StartSound.h>
#include <LibVitreWayland/LayerShell.h>

#include <QApplication>
#include <QContextMenuEvent>
#include <QHelpEvent>
#include <QMouseEvent>
#include <QScopedValueRollback>
#include <QToolTip>
#include <QWidget>
#include <QScreen>
#include <QStandardPaths>
#include <QPointer>
#include <QTimer>

#include <memory>
#include <utility>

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

// The icons of the tray look pressed in Windows 7 for as long as the button is held, and
// only then something opens, which would take the pointer away. So they get the press
// together with the release.
class PressPainter final : public QObject {
public:
    using QObject::QObject;
    bool eventFilter(QObject* object, QEvent* event) override
    {
        if (Vitre::IconOfClosed && (event->type() == QEvent::MouseButtonRelease || (event->type() == QEvent::MouseMove && !static_cast<QMouseEvent*>(event)->buttons()))) {
            auto& icon = *std::exchange(Vitre::IconOfClosed, nullptr);
            icon.setProperty(Vitre::HeldProperty, false);
            icon.setAttribute(Qt::WA_UnderMouse, icon.rect().contains(icon.mapFromGlobal(static_cast<QMouseEvent*>(event)->globalPosition().toPoint())));
            icon.update();
        }
        // Moved far enough, an icon is dragged instead.
        if (event->type() == QEvent::MouseMove && m_held && m_press && object == m_held && m_press->button() == Qt::LeftButton) {
            auto const& move = static_cast<QMouseEvent&>(*event);
            auto* tray = Vitre::TrayWidget::Instance();
            if (tray && (move.globalPosition() - m_press->globalPosition()).manhattanLength() >= s_dragDistance && tray->BeginDrag(*m_held, move.globalPosition().toPoint())) {
                m_held->setProperty(Vitre::HeldProperty, false);
                m_held->update();
                m_held = nullptr;
                m_press.reset();
                m_menu.reset();
            }
            return true;
        }
        bool const isPress = event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonDblClick;
        if (!isPress && event->type() != QEvent::MouseButtonRelease && event->type() != QEvent::ContextMenu)
            return false;
        if (object->isWidgetType() && !m_isSending && Vitre::HasSevenLook() && object->property(Vitre::TrayIconProperty).toBool() && Hold(*static_cast<QWidget*>(object), *event, isPress))
            return true;
        if (event->type() == QEvent::ContextMenu)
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
    // Whether the icon shall not hear of it yet
    bool Hold(QWidget& icon, QEvent& event, bool isPress)
    {
        if (isPress) {
            m_held = &icon;
            icon.setProperty(Vitre::HeldProperty, true);
            m_press.reset(static_cast<QMouseEvent*>(event.clone()));
            m_menu.reset();
            icon.update();
            return true;
        }
        if (event.type() == QEvent::ContextMenu) {
            // By the keyboard there is no press before it.
            if (m_held != &icon || static_cast<QContextMenuEvent&>(event).reason() != QContextMenuEvent::Mouse)
                return false;
            m_menu.reset(static_cast<QContextMenuEvent*>(event.clone()));
            return true;
        }
        auto const& release = static_cast<QMouseEvent&>(event);
        if (m_held != &icon || !m_press || release.button() != m_press->button())
            return false;
        m_held = nullptr;
        icon.setProperty(Vitre::HeldProperty, false);
        icon.update();
        auto const press = std::move(m_press);
        auto const menu = std::move(m_menu);
        if (!icon.rect().contains(release.position().toPoint()))
            return true;
        QPointer<QWidget> const still = &icon;
        QScopedValueRollback const sending(m_isSending, true);
        QCoreApplication::sendEvent(&icon, press.get());
        if (still && menu)
            QCoreApplication::sendEvent(&icon, menu.get());
        return !still;
    }

    static constexpr int s_dragDistance = 5;
    QPointer<QWidget> m_last;
    QPointer<QWidget> m_held;
    std::unique_ptr<QMouseEvent> m_press;
    std::unique_ptr<QContextMenuEvent> m_menu;
    bool m_isSending { false };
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
    AwakeService const awake(shell);
    SessionService const session(shell);
    FolderService const folders;
    // Without it, nm-applet is there, see SessionManager.
    if (!qEnvironmentVariableIsSet("VITRE_NESTED") && (NetworkApplet::IsWanted() || QStandardPaths::findExecutable(QStringLiteral("nm-applet")).isEmpty()))
        NetworkAgent::Instance().Register();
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
    if (!qEnvironmentVariableIsSet("VITRE_NESTED")) {
        QTimer::singleShot(10000, &app, &StartSound::Remember);
        QTimer::singleShot(10000, &app, &ShareUserPicture); // which another desktop may have changed
    }
    return app.exec();
}
