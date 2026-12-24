// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreSettings/SettingsWindow.h>
#include <LibVitreWayland/ShellClient.h>

class QSpinBox;

namespace Vitre {

// Windows has none of these, so there is one unless the user wants more.
class WorkspacesTab final : public SettingsTab {
    Q_OBJECT
public:
    WorkspacesTab();
    void Load(ConfigFile const&) override;
    void Save(ConfigFile&) override;

private:
    void Show();
    ShellClient m_shell;
    QSpinBox* m_rows;
    QSpinBox* m_columns;
    bool m_changed { false };
};

}
