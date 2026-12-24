// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "GraphWidget.h"

#include <LibVitre32Core/SysInfo.h>

#include <QElapsedTimer>
#include <QWidget>

class QGroupBox;
class QLabel;
class QTreeWidget;

namespace Vitre32 {

class PerformanceTab final : public QWidget {
    Q_OBJECT
public:
    PerformanceTab();
    void Update();
    int CpuPercent() const { return m_percent; }

private:
    QLabel* AddLabel(QWidget& parent, QString const& text);

    std::vector<SysInfo::CpuTimes> m_last;
    QElapsedTimer m_sinceLast;
    QList<GraphWidget*> m_cores;
    GraphWidget* m_memory;
    QLabel* m_physical;
    QLabel* m_cached;
    QLabel* m_swap;
    QLabel* m_load;
    QLabel* m_uptime;
    int m_percent { 0 };
};

// The mounted disks
class StorageTab final : public QWidget {
    Q_OBJECT
public:
    StorageTab();
    void Update();

private:
    QTreeWidget* m_list;
};

class NetworkTab final : public QWidget {
    Q_OBJECT
public:
    NetworkTab();
    void Update();

private:
    void UpdateSockets(QTreeWidget&, QString const& protocol);

    QTreeWidget* m_adapters;
    QTreeWidget* m_tcp;
    QTreeWidget* m_udp;
    QGroupBox* m_tcpGroup;
    QGroupBox* m_udpGroup;
};

}
