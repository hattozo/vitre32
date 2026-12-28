// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QWidget>

class QGroupBox;
class QTreeWidget;
class QVBoxLayout;

namespace Vitre {

// How much of a connection is used, over time, with a scale at the left as in Windows XP
class UtilizationGraph final : public QWidget {
    Q_OBJECT
public:
    enum Line { Total, Sent, Received };
    explicit UtilizationGraph(QWidget* parent = nullptr);
    void Add(double sent, double received); // in percent
    void Reset();
    double Maximum() const { return m_maximum; }
    static double ScaleFor(double most); // the next larger one of those that it has

    static bool s_shows[3];
    static bool s_hasScale;
    static bool s_adjusts;

protected:
    void paintEvent(QPaintEvent*) override;

private:
    QList<std::array<double, 3>> m_values;
    double m_maximum { 1 };
    int m_offset { 0 };
};

// The page Networking of Windows XP
class NetworkingTab final : public QWidget {
    Q_OBJECT
public:
    NetworkingTab();
    void Update(); // always, as its graphs tell the past
    void Reset();

private:
    struct Adapter {
        QGroupBox* box { nullptr };
        UtilizationGraph* graph { nullptr };
        qulonglong sent { 0 };
        qulonglong received { 0 };
    };
    QHash<QString, Adapter> m_adapters;
    QVBoxLayout* m_graphs;
    QWidget* m_nothing;
    QTreeWidget* m_list;
    QElapsedTimer m_sinceLast;
};

}
