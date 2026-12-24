// SPDX-License-Identifier: BSD-2-Clause
#include "MainScreen.h"

#include "Global.h"
#include "ShellListener.h"

#include <QGuiApplication>
#include <QScreen>

namespace Vitre32 {

MainScreen& MainScreen::Instance()
{
    static auto* const instance = new MainScreen;
    return *instance;
}

MainScreen::MainScreen()
{
    // Known from the start, so that panels don't jump.
    m_shell = static_cast<vitre32_shell_v1*>(BindGlobal(&vitre32_shell_v1_interface, 3, [this](void* shell) {
        static auto const listener = [] {
            auto l = EmptyShellListener();
            l.main_output = [](void* data, vitre32_shell_v1*, char const* name) {
                auto* self = static_cast<MainScreen*>(data);
                self->m_name = QString::fromUtf8(name);
                QMetaObject::invokeMethod(self, &MainScreen::Changed, Qt::QueuedConnection);
            };
            return l;
        }();
        vitre32_shell_v1_add_listener(static_cast<vitre32_shell_v1*>(shell), &listener, this);
    }));
    for (auto signal : { &QGuiApplication::screenAdded, &QGuiApplication::primaryScreenChanged })
        connect(qGuiApp, signal, this, &MainScreen::Changed, Qt::QueuedConnection);
    connect(qGuiApp, &QGuiApplication::screenRemoved, this, &MainScreen::Changed, Qt::QueuedConnection);
}

bool MainScreen::IsReal(QScreen const* screen)
{
    auto const* wayland = screen ? screen->nativeInterface<QNativeInterface::QWaylandScreen>() : nullptr;
    return wayland && wayland->output();
}

QScreen* MainScreen::Get() const
{
    for (auto* screen : QGuiApplication::screens()) {
        if (IsReal(screen) && screen->name() == m_name)
            return screen;
    }
    // Another compositor, or the screen's events are still on their way.
    auto* primary = QGuiApplication::primaryScreen();
    return IsReal(primary) ? primary : nullptr;
}

}
