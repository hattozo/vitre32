/*
 * Copyright (c) 2018-2021, Andreas Kling <kling@serenityos.org>
 * Copyright (c) 2021, Undefine <cqundefine@gmail.com>
 * Copyright (c) 2022, the SerenityOS developers.
 * Copyright (c) 2026, the Serene developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */
#include "MonitorWindow.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/HelpMenu.h>

#include <QActionGroup>
#include <QHeaderView>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QSortFilterProxyModel>
#include <QStatusBar>
#include <QTabWidget>
#include <QTreeView>
#include <QVBoxLayout>

#include <cerrno>
#include <csignal>
#include <cstring>

namespace Vitre {

static constexpr char const* s_section = "SystemMonitor";

static void Remember(std::string const& key, std::string const& value)
{
    auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    settings.Set(s_section, key, value);
    settings.Save(XdgPaths::SettingsFile());
}

MonitorWindow::MonitorWindow()
    : m_tabs(new QTabWidget)
    , m_processes(new QTreeView)
    , m_sorted(new QSortFilterProxyModel(this))
    , m_performance(new PerformanceTab)
    , m_storage(new StorageTab)
    , m_network(new NetworkTab)
    , m_processCount(new QLabel)
    , m_threadCount(new QLabel)
    , m_cpu(new QLabel)
{
    setWindowTitle(tr("Windows Task Manager"));
    setWindowIcon(QIcon::fromTheme(QStringLiteral("utilities-system-monitor")));
    resize(420, 440);

    m_sorted->setSourceModel(&m_model);
    m_sorted->setSortRole(ProcessModel::SortRole);
    m_sorted->setSortCaseSensitivity(Qt::CaseInsensitive);
    m_processes->setModel(m_sorted);
    m_processes->setRootIsDecorated(false);
    m_processes->setUniformRowHeights(true);
    m_processes->setIconSize({ 16, 16 });
    m_processes->setSortingEnabled(true);
    m_processes->sortByColumn(ProcessModel::Cpu, Qt::DescendingOrder);
    m_processes->setAccessibleName(tr("Processes"));
    m_processes->setObjectName(QStringLiteral("processes"));
    int const widths[] = { 150, 55, 55, 65, 70, 70, 62, 65, 55, 300 };
    for (int column = 0; column < ProcessModel::ColumnCount; ++column)
        m_processes->setColumnWidth(column, widths[column]);
    m_processes->header()->setStretchLastSection(false);
    m_processes->header()->setContextMenuPolicy(Qt::CustomContextMenu);

    auto* processTab = new QWidget;
    auto* column = new QVBoxLayout(processTab);
    column->setContentsMargins(4, 4, 4, 4);
    column->addWidget(m_processes);
    m_tabs->addTab(processTab, tr("Processes"));
    m_tabs->addTab(m_performance, tr("Performance"));
    m_tabs->addTab(m_storage, tr("Storage"));
    m_tabs->addTab(m_network, tr("Network"));
    auto* central = new QWidget;
    auto* around = new QVBoxLayout(central);
    around->setContentsMargins(4, 4, 4, 0);
    around->addWidget(m_tabs);
    setCentralWidget(central);
    for (auto* label : { m_processCount, m_threadCount, m_cpu })
        statusBar()->addWidget(label, 1);

    CreateMenus();
    connect(&m_timer, &QTimer::timeout, this, &MonitorWindow::Refresh);
    // The other pages only change while someone looks at them.
    connect(m_tabs, &QTabWidget::currentChanged, this, [this] {
        m_storage->isVisible() ? m_storage->Update() : void();
        m_network->isVisible() ? m_network->Update() : void();
    });
    connect(m_processes->selectionModel(), &QItemSelectionModel::selectionChanged, this, &MonitorWindow::UpdateActions);
    Refresh();
    UpdateActions();
    QTimer::singleShot(500, this, &MonitorWindow::Refresh); // the first differences
    m_processes->setFocus();
}

void MonitorWindow::CreateMenus()
{
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    auto const make = [this](QString const& text, char const* icon, QKeySequence const& shortcut, auto&& callback) {
        auto* action = new QAction(QIcon::fromTheme(QLatin1String(icon)), text, this);
        action->setShortcut(shortcut);
        connect(action, &QAction::triggered, this, callback);
        addAction(action);
        return action;
    };
    auto* kill = make(tr("&Kill Process"), "vitre32-kill", QKeySequence(Qt::CTRL | Qt::Key_K), [this] { Signal(SIGKILL, tr("Do you really want to kill \"%1\" (PID %2)?")); });
    kill->setShortcuts({ QKeySequence(Qt::CTRL | Qt::Key_K), QKeySequence(Qt::Key_Delete) });
    auto* terminate = make(tr("Ask to &End"), "window-close", QKeySequence(Qt::CTRL | Qt::Key_E), [this] { Signal(SIGTERM, {}); });
    auto* stop = make(tr("&Stop Process"), "vitre32-stop", QKeySequence(Qt::CTRL | Qt::Key_S), [this] { Signal(SIGSTOP, tr("Do you really want to stop \"%1\" (PID %2)?")); });
    auto* resume = make(tr("&Continue Process"), "vitre32-continue", QKeySequence(Qt::CTRL | Qt::Key_G), [this] { Signal(SIGCONT, {}); });
    m_processActions = { kill, terminate, stop, resume };

    auto* file = menuBar()->addMenu(tr("&File"));
    file->addActions(m_processActions);
    file->addSeparator();
    file->addAction(make(tr("&Quit"), "", QKeySequence(Qt::CTRL | Qt::Key_Q), [this] { close(); }));

    auto* frequency = menuBar()->addMenu(tr("F&requency"));
    auto* group = new QActionGroup(this);
    int const chosen = settings.GetInt(s_section, "Frequency").value_or(3);
    auto const set = [this](int seconds) { seconds ? m_timer.start(seconds * 1000) : m_timer.stop(); };
    for (int seconds : { 1, 3, 5, 0 }) {
        auto* action = make(seconds ? tr("&%1 sec").arg(seconds) : tr("&Paused"), "", {}, [seconds, set] {
            set(seconds);
            Remember("Frequency", std::to_string(seconds));
        });
        action->setCheckable(true);
        action->setChecked(seconds == chosen);
        group->addAction(action);
        frequency->addAction(action);
    }
    if (!group->checkedAction())
        group->actions().at(1)->setChecked(true);
    set(chosen == 1 || chosen == 5 || chosen == 0 ? chosen : 3);
    frequency->addSeparator();
    frequency->addAction(make(tr("&Refresh Now"), "view-refresh", QKeySequence(Qt::Key_F5), [this] { Refresh(); }));

    auto* view = menuBar()->addMenu(tr("&View"));
    auto* columns = view->addMenu(tr("&Columns"));
    for (int column = 1; column < ProcessModel::ColumnCount; ++column) {
        auto const title = m_model.headerData(column, Qt::Horizontal, Qt::DisplayRole).toString();
        auto const key = "Column" + std::to_string(column);
        auto* action = columns->addAction(title, this, [this, column, key](bool show) {
            m_processes->setColumnHidden(column, !show);
            Remember(key, show ? "true" : "false");
        });
        bool const shown = settings.GetBool(s_section, key).value_or(ProcessModel::IsDefault(ProcessModel::Column(column)));
        action->setCheckable(true);
        action->setChecked(shown);
        m_processes->setColumnHidden(column, !shown);
    }
    connect(m_processes->header(), &QWidget::customContextMenuRequested, this,
        [this, columns](QPoint position) { columns->popup(m_processes->header()->mapToGlobal(position)); });
    AddHelpMenu(*this, tr("Task Manager"));

    m_processes->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_processes, &QWidget::customContextMenuRequested, this, [this, kill](QPoint position) {
        if (!Selected())
            return;
        auto* menu = new QMenu(this);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        menu->addActions(m_processActions);
        menu->setDefaultAction(kill);
        menu->popup(m_processes->viewport()->mapToGlobal(position));
    });
}

void MonitorWindow::OpenTab(QString const& id)
{
    if (int const index = int(QStringList { QStringLiteral("processes"), QStringLiteral("graphs"), QStringLiteral("fs"), QStringLiteral("network") }.indexOf(id)); index >= 0)
        m_tabs->setCurrentIndex(index);
}

void MonitorWindow::Refresh()
{
    m_model.Update();
    m_performance->Update(); // always, as its graphs tell the past
    if (m_storage->isVisible())
        m_storage->Update();
    if (m_network->isVisible())
        m_network->Update();
    m_processCount->setText(tr("Processes: %1").arg(m_model.rowCount()));
    m_threadCount->setText(tr("Threads: %1").arg(m_model.ThreadCount()));
    m_cpu->setText(tr("CPU usage: %1%").arg(m_performance->CpuPercent()));
}

ProcessInfo const* MonitorWindow::Selected() const
{
    auto const rows = m_processes->selectionModel()->selectedRows();
    return rows.isEmpty() ? nullptr : &m_model.At(m_sorted->mapToSource(rows.first()).row());
}

void MonitorWindow::UpdateActions()
{
    for (auto* action : m_processActions)
        action->setEnabled(Selected());
}

void MonitorWindow::Signal(int number, QString const& question)
{
    auto const* selected = Selected();
    if (!selected || selected->pid <= 1)
        return;
    // The list can change while the question is shown.
    auto const pid = selected->pid;
    auto const time = selected->cpuSeconds;
    auto const name = QString::fromStdString(selected->name);
    if (!question.isEmpty()
        && QMessageBox::warning(this, tr("Windows Task Manager"), question.arg(name).arg(pid), QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;
    for (auto const& process : ReadProcesses()) {
        if (process.pid != pid || process.cpuSeconds + 0.001 < time)
            continue;
        if (::kill(pid, number) != 0)
            QMessageBox::warning(this, tr("Windows Task Manager"), tr("This is not possible for \"%1\": %2").arg(name, QString::fromLocal8Bit(std::strerror(errno))));
        break;
    }
    Refresh();
}

}
