// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QList>
#include <QObject>
#include <QString>

struct serene_shell_v1;
struct wl_registry;
struct zwlr_foreign_toplevel_handle_v1;
struct zwlr_foreign_toplevel_manager_v1;

namespace Serene {

class ShellClient;

// Another program's window.
class ShellWindow final : public QObject {
    Q_OBJECT
public:
    ~ShellWindow() override;

    QString Title() const { return m_title; }
    QString AppId() const { return m_appId; }
    bool IsActive() const { return m_active; }
    bool IsMinimized() const { return m_minimized; }
    bool IsMaximized() const { return m_maximized; }

    void Activate();
    void SetMinimized(bool);
    void SetMaximized(bool);
    void Close();
    void MoveToWorkspace(int);

Q_SIGNALS:
    void Changed();

private:
    friend class ShellClient;
    ShellWindow(ShellClient&, zwlr_foreign_toplevel_handle_v1*);

    ShellClient& m_client;
    zwlr_foreign_toplevel_handle_v1* m_handle;
    QString m_title;
    QString m_appId;
    bool m_active { false };
    bool m_minimized { false };
    bool m_maximized { false };
    bool m_announced { false };
};

// The compositor's windows and workspaces, for the taskbar.
class ShellClient final : public QObject {
    Q_OBJECT
public:
    explicit ShellClient(QObject* parent = nullptr);
    ~ShellClient() override;

    bool IsAvailable() const { return m_shell; }
    QList<ShellWindow*> const& Windows() const { return m_windows; }
    int WorkspaceCount() const { return m_workspaceCount; }
    int CurrentWorkspace() const { return m_workspace; }

    void SwitchWorkspace(int);
    void ReloadTheme();
    void LogOut();

Q_SIGNALS:
    void WindowAdded(Serene::ShellWindow*);
    void WindowRemoved(Serene::ShellWindow*); // deleted afterwards
    void WorkspacesChanged();
    void SystemMenuRequested();

private:
    friend class ShellWindow;
    void AddWindow(zwlr_foreign_toplevel_handle_v1*);

    wl_registry* m_registry { nullptr };
    serene_shell_v1* m_shell { nullptr };
    zwlr_foreign_toplevel_manager_v1* m_manager { nullptr };
    QList<ShellWindow*> m_windows;
    int m_workspaceCount { 1 };
    int m_workspace { 0 };
};

}
