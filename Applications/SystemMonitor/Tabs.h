// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Background.h"
#include "GraphWidget.h"

#include <LibVitreCore/GpuInfo.h>
#include <LibVitreCore/SysInfo.h>

#include <QElapsedTimer>
#include <QGroupBox>
#include <QHash>
#include <QStorageInfo>
#include <QWidget>

class QComboBox;
class QLabel;
class QStackedLayout;
class QTreeWidget;

namespace Vitre {

// Some names with values
class InfoBox final : public QGroupBox {
    Q_OBJECT
public:
    InfoBox(QString const& title, QStringList const& names);
    void Set(int row, QString const& text);

private:
    QList<QLabel*> m_values;
};

// Looks like that of Windows 2000, but says what people of today look for.
class PerformanceTab final : public QWidget {
    Q_OBJECT
public:
    PerformanceTab();
    void Update();
    int CpuPercent() const { return m_percent; }
    int MemoryPercent() const { return m_memoryPercent; }
    QString const& MemoryText() const { return m_memoryText; } // "3 GB / 16 GB"
    int ProcessorCount() const { return int(m_cores.size()); }
    void SetCounts(int processes, int threads);
    void ShowEachProcessor(bool);
    void ShowKernelTimes(bool);

private:
    std::vector<SysInfo::CpuTimes> m_last;
    QElapsedTimer m_sinceLast;
    MeterWidget* m_cpuMeter;
    MeterWidget* m_memoryMeter;
    QStackedLayout* m_histories;
    GraphWidget* m_all;
    QList<GraphWidget*> m_cores;
    GraphWidget* m_memory;
    InfoBox* m_processor;
    InfoBox* m_programs;
    InfoBox* m_ram;
    InfoBox* m_swap;
    QString m_memoryText;
    int m_percent { 0 };
    int m_memoryPercent { 0 };
};

// The same for the graphics cards, which Windows 2000 did not watch.
class GraphicsTab final : public QWidget {
    Q_OBJECT
public:
    GraphicsTab();
    void Update();

private:
    struct Card {
        MeterWidget* meter;
        MeterWidget* memoryMeter;
        GraphWidget* usage;
        GraphWidget* memory;
        InfoBox* info;
        InfoBox* memoryInfo;
    };
    void Show(std::vector<GpuInfo> const&);

    std::shared_ptr<GpuReader> m_gpus { std::make_shared<GpuReader>() };
    Background<std::vector<GpuInfo>> m_reader;
    QComboBox* m_choice;
    QStackedLayout* m_pages;
    QHash<QString, Card> m_cards;
    QElapsedTimer m_sinceLast;
    bool m_started { false };
};

// The mounted disks
class StorageTab final : public QWidget {
    Q_OBJECT
public:
    StorageTab();
    void Update();

private:
    void Show(QList<QStorageInfo> const&);

    Background<QList<QStorageInfo>> m_reader;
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
