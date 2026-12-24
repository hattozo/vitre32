// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "ProcessModel.h"
#include "Tabs.h"

#include <QMainWindow>
#include <QTimer>

class QLabel;
class QSortFilterProxyModel;
class QTabWidget;
class QTreeView;

namespace Vitre32 {

class MonitorWindow final : public QMainWindow {
    Q_OBJECT
public:
    MonitorWindow();
    void OpenTab(QString const& id); // processes, graphs, fs or network

private:
    void CreateMenus();
    void Refresh();
    void Signal(int number, QString const& question);
    void UpdateActions();
    ProcessInfo const* Selected() const;

    ProcessModel m_model;
    QTimer m_timer;
    QTabWidget* m_tabs;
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
