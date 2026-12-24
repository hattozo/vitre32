// SPDX-License-Identifier: BSD-2-Clause
#include "WorkspacesTab.h"

#include <QBoxLayout>
#include <QGroupBox>
#include <QIcon>
#include <QLabel>
#include <QSpinBox>

namespace Vitre {

WorkspacesTab::WorkspacesTab()
    : m_rows(new QSpinBox)
    , m_columns(new QSpinBox)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(8, 8, 8, 8);
    auto* column = AddPictureGroup(*layout, tr("Virtual desktops"), "user-desktop");
    layout->addStretch(1);
    column->setSpacing(10);
    auto* row = new QHBoxLayout;
    row->setSpacing(8);
    auto* rows = new QLabel(tr("&Rows:"));
    rows->setBuddy(m_rows);
    auto* columns = new QLabel(tr("&Columns:"));
    columns->setBuddy(m_columns);
    row->addWidget(rows);
    row->addWidget(m_rows, 1);
    row->addSpacing(8);
    row->addWidget(columns);
    row->addWidget(m_columns, 1);
    column->addLayout(row);
    auto* help = new QLabel(tr("With more than one, Ctrl+Alt+Arrows moves between them, and with Shift takes the window along."));
    help->setWordWrap(true);
    column->addWidget(help);
    connect(&m_shell, &ShellClient::WorkspacesChanged, this, &WorkspacesTab::Show);
    for (auto* box : { m_rows, m_columns }) {
        box->setRange(1, 16);
        connect(box, &QSpinBox::valueChanged, this, [this] {
            m_changed = true;
            Q_EMIT Modified();
        });
    }
}

void WorkspacesTab::Load(ConfigFile const&)
{
    m_changed = false;
    Show();
}

void WorkspacesTab::Show()
{
    if (m_changed)
        return;
    QSignalBlocker const rows(m_rows);
    QSignalBlocker const columns(m_columns);
    m_columns->setValue(m_shell.WorkspaceColumns());
    m_rows->setValue(m_shell.WorkspaceCount() / std::max(1, m_shell.WorkspaceColumns()));
}

void WorkspacesTab::Save(ConfigFile& settings)
{
    if (!m_changed)
        return;
    settings.Remove("Workspaces", "Count");
    settings.Set("Workspaces", "Rows", std::to_string(m_rows->value()));
    settings.Set("Workspaces", "Columns", std::to_string(m_columns->value()));
}

}
