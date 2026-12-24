// SPDX-License-Identifier: BSD-2-Clause
#include "WorkspacePicker.h"

#include <LibVitre32QtTheme/QtCanvas.h>
#include <LibVitre32QtTheme/ThemeWatcher.h>

#include <QMouseEvent>
#include <QPainter>

namespace Vitre32 {

static constexpr int s_cellWidth = 13;
static constexpr int s_cellHeight = 8;
static constexpr int s_gap = 1;

WorkspacePicker::WorkspacePicker(ShellClient& shell, QWidget* parent)
    : QWidget(parent)
    , m_shell(shell)
{
    auto const update = [this] {
        int const count = m_shell.WorkspaceCount();
        int const columns = m_shell.WorkspaceColumns();
        int const rows = count / columns;
        // The panel has room for two rows, more of them become thinner.
        m_cellHeight = rows <= 2 ? s_cellHeight : std::max(1, (2 * s_cellHeight + s_gap + s_gap) / rows - s_gap);
        setFixedSize(columns * (s_cellWidth + s_gap) - s_gap, rows * (m_cellHeight + s_gap) - s_gap);
        setVisible(count > 1);
        setToolTip(tr("Workspace %1").arg(m_shell.CurrentWorkspace() + 1));
        QWidget::update();
    };
    connect(&shell, &ShellClient::WorkspacesChanged, this, update);
    update();
}

QRect WorkspacePicker::CellRect(int index) const
{
    int const columns = m_shell.WorkspaceColumns();
    return { (index % columns) * (s_cellWidth + s_gap), (index / columns) * (m_cellHeight + s_gap), s_cellWidth, m_cellHeight };
}

void WorkspacePicker::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    auto const& theme = ThemeWatcher::Instance().Current();
    for (int i = 0; i < m_shell.WorkspaceCount(); ++i)
        painter.fillRect(CellRect(i), ToQColor(theme[i == m_shell.CurrentWorkspace() ? ColorRole::Selection : ColorRole::ThreedShadow1]));
}

void WorkspacePicker::mousePressEvent(QMouseEvent* event)
{
    for (int i = 0; i < m_shell.WorkspaceCount(); ++i) {
        if (event->button() == Qt::LeftButton && CellRect(i).contains(event->position().toPoint()))
            m_shell.SwitchWorkspace(i);
    }
}

void WorkspacePicker::wheelEvent(QWheelEvent* event)
{
    int const count = m_shell.WorkspaceCount();
    if (int const delta = event->angleDelta().y())
        m_shell.SwitchWorkspace((m_shell.CurrentWorkspace() + (delta < 0 ? 1 : count - 1)) % count);
}

}
