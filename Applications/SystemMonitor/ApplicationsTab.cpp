// SPDX-License-Identifier: BSD-2-Clause
#include "ApplicationsTab.h"

#include <Taskbar/Dialogs.h>
#include <Taskbar/EndTask.h>

#include <LibVitreWayland/ShellClient.h>

#include <QCoreApplication>
#include <QHeaderView>
#include <QListView>
#include <QMenu>
#include <QPushButton>
#include <QStackedLayout>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace Vitre {

ApplicationsTab::ApplicationsTab()
    : m_shell(new ShellClient(this))
    , m_list(new QTreeWidget)
    , m_end(new QPushButton(tr("&End Task")))
    , m_switch(new QPushButton(tr("&Switch To")))
{
    m_list->setObjectName(QStringLiteral("applications"));
    m_list->setAccessibleName(tr("Applications"));
    m_list->setHeaderLabels({ tr("Task"), tr("Status") });
    m_list->setRootIsDecorated(false);
    m_list->setProperty("vitreExplorer", true);
    m_list->setProperty("vitreUsualHeader", true);
    m_list->setUniformRowHeights(true);
    m_list->setIconSize({ 16, 16 });
    m_list->setSortingEnabled(true);
    m_list->sortByColumn(0, Qt::AscendingOrder);
    m_list->header()->setStretchLastSection(false);
    m_list->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_list->header()->resizeSection(1, 100);
    m_list->setContextMenuPolicy(Qt::CustomContextMenu);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(15, 15, 15, 12);
    layout->setSpacing(7);
    m_icons = new QListView;
    m_icons->setModel(m_list->model());
    m_icons->setSelectionModel(m_list->selectionModel());
    m_icons->setMovement(QListView::Static);
    m_icons->setResizeMode(QListView::Adjust);
    m_icons->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_icons->setContextMenuPolicy(Qt::CustomContextMenu);
    m_icons->setAccessibleName(tr("Applications"));
    m_views = new QStackedLayout;
    m_views->addWidget(m_list);
    m_views->addWidget(m_icons);
    layout->addLayout(m_views, 1);
    auto* row = new QHBoxLayout;
    row->setSpacing(4);
    row->addStretch(1);
    auto* start = new QPushButton(tr("&New Task..."));
    for (auto* button : { m_end, m_switch, start }) {
        button->setFixedSize(80, 23);
        row->addWidget(button);
    }
    layout->addLayout(row);

    connect(m_end, &QPushButton::clicked, this, [this] {
        if (auto* window = Selected())
            EndTask(*window);
    });
    connect(m_switch, &QPushButton::clicked, this, &ApplicationsTab::SwitchTo);
    connect(start, &QPushButton::clicked, this, &ApplicationsTab::NewTask);
    connect(m_list, &QTreeWidget::itemActivated, this, &ApplicationsTab::SwitchTo);
    connect(m_list, &QTreeWidget::itemSelectionChanged, this, &ApplicationsTab::UpdateButtons);
    connect(m_icons, &QAbstractItemView::activated, this, &ApplicationsTab::SwitchTo);
    for (auto* view : { static_cast<QAbstractItemView*>(m_list), static_cast<QAbstractItemView*>(m_icons) })
        connect(view, &QWidget::customContextMenuRequested, this, [this, view](QPoint position) { ShowMenu(*view, position); });
    connect(m_list->model(), &QAbstractItemModel::layoutChanged, this, &ApplicationsTab::HideOwn);
    for (auto* window : m_shell->Windows())
        Add(*window);
    connect(m_shell, &ShellClient::WindowAdded, this, [this](ShellWindow* window) {
        Add(*window);
        if (!m_nextAbove.isEmpty() && !m_nextAboveUntil.hasExpired() && window->AppId() == m_nextAbove) {
            m_nextAbove.clear();
            window->SetAlwaysOnTop(true);
        }
    });
    UpdateButtons();
}

void ApplicationsTab::Add(ShellWindow& window)
{
    auto* item = new QTreeWidgetItem;
    item->setData(0, Qt::UserRole, QVariant::fromValue(static_cast<QObject*>(&window)));
    auto const update = [this, &window, item] {
        item->setText(0, window.Title().isEmpty() ? window.AppId() : window.Title());
        item->setIcon(0, Launcher::IconFor(m_launcher.FindForWindow(window.AppId())));
        item->setText(1, window.IsResponding() ? tr("Running") : tr("Not Responding"));
        item->setData(0, Qt::UserRole + 1, window.ProcessId() == QCoreApplication::applicationPid());
        HideOwn();
        if (window.ProcessId() == QCoreApplication::applicationPid())
            Q_EMIT FoundOwnWindow(&window);
    };
    update();
    m_list->addTopLevelItem(item);
    HideOwn();
    connect(&window, &ShellWindow::Changed, this, update);
    connect(&window, &ShellWindow::StatusChanged, this, update);
    connect(&window, &QObject::destroyed, this, [this, item] {
        delete item;
        UpdateButtons();
    });
    window.Check();
}

void ApplicationsTab::HideOwn()
{
    for (int row = 0; row < m_list->topLevelItemCount(); ++row) {
        bool const own = m_list->topLevelItem(row)->data(0, Qt::UserRole + 1).toBool();
        m_list->topLevelItem(row)->setHidden(own);
        m_icons->setRowHidden(row, own);
    }
}

void ApplicationsTab::SetView(View view)
{
    bool const isLarge = view == View::LargeIcons;
    m_icons->setViewMode(isLarge ? QListView::IconMode : QListView::ListMode);
    m_icons->setMovement(QListView::Static); // the mode changes these
    m_icons->setResizeMode(QListView::Adjust);
    m_icons->setWrapping(true);
    m_icons->setIconSize(isLarge ? QSize(32, 32) : QSize(16, 16));
    m_icons->setGridSize(isLarge ? QSize(75, 75) : QSize());
    m_icons->setWordWrap(isLarge);
    m_views->setCurrentIndex(view != View::Details);
}

void ApplicationsTab::KeepNextAbove(QString const& program, bool isWanted)
{
    m_nextAbove = isWanted ? program : QString();
    m_nextAboveUntil.setRemainingTime(10000);
}

void ApplicationsTab::Arrange(int arrangement) { m_shell->ArrangeWindows(ShellClient::Arrangement(arrangement)); }

void ApplicationsTab::MinimizeSelected()
{
    if (auto* window = Selected())
        window->SetMinimized(true);
}

void ApplicationsTab::MaximizeSelected()
{
    if (auto* window = Selected()) {
        if (window->IsMinimized())
            window->Activate();
        window->SetMaximized(true);
    }
}

void ApplicationsTab::BringToFront()
{
    if (auto* window = Selected())
        window->Activate();
}

ShellWindow* ApplicationsTab::Selected() const
{
    auto const items = m_list->selectedItems();
    return items.isEmpty() ? nullptr : qobject_cast<ShellWindow*>(items.first()->data(0, Qt::UserRole).value<QObject*>());
}

void ApplicationsTab::Update()
{
    for (auto* window : m_shell->Windows())
        window->Check();
}

void ApplicationsTab::NewTask() { ShowRunDialog(m_launcher); }

void ApplicationsTab::SwitchTo()
{
    if (auto* window = Selected()) {
        Q_EMIT SwitchedTo();
        window->Activate();
    }
}

void ApplicationsTab::UpdateButtons()
{
    for (auto* button : { m_end, m_switch })
        button->setEnabled(Selected());
}

void ApplicationsTab::ShowMenu(QAbstractItemView& view, QPoint position)
{
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    auto* window = view.indexAt(position).isValid() ? Selected() : nullptr;
    if (!window) {
        menu->addAction(tr("&New Task (Run...)"), this, &ApplicationsTab::NewTask);
    } else {
        // `window` as the context: nothing happens if it closes first.
        connect(window, &QObject::destroyed, menu, &QWidget::close);
        menu->setDefaultAction(menu->addAction(tr("&Switch To"), this, &ApplicationsTab::SwitchTo));
        menu->addAction(tr("&Bring To Front"), window, [window] { window->Activate(); });
        menu->addSeparator();
        menu->addAction(tr("&Minimize"), window, [window] { window->SetMinimized(true); });
        menu->addAction(tr("Ma&ximize"), window, [window] {
            if (window->IsMinimized())
                window->Activate();
            window->SetMaximized(true);
        });
        menu->addSeparator();
        menu->addAction(tr("&End Task"), window, [window] { EndTask(*window); });
        menu->addAction(tr("&Go To Process"), window, [this, window] { Q_EMIT GoToProcess(window->ProcessId()); })->setEnabled(window->ProcessId() > 0);
    }
    menu->popup(view.viewport()->mapToGlobal(position));
}

}
