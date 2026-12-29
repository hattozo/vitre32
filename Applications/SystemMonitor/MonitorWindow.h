// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "ApplicationsTab.h"
#include "Background.h"
#include "ProcessModel.h"
#include "ProcessTree.h"
#include "NetworkingTab.h"
#include "Tabs.h"

#include <QMainWindow>
#include <QPointer>
#include <QTimer>

class QLabel;
class QPushButton;
class QSystemTrayIcon;
class QSortFilterProxyModel;
class QTabWidget;
class QTreeView;

namespace Vitre {

class ServicesTab;
class StartupTab;
class ShellWindow;
class UsersTab;

class MonitorWindow final : public QMainWindow {
    Q_OBJECT
public:
    MonitorWindow();
    void ComeBack(); // in front, wherever it is
    void OpenTab(QString const& id); // applications, processes, graphs, graphics, fs, network, services or users

private:
    void CreateMenus();
    void AddOptions(QMenu&);
    void ShowMenusOf(int page);
    void ChooseColumns();
    void FoundWindow(ShellWindow*);
    void ShowInTray();
    void Refresh();
    void ShowTree(bool);
    void Select(int pid);
    void Signal(int number, QString const& question);
    void UpdateActions();
    ProcessInfo const* Selected() const;

    ProcessModel m_model;
    Background<std::vector<ProcessInfo>> m_reader;
    ProcessTree m_tree { m_model };
    QTimer m_timer;
    QTabWidget* m_tabs;
    ApplicationsTab* m_applications;
    QTreeView* m_processes;
    QSortFilterProxyModel* m_sorted;
    PerformanceTab* m_performance;
    GraphicsTab* m_graphics; // null without a graphics card
    QStringList m_pages;     // what OpenTab() calls them
    StorageTab* m_storage;
    NetworkTab* m_network;
    NetworkingTab* m_networking; // instead of it in Windows XP
    ServicesTab* m_services; // both only since Windows Vista
    StartupTab* m_startup;
    UsersTab* m_users;
    QLabel* m_processCount;
    QLabel* m_cpu;
    QLabel* m_memory;
    QPushButton* m_endProcess;
    QPointer<ShellWindow> m_window; // as the compositor knows it
    QSystemTrayIcon* m_tray;
    QAction* m_onTop;
    QAction* m_minimizeOnUse;
    QAction* m_hideWhenMinimized;
    QList<std::pair<QAction*, QString>> m_onlyOn; // actions of menus, and their page
    QList<QAction*> m_processActions;
    QAction* m_showTree;
};

}
