// SPDX-License-Identifier: BSD-2-Clause
#include "ProcessModel.h"

#include <LibVitreCore/XdgPaths.h>

#include <LibVitreShell/HumanSize.h>

#include <QLocale>
#include <QThread>

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace Vitre {

bool ProcessModel::IsDefault(Column column)
{
    if (XdgPaths::Edition() == "XP")
        return column == Name || column == User || column == Cpu || column == Private;
    return column <= Cpu || column == CpuTime || column == Private;
}

ProcessModel::ProcessModel(QObject* parent)
    : QAbstractTableModel(parent)
{
    connect(&m_launcher, &Launcher::Changed, this, [this] {
        m_programs.clear();
        m_icons.clear();
    });
}

void ProcessModel::Update(std::vector<ProcessInfo> processes)
{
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

// That of the program in the start menu which starts it, or a plain one.
QIcon ProcessModel::IconFor(ProcessInfo const& process) const
{
    if (auto const it = m_icons.constFind(process.name); it != m_icons.constEnd())
        return *it;
    if (m_programs.isEmpty()) {
        for (auto const& entry : m_launcher.Entries()) {
            auto const command = entry.Command();
            if (command.empty())
                continue;
            auto const program = QFileInfo(QString::fromStdString(command.front())).fileName();
            // These start many different ones.
            static QStringList const s_starters { QStringLiteral("env"), QStringLiteral("sh"), QStringLiteral("bash"), QStringLiteral("flatpak"), QStringLiteral("wine"), QStringLiteral("python"), QStringLiteral("python3"), QStringLiteral("java") };
            auto const id = QString::fromStdString(entry.id);
            // The one that is in the menu comes first, and that without options.
            if (!s_starters.contains(program) && (!m_programs.contains(program) || (!entry.hidden && command.size() == 1)))
                m_programs.insert(program, id);
        }
    }
    auto const name = QString::fromStdString(process.name);
    auto const first = QFileInfo(QString::fromStdString(process.command).section(QLatin1Char(' '), 0, 0)).fileName();
    DesktopEntry const* entry = nullptr;
    if (!process.command.empty()) {
        // Also "discord" for "discord-something"
        for (auto const& key : { first, name, name.section(QLatin1Char('-'), 0, 0) }) {
            if (!entry && m_programs.contains(key))
                entry = m_launcher.Find(m_programs.value(key));
        }
        if (!entry)
            entry = m_launcher.FindForWindow(name);
    }
    // Drawn once, as the list is painted often.
    return *m_icons.insert(process.name, QIcon(Launcher::IconFor(entry).pixmap(16, 16)));
}

int ProcessModel::ThreadCount() const
{
    int count = 0;
    for (auto const& row : m_rows)
        count += row.process.threads;
    return count;
}

QVariant ProcessModel::data(QModelIndex const& index, int role) const
{
    auto const& row = m_rows[std::size_t(index.row())];
    auto const& process = row.process;
    if (role == Qt::TextAlignmentRole) {
        return headerData(index.column(), Qt::Horizontal, role);
    }
    if (role == Qt::ToolTipRole)
        return QString::fromStdString(process.command.substr(0, 1000));
    // Windows XP has none here.
    static bool const s_hasIcons = XdgPaths::Edition() != "XP";
    if (role == Qt::DecorationRole && index.column() == Name && s_hasIcons)
        return IconFor(process);
    if (role != Qt::DisplayRole && role != SortRole)
        return {};
    bool const shown = role == Qt::DisplayRole;
    auto const size = [&](std::uint64_t bytes) { return shown ? QVariant(HumanSize(qint64(bytes)).replace(QLatin1String("iB"), QLatin1String("B"))) : QVariant(qulonglong(bytes)); };
    switch (index.column()) {
    case Name:
        return QString::fromStdString(process.name);
    case Pid:
        return int(process.pid);
    case Cpu:
        if (!shown)
            return row.cpu;
        return QStringLiteral("%1").arg(qRound(row.cpu), 2, 10, QLatin1Char('0'));
    case CpuTime: {
        if (!shown)
            return process.cpuSeconds;
        auto const time = qint64(process.cpuSeconds);
        return QStringLiteral("%1:%2:%3").arg(time / 3600).arg(time / 60 % 60, 2, 10, QLatin1Char('0')).arg(time % 60, 2, 10, QLatin1Char('0'));
    }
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
    case Name: return tr("Image Name");
    case Pid: return tr("PID");
    case Cpu: return tr("CPU");
    case User: return tr("User Name");
    case Virtual: return tr("VM Size");
    case Private: return tr("Mem Usage");
    case Threads: return tr("Threads");
    case State: return tr("State");
    case Parent: return tr("Parent");
    case Command: return tr("Command");
    case CpuTime: return tr("CPU Time");
    default: return {};
    }
}

}
