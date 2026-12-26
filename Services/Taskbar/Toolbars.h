// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreShell/Launcher.h>

#include <QWidget>

class QMenu;

namespace Vitre {

// What Windows 7 can have between its buttons and the tray: Address, Links, the
// Desktop, and any folder. Folders open as menus.
class Toolbars final : public QWidget {
    Q_OBJECT
public:
    explicit Toolbars(Launcher&, QWidget* parent = nullptr);

    void Load(); // from the settings: [Taskbar] Toolbars
    void FillMenu(QMenu&);

private:
    static QStringList Shown();
    static void Save(QStringList const&);
    void ChooseFolder();

    Launcher& m_launcher;
    QStringList m_shown;
};

}
