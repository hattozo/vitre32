// SPDX-License-Identifier: BSD-2-Clause
#include "ProcessModel.h"

#include <LibVitre32Shell/HumanSize.h>

#include <QLocale>
#include <QThread>

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace Vitre32 {

ProcessModel::ProcessModel(QObject* parent)
    : QAbstractTableModel(parent)
{
    connect(&m_launcher, &Launcher::Changed, this, [this] { m_icons.clear(); });
}

void ProcessModel::Update()
{
    auto processes = ReadProcesses();
    double const seconds = m_time.isValid() ? double(m_time.restart()) / 1000 : 0;
    if (!m_time.isValid())
        m_time.start();
    Update(std::move(processes), seconds);
}

void ProcessModel::Update(std::vector<ProcessInfo> processes, double seconds)
{
    std::unordered_map<pid_t, std::size_t> current;
    for (std::size_t i = 0; i < processes.size(); ++i)
        current.emplace(processes[i].pid, i);
    // A number can be used again. The time never runs backwards.
    auto const isSame = [&](Row const& row) {
        auto const it = current.find(row.process.pid);
        return it != current.end() && processes[it->second].cpuSeconds + 0.001 >= row.process.cpuSeconds;
    };
    for (int i = int(m_rows.size()) - 1; i >= 0; --i) {
        if (isSame(m_rows[std::size_t(i)]))
            continue;
        beginRemoveRows({}, i, i);
        m_rows.erase(m_rows.begin() + i);
        endRemoveRows();
    }
    double const available = seconds * std::max(1, QThread::idealThreadCount());
    for (auto& row : m_rows) {
        auto const it = current.find(row.process.pid);
        auto& process = processes[it->second];
        row.cpu = available > 0 ? std::clamp((process.cpuSeconds - row.process.cpuSeconds) / available * 100, 0.0, 100.0) : 0;
        row.process = std::move(process);
        current.erase(it);
    }
    if (!m_rows.empty())
        Q_EMIT dataChanged(index(0, 0), index(int(m_rows.size()) - 1, ColumnCount - 1));
    if (!current.empty()) {
        beginInsertRows({}, int(m_rows.size()), int(m_rows.size() + current.size()) - 1);
        for (auto& process : processes) {
            if (current.contains(process.pid))
                m_rows.push_back({ std::move(process) });
        }
        endInsertRows();
    }
}

int ProcessModel::ThreadCount() const
{
    int count = 0;
    for (auto const& row : m_rows)
        count += row.process.threads;
    return count;
}

QIcon ProcessModel::IconFor(ProcessInfo const& process) const
{
    auto const name = QString::fromStdString(process.name);
    auto it = m_icons.constFind(name);
    if (it == m_icons.constEnd()) {
        QIcon icon;
        if (process.command.empty()) {
            icon = QIcon::fromTheme(QStringLiteral("applications-system")); // the kernel's
        } else if (auto const* entry = m_launcher.FindForWindow(name)) {
            icon = Launcher::IconFor(entry);
        }
        if (icon.isNull())
            icon = QIcon::fromTheme(QStringLiteral("application-x-executable"));
        it = m_icons.insert(name, icon);
    }
    return *it;
}

QVariant ProcessModel::data(QModelIndex const& index, int role) const
{
    auto const& row = m_rows[std::size_t(index.row())];
    auto const& process = row.process;
    if (role == Qt::DecorationRole)
        return index.column() == Name ? QVariant(IconFor(process)) : QVariant();
    if (role == Qt::TextAlignmentRole) {
        return headerData(index.column(), Qt::Horizontal, role);
    }
    if (role == Qt::ToolTipRole)
        return QString::fromStdString(process.command.substr(0, 1000));
    if (role != Qt::DisplayRole && role != SortRole)
        return {};
    bool const shown = role == Qt::DisplayRole;
    auto const size = [&](std::uint64_t bytes) { return shown ? QVariant(HumanSize(qint64(bytes))) : QVariant(qulonglong(bytes)); };
    switch (index.column()) {
    case Name:
        return QString::fromStdString(process.name);
    case Pid:
        return int(process.pid);
    case Cpu:
        if (!shown)
            return row.cpu;
        return row.cpu < 0.05 ? QStringLiteral("0") : QString::number(row.cpu, 'f', 1);
    case User:
        return QString::fromStdString(process.user);
    case Virtual:
        return size(process.virtualBytes);
    case Private:
        return size(process.privateBytes);
    case Threads:
        return process.threads;
    case State:
        switch (process.state) {
        case 'R':
            return tr("Running");
        case 'S':
        case 'I':
            return tr("Sleeping");
        case 'D':
        case 'U':
            return tr("Waiting");
        case 'T':
        case 't':
            return tr("Stopped");
        case 'Z':
            return tr("Ended");
        default:
            return QString(QLatin1Char(process.state));
        }
    case Parent:
        return int(process.parent);
    case Command:
        return QString::fromStdString(process.command.substr(0, 1000));
    default:
        return {};
    }
}

QVariant ProcessModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal)
        return {};
    if (role == Qt::TextAlignmentRole)
        return QVariant::fromValue((section == Name || section == User || section == State || section == Command ? Qt::AlignLeft : Qt::AlignRight) | Qt::AlignVCenter);
    if (role != Qt::DisplayRole)
        return {};
    switch (section) {
    case Name: return tr("Name");
    case Pid: return tr("PID");
    case Cpu: return tr("CPU");
    case User: return tr("User");
    case Virtual: return tr("Virtual");
    case Private: return tr("Private");
    case Threads: return tr("Threads");
    case State: return tr("State");
    case Parent: return tr("Parent");
    case Command: return tr("Command");
    default: return {};
    }
}

}
