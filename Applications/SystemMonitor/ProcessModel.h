// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreCore/ProcessList.h>
#include <LibVitreShell/Launcher.h>

#include <QAbstractTableModel>
#include <QElapsedTimer>
#include <QHash>
#include <QIcon>

namespace Vitre {

class ProcessModel final : public QAbstractTableModel {
    Q_OBJECT
public:
    enum Column { Name, Pid, Cpu, User, Virtual, Private, Threads, State, Parent, Command, CpuTime, ColumnCount };
    static constexpr int SortRole = Qt::UserRole;

    explicit ProcessModel(QObject* parent = nullptr);

    // Keeps the rows of processes that are still there, so that a selection
    // stays with them.
    void Update(std::vector<ProcessInfo> processes, double secondsSinceLast);
    void Update(std::vector<ProcessInfo> processes); // read just now
    static bool IsDefault(Column column) { return column <= Cpu || column == CpuTime || column == Private; }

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

    mutable Launcher m_launcher;
    mutable QHash<QString, QString> m_programs;  // which .desktop file starts a program
    mutable QHash<std::string, QIcon> m_icons; // by the name of the process
    std::vector<Row> m_rows;
    QElapsedTimer m_time;
};

}
