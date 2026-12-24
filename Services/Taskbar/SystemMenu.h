// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibSereneShell/Launcher.h>

#include <LibSereneWayland/ShellClient.h>

#include <QMenu>

class QActionGroup;

namespace Serene {

// The start menu.
class SystemMenu final : public QMenu {
    Q_OBJECT
public:
    SystemMenu(Launcher&, ShellClient&, QWidget* parent = nullptr);

private:
    void Fill();
    void CheckTheme();
    void AddThemes();

    Launcher& m_launcher;
    ShellClient& m_shell;
    QActionGroup* m_themes { nullptr };
    bool m_stale { false }; // the programs changed while it was open
};

}
