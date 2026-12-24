// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitre32Core/ProcessList.h>
#include <LibVitre32Shell/Launcher.h>

#include <QAbstractTableModel>
#include <QElapsedTimer>
#include <QHash>
#include <QIcon>

namespace Vitre32 {

class ProcessModel final : public QAbstractTableModel {
    Q_OBJECT
public:
    enum Column { Name, Pid, Cpu, User, Virtual, Private, Threads, State, Parent, Command, ColumnCount };
    static constexpr int SortRole = Qt::UserRole;

    explicit ProcessModel(QObject* parent = nullptr);

    // Keeps the rows of processes that are still there, so that a selection
    // stays with them.
    void Update(std::vector<ProcessInfo> processes, double secondsSinceLast);
    void Update();
    static bool IsDefault(Column column) { return column <= Threads; }

    ProcessInfo const& At(int row) const { return m_rows[std::size_t(row)].process; }
    int ThreadCount() const;

    int rowCount(QModelIndex const& parent = {}) const override { return parent.isValid() ? 0 : int(m_rows.size()); }
    int columnCount(QModelIndex const& parent = {}) const override { return parent.isValid() ? 0 : ColumnCount; }
    QVariant data(QModelIndex const&, int role) const override;
    QVariant headerData(int section, Qt::Orientation, int role) const override;

private:
    struct Row {
        ProcessInfo process;
        double cpu { 0 }; // percent of all processors
    };
    QIcon IconFor(ProcessInfo const&) const;

    std::vector<Row> m_rows;
    QElapsedTimer m_time;
    mutable Launcher m_launcher;
    mutable QHash<QString, QIcon> m_icons;
};

}
