// SPDX-License-Identifier: BSD-2-Clause
#include "IdleInhibitor.h"

#include "Global.h"
#include "LayerShell.h"
#include "Protocols.h"

namespace Vitre32 {

IdleInhibitor::IdleInhibitor(QWidget& window)
    : m_window(window)
    , m_manager(static_cast<zwp_idle_inhibit_manager_v1*>(BindGlobal(&zwp_idle_inhibit_manager_v1_interface, 1)))
{
}

IdleInhibitor::~IdleInhibitor()
{
    Set(false);
    if (m_manager)
        zwp_idle_inhibit_manager_v1_destroy(m_manager);
}

void IdleInhibitor::Set(bool active)
{
    if (!active && m_inhibitor) {
        zwp_idle_inhibitor_v1_destroy(m_inhibitor);
        m_inhibitor = nullptr;
    } else if (active && !m_inhibitor && m_manager) {
        if (auto* surface = WaylandSurface(m_window))
            m_inhibitor = zwp_idle_inhibit_manager_v1_create_inhibitor(m_manager, surface);
    }
}

}
