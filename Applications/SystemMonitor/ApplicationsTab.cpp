// SPDX-License-Identifier: BSD-2-Clause
#include "ApplicationsTab.h"

#include <Taskbar/Dialogs.h>
#include <Taskbar/EndTask.h>

#include <LibVitreWayland/ShellClient.h>

#include <QCoreApplication>
#include <QHeaderView>
#include <QMenu>
#include <QPushButton>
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
    layout->addWidget(m_list, 1);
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
    connect(m_list, &QWidget::customContextMenuRequested, this, &ApplicationsTab::ShowMenu);
    for (auto* window : m_shell->Windows())
        Add(*window);
    connect(m_shell, &ShellClient::WindowAdded, this, [this](ShellWindow* window) { Add(*window); });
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
        // Not itself
        item->setHidden(window.AppId() == QCoreApplication::applicationName() || window.ProcessId() == QCoreApplication::applicationPid());
    };
    update();
    m_list->addTopLevelItem(item);
    update(); // it can only be hidden now
    connect(&window, &ShellWindow::Changed, this, update);
    connect(&window, &ShellWindow::StatusChanged, this, update);
    connect(&window, &QObject::destroyed, this, [this, item] {
        delete item;
        UpdateButtons();
    });
    window.Check();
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

void ApplicationsTab::ShowMenu(QPoint position)
{
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    auto* window = m_list->itemAt(position) ? Selected() : nullptr;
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
    menu->popup(m_list->viewport()->mapToGlobal(position));
}

}
