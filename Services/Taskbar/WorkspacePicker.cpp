// SPDX-License-Identifier: BSD-2-Clause
#include "WorkspacePicker.h"

#include <LibSereneQtTheme/QtCanvas.h>
#include <LibSereneQtTheme/ThemeWatcher.h>

#include <QMouseEvent>
#include <QPainter>

namespace Serene {

static constexpr int s_cellWidth = 13;
static constexpr int s_cellHeight = 8;
static constexpr int s_gap = 1;

WorkspacePicker::WorkspacePicker(ShellClient& shell, QWidget* parent)
    : QWidget(parent)
    , m_shell(shell)
{
    auto const update = [this] {
        int const count = m_shell.WorkspaceCount();
        int const columns = (count + 1) / 2;
        setFixedSize(columns * (s_cellWidth + s_gap) - s_gap, 2 * s_cellHeight + s_gap);
        setVisible(count > 1);
        setToolTip(tr("Workspace %1").arg(m_shell.CurrentWorkspace() + 1));
        QWidget::update();
    };
    connect(&shell, &ShellClient::WorkspacesChanged, this, update);
    update();
}

QRect WorkspacePicker::CellRect(int index) const
{
    int const columns = (m_shell.WorkspaceCount() + 1) / 2;
    return { (index % columns) * (s_cellWidth + s_gap), (index / columns) * (s_cellHeight + s_gap), s_cellWidth, s_cellHeight };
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
