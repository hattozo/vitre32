// SPDX-License-Identifier: BSD-2-Clause
#include "Launcher.h"

#include "Restrictions.h"

#include "MissingParts.h"
#include "OpenWithDialog.h"
#include "ProgramFile.h"
#include "RootDialog.h"
#include "RootFiles.h"
#include "Usage.h"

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
#include <QSet>
#include <QStandardPaths>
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

// "Add/Remove Software" could be ours. Such names get that of the program:
// "Add/Remove Software (Pamac)".
static void NamePackageManager(DesktopEntry& entry)
{
    auto const command = entry.Command();
    if (!entry.HasCategory("PackageManager") || entry.id.starts_with("org.vitre32.") || command.empty())
        return;
    auto maker = QFileInfo(QString::fromStdString(command.front())).fileName().section(QLatin1Char('-'), 0, 0);
    if (maker.size() < 3 || QString::fromStdString(entry.name).contains(maker, Qt::CaseInsensitive) || maker == QLatin1String("flatpak") || maker == QLatin1String("env"))
        return;
    maker[0] = maker[0].toUpper();
    entry.name += " (" + maker.toStdString() + ")";
}

std::vector<DesktopEntry> const& Launcher::Entries()
{
    if (m_stale) {
        m_entries = LoadDesktopEntries();
        for (auto& entry : m_entries)
            NamePackageManager(entry);
    }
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

QIcon Launcher::IconForWindow(QString const& appId, QIcon const& own)
{
    auto const* entry = FindForWindow(appId);
    return !entry && !own.isNull() ? own : IconFor(entry);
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
    if (auto const themed = QIcon::fromTheme(base); themed.availableSizes().contains(QSize(24, 24))) {
        // Those of Windows XP are in color, and pale when disabled.
        auto const large = themed.pixmap(QSize(24, 24), 1.0);
        auto const hot = QIcon::fromTheme(base + QStringLiteral("-hot")).pixmap(QSize(24, 24), 1.0);
        QIcon icon;
        auto gray = large.toImage().convertToFormat(QImage::Format_ARGB32);
        for (int y = 0; y < gray.height(); ++y) {
            for (int x = 0; x < gray.width(); ++x) {
                auto const pixel = gray.pixel(x, y);
                int const value = 128 + qGray(pixel) / 2;
                gray.setPixel(x, y, qRgba(value, value, value, qAlpha(pixel) * 2 / 3));
            }
        }
        for (int const size : { 24, 16 }) {
            auto const fit = [size](QImage const& image) { return QPixmap::fromImage(image.scaled(size, size, Qt::KeepAspectRatio, Qt::SmoothTransformation)); };
            icon.addPixmap(fit(large.toImage()), QIcon::Normal);
            icon.addPixmap(fit(hot.toImage()), QIcon::Active);
            icon.addPixmap(fit(gray), QIcon::Disabled);
        }
        return icon;
    }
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

QString Launcher::ScopeFor(QString const& id, qint64 process)
{
    auto name = id;
    if (name.endsWith(QLatin1String(".desktop")))
        name.chop(8);
    // The rules of systemd. A dash separates the parts of the name.
    QString escaped;
    for (char const c : name.toUtf8()) {
        bool const isPlain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == ':' || (c == '.' && !escaped.isEmpty());
        escaped += isPlain ? QString(QLatin1Char(c)) : QStringLiteral("\\x%1").arg(uchar(c), 2, 16, QLatin1Char('0'));
    }
    return QStringLiteral("app-vitre32-%1-%2.scope").arg(escaped).arg(process);
}

bool Launcher::Run(QStringList command, QString const& workingDirectory, QString const& id)
{
    if (command.isEmpty())
        return false;
    if (!Restrictions::Allows(command)) {
        Restrictions::Tell();
        return true; // that is all there is to say
    }
    if (RootFiles::StartFromWindow(command, workingDirectory, id))
        return true;
    // The portal only lets programs with a name use global shortcuts and some
    // other things. It has to be there before the program starts any others.
    auto const helper = QCoreApplication::applicationDirPath() + QStringLiteral("/StartProgram");
    bool const hasSystemd = QFileInfo::exists(qEnvironmentVariable("XDG_RUNTIME_DIR") + QStringLiteral("/systemd/private"));
    if (!id.isEmpty() && hasSystemd && QFileInfo(helper).isExecutable()) {
        if (QStandardPaths::findExecutable(command.first()).isEmpty())
            return false;
        command = QStringList { helper, id } + command;
    }
    QProcess process;
    process.setProgram(command.takeFirst());
    process.setArguments(command);
    process.setWorkingDirectory(workingDirectory.isEmpty() ? QDir::homePath() : workingDirectory);
    return process.startDetached();
}

void Launcher::Launch(DesktopEntry const& entry, QStringList const& files)
{
    CountUse(QString::fromStdString(entry.id));
    auto const name = QString::fromStdString(entry.name);
    QStringList command;
    std::vector<std::string> names;
    for (auto const& file : files)
        names.push_back(file.toStdString());
    for (auto const& word : entry.Command(names))
        command << QString::fromStdString(word);
    if (entry.id == "org.vitre32.MediaPlayer.desktop" && !MissingParts::Require(QStringLiteral("multimedia")))
        return;
    if (entry.terminal)
        RunInTerminal(name, command, QString::fromStdString(entry.workingDirectory));
    else if (!Run(command, QString::fromStdString(entry.workingDirectory), QString::fromStdString(entry.id)))
        QMessageBox::warning(nullptr, name, tr("%1 could not be started.").arg(name));
}

QStringList Launcher::TerminalFor(QStringList const& command, bool keepOpen)
{
    auto const* terminal = FirstInCategory("TerminalEmulator");
    if (!terminal)
        return {};
    QStringList prefix;
    for (auto const& word : terminal->Command())
        prefix << QString::fromStdString(word);
    // Only known for our own
    if (keepOpen && terminal->id == "org.vitre32.Terminal.desktop")
        prefix << QStringLiteral("-k");
    // -x takes separate arguments in Xfce's terminal, where -e doesn't.
    bool const xfce = prefix.value(0).endsWith(QLatin1String("xfce4-terminal"));
    return prefix + QStringList { xfce ? QStringLiteral("-x") : QStringLiteral("-e") } + command;
}

bool Launcher::RunInTerminal(QString const& name, QStringList const& command, QString const& directory, bool keepOpen)
{
    auto const all = TerminalFor(command, keepOpen);
    if (all.isEmpty()) {
        QMessageBox::warning(nullptr, name, tr("%1 needs a terminal, but none is installed.").arg(name));
        return false;
    }
    if (Run(all, directory))
        return true;
    QMessageBox::warning(nullptr, name, tr("%1 could not be started.").arg(name));
    return false;
}

QString Launcher::AdministratorText() { return XdgPaths::IsSince("Vista") ? tr("Run as &administrator") : tr("Run &As..."); }
QIcon Launcher::AdministratorIcon() { return XdgPaths::IsSince("Vista") ? QIcon::fromTheme(QStringLiteral("vitre32-shield"), QIcon::fromTheme(QStringLiteral("security-high"))) : QIcon(); }

void Launcher::LaunchAsAdministrator(DesktopEntry const& entry)
{
    QStringList command;
    for (auto const& word : entry.Command())
        command << QString::fromStdString(word);
    if (entry.terminal)
        command = TerminalFor(command, false);
    if (command.isEmpty())
        return;
    CountUse(QString::fromStdString(entry.id));
    RootDialog::Launch({ .name = QString::fromStdString(entry.name), .icon = IconFor(&entry), .program = QStandardPaths::findExecutable(command.first()), .command = command, .directory = QString::fromStdString(entry.workingDirectory) });
}

void Launcher::RunAsAdministrator(QFileInfo const& file)
{
    if (IsLauncher(file)) {
        auto const config = ConfigFile::Load(file.filePath().toStdString());
        if (auto const entry = config ? DesktopEntry::FromConfig(*config, file.fileName().toStdString(), QLocale().name().toStdString()) : std::nullopt)
            LaunchAsAdministrator(*entry);
        return;
    }
    auto const start = StartOf(file);
    if (!start || (ProgramTypeOf(file) == ProgramType::Windows && !MissingParts::Require(QStringLiteral("wine"))))
        return;
    auto const command = start->inTerminal ? TerminalFor(start->command, true) : start->command;
    if (command.isEmpty()) {
        QMessageBox::warning(nullptr, file.fileName(), tr("%1 needs a terminal, but none is installed.").arg(file.fileName()));
        return;
    }
    RootDialog::Launch({ .name = file.fileName(), .icon = IconForFile(file), .program = file.absoluteFilePath(), .command = command, .directory = file.absolutePath() });
}

// A file can be a download, and running it can do anything. As elsewhere, being
// executable means that the user trusts it.
bool Launcher::AskForTrust(QFileInfo const& file, QString const& question)
{
    if (file.isExecutable())
        return true;
    if (QMessageBox::question(nullptr, tr("Untrusted Program"), question, QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return false;
    QFile::setPermissions(file.filePath(), file.permissions() | QFileDevice::ExeOwner);
    return true;
}

std::optional<Launcher::Start> Launcher::StartOf(QFileInfo const& file)
{
    auto const type = ProgramTypeOf(file);
    if (type == ProgramType::None)
        return {};
    auto const path = file.absoluteFilePath();
    if (type == ProgramType::Windows) {
        QStringList command { QStringLiteral("wine") };
        auto const suffix = file.suffix().toLower();
        if (suffix == QLatin1String("msi"))
            command << QStringLiteral("msiexec") << QStringLiteral("/i");
        else if (suffix == QLatin1String("bat") || suffix == QLatin1String("cmd"))
            command << QStringLiteral("cmd") << QStringLiteral("/c");
        command << path;
        auto const details = ReadProgramDetails(file);
        return Start { command, command.size() == 4 ? suffix != QLatin1String("msi") : details && details->kind == Import::ProgramDetails::Kind::Console };
    }
    if (type == ProgramType::Script) {
        // One without a "#!" line is for the shell.
        QFile script(path);
        bool const hasInterpreter = file.isExecutable() && script.open(QIODevice::ReadOnly) && script.read(2) == "#!";
        return Start { hasInterpreter ? QStringList { path } : QStringList { QStringLiteral("/bin/sh"), path }, true };
    }
    auto const details = ReadProgramDetails(file);
    // An AppImage is a small static program that starts another.
    bool const hasWindow = (details && details->kind == Import::ProgramDetails::Kind::Window) || file.suffix().compare(QLatin1String("AppImage"), Qt::CaseInsensitive) == 0;
    return Start { { path }, !hasWindow };
}

bool Launcher::RunProgram(QFileInfo const& file)
{
    auto const type = ProgramTypeOf(file);
    if (type == ProgramType::None)
        return false;
    if (type == ProgramType::Windows) {
        if (!MissingParts::Require(QStringLiteral("wine")))
            return true;
    } else if (!AskForTrust(file, tr("\"%1\" is a program that is not marked as executable. It may have been downloaded.\n\nDo you trust it and want to run it?").arg(file.fileName()))) {
        return true;
    }
    auto const start = StartOf(QFileInfo(file.filePath())); // it may be executable only now
    if (!start)
        return true;
    if (start->inTerminal)
        RunInTerminal(file.fileName(), start->command, file.absolutePath(), true);
    else if (!Run(start->command, file.absolutePath()))
        QMessageBox::warning(nullptr, file.fileName(), tr("%1 could not be started.").arg(file.fileName()));
    return true;
}

QIcon Launcher::IconForFile(QFileInfo const& file)
{
    if (file.isDir())
        return QIcon::fromTheme(QStringLiteral("folder"));
    if (auto const icon = ReadProgramIcon(file); !icon.isNull())
        return icon;
    auto const type = QMimeDatabase().mimeTypeForFile(file);
    // GNOME's theme, which stands behind all others, has these. Windows has its own
    // picture for what it doesn't know.
    static QSet<QString> const s_foreign { QStringLiteral("application-x-generic"), QStringLiteral("application-certificate"), QStringLiteral("application-x-addon"), QStringLiteral("application-x-appliance"),
        QStringLiteral("application-x-firmware"), QStringLiteral("inode-symlink"), QStringLiteral("model"), QStringLiteral("text-x-preview"), QStringLiteral("x-package-repository") };
    for (auto const& name : { type.iconName(), type.genericIconName(), QStringLiteral("unknown") }) {
        if (s_foreign.contains(name))
            continue;
        if (auto const icon = QIcon::fromTheme(name); !icon.isNull())
            return icon;
    }
    return {};
}

std::vector<DesktopEntry> Launcher::ProgramsFor(QFileInfo const& file) { return ProgramsForType(QMimeDatabase().mimeTypeForFile(file).name()); }

// It may be one that no file has, such as x-scheme-handler/https.
std::vector<DesktopEntry> Launcher::ProgramsForType(QString const& mimeType)
{
    std::vector<DesktopEntry> programs;
    for (auto const& name : QStringList(mimeType) + QMimeDatabase().mimeTypeForName(mimeType).allAncestors()) {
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
DesktopEntry const* Launcher::DefaultFor(QFileInfo const& file) { return DefaultForType(QMimeDatabase().mimeTypeForFile(file).name()); }

DesktopEntry const* Launcher::DefaultForType(QString const& mimeType)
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
    auto const type = QMimeDatabase().mimeTypeForName(mimeType);
    for (auto const& name : QStringList(mimeType) + type.aliases() + type.allAncestors()) {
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

bool Launcher::SetDefault(QStringList const& mimeTypes, QString const& id)
{
    auto const path = XdgPaths::SettingsFile().parent_path().parent_path() / "mimeapps.list";
    auto list = ConfigFile::Load(path).value_or(ConfigFile {});
    for (auto const& type : mimeTypes)
        list.Set("Default Applications", type.toStdString(), id.toStdString() + ";");
    return list.Save(path);
}

std::optional<DesktopEntry> Launcher::AddProgram(QFileInfo const& program)
{
    auto const type = ProgramTypeOf(program);
    if (type != ProgramType::Windows && !(program.isFile() && program.isExecutable()))
        return {};
    // As the specification of .desktop files wants it
    auto path = program.absoluteFilePath();
    for (auto const* special : { "\\", "\"", "`", "$" })
        path.replace(QLatin1String(special), QLatin1Char('\\') + QLatin1String(special));
    path.replace(QLatin1Char('%'), QLatin1String("%%"));
    ConfigFile entry;
    auto const set = [&](char const* key, QString const& value) { entry.Set("Desktop Entry", key, value.toStdString()); };
    set("Type", QStringLiteral("Application"));
    set("Name", program.completeBaseName());
    set("Exec", (type == ProgramType::Windows ? QStringLiteral("wine \"%1\" %f") : QStringLiteral("\"%1\" %f")).arg(path));
    set("NoDisplay", QStringLiteral("true"));
    auto name = program.completeBaseName().toLower();
    for (auto& c : name) {
        if (!c.isLetterOrNumber())
            c = QLatin1Char('-');
    }
    auto const directory = QString::fromStdString((XdgPaths::DataHome() / "applications").string());
    QDir().mkpath(directory);
    for (int i = 1; i < 1000; ++i) {
        auto const id = (i == 1 ? QStringLiteral("vitre32-open-%1.desktop").arg(name) : QStringLiteral("vitre32-open-%1-%2.desktop").arg(name).arg(i));
        auto const file = (directory + QLatin1Char('/') + id).toStdString();
        auto const existing = ConfigFile::Load(file);
        if (existing && existing->Get("Desktop Entry", "Exec") != entry.Get("Desktop Entry", "Exec"))
            continue; // another program of this name
        if (!existing && !entry.Save(file))
            return {};
        return DesktopEntry::FromConfig(entry, id.toStdString(), "");
    }
    return {};
}

void Launcher::AskAndOpen(QFileInfo const& file, QWidget* parent, bool isUnknown)
{
    OpenWithDialog dialog(file.fileName(), ProgramsFor(file), Entries(), parent);
    auto const type = QMimeDatabase().mimeTypeForFile(file);
    dialog.OfferDefault(type.comment(), isUnknown);
    if (dialog.exec() != QDialog::Accepted)
        return;
    auto const id = dialog.Chosen();
    if (dialog.IsDefault() && !SetDefault(type.name(), id))
        QMessageBox::warning(parent, tr("Open With"), tr("The choice could not be saved."));
    m_stale = true; // it may be a new one
    if (auto const* program = Find(id))
        Launch(*program, { file.absoluteFilePath() });
}

QString Launcher::ChooseDefault(QFileInfo const& file, QWidget* parent)
{
    OpenWithDialog dialog(file.fileName(), ProgramsFor(file), Entries(), parent);
    if (dialog.exec() != QDialog::Accepted)
        return {};
    m_stale = true;
    auto const id = dialog.Chosen();
    if (!SetDefault(QMimeDatabase().mimeTypeForFile(file).name(), id)) {
        QMessageBox::warning(parent, tr("Open With"), tr("The choice could not be saved."));
        return {};
    }
    return id;
}

QString Launcher::Choose(QString const& mimeType, QString const& subject, QWidget* parent)
{
    OpenWithDialog dialog(subject, ProgramsForType(mimeType), Entries(), parent);
    if (auto const* program = DefaultForType(mimeType))
        dialog.Select(QString::fromStdString(program->id));
    if (dialog.exec() != QDialog::Accepted)
        return {};
    m_stale = true; // it may be a new one
    return dialog.Chosen();
}

void Launcher::OpenFile(QFileInfo const& file, bool mayRun)
{
    if (!IsLauncher(file)) {
        auto const manager = QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager");
        if (file.isDir() && QFileInfo(manager).isExecutable() && Run({ manager, file.absoluteFilePath() }))
            return;
        // First, as every script is also a text, which has a program.
        if (mayRun && RunProgram(file))
            return;
        // That one would only run it after all.
        if (auto const* program = DefaultFor(file); program && program->id != "org.vitre32.RunProgram.desktop")
            Launch(*program, { file.absoluteFilePath() });
        else if (auto const programs = ProgramsFor(file); programs.size() == 1)
            Launch(programs.front(), { file.absoluteFilePath() });
        else
            AskAndOpen(file, qobject_cast<QMainWindow*>(QApplication::activeWindow()), programs.empty()); // not of the desktop
        return;
    }
    auto const config = ConfigFile::Load(file.filePath().toStdString());
    auto const entry = config ? DesktopEntry::FromConfig(*config, file.fileName().toStdString(), "") : std::nullopt;
    if (!entry) {
        QMessageBox::warning(nullptr, tr("Open"), tr("\"%1\" does not start a program that is installed.").arg(file.fileName()));
        return;
    }
    // Such a file can look like anything and run anything.
    if (AskForTrust(file, tr("\"%1\" wants to run this command:\n\n%2\n\nDo you trust it?").arg(file.fileName(), QString::fromStdString(entry->exec))))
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
