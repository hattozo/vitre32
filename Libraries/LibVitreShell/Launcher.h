// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreCore/DesktopEntry.h>

#include <QFileInfo>
#include <QIcon>
#include <QObject>

class QFileSystemWatcher;
class QWidget;

namespace Vitre {

// The installed programs, and how to start them.
class Launcher final : public QObject {
    Q_OBJECT
public:
    explicit Launcher(QObject* parent = nullptr);

    std::vector<DesktopEntry> const& Entries();
    DesktopEntry const* Find(QString const& id);
    DesktopEntry const* FindForWindow(QString const& appId);
    // That of its program, or else its own
    QIcon IconForWindow(QString const& appId, QIcon const& own);
    DesktopEntry const* FirstInCategory(char const* category);

    static QIcon IconFor(DesktopEntry const*);
    static QIcon IconForFile(QFileInfo const&);
    // For toolbars: gray until the pointer is over it. Without the pictures of
    // Windows, the icon called `fallback`.
    static QIcon ToolbarIcon(char const* name, char const* fallback);
    static bool IsLauncher(QFileInfo const& file) { return file.isFile() && file.suffix() == QLatin1String("desktop"); }
    // These report failures in a message box.
    void Launch(DesktopEntry const&, QStringList const& files = {});
    // Shows a directory, starts a launcher that the user trusts, or opens
    // anything else in the program chosen for its type. Programs and scripts are
    // run, unless they shall be shown in another program.
    void OpenFile(QFileInfo const&, bool mayRun = true);
    // Programs for Windows go to Wine. Scripts and programs without windows run
    // in a terminal, which stays open. Returns false for other files.
    bool RunProgram(QFileInfo const&);
    void OpenTerminal(QString const& directory);
    // The same as root, once an administrator has allowed it. A program for Windows gets a
    // Wine of root's own, as Wine works with nobody else's.
    void LaunchAsAdministrator(DesktopEntry const&);
    void RunAsAdministrator(QFileInfo const&);
    static QString AdministratorText(); // for menus: "Run as administrator" or "Run As..."
    static QIcon AdministratorIcon();
    // The visible programs that say they can open such files.
    std::vector<DesktopEntry> ProgramsFor(QFileInfo const&);
    std::vector<DesktopEntry> ProgramsForType(QString const& mimeType);
    // The one that the user or the desktop has chosen for this type.
    DesktopEntry const* DefaultFor(QFileInfo const&);
    DesktopEntry const* DefaultForType(QString const& mimeType);
    static bool SetDefault(QString const& mimeType, QString const& id) { return SetDefault(QStringList { mimeType }, id); }
    static bool SetDefault(QStringList const& mimeTypes, QString const& id);
    // Makes any executable file known as a program that opens files. It gets no
    // place in the menus. Nothing if it is not a program.
    static std::optional<DesktopEntry> AddProgram(QFileInfo const&);
    // `isUnknown`: nothing opens this type yet, so the choice is worth keeping.
    void AskAndOpen(QFileInfo const&, QWidget* parent = nullptr, bool isUnknown = false);
    // Lets the user choose the program for all files of this type. Returns its
    // id, or nothing.
    QString ChooseDefault(QFileInfo const&, QWidget* parent = nullptr);
    // The same without keeping it yet
    QString Choose(QString const& mimeType, QString const& subject, QWidget* parent);
    // `id` is that of its .desktop file, if there is one, by which other services
    // know the program.
    static bool Run(QStringList command, QString const& workingDirectory = {}, QString const& id = {});
    // The unit of systemd for a program, as other desktops call theirs.
    static QString ScopeFor(QString const& id, qint64 process);

Q_SIGNALS:
    void Changed(); // programs were installed or removed

private:
    bool RunInTerminal(QString const& name, QStringList const& command, QString const& directory = {}, bool keepOpen = false);
    static bool AskForTrust(QFileInfo const&, QString const& question);
    QStringList TerminalFor(QStringList const& command, bool keepOpen); // empty if there is none
    // What runs such a file. Nothing if it is no program.
    struct Start {
        QStringList command;
        bool inTerminal { false };
    };
    static std::optional<Start> StartOf(QFileInfo const&);

    std::vector<DesktopEntry> m_entries;
    QFileSystemWatcher* m_watcher;
    bool m_stale { true };
};

}
