// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibSereneShell/Launcher.h>

#include <LibSereneWayland/ShellClient.h>

#include <QMenu>

namespace Serene {

// The start menu.
class SystemMenu final : public QMenu {
    Q_OBJECT
public:
    SystemMenu(Launcher&, ShellClient&, QWidget* parent = nullptr);

private:
    void Fill();
    void AddThemes();

    Launcher& m_launcher;
    ShellClient& m_shell;
};

}
