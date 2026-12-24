// SPDX-License-Identifier: BSD-2-Clause
#include "Launcher.h"

#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QMessageBox>
#include <QProcess>
#include <QStyle>

namespace Serene {

Launcher::Launcher(QObject* parent)
    : QObject(parent)
    , m_watcher(new QFileSystemWatcher(this))
{
    for (auto const& dir : ApplicationDirs()) {
        if (auto const path = QString::fromStdString(dir.string()); QFileInfo(path).isDir())
            m_watcher->addPath(path);
    }
    connect(m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] { m_stale = true; });
}

std::vector<DesktopEntry> const& Launcher::Entries()
{
    if (m_stale)
        m_entries = LoadDesktopEntries();
    m_stale = false;
    return m_entries;
}

DesktopEntry const* Launcher::Find(QString const& id)
{
    for (auto const& entry : Entries()) {
        if (QString::fromStdString(entry.id).compare(id, Qt::CaseInsensitive) == 0)
            return &entry;
    }
    return nullptr;
}

DesktopEntry const* Launcher::FindForWindow(QString const& appId)
{
    if (appId.isEmpty())
        return nullptr;
    if (auto const* entry = Find(appId + QStringLiteral(".desktop")))
        return entry;
    for (auto const& entry : Entries()) {
        if (QString::fromStdString(entry.windowClass).compare(appId, Qt::CaseInsensitive) == 0)
            return &entry;
    }
    // "thunar" for "org.xfce.thunar.desktop".
    for (auto const& entry : Entries()) {
        auto const id = QString::fromStdString(entry.id).chopped(8);
        if (id.section(QLatin1Char('.'), -1).compare(appId, Qt::CaseInsensitive) == 0)
            return &entry;
    }
    return nullptr;
}

DesktopEntry const* Launcher::FirstInCategory(char const* category)
{
    for (auto const& entry : Entries()) {
        if (!entry.hidden && entry.HasCategory(category))
            return &entry;
    }
    return nullptr;
}

QIcon Launcher::IconFor(DesktopEntry const* entry)
{
    auto const fallback = [] {
        return QIcon::fromTheme(QStringLiteral("application-x-executable"), QApplication::style()->standardIcon(QStyle::SP_FileIcon));
    };
    if (!entry || entry->icon.empty())
        return fallback();
    auto const name = QString::fromStdString(entry->icon);
    if (name.startsWith(QLatin1Char('/')))
        return QFileInfo::exists(name) ? QIcon(name) : fallback();
    auto const icon = QIcon::fromTheme(name);
    return icon.isNull() ? fallback() : icon;
}

bool Launcher::Run(QStringList command, QString const& workingDirectory)
{
    if (command.isEmpty())
        return false;
    QProcess process;
    process.setProgram(command.takeFirst());
    process.setArguments(command);
    process.setWorkingDirectory(workingDirectory.isEmpty() ? QDir::homePath() : workingDirectory);
    return process.startDetached();
}

void Launcher::Launch(DesktopEntry const& entry)
{
    auto const name = QString::fromStdString(entry.name);
    QStringList command;
    for (auto const& word : entry.Command())
        command << QString::fromStdString(word);
    if (entry.terminal) {
        auto const* terminal = FirstInCategory("TerminalEmulator");
        if (!terminal) {
            QMessageBox::warning(nullptr, name, tr("%1 needs a terminal, but none is installed.").arg(name));
            return;
        }
        QStringList prefix;
        for (auto const& word : terminal->Command())
            prefix << QString::fromStdString(word);
        // -x takes separate arguments in Xfce's terminal, where -e doesn't.
        bool const xfce = prefix.value(0).endsWith(QLatin1String("xfce4-terminal"));
        command = prefix + QStringList { xfce ? QStringLiteral("-x") : QStringLiteral("-e") } + command;
    }
    if (!Run(command, QString::fromStdString(entry.workingDirectory)))
        QMessageBox::warning(nullptr, name, tr("%1 could not be started.").arg(name));
}

}
