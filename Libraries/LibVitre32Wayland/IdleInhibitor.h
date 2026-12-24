// SPDX-License-Identifier: BSD-2-Clause
#pragma once

class QWidget;
struct zwp_idle_inhibit_manager_v1;
struct zwp_idle_inhibitor_v1;

namespace Vitre32 {

// Keeps the screen from being locked while someone watches something.
class IdleInhibitor {
public:
    explicit IdleInhibitor(QWidget& window);
    ~IdleInhibitor();
    IdleInhibitor(IdleInhibitor const&) = delete;
    IdleInhibitor& operator=(IdleInhibitor const&) = delete;

    // The window must be visible for this to have an effect.
    void Set(bool active);
    bool IsActive() const { return m_inhibitor; }

private:
    QWidget& m_window;
    zwp_idle_inhibit_manager_v1* m_manager;
    zwp_idle_inhibitor_v1* m_inhibitor { nullptr };
};

}
