// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitre32Shell/Launcher.h>

#include <LibVitre32Wayland/ShellClient.h>

#include <QMenu>

class QActionGroup;

namespace Vitre32 {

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
