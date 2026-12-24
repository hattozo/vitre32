// SPDX-License-Identifier: BSD-2-Clause
#include "CompositorApi.h"

namespace Vitre32 {

std::vector<WindowInfo> GuardedCompositorApi::Windows() const
{
    return m_granted.Has(Capability::ReadWindows) ? m_api.Windows() : std::vector<WindowInfo> {};
}

bool GuardedCompositorApi::ActivateWindow(std::uint64_t id)
{
    return m_granted.Has(Capability::ControlWindows) && m_api.ActivateWindow(id);
}

bool GuardedCompositorApi::SetWindowMinimized(std::uint64_t id, bool minimized)
{
    return m_granted.Has(Capability::ControlWindows) && m_api.SetWindowMinimized(id, minimized);
}

bool GuardedCompositorApi::MoveWindowToWorkspace(std::uint64_t id, int workspace)
{
    return m_granted.Has(Capability::ControlWindows) && m_api.MoveWindowToWorkspace(id, workspace);
}

bool GuardedCompositorApi::CloseWindow(std::uint64_t id)
{
    return m_granted.Has(Capability::ControlWindows) && m_api.CloseWindow(id);
}

int GuardedCompositorApi::WorkspaceCount() const
{
    return m_granted.Has(Capability::ReadWorkspaces) ? m_api.WorkspaceCount() : 1;
}

int GuardedCompositorApi::CurrentWorkspace() const
{
    return m_granted.Has(Capability::ReadWorkspaces) ? m_api.CurrentWorkspace() : 0;
}

bool GuardedCompositorApi::SwitchToWorkspace(int workspace)
{
    return m_granted.Has(Capability::SwitchWorkspaces) && m_api.SwitchToWorkspace(workspace);
}

}
