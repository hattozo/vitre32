// SPDX-License-Identifier: BSD-2-Clause
#include "ShellClient.h"

#include <LibVitreCore/Policy.h>

#include "Global.h"
#include "LayerShell.h"
#include "ShellListener.h"

#include <QEventLoop>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QPixmap>
#include <QPointer>
#include <QTimer>
#include <QWidget>
#include <QWindow>

#include <algorithm>
#include <string_view>
#include <utility>

namespace Vitre {

static QNativeInterface::QWaylandApplication* Wayland()
{
    return qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>();
}

static void Flush()
{
    if (auto* wayland = Wayland())
        wl_display_flush(wayland->display());
}

namespace {

static std::uint32_t s_effects = 0;
static QList<std::pair<QPointer<QObject>, std::function<void()>>> s_whenDark;

static QList<std::pair<QPointer<QWidget>, std::function<void(QPoint)>>> s_followed;
static QList<QRect> s_areas; // of FindWindows()
static std::function<void()> s_areasDone;

static void IsDark()
{
    for (auto const& [context, then] : std::exchange(s_whenDark, {})) {
        if (context)
            then();
    }
}

static vitre_shell_v1* Shell()
{
    static auto* const shell = [] {
        auto* bound = static_cast<vitre_shell_v1*>(BindGlobal(&vitre_shell_v1_interface, 22, [](void* object) {
            static auto const listener = [] {
                auto l = EmptyShellListener();
                l.effects = [](void*, vitre_shell_v1*, std::uint32_t effects) { s_effects = effects; };
                l.window_area = [](void*, vitre_shell_v1*, std::int32_t x, std::int32_t y, std::int32_t width, std::int32_t height) { s_areas << QRect(x, y, width, height); };
                l.window_areas_done = [](void*, vitre_shell_v1*) {
                    if (s_areasDone)
                        s_areasDone();
                };
                l.window_place = [](void*, vitre_shell_v1*, wl_surface* surface, std::int32_t x, std::int32_t y) {
                    for (auto const& [window, moved] : s_followed) {
                        if (window && surface && WaylandSurface(*window) == surface)
                            moved({ x, y });
                    }
                };
                l.curtain_closed = [](void*, vitre_shell_v1*) { QMetaObject::invokeMethod(qApp, IsDark, Qt::QueuedConnection); };
                return l;
            }();
            vitre_shell_v1_add_listener(static_cast<vitre_shell_v1*>(object), &listener, nullptr);
        }));
        return bound;
    }();
    return shell;
}

// Tells the compositor when the window has a surface but no content yet, as it
// is too late once it is visible. That is when Qt wants to paint it first.
class SurfaceMarker final : public QObject {
public:
    using Request = std::function<void(vitre_shell_v1*, wl_surface*)>;
    SurfaceMarker(QWidget& window, Request request)
        : QObject(&window)
        , m_window(window)
        , m_request(std::move(request))
    {
        window.installEventFilter(this);
    }

protected:
    bool eventFilter(QObject* object, QEvent* event) override
    {
        if (object == &m_window && event->type() == QEvent::Show) {
            m_isPending = true;
            if (auto* handle = m_window.windowHandle())
                handle->installEventFilter(this); // harmless to repeat
        } else if (object != &m_window && event->type() == QEvent::Expose && m_isPending) {
            Mark();
        }
        return false;
    }

private:
    void Mark()
    {
        auto* surface = WaylandSurface(m_window);
        if (!surface)
            return; // not on Wayland, or hidden again
        m_isPending = false;
        auto* shell = Shell();
        if (!shell || vitre_shell_v1_get_version(shell) < VITRE_SHELL_V1_PLACE_IN_CORNER_SINCE_VERSION)
            return;
        m_request(shell, surface);
        Flush();
    }

    QWidget& m_window;
    Request m_request;
    bool m_isPending { false };
};

}

void MarkAsDialog(QWidget& window) { new SurfaceMarker(window, vitre_shell_v1_mark_dialog); }

static void SendProgram(QWidget const& window)
{
    auto const id = window.property("vitreProgram").toString().toUtf8();
    auto* toplevel = WaylandToplevel(window);
    static constexpr std::uint32_t setAppId = 3; // the number of this request of xdg_toplevel
    if (toplevel && !id.isEmpty())
        wl_proxy_marshal(toplevel, setAppId, id.constData());
    Flush();
}

void SetWindowProgram(QWidget& window, QString const& id)
{
    bool const isFirst = !window.property("vitreProgram").isValid();
    window.setProperty("vitreProgram", id);
    if (isFirst)
        WhenItHasASurface(window, [&window] { SendProgram(window); });
    if (window.isVisible())
        SendProgram(window);
}

void PlaceInCorner(QWidget& window) { new SurfaceMarker(window, vitre_shell_v1_place_in_corner); }

void FollowPlace(QWidget& window, std::optional<QPoint> place, std::function<void(QPoint)> moved)
{
    erase_if(s_followed, [](auto const& one) { return !one.first; });
    s_followed.emplace_back(&window, std::move(moved));
    new SurfaceMarker(window, [place](vitre_shell_v1* shell, wl_surface* surface) {
        if (vitre_shell_v1_get_version(shell) >= VITRE_SHELL_V1_FOLLOW_PLACE_SINCE_VERSION)
            vitre_shell_v1_follow_place(shell, surface, place.has_value(), place ? place->x() : 0, place ? place->y() : 0);
    });
}

void StayAbove(QWidget& window, bool isWanted)
{
    auto* surface = WaylandSurface(window);
    auto* shell = surface ? Shell() : nullptr;
    if (!shell || vitre_shell_v1_get_version(shell) < VITRE_SHELL_V1_STAY_ABOVE_SINCE_VERSION)
        return;
    vitre_shell_v1_stay_above(shell, surface, isWanted);
    Flush();
}

QList<QRect> FindWindows()
{
    auto* shell = Shell();
    if (!shell || vitre_shell_v1_get_version(shell) < VITRE_SHELL_V1_FIND_WINDOWS_SINCE_VERSION)
        return {};
    s_areas.clear();
    QEventLoop loop;
    s_areasDone = [&loop] { loop.quit(); };
    QTimer::singleShot(1000, &loop, &QEventLoop::quit);
    vitre_shell_v1_find_windows(shell);
    Flush();
    loop.exec(QEventLoop::ExcludeUserInputEvents);
    s_areasDone = {};
    return s_areas;
}

void PlaceByTray(QWidget& window)
{
    new SurfaceMarker(window, [](vitre_shell_v1* shell, wl_surface* surface) {
        if (vitre_shell_v1_get_version(shell) >= VITRE_SHELL_V1_PLACE_BY_TRAY_SINCE_VERSION)
            vitre_shell_v1_place_by_tray(shell, surface);
    });
}

void SetPopupChoice(QWidget& popup, QRect const& item)
{
    auto* surface = WaylandSurface(popup);
    auto* shell = surface ? Shell() : nullptr;
    if (!shell || vitre_shell_v1_get_version(shell) < VITRE_SHELL_V1_SET_POPUP_CHOICE_SINCE_VERSION)
        return;
    vitre_shell_v1_set_popup_choice(shell, surface, item.x(), item.y(), item.width(), item.height());
    Flush();
}

void SetPopupEffect(QWidget& popup, PopupEffect effect)
{
    if (effect == PopupEffect::Rise)
        new SurfaceMarker(popup, [](vitre_shell_v1* shell, wl_surface* surface) { vitre_shell_v1_set_popup_effect(shell, surface, vitre_shell_v1_get_version(shell) >= VITRE_SHELL_V1_PEEK_SINCE_VERSION ? VITRE_SHELL_V1_POPUP_EFFECT_RISE : VITRE_SHELL_V1_POPUP_EFFECT_NONE); });
    else if (effect == PopupEffect::Dropdown)
        new SurfaceMarker(popup, [](vitre_shell_v1* shell, wl_surface* surface) { vitre_shell_v1_set_popup_effect(shell, surface, VITRE_SHELL_V1_POPUP_EFFECT_DROPDOWN); });
    else
        new SurfaceMarker(popup, [](vitre_shell_v1* shell, wl_surface* surface) { vitre_shell_v1_set_popup_effect(shell, surface, VITRE_SHELL_V1_POPUP_EFFECT_NONE); });
}

bool CanHaveGlass() { return Shell() && s_effects & VITRE_SHELL_V1_EFFECTS_GLASS; }
bool CanExtendGlass() { return Shell() && s_effects & VITRE_SHELL_V1_EFFECTS_GLASS_IN_WINDOWS; }
bool CanHaveThumbnails() { return Shell() && s_effects & VITRE_SHELL_V1_EFFECTS_THUMBNAILS; }

void SetGlass(QWidget const& window, GlassKind kind, QRect const& area, int corner, bool hasLowerCorners)
{
    // The compositor ignores it if there is none, but then the popup still has no
    // shadow of a menu.
    auto* surface = Shell() && vitre_shell_v1_get_version(Shell()) >= VITRE_SHELL_V1_SET_GLASS_SINCE_VERSION ? WaylandSurface(window) : nullptr;
    if (!surface)
        return;
    vitre_shell_v1_set_glass(Shell(), surface, std::uint32_t(kind), area.x(), area.y(), area.width(), area.height(), std::uint32_t(corner), hasLowerCorners);
    Flush();
}

void WhenItHasASurface(QWidget& window, std::function<void()> set)
{
    new SurfaceMarker(window, [set = std::move(set)](vitre_shell_v1*, wl_surface*) { set(); });
}

void ShowThumbnail(QWidget const& window, ShellWindow const* shown, QRect const& area)
{
    auto* surface = CanHaveThumbnails() ? WaylandSurface(window) : nullptr;
    if (!surface)
        return;
    vitre_shell_v1_show_thumbnail(Shell(), surface, shown ? shown->m_handle : nullptr, area.x(), area.y(), area.width(), area.height());
    Flush();
}

void ShowThumbnails(QWidget const& window, QList<Shown> const& shown)
{
    ShowThumbnail(window, nullptr, {});
    auto* surface = CanHaveThumbnails() ? WaylandSurface(window) : nullptr;
    if (!surface || vitre_shell_v1_get_version(Shell()) < VITRE_SHELL_V1_ADD_THUMBNAIL_SINCE_VERSION)
        return;
    bool const canBeFaint = vitre_shell_v1_get_version(Shell()) >= VITRE_SHELL_V1_ADD_FAINT_THUMBNAIL_SINCE_VERSION;
    for (auto const& [each, area, opacity] : shown) {
        if (opacity < 1 && canBeFaint)
            vitre_shell_v1_add_faint_thumbnail(Shell(), surface, each->m_handle, area.x(), area.y(), area.width(), area.height(), std::uint32_t(std::clamp(opacity, 0.0, 1.0) * 255 + 0.5));
        else
            vitre_shell_v1_add_thumbnail(Shell(), surface, each->m_handle, area.x(), area.y(), area.width(), area.height());
    }
    Flush();
}

void ShellWindow::AskForSize()
{
    if (auto* shell = m_client.m_shell; shell && vitre_shell_v1_get_version(shell) >= VITRE_SHELL_V1_GET_TOPLEVEL_SIZE_SINCE_VERSION)
        vitre_shell_v1_get_toplevel_size(shell, m_handle);
    Flush();
}

ShellWindow::ShellWindow(ShellClient& client, zwlr_foreign_toplevel_handle_v1* handle)
    : QObject(&client)
    , m_client(client)
    , m_handle(handle)
{
    static zwlr_foreign_toplevel_handle_v1_listener const listener = {
        .title = [](void* data, zwlr_foreign_toplevel_handle_v1*, char const* title) { static_cast<ShellWindow*>(data)->m_title = QString::fromUtf8(title); },
        .app_id = [](void* data, zwlr_foreign_toplevel_handle_v1*, char const* id) { static_cast<ShellWindow*>(data)->m_appId = QString::fromUtf8(id); },
        .output_enter = [](void*, zwlr_foreign_toplevel_handle_v1*, wl_output*) {},
        .output_leave = [](void*, zwlr_foreign_toplevel_handle_v1*, wl_output*) {},
        .state = [](void* data, zwlr_foreign_toplevel_handle_v1*, wl_array* array) {
            auto* self = static_cast<ShellWindow*>(data);
            auto const* first = static_cast<std::uint32_t const*>(array->data);
            auto const* last = first + array->size / sizeof(std::uint32_t);
            auto const has = [&](std::uint32_t state) { return std::find(first, last, state) != last; };
            self->m_active = has(ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_ACTIVATED);
            self->m_minimized = has(ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_MINIMIZED);
            self->m_maximized = has(ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_MAXIMIZED);
        },
        .done = [](void* data, zwlr_foreign_toplevel_handle_v1*) {
            auto* self = static_cast<ShellWindow*>(data);
            if (!self->m_announced) {
                self->m_announced = true;
                self->m_client.m_windows.append(self);
                if (auto* shell = self->m_client.m_shell; shell && vitre_shell_v1_get_version(shell) >= VITRE_SHELL_V1_GET_TOPLEVEL_STATE_SINCE_VERSION)
                    vitre_shell_v1_get_toplevel_state(shell, self->m_handle);
                if (auto* shell = self->m_client.m_shell; shell && vitre_shell_v1_get_version(shell) >= VITRE_SHELL_V1_GET_TOPLEVEL_ICON_SINCE_VERSION)
                    vitre_shell_v1_get_toplevel_icon(shell, self->m_handle);
                Q_EMIT self->m_client.WindowAdded(self);
            }
            Q_EMIT self->Changed();
        },
        .closed = [](void* data, zwlr_foreign_toplevel_handle_v1*) {
            auto* self = static_cast<ShellWindow*>(data);
            if (self->m_client.m_windows.removeOne(self))
                Q_EMIT self->m_client.WindowRemoved(self);
            self->deleteLater();
        },
        .parent = [](void*, zwlr_foreign_toplevel_handle_v1*, zwlr_foreign_toplevel_handle_v1*) {},
    };
    zwlr_foreign_toplevel_handle_v1_add_listener(handle, &listener, this);
}

ShellWindow::~ShellWindow() { zwlr_foreign_toplevel_handle_v1_destroy(m_handle); }

void ShellWindow::SetButton(QWidget const& button) { SetButton(button, button.rect()); }

void ShellWindow::SetButton(QWidget const& button, QRect const& part)
{
    auto* surface = WaylandSurface(*button.window());
    if (!surface)
        return;
    QRect const area(button.mapTo(button.window(), part.topLeft()), part.size());
    // The compositor ends the connection for a negative size, which there can be
    // while a taskbar turns to another edge.
    if (area == m_buttonArea || area.width() < 0 || area.height() < 0)
        return;
    m_buttonArea = area;
    zwlr_foreign_toplevel_handle_v1_set_rectangle(m_handle, surface, area.x(), area.y(), area.width(), area.height());
    Flush();
}

void ShellWindow::Activate()
{
    if (auto* wayland = Wayland(); wayland && wayland->seat())
        zwlr_foreign_toplevel_handle_v1_activate(m_handle, wayland->seat());
    Flush();
}

void ShellWindow::SetMinimized(bool minimized)
{
    minimized ? zwlr_foreign_toplevel_handle_v1_set_minimized(m_handle) : zwlr_foreign_toplevel_handle_v1_unset_minimized(m_handle);
    Flush();
}

void ShellWindow::SetMaximized(bool maximized)
{
    maximized ? zwlr_foreign_toplevel_handle_v1_set_maximized(m_handle) : zwlr_foreign_toplevel_handle_v1_unset_maximized(m_handle);
    Flush();
}

void ShellWindow::Close()
{
    zwlr_foreign_toplevel_handle_v1_close(m_handle);
    Flush();
}

void ShellWindow::MoveToWorkspace(int workspace)
{
    if (m_client.m_shell)
        vitre_shell_v1_set_toplevel_workspace(m_client.m_shell, m_handle, std::uint32_t(workspace));
    Flush();
}

void ShellWindow::SetAlwaysOnTop(bool onTop)
{
    if (auto* shell = m_client.m_shell; shell && vitre_shell_v1_get_version(shell) >= VITRE_SHELL_V1_SET_TOPLEVEL_ALWAYS_ON_TOP_SINCE_VERSION)
        vitre_shell_v1_set_toplevel_always_on_top(shell, m_handle, onTop);
    Flush();
}

void ShellWindow::Kill()
{
    if (auto* shell = m_client.m_shell; shell && vitre_shell_v1_get_version(shell) >= VITRE_SHELL_V1_KILL_TOPLEVEL_SINCE_VERSION)
        vitre_shell_v1_kill_toplevel(shell, m_handle);
    Flush();
}

void ShellWindow::Check()
{
    if (auto* shell = m_client.m_shell; shell && vitre_shell_v1_get_version(shell) >= VITRE_SHELL_V1_CHECK_TOPLEVEL_SINCE_VERSION)
        vitre_shell_v1_check_toplevel(shell, m_handle);
    Flush();
}

void ShellWindow::Move()
{
    if (auto* shell = m_client.m_shell; shell && vitre_shell_v1_get_version(shell) >= VITRE_SHELL_V1_MOVE_TOPLEVEL_SINCE_VERSION)
        vitre_shell_v1_move_toplevel(shell, m_handle);
    Flush();
}

void ShellClient::GrabKey(int id, std::uint32_t modifiers, std::uint32_t keysym)
{
    if (m_shell && vitre_shell_v1_get_version(m_shell) >= VITRE_SHELL_V1_GRAB_KEY_SINCE_VERSION)
        vitre_shell_v1_grab_key(m_shell, std::uint32_t(id), modifiers, keysym);
    Flush();
}

void ShellClient::UngrabKey(int id)
{
    if (m_shell && vitre_shell_v1_get_version(m_shell) >= VITRE_SHELL_V1_UNGRAB_KEY_SINCE_VERSION)
        vitre_shell_v1_ungrab_key(m_shell, std::uint32_t(id));
    Flush();
}

void SetEnding(Ending ending)
{
    if (auto* shell = Shell(); shell && vitre_shell_v1_get_version(shell) >= VITRE_SHELL_V1_SET_ENDING_SINCE_VERSION)
        vitre_shell_v1_set_ending(shell, std::uint32_t(ending));
    Flush();
}

void CloseCurtain(QObject* context, std::function<void()> then)
{
    auto* shell = Shell();
    if (!shell || vitre_shell_v1_get_version(shell) < VITRE_SHELL_V1_SET_CURTAIN_SINCE_VERSION) {
        QMetaObject::invokeMethod(context, std::move(then), Qt::QueuedConnection);
        return;
    }
    s_whenDark.append({ context, std::move(then) });
    vitre_shell_v1_set_curtain(shell, 1);
    Flush();
    // What is to happen then may be locking the screen, which must not depend on
    // the effect.
    QTimer::singleShot(2000, qApp, IsDark);
}

void OpenCurtain()
{
    if (auto* shell = Shell(); shell && vitre_shell_v1_get_version(shell) >= VITRE_SHELL_V1_SET_CURTAIN_SINCE_VERSION)
        vitre_shell_v1_set_curtain(shell, 0);
    Flush();
}

void BeginWithoutCurtain()
{
    if (auto* shell = Shell(); shell && vitre_shell_v1_get_version(shell) >= VITRE_SHELL_V1_PLACE_BY_TRAY_SINCE_VERSION)
        vitre_shell_v1_set_curtain(shell, 2);
    Flush();
}

ShellClient::ShellClient(QObject* parent)
    : QObject(parent)
{
    auto* wayland = Wayland();
    if (!wayland)
        return;
    // Everything stays on the queue that Qt itself handles in its event loop.
    m_registry = wl_display_get_registry(wayland->display());
    static wl_registry_listener const listener = {
        .global = [](void* data, wl_registry* registry, std::uint32_t name, char const* type, std::uint32_t version) {
            auto* self = static_cast<ShellClient*>(data);
            std::string_view const interface(type);
            if (interface == vitre_shell_v1_interface.name) {
                self->m_shell = static_cast<vitre_shell_v1*>(wl_registry_bind(registry, name, &vitre_shell_v1_interface, std::min(version, 22u)));
                static auto const shellListener = [] {
                    auto l = EmptyShellListener();
                    l.workspace_count = [](void* d, vitre_shell_v1*, std::uint32_t count) {
                        static_cast<ShellClient*>(d)->m_workspaceCount = int(count);
                        Q_EMIT static_cast<ShellClient*>(d)->WorkspacesChanged();
                    };
                    l.current_workspace = [](void* d, vitre_shell_v1*, std::uint32_t index) {
                        static_cast<ShellClient*>(d)->m_workspace = int(index);
                        Q_EMIT static_cast<ShellClient*>(d)->WorkspacesChanged();
                    };
                    l.workspace_grid = [](void* d, vitre_shell_v1*, std::uint32_t, std::uint32_t columns) { static_cast<ShellClient*>(d)->m_workspaceColumns = int(columns); };
                    l.system_menu_requested = [](void* d, vitre_shell_v1*) { Q_EMIT static_cast<ShellClient*>(d)->SystemMenuRequested(); };
                    l.volume_key = [](void* d, vitre_shell_v1*, std::uint32_t key) {
                        Q_EMIT static_cast<ShellClient*>(d)->VolumeKeyPressed(key == VITRE_SHELL_V1_VOLUME_KEY_UP ? 1 : key == VITRE_SHELL_V1_VOLUME_KEY_DOWN ? -1 : 0);
                    };
                    l.shortcut_pressed = [](void* d, vitre_shell_v1*, std::uint32_t shortcut) { Q_EMIT static_cast<ShellClient*>(d)->ShortcutPressed(Shortcut(shortcut)); };
                    l.logging_out = [](void* d, vitre_shell_v1*) { Q_EMIT static_cast<ShellClient*>(d)->LoggingOut(); };
                    l.staying = [](void* d, vitre_shell_v1*) { Q_EMIT static_cast<ShellClient*>(d)->Staying(); };
                    l.lock_requested = [](void* d, vitre_shell_v1*) { Q_EMIT static_cast<ShellClient*>(d)->LockRequested(); };
                    l.screenshot_requested = [](void* d, vitre_shell_v1*, std::uint32_t kind) { Q_EMIT static_cast<ShellClient*>(d)->ScreenshotRequested(int(kind)); };
                    l.toplevel_state = [](void* d, vitre_shell_v1*, zwlr_foreign_toplevel_handle_v1* handle, std::uint32_t onTop) {
                        for (auto* window : static_cast<ShellClient*>(d)->m_windows) {
                            if (window->m_handle == handle) {
                                window->m_onTop = onTop & 1;
                                window->m_isDialog = onTop & 2;
                            }
                        }
                    };
                    l.toplevel_attention = [](void* d, vitre_shell_v1*, zwlr_foreign_toplevel_handle_v1* handle, std::uint32_t wanted) {
                        for (auto* window : QList(static_cast<ShellClient*>(d)->m_windows)) {
                            if (window->m_handle != handle)
                                continue;
                            wanted ? window->m_attention.start() : window->m_attention.invalidate();
                            Q_EMIT window->Changed();
                        }
                    };
                    l.toplevel_icon = [](void* d, vitre_shell_v1*, zwlr_foreign_toplevel_handle_v1* handle, std::uint32_t first, std::uint32_t width, std::uint32_t height, std::int32_t descriptor) {
                        QFile file;
                        if (!file.open(descriptor, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle) || width > 256 || height > 256)
                            return;
                        file.seek(0);
                        auto const pixels = file.read(qint64(width) * height * 4);
                        if (pixels.isEmpty() || pixels.size() != qint64(width) * height * 4)
                            return;
                        QImage const picture(reinterpret_cast<uchar const*>(pixels.constData()), int(width), int(height), int(width) * 4, QImage::Format_ARGB32_Premultiplied);
                        for (auto* window : QList(static_cast<ShellClient*>(d)->m_windows)) {
                            if (window->m_handle != handle)
                                continue;
                            if (first)
                                window->m_icon = {};
                            window->m_icon.addPixmap(QPixmap::fromImage(picture.copy()));
                            Q_EMIT window->Changed();
                        }
                    };
                    l.toplevel_hangs = [](void* d, vitre_shell_v1*, zwlr_foreign_toplevel_handle_v1* handle) {
                        for (auto* window : QList(static_cast<ShellClient*>(d)->m_windows)) {
                            if (window->m_handle == handle)
                                Q_EMIT window->Hangs();
                        }
                    };
                    l.toplevel_status = [](void* d, vitre_shell_v1*, zwlr_foreign_toplevel_handle_v1* handle, std::uint32_t process, std::uint32_t responding) {
                        for (auto* window : QList(static_cast<ShellClient*>(d)->m_windows)) {
                            if (window->m_handle != handle || (window->m_process == int(process) && window->m_responding == bool(responding)))
                                continue;
                            window->m_process = int(process);
                            window->m_responding = responding;
                            Q_EMIT window->StatusChanged();
                        }
                    };
                    l.toplevel_size = [](void* d, vitre_shell_v1*, zwlr_foreign_toplevel_handle_v1* handle, std::uint32_t width, std::uint32_t height) {
                        for (auto* window : QList(static_cast<ShellClient*>(d)->m_windows)) {
                            if (window->m_handle == handle)
                                Q_EMIT window->SizeKnown(QSize(int(width), int(height)));
                        }
                    };
                    l.grabbed_key = [](void* d, vitre_shell_v1*, std::uint32_t id, std::uint32_t pressed, std::uint32_t time) { Q_EMIT static_cast<ShellClient*>(d)->KeyChanged(int(id), pressed, time); };
                    return l;
                }();
                vitre_shell_v1_add_listener(self->m_shell, &shellListener, self);
            } else if (interface == zwlr_foreign_toplevel_manager_v1_interface.name) {
                self->m_manager = static_cast<zwlr_foreign_toplevel_manager_v1*>(
                    wl_registry_bind(registry, name, &zwlr_foreign_toplevel_manager_v1_interface, std::min(version, 3u)));
                static zwlr_foreign_toplevel_manager_v1_listener const managerListener = {
                    .toplevel = [](void* d, zwlr_foreign_toplevel_manager_v1*, zwlr_foreign_toplevel_handle_v1* handle) {
                        if (d)
                            static_cast<ShellClient*>(d)->AddWindow(handle);
                        else
                            zwlr_foreign_toplevel_handle_v1_destroy(handle);
                    },
                    .finished = [](void* d, zwlr_foreign_toplevel_manager_v1* manager) {
                        zwlr_foreign_toplevel_manager_v1_destroy(manager);
                        if (d)
                            static_cast<ShellClient*>(d)->m_manager = nullptr;
                    },
                };
                zwlr_foreign_toplevel_manager_v1_add_listener(self->m_manager, &managerListener, self);
            }
        },
        .global_remove = [](void*, wl_registry*, std::uint32_t) {},
    };
    wl_registry_add_listener(m_registry, &listener, this);
    wl_display_roundtrip(wayland->display());
}

ShellClient::~ShellClient()
{
    // While the connection still exists.
    for (auto* window : findChildren<ShellWindow*>(Qt::FindDirectChildrenOnly))
        delete window;
    if (m_manager) {
        // It announces windows until it is told to stop. Destroying it earlier
        // would lose their object numbers, which breaks the connection.
        wl_proxy_set_user_data(reinterpret_cast<wl_proxy*>(m_manager), nullptr);
        zwlr_foreign_toplevel_manager_v1_stop(m_manager);
    }
    if (m_shell)
        vitre_shell_v1_destroy(m_shell);
    if (m_registry)
        wl_registry_destroy(m_registry);
    Flush();
}

void ShellClient::AddWindow(zwlr_foreign_toplevel_handle_v1* handle) { new ShellWindow(*this, handle); }

void ShellClient::SwitchWorkspace(int index)
{
    if (m_shell)
        vitre_shell_v1_switch_workspace(m_shell, std::uint32_t(index));
    Flush();
}

void ShellClient::ReloadTheme()
{
    if (m_shell)
        vitre_shell_v1_reload_theme(m_shell);
    Flush();
}

void ShellClient::LogOut()
{
    if (m_shell)
        vitre_shell_v1_log_out(m_shell);
    Flush();
}

void ShellClient::ArrangeWindows(Arrangement arrangement)
{
    if (m_shell && vitre_shell_v1_get_version(m_shell) >= VITRE_SHELL_V1_ARRANGE_WINDOWS_SINCE_VERSION)
        vitre_shell_v1_arrange_windows(m_shell, std::uint32_t(arrangement));
    Flush();
}

void ShellClient::ToggleShowDesktop()
{
    if (m_shell && vitre_shell_v1_get_version(m_shell) >= VITRE_SHELL_V1_TOGGLE_SHOW_DESKTOP_SINCE_VERSION)
        vitre_shell_v1_toggle_show_desktop(m_shell);
    Flush();
}

void ShellClient::StartPeek(ShellWindow const* window)
{
    if (m_shell && vitre_shell_v1_get_version(m_shell) >= VITRE_SHELL_V1_PEEK_SINCE_VERSION)
        vitre_shell_v1_peek(m_shell, window ? window->m_handle : nullptr);
    Flush();
}

void ShellClient::StopPeek()
{
    if (m_shell && vitre_shell_v1_get_version(m_shell) >= VITRE_SHELL_V1_STOP_PEEK_SINCE_VERSION)
        vitre_shell_v1_stop_peek(m_shell);
    Flush();
}

void ShellClient::KeepAwake(bool isWanted)
{
    if (m_shell && vitre_shell_v1_get_version(m_shell) >= VITRE_SHELL_V1_KEEP_AWAKE_SINCE_VERSION)
        vitre_shell_v1_keep_awake(m_shell, isWanted);
    Flush();
}

void ShellClient::SetPowerSource(bool onBattery)
{
    if (m_shell && vitre_shell_v1_get_version(m_shell) >= VITRE_SHELL_V1_SET_POWER_SOURCE_SINCE_VERSION)
        vitre_shell_v1_set_power_source(m_shell, onBattery);
    Flush();
}

bool ShellClient::SetMagnification(int percent)
{
    if (!m_shell || vitre_shell_v1_get_version(m_shell) < VITRE_SHELL_V1_SET_MAGNIFICATION_SINCE_VERSION)
        return false;
    vitre_shell_v1_set_magnification(m_shell, std::uint32_t(percent));
    Flush();
    return true;
}

void ShellClient::Lock()
{
    if (Policy::IsEnabled("NoLock"))
        return;
    if (m_shell && vitre_shell_v1_get_version(m_shell) >= VITRE_SHELL_V1_LOCK_SINCE_VERSION)
        vitre_shell_v1_lock(m_shell);
    Flush();
}

}
