// SPDX-License-Identifier: BSD-2-Clause
#include "SessionLocker.h"

#include "Global.h"
#include "LayerShell.h"
#include "MainScreen.h"
#include "Protocols.h"

#include <QGuiApplication>
#include <QScreen>
#include <QWidget>
#include <QWindow>

#include <utility>

namespace Vitre {

static QNativeInterface::QWaylandApplication* Wayland() { return qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>(); }

SessionLocker::SessionLocker(std::function<QWidget*(QScreen*)> create, QObject* parent)
    : QObject(parent)
    , m_create(std::move(create))
    , m_manager(static_cast<ext_session_lock_manager_v1*>(BindGlobal(&ext_session_lock_manager_v1_interface, 1)))
{
    connect(qGuiApp, &QGuiApplication::screenAdded, this, [this](QScreen* screen) {
        if (m_lock)
            AddScreen(screen);
    });
    connect(qGuiApp, &QGuiApplication::screenRemoved, this, &SessionLocker::RemoveScreen);
    connect(&MainScreen::Instance(), &MainScreen::Changed, this, &SessionLocker::ChangeMainScreen);
}

SessionLocker::~SessionLocker()
{
    // Ending without Unlock() leaves the session locked, on purpose.
    DeleteWidgets();
}

void SessionLocker::Lock()
{
    if (!m_manager || m_lock)
        return;
    m_locked = false;
    m_lock = ext_session_lock_manager_v1_lock(m_manager);
    static ext_session_lock_v1_listener const listener = {
        .locked = [](void* data, ext_session_lock_v1*) {
            static_cast<SessionLocker*>(data)->m_locked = true;
            Q_EMIT static_cast<SessionLocker*>(data)->Locked(); },
        .finished = [](void* data, ext_session_lock_v1*) {
            // Not from within a listener, as this deletes windows.
            QMetaObject::invokeMethod(static_cast<SessionLocker*>(data), [self = static_cast<SessionLocker*>(data)] {
                if (!self->m_lock)
                    return;
                self->DeleteWidgets();
                auto* lock = std::exchange(self->m_lock, nullptr);
                if (self->m_locked)
                    ext_session_lock_v1_unlock_and_destroy(lock);
                else
                    ext_session_lock_v1_destroy(lock);
                wl_display_flush(Wayland()->display());
                Q_EMIT self->Refused(); }, Qt::QueuedConnection); },
    };
    ext_session_lock_v1_add_listener(m_lock, &listener, this);
    for (auto* screen : QGuiApplication::screens())
        AddScreen(screen);
    wl_display_flush(Wayland()->display());
}

void SessionLocker::Unlock()
{
    if (!m_lock || !m_locked)
        return;
    // The lock goes first, or the screens would be black for a moment.
    ext_session_lock_v1_unlock_and_destroy(std::exchange(m_lock, nullptr));
    m_locked = false;
    wl_display_flush(Wayland()->display());
    DeleteWidgets();
}

void SessionLocker::AddScreen(QScreen* screen)
{
    // Qt has a placeholder while there is no real screen.
    if (m_widgets.contains(screen) || !screen->handle() || screen->name().isEmpty())
        return;
    auto* widget = m_create(screen);
    if (!widget) {
        m_leavesBlack = true;
        return;
    }
    widget->setScreen(screen);
    widget->setGeometry(screen->geometry());
    if (!MakeLockSurface(*widget, m_lock, *screen)) {
        delete widget;
        return;
    }
    m_widgets.insert(screen, widget);
    widget->show();
}

void SessionLocker::RemoveScreen(QScreen* screen) { delete m_widgets.take(screen); }

// All anew, as only `create` knows which screens it wants.
void SessionLocker::ChangeMainScreen()
{
    if (!m_lock || !m_leavesBlack)
        return;
    auto* main = MainScreen::Instance().Get();
    if (!main || m_widgets.contains(main))
        return;
    DeleteWidgets();
    for (auto* screen : QGuiApplication::screens())
        AddScreen(screen);
    wl_display_flush(Wayland()->display());
}

void SessionLocker::DeleteWidgets()
{
    for (auto* widget : std::exchange(m_widgets, {}))
        delete widget;
}

IdleWatcher::IdleWatcher(int seconds, QObject* parent)
    : QObject(parent)
    , m_notifier(static_cast<ext_idle_notifier_v1*>(BindGlobal(&ext_idle_notifier_v1_interface, 1)))
{
    if (!m_notifier || !Wayland()->seat())
        return;
    m_notification = ext_idle_notifier_v1_get_idle_notification(m_notifier, std::uint32_t(seconds) * 1000, Wayland()->seat());
    static ext_idle_notification_v1_listener const listener = {
        .idled = [](void* data, ext_idle_notification_v1*) { Q_EMIT static_cast<IdleWatcher*>(data)->Idle(); },
        .resumed = [](void* data, ext_idle_notification_v1*) { Q_EMIT static_cast<IdleWatcher*>(data)->Active(); },
    };
    ext_idle_notification_v1_add_listener(m_notification, &listener, this);
    wl_display_flush(Wayland()->display());
}

IdleWatcher::~IdleWatcher()
{
    if (m_notification)
        ext_idle_notification_v1_destroy(m_notification);
    if (m_notifier)
        ext_idle_notifier_v1_destroy(m_notifier);
}

}
