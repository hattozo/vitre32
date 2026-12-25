/*
 * Copyright (c) 2018-2021, Andreas Kling <kling@serenityos.org>
 * Copyright (c) 2021, Undefine <cqundefine@gmail.com>
 * Copyright (c) 2022, the SerenityOS developers.
 * Copyright (c) 2026, the Vitre32 developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */
#include "MonitorWindow.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/HelpMenu.h>

#include <QActionGroup>
#include <QGuiApplication>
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

static constexpr char const* s_tabs[] = { "applications", "processes", "graphs", "fs", "network" };

static void Remember(std::string const& key, std::string const& value)
{
    auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    settings.Set(s_section, key, value);
    settings.Save(XdgPaths::SettingsFile());
}

MonitorWindow::MonitorWindow()
    : m_tabs(new QTabWidget)
    , m_applications(new ApplicationsTab)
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
    m_tabs->addTab(m_applications, tr("Applications"));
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

    // Whatever is new in the tree shows what it has started.
    connect(m_sorted, &QAbstractItemModel::rowsInserted, this, [this](QModelIndex const& parent) {
        if (parent.isValid() && m_sorted->rowCount(parent) == 1)
            m_processes->expand(parent);
    });
    connect(m_applications, &ApplicationsTab::GoToProcess, this, [this](int pid) {
        OpenTab(QStringLiteral("processes"));
        Select(pid);
    });
    connect(m_applications, &ApplicationsTab::SwitchedTo, this, &QWidget::showMinimized);

    CreateMenus();
    connect(&m_timer, &QTimer::timeout, this, [this] {
        // As in Windows, everything stands still while Ctrl is held.
        if (!isActiveWindow() || !(QGuiApplication::queryKeyboardModifiers() & Qt::ControlModifier))
            Refresh();
    });
    // The other pages only change while someone looks at them.
    connect(m_tabs, &QTabWidget::currentChanged, this, [this] {
        m_applications->isVisible() ? m_applications->Update() : void();
        m_storage->isVisible() ? m_storage->Update() : void();
        m_network->isVisible() ? m_network->Update() : void();
    });
    connect(m_processes->selectionModel(), &QItemSelectionModel::selectionChanged, this, &MonitorWindow::UpdateActions);
    OpenTab(QString::fromStdString(ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}).Get(s_section, "Tab").value_or("applications")));
    connect(m_tabs, &QTabWidget::currentChanged, this, [](int index) { Remember("Tab", s_tabs[index]); });
    Refresh();
    UpdateActions();
    QTimer::singleShot(500, this, &MonitorWindow::Refresh); // the first differences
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
    file->addAction(make(tr("&New Task (Run...)"), "", {}, [this] { m_applications->NewTask(); }));
    file->addSeparator();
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
    auto* tree = make(tr("Show Processes as &Tree"), "", QKeySequence(Qt::CTRL | Qt::Key_T), [this](bool show) {
        ShowTree(show);
        Remember("Tree", show ? "true" : "false");
    });
    tree->setCheckable(true);
    tree->setChecked(settings.GetBool(s_section, "Tree").value_or(false));
    view->addAction(tree);
    if (tree->isChecked())
        ShowTree(true);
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
    connect(m_processes, &QWidget::customContextMenuRequested, this, [this, kill, tree](QPoint position) {
        if (!Selected())
            return;
        auto* menu = new QMenu(this);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        menu->addActions(m_processActions);
        menu->setDefaultAction(kill);
        menu->addSeparator();
        menu->addAction(tree);
        menu->popup(m_processes->viewport()->mapToGlobal(position));
    });
}

void MonitorWindow::OpenTab(QString const& id)
{
    for (int i = 0; i < m_tabs->count(); ++i) {
        if (id == QLatin1String(s_tabs[i]))
            m_tabs->setCurrentIndex(i);
    }
}

void MonitorWindow::Refresh()
{
    m_model.Update();
    if (m_sorted->sourceModel() == &m_tree)
        m_tree.Update();
    if (m_applications->isVisible())
        m_applications->Update();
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
    if (rows.isEmpty())
        return nullptr;
    auto const index = m_sorted->mapToSource(rows.first());
    if (m_sorted->sourceModel() != &m_tree)
        return &m_model.At(index.row());
    for (int row = 0; row < m_model.rowCount(); ++row) {
        if (m_model.At(row).pid == m_tree.PidAt(index))
            return &m_model.At(row);
    }
    return nullptr;
}

void MonitorWindow::ShowTree(bool show)
{
    auto const* selected = Selected();
    int const pid = selected ? int(selected->pid) : 0;
    if (show)
        m_tree.Update();
    m_sorted->setSourceModel(show ? static_cast<QAbstractItemModel*>(&m_tree) : &m_model);
    m_processes->setRootIsDecorated(show);
    if (show)
        m_processes->expandAll();
    if (pid)
        Select(pid);
    UpdateActions();
}

void MonitorWindow::Select(int pid)
{
    auto const found = m_sorted->match(m_sorted->index(0, ProcessModel::Pid), Qt::DisplayRole, pid, 1, Qt::MatchExactly | Qt::MatchRecursive);
    if (found.isEmpty())
        return;
    m_processes->setCurrentIndex(found.first().siblingAtColumn(0));
    m_processes->scrollTo(found.first());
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
