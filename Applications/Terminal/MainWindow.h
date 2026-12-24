// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "TerminalView.h"

#include <QMainWindow>

class QDialog;
class QTabWidget;

namespace Vitre32 {

// One or several terminals in tabs. The tabs only show once there are two.
class MainWindow final : public QMainWindow {
    Q_OBJECT
public:
    MainWindow();

    // Returns what went wrong.
    QString AddTerminal(QStringList const& command, QString const& directory, bool keepOpen);

protected:
    void closeEvent(QCloseEvent*) override;

private:
    TerminalView* Current() const;
    void AddMenus();
    void OpenTab();
    void CloseTab(int index);
    bool MayClose(QList<TerminalView*> const&);
    void Update(); // the title, the tabs and the actions
    void ShowFind();
    void ShowSettings();

    QTabWidget* m_tabs;
    QMenu* m_contextMenu;
    QAction* m_copy;
    QDialog* m_find { nullptr };
    QDialog* m_settings { nullptr };
};

}
