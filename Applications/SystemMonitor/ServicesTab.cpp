// SPDX-License-Identifier: BSD-2-Clause
#include "ServicesTab.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreCore/DesktopEntry.h>
#include <LibVitreShell/Launcher.h>
#include <LibVitreShell/RootDialog.h>
#include <LibVitreShell/SwitchUser.h>

#include <QCoreApplication>
#include <QDesktopServices>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QMenu>
#include <QMessageBox>
#include <QProcess>
#include <QPushButton>
#include <QStandardPaths>
#include <QTreeWidget>
#include <QUrl>

#include <algorithm>

namespace Vitre {

static bool Has(char const* program) { return !QStandardPaths::findExecutable(QLatin1String(program)).isEmpty(); }

static QByteArray OutputOf(QString const& program, QStringList const& arguments)
{
    QProcess process;
    process.start(program, arguments, QIODevice::ReadOnly);
    if (!process.waitForFinished(5000)) {
        process.kill();
        process.waitForFinished(1000);
        return {};
    }
    return process.readAllStandardOutput();
}

// Blocks of NAME=VALUE with empty lines between them
static QList<QHash<QByteArray, QString>> ReadBlocks(QByteArray const& text)
{
    QList<QHash<QByteArray, QString>> blocks(1);
    for (auto const& line : text.split('\n')) {
        auto const equals = line.indexOf('=');
        if (line.isEmpty() && !blocks.last().isEmpty())
            blocks.append(QHash<QByteArray, QString> {});
        else if (equals > 0)
            blocks.last().insert(line.left(equals), QString::fromUtf8(line.mid(equals + 1)));
    }
    if (blocks.last().isEmpty())
        blocks.removeLast();
    return blocks;
}

QList<ServiceInfo> ParseServices(QByteArray const& text)
{
    QList<ServiceInfo> services;
    for (auto const& block : ReadBlocks(text)) {
        ServiceInfo service;
        service.name = block.value("Id");
        if (service.name.endsWith(QLatin1String(".service")))
            service.name.chop(8);
        if (service.name.isEmpty() || block.value("LoadState") != QLatin1String("loaded"))
            continue;
        service.process = block.value("MainPID").toInt();
        service.description = block.value("Description");
        // "exited" is one that did what it had to and is done.
        service.isRunning = block.value("ActiveState") == QLatin1String("active") && block.value("SubState") != QLatin1String("exited");
        service.group = block.value("Slice").section(QLatin1Char('.'), 0, 0);
        services << service;
    }
    return services;
}

QList<SessionInfo> ParseSessions(QByteArray const& text)
{
    QList<SessionInfo> sessions;
    for (auto const& block : ReadBlocks(text)) {
        if (block.value("Class") != QLatin1String("user"))
            continue;
        auto const seat = block.value("Seat");
        auto const terminal = block.value("TTY");
        sessions << SessionInfo { block.value("Id"), block.value("Name"), block.value("State") == QLatin1String("active"), block.value("RemoteHost"),
            seat.isEmpty() ? terminal : terminal.isEmpty() ? QStringLiteral("Console") : QStringLiteral("Console (%1)").arg(terminal) };
    }
    return sessions;
}

static QTreeWidget* MakeList(QWidget& tab, QStringList const& titles, std::initializer_list<int> widths, QString const& name)
{
    auto* list = new QTreeWidget(&tab);
    list->setHeaderLabels(titles);
    list->setRootIsDecorated(false);
    list->setProperty("vitreExplorer", true); // the look of its rows
    list->setProperty("vitreUsualHeader", true);
    list->setUniformRowHeights(true);
    list->setIconSize({ 16, 16 });
    list->setSortingEnabled(true);
    list->sortByColumn(0, Qt::AscendingOrder);
    list->setAccessibleName(name);
    list->setContextMenuPolicy(Qt::CustomContextMenu);
    for (int column = 0; int const width : widths)
        list->setColumnWidth(column++, width);
    list->header()->setStretchLastSection(false);
    return list;
}

static QHBoxLayout* LayOut(QWidget& tab, QTreeWidget& list)
{
    auto* column = new QVBoxLayout(&tab);
    column->setContentsMargins(15, 15, 15, 12);
    column->setSpacing(7);
    column->addWidget(&list, 1);
    auto* row = new QHBoxLayout;
    row->setSpacing(8);
    row->addStretch(1);
    column->addLayout(row);
    return row;
}

// Numbers sort as such.
class Row final : public QTreeWidgetItem {
public:
    using QTreeWidgetItem::QTreeWidgetItem;
    bool operator<(QTreeWidgetItem const& other) const override
    {
        int const column = treeWidget()->sortColumn();
        bool isNumber = false;
        bool isOtherNumber = false;
        int const a = text(column).toInt(&isNumber);
        int const b = other.text(column).toInt(&isOtherNumber);
        return isNumber && isOtherNumber ? a < b : text(column).localeAwareCompare(other.text(column)) < 0;
    }
};

// Keeps what is selected and where the list is scrolled to.
static void Fill(QTreeWidget& list, QList<QStringList> const& rows, QIcon const& icon = {})
{
    auto known = QHash<QString, QTreeWidgetItem*> {};
    for (int i = 0; i < list.topLevelItemCount(); ++i)
        known.insert(list.topLevelItem(i)->data(0, Qt::UserRole).toString(), list.topLevelItem(i));
    list.setSortingEnabled(false);
    for (auto const& row : rows) {
        // The last one only tells them apart.
        auto* item = known.take(row.last());
        if (!item) {
            item = new Row(&list);
            item->setData(0, Qt::UserRole, row.last());
            item->setIcon(0, icon);
        }
        for (int column = 0; column + 1 < row.size(); ++column)
            item->setText(column, row[column]);
    }
    qDeleteAll(known);
    list.setSortingEnabled(true);
}

static QString ChosenIn(QTreeWidget const& list)
{
    auto const chosen = list.selectedItems();
    return chosen.isEmpty() ? QString() : chosen.first()->data(0, Qt::UserRole).toString();
}

bool ServicesTab::IsAvailable() { return Has("systemctl"); } // by the user's wish also in 2000 and XP

ServicesTab::ServicesTab()
    : m_list(MakeList(*this, { tr("Name"), tr("PID"), tr("Description"), tr("Status"), tr("Group") }, { 92, 44, 105, 58, 70 }, tr("Services")))
    , m_switch(new QPushButton)
{
    m_switch->setFixedSize(100, 23);
    LayOut(*this, *m_list)->addWidget(m_switch);
    connect(m_switch, &QPushButton::clicked, this, &ServicesTab::Switch);
    connect(m_list, &QTreeWidget::itemSelectionChanged, this, &ServicesTab::UpdateButton);
    connect(m_list, &QWidget::customContextMenuRequested, this, [this](QPoint position) {
        auto const* item = m_list->itemAt(position);
        if (!item)
            return;
        auto* menu = new QMenu(this);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        bool const isRunning = item->text(3) == tr("Running");
        auto* start = menu->addAction(tr("&Start Service"), this, &ServicesTab::Switch);
        start->setEnabled(!isRunning);
        auto* stop = menu->addAction(tr("S&top Service"), this, &ServicesTab::Switch);
        stop->setEnabled(isRunning);
        menu->addSeparator();
        int const process = item->text(1).toInt();
        menu->addAction(tr("&Go to Process"), this, [this, process] { Q_EMIT GoToProcess(process); })->setEnabled(process > 0);
        menu->popup(m_list->viewport()->mapToGlobal(position));
    });
    UpdateButton();
}

void ServicesTab::Update()
{
    m_reader.Start([] {
        return ParseServices(OutputOf(QStringLiteral("systemctl"), { QStringLiteral("show"), QStringLiteral("*.service"), QStringLiteral("--no-pager"), QStringLiteral("-p"), QStringLiteral("Id,MainPID,Description,ActiveState,SubState,Slice,LoadState") })); },
        [this](QList<ServiceInfo> const& services) { Show(services); });
}

void ServicesTab::Show(QList<ServiceInfo> const& services)
{
    QList<QStringList> rows;
    for (auto const& service : services)
        rows << QStringList { service.name, service.process ? QString::number(service.process) : QString(), service.description, service.isRunning ? tr("Running") : tr("Stopped"), service.group, service.name };
    Fill(*m_list, rows);
    UpdateButton();
}

void ServicesTab::UpdateButton()
{
    auto const chosen = m_list->selectedItems();
    m_switch->setEnabled(!chosen.isEmpty());
    m_switch->setText(!chosen.isEmpty() && chosen.first()->text(3) == tr("Running") ? tr("S&top Service") : tr("&Start Service"));
}

void ServicesTab::Switch()
{
    auto const name = ChosenIn(*m_list);
    if (name.isEmpty())
        return;
    bool const isRunning = m_list->selectedItems().first()->text(3) == tr("Running");
    // Some are needed by everything that is on the screen.
    if (isRunning && QMessageBox::warning(this, tr("Windows Task Manager"), tr("Stopping \"%1\" can make the computer unstable, or end your session.\n\nDo you want to stop it?").arg(name), QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;
    RootDialog::Run(this, tr("Windows Task Manager"), isRunning ? tr("stop the service \"%1\"").arg(name) : tr("start the service \"%1\"").arg(name),
        { QStringLiteral("systemctl"), isRunning ? QStringLiteral("stop") : QStringLiteral("start"), name + QStringLiteral(".service") });
    Update();
}

StartupTab::StartupTab()
    : m_list(MakeList(*this, { tr("Name"), tr("Status"), tr("Command") }, { 150, 62, 180 }, tr("Startup")))
    , m_switch(new QPushButton)
{
    m_switch->setFixedSize(100, 23);
    LayOut(*this, *m_list)->addWidget(m_switch);
    connect(m_switch, &QPushButton::clicked, this, &StartupTab::Switch);
    connect(m_list, &QTreeWidget::itemSelectionChanged, this, &StartupTab::UpdateButton);
    connect(m_list, &QWidget::customContextMenuRequested, this, &StartupTab::ShowMenu);
    UpdateButton();
}

void StartupTab::Update()
{
    m_items = ReadStartup(ConfigFile::Load(WhenDisabledFile()).value_or(ConfigFile {}));
    QList<QStringList> rows;
    for (auto const& item : std::as_const(m_items))
        rows << QStringList { item.name, item.isOn ? tr("Enabled") : tr("Disabled"), item.command, item.id };
    Fill(*m_list, rows);
    for (int i = 0; i < m_list->topLevelItemCount(); ++i) {
        auto* row = m_list->topLevelItem(i);
        auto const item = std::ranges::find(m_items, row->data(0, Qt::UserRole).toString(), &StartupItem::id);
        if (item == m_items.end() || !row->icon(0).isNull())
            continue;
        DesktopEntry entry;
        entry.icon = item->icon.toStdString();
        row->setIcon(0, Launcher::IconFor(&entry));
        row->setToolTip(2, item->command);
    }
    UpdateButton();
}

void StartupTab::ShowMenu(QPoint position)
{
    auto const* row = m_list->itemAt(position);
    auto const item = row ? std::ranges::find(m_items, row->data(0, Qt::UserRole).toString(), &StartupItem::id) : m_items.end();
    if (item == m_items.end())
        return;
    auto const program = QFileInfo(item->program).isAbsolute() ? item->program : QStandardPaths::findExecutable(item->program);
    bool const isThere = !program.isEmpty() && QFileInfo::exists(program);
    auto const explore = [program](char const* what) {
        Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager"), QLatin1String(what), program });
    };
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->addAction(item->isOn ? tr("&Disable") : tr("&Enable"), this, &StartupTab::Switch);
    menu->addSeparator();
    menu->addAction(tr("&Open File Location"), this, [explore] { explore("--select"); })->setEnabled(isThere);
    menu->addAction(tr("Search O&nline"), this, [name = item->name + QLatin1Char(' ') + QFileInfo(item->program).fileName()] {
        QDesktopServices::openUrl(QUrl(QStringLiteral("https://www.google.com/search?q=") + QString::fromLatin1(QUrl::toPercentEncoding(name)), QUrl::StrictMode));
    });
    menu->addAction(tr("P&roperties"), this, [explore] { explore("--properties"); })->setEnabled(isThere);
    menu->popup(m_list->viewport()->mapToGlobal(position));
}

void StartupTab::UpdateButton()
{
    auto const item = std::ranges::find(m_items, ChosenIn(*m_list), &StartupItem::id);
    m_switch->setEnabled(item != m_items.end());
    m_switch->setText(item != m_items.end() && item->isOn ? tr("&Disable") : tr("&Enable"));
}

void StartupTab::Switch()
{
    auto const item = std::ranges::find(m_items, ChosenIn(*m_list), &StartupItem::id);
    if (item == m_items.end())
        return;
    if (!TurnStartup(*item, !item->isOn)) {
        QMessageBox::warning(this, tr("Windows Task Manager"), tr("\"%1\" could not be changed.").arg(item->name));
        return;
    }
    auto own = ConfigFile::Load(WhenDisabledFile()).value_or(ConfigFile {});
    NoteStartup(own, *item, !item->isOn);
    own.Save(WhenDisabledFile());
    Update();
}

bool UsersTab::IsAvailable() { return XdgPaths::IsSince("XP") && Has("loginctl"); }

UsersTab::UsersTab()
    : m_list(MakeList(*this, { tr("User"), tr("ID"), tr("Status"), tr("Client Name"), tr("Session") }, { 80, 34, 66, 78, 86 }, tr("Users")))
    , m_disconnect(new QPushButton(XdgPaths::Edition() == "XP" ? tr("&Disconnect") : tr("&Switch User")))
    , m_logOff(new QPushButton(tr("&Logoff")))
{
    auto* row = LayOut(*this, *m_list);
    for (auto* button : { m_disconnect, m_logOff }) {
        button->setFixedSize(82, 23);
        row->addWidget(button);
    }
    connect(m_disconnect, &QPushButton::clicked, this, [] { SwitchUser::LockAndLeave(); });
    connect(m_logOff, &QPushButton::clicked, this, &UsersTab::LogOff);
    connect(m_list, &QTreeWidget::itemSelectionChanged, this, &UsersTab::UpdateButtons);
    UpdateButtons();
}

void UsersTab::Update()
{
    m_reader.Start([] {
        QStringList arguments { QStringLiteral("show-session"), QStringLiteral("--no-pager"), QStringLiteral("-p"), QStringLiteral("Id,Name,State,TTY,RemoteHost,Class,Seat") };
        // One option for each works with every version.
        QList<SessionInfo> sessions;
        for (auto const& line : OutputOf(QStringLiteral("loginctl"), { QStringLiteral("list-sessions"), QStringLiteral("--no-legend"), QStringLiteral("--no-pager") }).split('\n')) {
            if (auto const id = QString::fromUtf8(line.simplified().split(' ').first()); !id.isEmpty())
                sessions << ParseSessions(OutputOf(QStringLiteral("loginctl"), arguments + QStringList { id }));
        }
        return sessions; },
        [this](QList<SessionInfo> const& sessions) { Show(sessions); });
}

void UsersTab::Show(QList<SessionInfo> const& sessions)
{
    QList<QStringList> rows;
    for (auto const& session : sessions)
        rows << QStringList { session.user, session.id, session.isActive ? tr("Active") : tr("Disconnected"), session.client, session.terminal, session.id };
    Fill(*m_list, rows, QIcon::fromTheme(QStringLiteral("system-users")));
    if (ChosenIn(*m_list).isEmpty() && m_list->topLevelItemCount() == 1)
        m_list->topLevelItem(0)->setSelected(true);
    UpdateButtons();
}

bool UsersTab::IsOwn() const { return ChosenIn(*m_list) == qEnvironmentVariable("XDG_SESSION_ID"); }

void UsersTab::UpdateButtons()
{
    bool const isChosen = !ChosenIn(*m_list).isEmpty();
    m_disconnect->setEnabled(isChosen && IsOwn() && SwitchUser::IsAvailable());
    m_logOff->setEnabled(isChosen);
}

void UsersTab::LogOff()
{
    auto const chosen = m_list->selectedItems();
    if (chosen.isEmpty())
        return;
    if (IsOwn()) {
        Q_EMIT LogOffWanted();
        return;
    }
    auto const id = ChosenIn(*m_list);
    auto const user = chosen.first()->text(0);
    if (QMessageBox::warning(this, tr("Windows Task Manager"), tr("If you log off \"%1\", that person will lose any unsaved data.\n\nDo you want to continue?").arg(user), QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;
    RootDialog::Run(this, tr("Windows Task Manager"), tr("log off \"%1\"").arg(user), { QStringLiteral("loginctl"), QStringLiteral("terminate-session"), id });
    Update();
}

}
