// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreShell/Launcher.h>
#include <LibVitreWayland/ShellClient.h>

#include <QMenu>

class QFileSystemWatcher;

namespace Vitre {

// The start menu of Windows 2000, with the banner at its side.
class StartMenu final : public QMenu {
    Q_OBJECT
public:
    StartMenu(Launcher&, ShellClient&, QWidget* parent = nullptr);

    // Also for the start menu of Windows XP
    QMenu* Programs() const { return m_programs; }
    QMenu* Documents() const { return m_documents; }

Q_SIGNALS:
    void Rebuilt();

protected:
    void paintEvent(QPaintEvent*) override;
    bool eventFilter(QObject*, QEvent*) override;

private:
    void Rebuild();
    void End(bool onlyLogOff);
    void Fill();
    void FillPrograms();
    void AddWinePrograms(std::vector<DesktopEntry> const& exported);
    void ProgramsChanged();
    void FillDocuments();
    void LoadBanner();
    QMenu* AddLargeMenu(char const* icon, QString const& text);
    void AddLarge(char const* icon, QString const& text, std::function<void()>);

    Launcher& m_launcher;
    ShellClient& m_shell;
    QMenu* m_programs { nullptr };
    QFileSystemWatcher* m_wineWatcher; // where its installers put shortcuts
    QMenu* m_documents { nullptr };
    QPixmap m_banner;
    bool m_hasBanner { true };
    std::string m_options; // the settings that it was filled with
    bool m_stale { false }; // the programs changed while it was open
};

}
