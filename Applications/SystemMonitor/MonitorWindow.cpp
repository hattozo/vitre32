/*
 * Copyright (c) 2018-2021, Andreas Kling <kling@serenityos.org>
 * Copyright (c) 2021, Undefine <cqundefine@gmail.com>
 * Copyright (c) 2022, the SerenityOS developers.
 * Copyright (c) 2026, the Vitre32 developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */
#include "MonitorWindow.h"

#include "Priority.h"
#include "ProgramPath.h"
#include "ServicesTab.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/Launcher.h>
#include <LibVitreShell/HelpMenu.h>
#include <LibVitreShell/Power.h>
#include <LibVitreShell/SwitchUser.h>
#include <LibVitreWayland/ShellClient.h>

#include <QActionGroup>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QSortFilterProxyModel>
#include <QStatusBar>
#include <QTabBar>
#include <QTabWidget>
#include <QTreeView>
#include <QCheckBox>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDialog>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QPainter>
#include <QPushButton>
#include <QSystemTrayIcon>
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

static bool IsXp() { return XdgPaths::Edition() == "XP"; }

// Leaves out those of others if the user doesn't want to see them, as in Windows XP
class ProcessFilter final : public QSortFilterProxyModel {
public:
    using QSortFilterProxyModel::QSortFilterProxyModel;
    void ShowAll(bool all)
    {
        beginFilterChange();
        m_showsAll = all;
        endFilterChange();
    }

protected:
    bool filterAcceptsRow(int row, QModelIndex const& parent) const override
    {
        return m_showsAll || sourceModel()->index(row, ProcessModel::User, parent).data().toString() == m_me;
    }

private:
    bool m_showsAll { true };
    QString const m_me { qEnvironmentVariable("USER") };
};

MonitorWindow::MonitorWindow()
    : m_tabs(new QTabWidget)
    , m_applications(new ApplicationsTab)
    , m_processes(new QTreeView)
    , m_sorted(new ProcessFilter(this))
    , m_performance(new PerformanceTab)
    , m_graphics(GpuReader::HasAny() ? new GraphicsTab : nullptr)
    , m_storage(new StorageTab)
    , m_network(IsXp() ? nullptr : new NetworkTab)
    , m_networking(IsXp() ? new NetworkingTab : nullptr)
    , m_services(ServicesTab::IsAvailable() ? new ServicesTab : nullptr)
    , m_startup(new StartupTab)
    , m_users(UsersTab::IsAvailable() ? new UsersTab : nullptr)
    , m_processCount(new QLabel)
    , m_cpu(new QLabel)
    , m_memory(new QLabel)
    , m_endProcess(new QPushButton(tr("&End Process")))
    , m_tray(new QSystemTrayIcon(this))
{
    setWindowTitle(tr("Windows Task Manager"));
    setWindowIcon(QIcon::fromTheme(QStringLiteral("utilities-system-monitor")));
    bool const isVista = XdgPaths::IsSince("Vista");
    resize(394, 420); // in every version, by the user's wish

    m_sorted->setSourceModel(&m_model);
    m_sorted->setSortRole(ProcessModel::SortRole);
    m_sorted->setSortCaseSensitivity(Qt::CaseInsensitive);
    m_processes->setModel(m_sorted);
    m_processes->setRootIsDecorated(false);
    m_processes->setProperty("vitreExplorer", true); // the look of its rows in Windows Vista
    m_processes->setProperty("vitreUsualHeader", true);
    m_processes->setUniformRowHeights(true);
    m_processes->setIconSize({ 16, 16 });
    m_processes->setSortingEnabled(true);
    m_processes->sortByColumn(ProcessModel::Cpu, Qt::DescendingOrder);
    m_processes->setAccessibleName(tr("Processes"));
    m_processes->setObjectName(QStringLiteral("processes"));
    int const widths[] = { 108, 50, 42, 70, 70, 70, 55, 65, 50, 300, 60 };
    for (int column = 0; column < ProcessModel::ColumnCount; ++column)
        m_processes->setColumnWidth(column, widths[column]);
    // Where Windows has them. The numbers are part of the settings.
    m_processes->header()->moveSection(ProcessModel::CpuTime, 3);
    m_processes->header()->moveSection(m_processes->header()->visualIndex(ProcessModel::Private), 4);
    if (IsXp()) {
        auto* header = m_processes->header();
        for (int visual = 0; auto const& [column, width] : { std::pair { ProcessModel::Name, 107 }, { ProcessModel::User, 108 }, { ProcessModel::Cpu, 40 }, { ProcessModel::Private, 72 } }) {
            header->moveSection(header->visualIndex(column), visual++);
            m_processes->setColumnWidth(column, width);
        }
        m_processes->sortByColumn(ProcessModel::Cpu, Qt::DescendingOrder);
    }
    m_processes->header()->setStretchLastSection(false);
    m_processes->header()->setContextMenuPolicy(Qt::CustomContextMenu);

    auto* processTab = new QWidget;
    auto* column = new QVBoxLayout(processTab);
    column->setContentsMargins(15, 15, 15, 12);
    column->setSpacing(7);
    column->addWidget(m_processes, 1);
    m_endProcess->setFixedSize(100, 23);
    if (IsXp()) {
        m_endProcess->setFixedWidth(97);
        auto* all = new QCheckBox(tr("&Show processes from all users"));
        all->setChecked(ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}).GetBool(s_section, "AllUsers").value_or(true));
        static_cast<ProcessFilter*>(m_sorted)->ShowAll(all->isChecked());
        connect(all, &QCheckBox::toggled, this, [this](bool is) {
            static_cast<ProcessFilter*>(m_sorted)->ShowAll(is);
            Remember("AllUsers", is ? "true" : "false");
        });
        auto* foot = new QHBoxLayout;
        foot->addWidget(all, 0, Qt::AlignTop);
        foot->addStretch(1);
        foot->addWidget(m_endProcess);
        column->addLayout(foot);
    } else {
        column->addWidget(m_endProcess, 0, Qt::AlignRight);
    }
    auto const add = [this](QWidget* page, QString const& title, char const* id) {
        m_tabs->addTab(page, title);
        m_pages << QLatin1String(id);
    };
    add(m_applications, tr("Applications"), "applications");
    add(processTab, tr("Processes"), "processes");
    // The pages that Windows XP had come first there.
    if (m_services && !IsXp())
        add(m_services, tr("Services"), "services");
    add(m_performance, tr("Performance"), "graphs");
    if (isVista) {
        add(m_network, tr("Networking"), "network");
        if (m_users)
            add(m_users, tr("Users"), "users");
    }
    if (m_networking) {
        add(m_networking, tr("Networking"), "network");
        if (m_users)
            add(m_users, tr("Users"), "users");
        if (m_services)
            add(m_services, tr("Services"), "services");
    }
    add(m_startup, tr("Startup"), "startup");
    if (m_graphics)
        add(m_graphics, tr("Graphics"), "graphics");
    add(m_storage, tr("Storage"), "fs");
    if (!isVista && m_network)
        add(m_network, tr("Network"), "network");
    // One more than in Windows, so they are closer to each other. In Windows Vista there
    // are too many anyway.
    m_tabs->tabBar()->setProperty("vitreTight", !isVista && !IsXp() && m_services);
    auto* central = new QWidget;
    auto* around = new QVBoxLayout(central);
    around->setContentsMargins(4, 4, 4, 0);
    around->addWidget(m_tabs);
    setCentralWidget(central);
    m_processCount->setFixedWidth(94);
    m_cpu->setFixedWidth(116);
    statusBar()->addWidget(m_processCount);
    statusBar()->addWidget(m_cpu);
    statusBar()->addWidget(m_memory, 1);

    // Whatever is new in the tree shows what it has started.
    connect(m_sorted, &QAbstractItemModel::rowsInserted, this, [this](QModelIndex const& parent) {
        if (parent.isValid() && m_sorted->rowCount(parent) == 1)
            m_processes->expand(parent);
    });
    auto const goToProcess = [this](int pid) {
        OpenTab(QStringLiteral("processes"));
        Select(pid);
    };
    connect(m_applications, &ApplicationsTab::GoToProcess, this, goToProcess);
    if (m_services)
        connect(m_services, &ServicesTab::GoToProcess, this, goToProcess);
    if (m_users) {
        connect(m_users, &UsersTab::LogOffWanted, this, [] {
            // The taskbar closes all programs first.
            QDBusConnection::sessionBus().call(QDBusMessage::createMethodCall(QStringLiteral("org.vitre32.Taskbar"), QStringLiteral("/Session"), QStringLiteral("org.vitre32.Session"), QStringLiteral("LogOff")), QDBus::NoBlock);
        });
    }
    connect(m_applications, &ApplicationsTab::SwitchedTo, this, [this] {
        if (m_minimizeOnUse->isChecked())
            m_window ? m_window->SetMinimized(true) : showMinimized();
    });
    connect(m_applications, &ApplicationsTab::FoundOwnWindow, this, &MonitorWindow::FoundWindow);
    connect(m_tray, &QSystemTrayIcon::activated, this, &MonitorWindow::ComeBack);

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
        m_network && m_network->isVisible() ? m_network->Update() : void();
        m_graphics && m_graphics->isVisible() ? m_graphics->Update() : void();
        m_services && m_services->isVisible() ? m_services->Update() : void();
        m_users && m_users->isVisible() ? m_users->Update() : void();
        ShowMenusOf(m_tabs->currentIndex());
    });
    connect(m_processes->selectionModel(), &QItemSelectionModel::selectionChanged, this, &MonitorWindow::UpdateActions);
    OpenTab(QString::fromStdString(ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}).Get(s_section, "Tab").value_or("applications")));
    connect(m_tabs, &QTabWidget::currentChanged, this, [this](int index) { Remember("Tab", m_pages[index].toStdString()); });
    ShowMenusOf(m_tabs->currentIndex());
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
    auto* kill = make(tr("&End Process"), "", QKeySequence(Qt::Key_Delete), [this] {
        Signal(SIGKILL, tr("WARNING: Ending a process can cause undesired results including loss of data and system instability. The process will not be given the chance to save its state or data before it is ended.\n\nAre you sure you want to end \"%1\" (PID %2)?"));
    });
    kill->setShortcuts({ QKeySequence(Qt::Key_Delete), QKeySequence(Qt::CTRL | Qt::Key_K) });
    auto* terminate = make(tr("Ask to &Close"), "", QKeySequence(Qt::CTRL | Qt::Key_E), [this] { Signal(SIGTERM, {}); });
    auto* stop = make(tr("&Suspend"), "", QKeySequence(Qt::CTRL | Qt::Key_S), [this] { Signal(SIGSTOP, tr("Do you really want to suspend \"%1\" (PID %2)?")); });
    auto* resume = make(tr("&Resume"), "", QKeySequence(Qt::CTRL | Qt::Key_G), [this] { Signal(SIGCONT, {}); });
    m_processActions = { kill, terminate, stop, resume };
    connect(m_endProcess, &QPushButton::clicked, kill, &QAction::trigger);

    // The menus of Windows 2000, with its explanations in the status bar. Some
    // are only there on one page.
    auto const explain = [](QAction* action, QString const& text) {
        action->setStatusTip(text);
        return action;
    };
    auto const only = [this](QString const& page, QList<QAction*> const& actions) {
        for (auto* action : actions)
            m_onlyOn.append({ action, page });
    };
    auto* file = menuBar()->addMenu(tr("&File"));
    file->addAction(explain(make(tr("&New Task (Run...)"), "", {}, [this] { m_applications->NewTask(); }), tr("Runs a new program")));
    file->addSeparator();
    file->addAction(explain(make(tr("E&xit Task Manager"), "", QKeySequence(Qt::CTRL | Qt::Key_Q), [this] { close(); }), tr("Exits the Task Manager application")));

    auto* options = menuBar()->addMenu(tr("&Options"));
    auto const option = [&](QString const& text, char const* key, bool byDefault, QString const& explanation, auto&& changed) {
        auto* action = make(text, "", {}, [key, changed](bool on) {
            Remember(key, on ? "true" : "false");
            changed();
        });
        action->setCheckable(true);
        action->setChecked(settings.GetBool(s_section, key).value_or(byDefault));
        options->addAction(explain(action, explanation));
        return action;
    };
    m_onTop = option(tr("&Always On Top"), "AlwaysOnTop", true, tr("Task Manager remains in front of all other windows unless minimized"), [this] {
        if (m_window)
            m_window->SetAlwaysOnTop(m_onTop->isChecked());
    });
    m_minimizeOnUse = option(tr("&Minimize On Use"), "MinimizeOnUse", true, tr("Task Manager is minimized when a SwitchTo operation is performed"), [] {});
    m_hideWhenMinimized = option(tr("&Hide When Minimized"), "HideWhenMinimized", false, tr("Hide the Task Manager when it is minimized"), [] {});

    auto* view = menuBar()->addMenu(tr("&View"));
    view->addAction(explain(make(tr("&Refresh Now"), "", QKeySequence(Qt::Key_F5), [this] { Refresh(); }), tr("Force Task Manager to update now, regardless of Update Speed setting")));
    auto* speeds = view->addMenu(tr("&Update Speed"));
    auto* group = new QActionGroup(this);
    auto const chosen = QString::fromStdString(settings.Get(s_section, "UpdateSpeed").value_or("Normal"));
    struct {
        QString text;
        char const* name;
        int milliseconds;
        QString explanation;
    } const all[] = {
        { tr("&High"), "High", 500, tr("Updates the display twice per second") },
        { tr("&Normal"), "Normal", 1000, tr("Updates the display once per second") },
        { tr("&Low"), "Low", 4000, tr("Updates the display every four seconds") },
        { tr("&Paused"), "Paused", 0, tr("Display does not automatically update") },
    };
    for (auto const& speed : all) {
        auto* action = make(speed.text, "", {}, [this, name = speed.name, milliseconds = speed.milliseconds] {
            milliseconds ? m_timer.start(milliseconds) : m_timer.stop();
            Remember("UpdateSpeed", name);
        });
        action->setCheckable(true);
        group->addAction(action);
        speeds->addAction(explain(action, speed.explanation));
        if (chosen == QLatin1String(speed.name) || (!group->checkedAction() && speed.milliseconds == 1000)) {
            action->setChecked(true);
            speed.milliseconds ? m_timer.start(speed.milliseconds) : m_timer.stop();
        }
    }
    view->addSeparator();

    auto* icons = new QActionGroup(this);
    int const shownAs = std::clamp(settings.GetInt(s_section, "ApplicationsView").value_or(2), 0, 2);
    int number = 0;
    for (auto const& [text, explanation] : { std::pair { tr("Lar&ge Icons"), tr("Displays tasks by using large icons") },
             { tr("S&mall Icons"), tr("Displays tasks by using small icons") }, { tr("&Details"), tr("Displays information about each task") } }) {
        auto* action = make(text, "", {}, [this, number] {
            m_applications->SetView(ApplicationsTab::View(number));
            Remember("ApplicationsView", std::to_string(number));
        });
        action->setCheckable(true);
        action->setChecked(number == shownAs);
        icons->addAction(action);
        view->addAction(explain(action, explanation));
        only(QStringLiteral("applications"), { action });
        ++number;
    }
    m_applications->SetView(ApplicationsTab::View(shownAs));

    m_showTree = make(tr("Show Processes as &Tree"), "", QKeySequence(Qt::CTRL | Qt::Key_T), [this](bool show) {
        ShowTree(show);
        Remember("Tree", show ? "true" : "false");
    });
    m_showTree->setCheckable(true);
    m_showTree->setChecked(settings.GetBool(s_section, "Tree").value_or(false));
    if (m_showTree->isChecked())
        ShowTree(true);
    auto* columns = make(tr("&Select Columns..."), "", {}, [this] { ChooseColumns(); });
    view->addActions({ explain(columns, tr("Select which columns will be visible on the Process page")), explain(m_showTree, tr("Shows below each process those that it started")) });
    only(QStringLiteral("processes"), { columns, m_showTree });
    for (int column = 1; column < ProcessModel::ColumnCount; ++column)
        m_processes->setColumnHidden(column, !settings.GetBool(s_section, "Column" + std::to_string(column)).value_or(ProcessModel::IsDefault(ProcessModel::Column(column))));
    connect(m_processes->header(), &QWidget::customContextMenuRequested, columns, &QAction::trigger);

    auto* history = view->addMenu(tr("&CPU History"));
    auto* graphs = new QActionGroup(this);
    bool const each = settings.GetBool(s_section, "GraphPerProcessor").value_or(true);
    for (bool const isEach : { false, true }) {
        auto* action = make(isEach ? tr("One Graph &Per CPU") : tr("&One Graph, All CPUs"), "", {}, [this, isEach] {
            m_performance->ShowEachProcessor(isEach);
            Remember("GraphPerProcessor", isEach ? "true" : "false");
        });
        action->setCheckable(true);
        action->setChecked(isEach == each);
        graphs->addAction(action);
        history->addAction(explain(action, isEach ? tr("Each CPU has its own history graph") : tr("A single history graph shows total CPU usage")));
    }
    m_performance->ShowEachProcessor(each);
    auto* kernel = make(tr("&Show Kernel Times"), "", {}, [this](bool show) {
        m_performance->ShowKernelTimes(show);
        Remember("KernelTimes", show ? "true" : "false");
    });
    kernel->setCheckable(true);
    kernel->setChecked(settings.GetBool(s_section, "KernelTimes").value_or(false));
    m_performance->ShowKernelTimes(kernel->isChecked());
    view->addAction(explain(kernel, tr("Displays kernel time in the performance graphs")));
    only(QStringLiteral("graphs"), { history->menuAction(), kernel });

    auto* windows = menuBar()->addMenu(tr("&Windows"));
    using Arrangement = ShellClient::Arrangement;
    auto const arrange = [&](QString const& text, Arrangement arrangement, QString const& explanation) {
        windows->addAction(explain(make(text, "", {}, [this, arrangement] { m_applications->Arrange(int(arrangement)); }), explanation));
    };
    arrange(tr("Tile &Horizontally"), Arrangement::TileHorizontally, tr("Tiles the windows horizontally on the desktop"));
    arrange(tr("Tile &Vertically"), Arrangement::TileVertically, tr("Tiles the windows vertically on the desktop"));
    windows->addAction(explain(make(tr("&Minimize"), "", {}, [this] { m_applications->MinimizeSelected(); }), tr("Minimizes the windows")));
    windows->addAction(explain(make(tr("Ma&ximize"), "", {}, [this] { m_applications->MaximizeSelected(); }), tr("Maximizes the windows")));
    arrange(tr("&Cascade"), Arrangement::Cascade, tr("Cascades the windows diagonally on the desktop"));
    windows->addAction(explain(make(tr("&Bring To Front"), "", {}, [this] { m_applications->BringToFront(); }), tr("Brings the windows to the front, but doesn't switch to them")));
    only(QStringLiteral("applications"), { windows->menuAction() });
    if (m_networking) {
        auto* history2 = view->addMenu(tr("&Network Adapter History"));
        for (auto const& [line, text, explanation] : { std::tuple { UtilizationGraph::Sent, tr("Bytes &Sent\t(Red)"), tr("Graph bytes sent.") }, { UtilizationGraph::Received, tr("Bytes &Received\t(Yellow)"), tr("Graph bytes received.") }, { UtilizationGraph::Total, tr("Bytes &Total\t(Green)"), tr("Graph the sum of the bytes sent and received.") } }) {
            auto* action = make(text, "", {}, [this, line](bool is) {
                UtilizationGraph::s_shows[line] = is;
                m_networking->update();
                for (auto* graph : m_networking->findChildren<UtilizationGraph*>())
                    graph->update();
            });
            action->setCheckable(true);
            action->setChecked(UtilizationGraph::s_shows[line]);
            history2->addAction(explain(action, explanation));
        }
        only(QStringLiteral("network"), { history2->menuAction() });
        for (auto const& [flag, text, explanation] : { std::tuple { &UtilizationGraph::s_adjusts, tr("A&uto Scale"), tr("Adjusts the scale of the graphs.") }, { &UtilizationGraph::s_hasScale, tr("&Show Scale"), tr("Show the scale.") } }) {
            auto* action = make(text, "", {}, [this, flag](bool is) {
                *flag = is;
                for (auto* graph : m_networking->findChildren<UtilizationGraph*>())
                    graph->update();
            });
            action->setCheckable(true);
            action->setChecked(*flag);
            options->addAction(explain(action, explanation));
            only(QStringLiteral("network"), { action });
        }
    }
    if (IsXp()) {
        auto* leave = menuBar()->addMenu(tr("Sh&ut Down"));
        // The taskbar closes all programs first.
        auto const ask = [](char const* method, QVariantList const& arguments) {
            auto message = QDBusMessage::createMethodCall(QStringLiteral("org.vitre32.Taskbar"), QStringLiteral("/Session"), QStringLiteral("org.vitre32.Session"), QLatin1String(method));
            message.setArguments(arguments);
            QDBusConnection::sessionBus().call(message, QDBus::NoBlock);
        };
        leave->addAction(tr("Stand &By"), this, [this] { Power::Do(Power::Action::StandBy, this); });
        if (Power::CanHibernate())
            leave->addAction(tr("&Hibernate"), this, [this] { Power::Do(Power::Action::Hibernate, this); });
        leave->addAction(tr("T&urn Off"), this, [ask] { ask("ShutDown", { false }); });
        leave->addAction(tr("&Restart"), this, [ask] { ask("ShutDown", { true }); });
        leave->addAction(tr("&Log Off %1").arg(qEnvironmentVariable("USER").replace(QLatin1Char('&'), QLatin1String("&&"))), this, [ask] { ask("LogOff", {}); });
        auto* change = leave->addAction(tr("&Switch User"), this, [] { SwitchUser::LockAndLeave(); });
        change->setEnabled(SwitchUser::IsAvailable());
    }
    AddHelpMenu(*this, tr("Task Manager"));

    m_processes->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_processes, &QWidget::customContextMenuRequested, this, [this, kill](QPoint position) {
        if (!Selected())
            return;
        auto* menu = new QMenu(this);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        menu->addActions(m_processActions);
        menu->setDefaultAction(kill);
        menu->addSeparator();
        // As in the original, with a mark at the one that it has
        auto* priorities = menu->addMenu(tr("Set &Priority"));
        auto* group = new QActionGroup(priorities);
        auto const now = Priority::Of(Selected()->pid);
        for (auto const priority : Priority::All) {
            auto* action = priorities->addAction(Priority::NameOf(priority), this, [this, priority, process = *Selected()] {
                if (Priority::Of(process.pid) == priority)
                    return;
                auto const name = QString::fromStdString(process.name);
                bool const isVista = XdgPaths::IsSince("Vista");
                QMessageBox box(QMessageBox::Warning, tr("Windows Task Manager"), isVista ? tr("Do you want to change the priority of '%1'?").arg(name) : tr("WARNING: Changing the priority class of this process may cause undesired results including system instability. Are you sure you want to change the priority class?"), QMessageBox::NoButton, this);
                if (isVista)
                    box.setInformativeText(tr("Changing the priority of certain processes could cause system instability."));
                auto* change = box.addButton(isVista ? tr("Change priority") : tr("&Yes"), QMessageBox::AcceptRole);
                box.addButton(isVista ? tr("Cancel") : tr("&No"), QMessageBox::RejectRole);
                box.exec();
                if (box.clickedButton() == change)
                    Priority::Set(process.pid, name, priority, this);
            });
            action->setCheckable(true);
            action->setChecked(now == priority);
            group->addAction(action);
        }
        priorities->setEnabled(now.has_value());
        menu->addSeparator();
        menu->addAction(m_showTree);
        menu->addSeparator();
        auto const program = ProgramPath(*Selected());
        auto* properties = menu->addAction(tr("P&roperties"), this, [this, program] {
            // It is a window of Explorer, but must not hide behind this one.
            m_applications->KeepNextAbove(QStringLiteral("org.vitre32.FileManager"), m_onTop->isChecked());
            Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager"), QStringLiteral("--properties"), program });
        });
        properties->setEnabled(!program.isEmpty());
        menu->popup(m_processes->viewport()->mapToGlobal(position));
    });
}

void MonitorWindow::ShowMenusOf(int page)
{
    for (auto const& [action, name] : m_onlyOn)
        action->setVisible(name == m_pages[page]);
}

void MonitorWindow::ChooseColumns()
{
    auto* dialog = new QDialog(this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(tr("Select Columns"));
    auto* layout = new QVBoxLayout(dialog);
    layout->setContentsMargins(11, 11, 11, 11);
    layout->setSpacing(8);
    auto* text = new QLabel(tr("Select the columns that will appear on the Process page of the Task Manager."));
    text->setWordWrap(true);
    layout->addWidget(text);
    auto* grid = new QGridLayout;
    grid->setHorizontalSpacing(20);
    QList<std::pair<int, QCheckBox*>> boxes;
    int const rows = (ProcessModel::ColumnCount + 1) / 2;
    for (int column = 0; column < ProcessModel::ColumnCount; ++column) {
        auto* box = new QCheckBox(m_model.headerData(column, Qt::Horizontal, Qt::DisplayRole).toString());
        box->setChecked(!m_processes->isColumnHidden(column));
        box->setEnabled(column != ProcessModel::Name);
        grid->addWidget(box, column % rows, column / rows);
        boxes.append({ column, box });
    }
    layout->addLayout(grid);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, dialog, &QDialog::accept);
    connect(dialog, &QDialog::accepted, this, [this, boxes] {
        for (auto const& [column, box] : boxes) {
            if (column == ProcessModel::Name)
                continue;
            m_processes->setColumnHidden(column, !box->isChecked());
            Remember("Column" + std::to_string(column), box->isChecked() ? "true" : "false");
        }
    });
    dialog->open();
}

// This one, or a dialog of it.
void MonitorWindow::FoundWindow(ShellWindow* window)
{
    if (window == m_window || window->Title() != windowTitle())
        return;
    m_window = window;
    window->SetAlwaysOnTop(m_onTop->isChecked());
    // Qt never hears of it when the user minimizes a window on Wayland.
    connect(window, &ShellWindow::Changed, this, [this, window] {
        if (window == m_window && window->IsMinimized() && m_hideWhenMinimized->isChecked() && m_tray->isVisible())
            hide();
    });
}

// How busy the processors are, as long as Task Manager runs.
void MonitorWindow::ShowInTray()
{
    int const percent = m_performance->CpuPercent();
    QPixmap picture(16, 16);
    picture.fill(Qt::transparent);
    QPainter painter(&picture);
    painter.fillRect(2, 1, 12, 14, QColor(0, 64, 0));
    int const height = std::clamp((percent * 14 + 50) / 100, 0, 14);
    painter.fillRect(2, 15 - height, 12, height, QColor(0, 255, 0));
    painter.setPen(QColor(0, 128, 0));
    painter.drawRect(1, 0, 13, 15);
    painter.end();
    m_tray->setIcon(picture);
    m_tray->setToolTip(tr("CPU Usage: %1%").arg(percent));
    if (!m_tray->isVisible())
        m_tray->show();
}

void MonitorWindow::ComeBack()
{
    show();
    // Otherwise the compositor activates it as a new window.
    if (m_window)
        m_window->Activate();
}

void MonitorWindow::OpenTab(QString const& id)
{
    for (int i = 0; i < m_tabs->count(); ++i) {
        if (id == m_pages[i])
            m_tabs->setCurrentIndex(i);
    }
}

void MonitorWindow::Refresh()
{
    m_reader.Start(ReadProcesses, [this](std::vector<ProcessInfo> processes) {
        m_model.Update(std::move(processes));
        if (m_sorted->sourceModel() == &m_tree)
            m_tree.Update();
        m_processCount->setText(tr("Processes: %1").arg(m_model.rowCount()));
        m_performance->SetCounts(m_model.rowCount(), m_model.ThreadCount());
    });
    if (m_applications->isVisible())
        m_applications->Update();
    m_performance->Update(); // always, as its graphs tell the past
    if (m_storage->isVisible())
        m_storage->Update();
    if (m_network && m_network->isVisible())
        m_network->Update();
    if (m_networking)
        m_networking->Update();
    m_cpu->setText(tr("CPU Usage: %1%").arg(m_performance->CpuPercent()));
    m_memory->setText(XdgPaths::IsSince("Vista") ? tr("Physical Memory: %1%").arg(m_performance->MemoryPercent()) : tr("Mem Usage: %1").arg(m_performance->MemoryText()));
    if (m_services && m_services->isVisible())
        m_services->Update();
    if (m_users && m_users->isVisible())
        m_users->Update();
    if (m_graphics)
        m_graphics->Update();
    ShowInTray();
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
    m_endProcess->setEnabled(Selected());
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
    // From what was read last, as reading can hang because of this very process.
    for (int row = 0; row < m_model.rowCount(); ++row) {
        auto const& process = m_model.At(row);
        if (process.pid != pid || process.cpuSeconds + 0.001 < time)
            continue;
        if (::kill(pid, number) != 0)
            QMessageBox::warning(this, tr("Windows Task Manager"), tr("This is not possible for \"%1\": %2").arg(name, QString::fromLocal8Bit(std::strerror(errno))));
        break;
    }
    Refresh();
}

}
