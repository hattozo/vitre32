// SPDX-License-Identifier: BSD-2-Clause
#include "Launcher.h"

#include "OpenWithDialog.h"

#include <LibVitreCore/XdgPaths.h>

#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QMainWindow>
#include <QMessageBox>
#include <QMimeDatabase>
#include <QPainter>
#include <QPalette>
#include <QProcess>
#include <QStyle>
#include <QTimer>
#include <QUrl>

#include <algorithm>

namespace Vitre {

Launcher::Launcher(QObject* parent)
    : QObject(parent)
    , m_watcher(new QFileSystemWatcher(this))
{
    for (auto const& dir : ApplicationDirs()) {
        if (auto const path = QString::fromStdString(dir.string()); QFileInfo(path).isDir())
            m_watcher->addPath(path);
    }
    // Installing one program changes the directories many times.
    auto* settled = new QTimer(this);
    settled->setSingleShot(true);
    settled->setInterval(500);
    connect(settled, &QTimer::timeout, this, &Launcher::Changed);
    connect(m_watcher, &QFileSystemWatcher::directoryChanged, this, [this, settled] {
        m_stale = true;
        settled->start();
    });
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
    return FindEntryForWindow(Entries(), appId.toStdString());
}

DesktopEntry const* Launcher::FirstInCategory(char const* category)
{
    DesktopEntry const* first = nullptr;
    for (auto const& entry : Entries()) {
        if (entry.hidden || !entry.HasCategory(category))
            continue;
        // Vitre32's own go before others.
        if (entry.id.starts_with("org.vitre32."))
            return &entry;
        if (!first)
            first = &entry;
    }
    return first;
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

QIcon Launcher::ToolbarIcon(char const* name, char const* fallback)
{
    auto const base = QStringLiteral("toolbar-") + QLatin1String(name);
    auto const normal = QIcon::fromTheme(base).pixmap(16, 16);
    if (normal.isNull())
        return QIcon::fromTheme(QLatin1String(fallback));
    QIcon icon(normal);
    auto const hot = QIcon::fromTheme(base + QStringLiteral("-hot")).pixmap(16, 16);
    icon.addPixmap(hot, QIcon::Active);
    icon.addPixmap(hot, QIcon::Normal, QIcon::On);
    icon.addPixmap(hot, QIcon::Active, QIcon::On);
    // Windows embosses them, in the colors of the scheme.
    auto const palette = QGuiApplication::palette();
    QPixmap disabled(17, 17); // with room for the light edge
    disabled.fill(Qt::transparent);
    QPainter painter(&disabled);
    for (auto const& [offset, role] : { std::pair { 1, QPalette::Light }, { 0, QPalette::Dark } }) {
        // Everything that is not white counts as the shape.
        auto shape = normal.toImage().convertToFormat(QImage::Format_ARGB32);
        for (int y = 0; y < shape.height(); ++y) {
            for (int x = 0; x < shape.width(); ++x) {
                auto const pixel = shape.pixel(x, y);
                shape.setPixel(x, y, qAlpha(pixel) && (pixel & 0xffffff) != 0xffffff ? palette.color(QPalette::Active, role).rgba() : 0);
            }
        }
        painter.drawImage(offset, offset, shape);
    }
    painter.end();
    icon.addPixmap(disabled, QIcon::Disabled);
    return icon;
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

void Launcher::Launch(DesktopEntry const& entry, QStringList const& files)
{
    auto const name = QString::fromStdString(entry.name);
    QStringList command;
    std::vector<std::string> names;
    for (auto const& file : files)
        names.push_back(file.toStdString());
    for (auto const& word : entry.Command(names))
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

QIcon Launcher::IconForFile(QFileInfo const& file)
{
    if (file.isDir())
        return QIcon::fromTheme(QStringLiteral("folder"));
    auto const type = QMimeDatabase().mimeTypeForFile(file);
    for (auto const& name : { type.iconName(), type.genericIconName(), QStringLiteral("unknown") }) {
        if (auto const icon = QIcon::fromTheme(name); !icon.isNull())
            return icon;
    }
    return {};
}

std::vector<DesktopEntry> Launcher::ProgramsFor(QFileInfo const& file)
{
    auto const type = QMimeDatabase().mimeTypeForFile(file);
    std::vector<DesktopEntry> programs;
    for (auto const& name : QStringList(type.name()) + type.allAncestors()) {
        // Everything is a stream of bytes; that says nothing.
        if (name == QLatin1String("application/octet-stream"))
            continue;
        for (auto const& entry : Entries()) {
            bool const matches = std::find(entry.mimeTypes.begin(), entry.mimeTypes.end(), name.toStdString()) != entry.mimeTypes.end();
            bool const known = std::any_of(programs.begin(), programs.end(), [&](auto const& other) { return other.id == entry.id; });
            if (matches && !known && !entry.hidden)
                programs.push_back(entry);
        }
    }
    return programs;
}

// See the "Association between MIME types and applications" specification.
DesktopEntry const* Launcher::DefaultFor(QFileInfo const& file)
{
    std::vector<std::filesystem::path> directories { XdgPaths::SettingsFile().parent_path().parent_path() };
    auto const system = qEnvironmentVariable("XDG_CONFIG_DIRS", QStringLiteral("/etc/xdg"));
    for (auto const& directory : system.split(QLatin1Char(':'), Qt::SkipEmptyParts))
        directories.push_back(directory.toStdString());
    for (auto const& directory : ApplicationDirs())
        directories.push_back(directory);
    std::vector<ConfigFile> lists;
    for (auto const& directory : directories) {
        for (auto const* name : { "vitre32-mimeapps.list", "mimeapps.list" }) {
            if (auto list = ConfigFile::Load(directory / name))
                lists.push_back(std::move(*list));
        }
    }
    auto const type = QMimeDatabase().mimeTypeForFile(file);
    for (auto const& name : QStringList(type.name()) + type.aliases() + type.allAncestors()) {
        if (name == QLatin1String("application/octet-stream"))
            continue;
        for (auto const& list : lists) {
            auto const programs = QString::fromStdString(list.Get("Default Applications", name.toStdString()).value_or(""));
            for (auto const& id : programs.split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
                if (auto const* entry = Find(id.trimmed()))
                    return entry;
            }
        }
    }
    return nullptr;
}

bool Launcher::SetDefault(QString const& mimeType, QString const& id)
{
    auto const path = XdgPaths::SettingsFile().parent_path().parent_path() / "mimeapps.list";
    auto list = ConfigFile::Load(path).value_or(ConfigFile {});
    list.Set("Default Applications", mimeType.toStdString(), id.toStdString() + ";");
    return list.Save(path);
}

void Launcher::AskAndOpen(QFileInfo const& file, QWidget* parent)
{
    OpenWithDialog dialog(file.fileName(), ProgramsFor(file), Entries(), parent);
    auto const type = QMimeDatabase().mimeTypeForFile(file);
    dialog.OfferDefault(type.comment());
    if (dialog.exec() != QDialog::Accepted)
        return;
    auto const id = dialog.Chosen();
    if (dialog.IsDefault() && !SetDefault(type.name(), id))
        QMessageBox::warning(parent, tr("Open With"), tr("The choice could not be saved."));
    if (auto const* program = Find(id))
        Launch(*program, { file.absoluteFilePath() });
}

void Launcher::OpenFile(QFileInfo const& file)
{
    if (!IsLauncher(file)) {
        auto const manager = QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager");
        if (file.isDir() && QFileInfo(manager).isExecutable() && Run({ manager, file.absoluteFilePath() }))
            return;
        if (auto const* program = DefaultFor(file))
            Launch(*program, { file.absoluteFilePath() });
        else if (auto const programs = ProgramsFor(file); programs.size() == 1)
            Launch(programs.front(), { file.absoluteFilePath() });
        else
            AskAndOpen(file, qobject_cast<QMainWindow*>(QApplication::activeWindow())); // not of the desktop
        return;
    }
    auto const config = ConfigFile::Load(file.filePath().toStdString());
    auto const entry = config ? DesktopEntry::FromConfig(*config, file.fileName().toStdString(), "") : std::nullopt;
    if (!entry) {
        QMessageBox::warning(nullptr, tr("Open"), tr("\"%1\" does not start a program that is installed.").arg(file.fileName()));
        return;
    }
    // Such a file can look like anything and run anything, and may be a
    // download. As elsewhere, being executable means that the user trusts it.
    if (!file.isExecutable()) {
        auto const answer = QMessageBox::question(nullptr, tr("Untrusted Program"),
            tr("\"%1\" wants to run this command:\n\n%2\n\nDo you trust it?").arg(file.fileName(), QString::fromStdString(entry->exec)),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (answer != QMessageBox::Yes)
            return;
        QFile::setPermissions(file.filePath(), file.permissions() | QFileDevice::ExeOwner);
    }
    Launch(*entry);
}

void Launcher::OpenTerminal(QString const& directory)
{
    auto const* terminal = FirstInCategory("TerminalEmulator");
    QStringList command;
    if (terminal) {
        for (auto const& word : terminal->Command())
            command << QString::fromStdString(word);
    }
    if (!Run(command, directory))
        QMessageBox::warning(nullptr, tr("Terminal"), tr("No terminal could be started."));
}

}
