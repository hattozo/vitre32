// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "ApplicationsTab.h"
#include "ProcessModel.h"
#include "ProcessTree.h"
#include "Tabs.h"

#include <QMainWindow>
#include <QTimer>

class QLabel;
class QSortFilterProxyModel;
class QTabWidget;
class QTreeView;

namespace Vitre {

class MonitorWindow final : public QMainWindow {
    Q_OBJECT
public:
    MonitorWindow();
    void OpenTab(QString const& id); // applications, processes, graphs, fs or network

private:
    void CreateMenus();
    void Refresh();
    void ShowTree(bool);
    void Select(int pid);
    void Signal(int number, QString const& question);
    void UpdateActions();
    ProcessInfo const* Selected() const;

    ProcessModel m_model;
    ProcessTree m_tree { m_model };
    QTimer m_timer;
    QTabWidget* m_tabs;
    ApplicationsTab* m_applications;
    QTreeView* m_processes;
    QSortFilterProxyModel* m_sorted;
    PerformanceTab* m_performance;
    StorageTab* m_storage;
    NetworkTab* m_network;
    QLabel* m_processCount;
    QLabel* m_threadCount;
    QLabel* m_cpu;
    QList<QAction*> m_processActions;
};

}
