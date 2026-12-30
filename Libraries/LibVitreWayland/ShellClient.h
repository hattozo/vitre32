// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QElapsedTimer>
#include <QIcon>
#include <QList>
#include <QObject>
#include <QRect>
#include <QSize>
#include <QString>

#include <functional>

class QWidget;
struct vitre_shell_v1;
struct wl_registry;
struct zwlr_foreign_toplevel_handle_v1;
struct zwlr_foreign_toplevel_manager_v1;

namespace Vitre {

class ShellClient;

class ShellWindow;
// A live picture of a window, which may be translucent
struct Shown {
    ShellWindow const* window;
    QRect area;
    double opacity { 1 };
};

// Another program's window.
class ShellWindow final : public QObject {
    Q_OBJECT
public:
    ~ShellWindow() override;

    QString Title() const { return m_title; }
    QString AppId() const { return m_appId; }
    // Its own, which only windows of X11 have. That of its program is usually better.
    QIcon Icon() const { return m_icon; }
    bool IsDialog() const { return m_isDialog; } // belongs to another window
    bool IsActive() const { return m_active; }
    bool IsMinimized() const { return m_minimized; }
    bool IsMaximized() const { return m_maximized; }
    bool IsAlwaysOnTop() const { return m_onTop; }
    // How long its program has wanted the user to look at it, in milliseconds, or -1
    qint64 AttentionTime() const { return m_attention.isValid() ? m_attention.elapsed() : -1; }

    void Activate();
    void SetMinimized(bool);
    void SetMaximized(bool);
    void Close();
    void Kill(); // its program, at once
    // Asks how its program is doing. StatusChanged() tells of anything new.
    void Check();
    int ProcessId() const { return m_process; } // 0 until then
    bool IsResponding() const { return m_responding; }
    void MoveToWorkspace(int);
    void SetAlwaysOnTop(bool);
    void Move(); // with the pointer, until the user clicks
    // Where the window goes when it is minimized. Only once it is shown.
    void SetButton(QWidget const&);
    void SetButton(QWidget const&, QRect const& area); // only a part of it
    // The size of its content. SizeKnown() has the answer.
    void AskForSize();

Q_SIGNALS:
    void Changed();
    void StatusChanged();
    void SizeKnown(QSize);
    void Hangs(); // and the user wants to close it

private:
    friend class ShellClient;
    friend void ShowThumbnails(QWidget const&, QList<Shown> const&);
    friend void ShowThumbnail(QWidget const&, ShellWindow const*, QRect const&);
    ShellWindow(ShellClient&, zwlr_foreign_toplevel_handle_v1*);

    ShellClient& m_client;
    zwlr_foreign_toplevel_handle_v1* m_handle;
    QString m_title;
    QString m_appId;
    QIcon m_icon;
    QRect m_buttonArea;
    bool m_isDialog { false };
    bool m_active { false };
    bool m_minimized { false };
    bool m_maximized { false };
    bool m_onTop { false };
    QElapsedTimer m_attention;
    bool m_announced { false };
    int m_process { 0 };
    bool m_responding { true };
};

// Gives a window without a parent the titlebar of a dialog, with nothing but the
// button that closes it. Call it before showing the window.
void MarkAsDialog(QWidget&);
// For popups that are no menus: they come and go at once, or slide open.
// Those of the taskbar in Windows 7 rise a bit while they fade in.
enum class PopupEffect { None, Dropdown, Rise };
void SetPopupEffect(QWidget&, PopupEffect);
// The item of a menu that was chosen fades out. Call it right before the menu
// closes.
void SetPopupChoice(QWidget&, QRect const& item);
// Which program the window belongs to, by the id of its .desktop file without the
// ending, if that is not the one of the process.
void SetWindowProgram(QWidget&, QString const& id);
// Above the start button, where Windows has Run. Call it before it is shown.
void PlaceInCorner(QWidget&);
// Before it is shown: opens it with its content there, and tells where it goes from then on.
void FollowPlace(QWidget&, std::optional<QPoint>, std::function<void(QPoint)> moved);
void PlaceByTray(QWidget&); // at the lower right, as the volume mixer since Windows Vista
// Above all other windows and the panels, for one that is shown. Only for programs of Vitre32.
void StayAbove(QWidget&, bool);
// Where all windows and panels are that can be seen, from the front, but not those of this
// program. Runs the event loop until the compositor has answered.
QList<QRect> FindWindows();

// Glass behind a part of a panel or popup, which has to be translucent there. Not
// before it is shown. Nothing without CanHaveGlass(), and an empty place takes it
// away.
enum class GlassKind { Shell, Window, InactiveWindow };
bool CanHaveGlass();
// Whether it can also go on from the title into an ordinary window, down to the
// height of the place. The window then has no title.
bool CanExtendGlass();
void SetGlass(QWidget const&, GlassKind, QRect const&, int corner = 0, bool hasLowerCorners = false);
// The same from the first picture on: `set` is called as soon as there is a surface.
void WhenItHasASurface(QWidget&, std::function<void()> set);
// A live picture of a window on a popup; null takes it away.
bool CanHaveThumbnails();
void ShowThumbnail(QWidget const&, ShellWindow const*, QRect const&);
// Several, each in its place
void ShowThumbnails(QWidget const&, QList<Shown> const&);

// How far the end of the session is: only the wallpaper is left, or the picture
// doesn't change any more, until something else has the screen.
enum class Ending { None, Hidden, Frozen };
void SetEnding(Ending);

// Turns all screens dark as Windows Vista does between two of its screens, and
// then calls `then`, unless `context` is gone. Without that effect it comes at once.
void CloseCurtain(QObject* context, std::function<void()> then);
void OpenCurtain();
void BeginWithoutCurtain(); // the first picture of this session appears at once

// The compositor's windows and workspaces, for the taskbar.
class ShellClient final : public QObject {
    Q_OBJECT
public:
    explicit ShellClient(QObject* parent = nullptr);
    ~ShellClient() override;

    bool IsAvailable() const { return m_shell; }
    QList<ShellWindow*> const& Windows() const { return m_windows; }
    int WorkspaceCount() const { return m_workspaceCount; }
    int WorkspaceColumns() const { return m_workspaceColumns; }
    int CurrentWorkspace() const { return m_workspace; }

    void SwitchWorkspace(int);
    void ReloadTheme();
    void LogOut();
    void ToggleShowDesktop();
    // All windows turn to glass, but for this one, or none.
    void StartPeek(ShellWindow const*);
    void StopPeek();
    enum class Arrangement { Cascade, TileHorizontally, TileVertically };
    void ArrangeWindows(Arrangement);
    enum class Shortcut { Run, Explorer, Search, Security /* Ctrl+Alt+Del */, PowerButton, SleepButton, LidClosed, LidOpened, Brighter, Darker, Microphone };
    bool SetMagnification(int percent); // of all screens, for as long as this program runs
    void Lock();
    void SetPowerSource(bool onBattery);
    void KeepAwake(bool); // the screens, for programs that ask for it

    // Hears of a key wherever the focus is, as KeyChanged(). Modifiers are
    // those of the protocol, and the key is an XKB one.
    void GrabKey(int id, std::uint32_t modifiers, std::uint32_t keysym);
    void UngrabKey(int id);

Q_SIGNALS:
    void WindowAdded(Vitre::ShellWindow*);
    void WindowRemoved(Vitre::ShellWindow*); // deleted afterwards
    void WorkspacesChanged();
    void SystemMenuRequested();
    void VolumeKeyPressed(int step); // 1 or -1, and 0 to mute
    void LockRequested();
    void ShortcutPressed(Vitre::ShellClient::Shortcut);
    void LoggingOut(); // in a moment
    void Staying();    // after all
    void KeyChanged(int id, bool pressed, uint time);
    void ScreenshotRequested(int kind); // the desktop, a region or a window

private:
    friend class ShellWindow;
    void AddWindow(zwlr_foreign_toplevel_handle_v1*);

    wl_registry* m_registry { nullptr };
    vitre_shell_v1* m_shell { nullptr };
    zwlr_foreign_toplevel_manager_v1* m_manager { nullptr };
    QList<ShellWindow*> m_windows;
    int m_workspaceCount { 1 };
    int m_workspaceColumns { 1 };
    int m_workspace { 0 };
};

}
