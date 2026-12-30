// SPDX-License-Identifier: BSD-2-Clause
#include "ProgramMenu.h"

#include "Look.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/DesktopIcons.h>
#include <LibVitreShell/FileClipboard.h>
#include <LibVitreShell/Libraries.h>
#include <LibVitreShell/MakeShortcuts.h>
#include <LibVitreShell/ProgramFile.h>
#include <LibVitreWayland/ShellClient.h>

#include <QAction>
#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QInputDialog>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QStandardPaths>
#include <QTimer>

namespace Vitre {

static QString Tr(char const* text) { return QCoreApplication::translate("Vitre::ProgramMenu", text); }

static constexpr char s_id[] = "vitreProgram";
static constexpr char s_file[] = "vitreProgramFile";
static constexpr char s_target[] = "vitreProgramTarget";
static constexpr char s_name[] = "vitreProgramName";

void ProgramShortcut::KeepIn(QAction& action) const
{
    action.setProperty(s_id, id);
    action.setProperty(s_file, file);
    action.setProperty(s_target, target);
    action.setProperty(s_name, name);
}

ProgramShortcut ProgramShortcut::Of(QAction const& action) { return { action.property(s_id).toString(), action.property(s_file).toString(), action.property(s_target).toString(), action.property(s_name).toString() }; }
ProgramShortcut ProgramShortcut::Of(DesktopEntry const& entry) { return { QString::fromStdString(entry.id), QString::fromStdString(entry.path.string()), {}, QString::fromStdString(entry.name) }; }

static ConfigFile Settings() { return ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}); }
static QStringList List(ConfigFile const& settings, char const* section, char const* key) { return QString::fromStdString(settings.Get(section, key).value_or("")).split(QLatin1Char(','), Qt::SkipEmptyParts); }

static bool IsOfUser(QString const& file) { return QFileInfo(QFileInfo(file).path()).isWritable(); }

// Those that belong to the system stay for all others, so this user only doesn't see them.
static void Delete(ProgramShortcut const& program)
{
    QMessageBox box(QMessageBox::Question, Tr("Confirm Shortcut Delete"),
        Tr("Are you sure you want to delete the shortcut to \"%1\"?\n\nThe program itself stays. To remove it, use %2.").arg(program.name, XdgPaths::IsSince("Vista") ? Tr("Programs and Features") : Tr("Add or Remove Programs")), QMessageBox::Yes | QMessageBox::No);
    MarkAsDialog(box);
    if (box.exec() != QMessageBox::Yes)
        return;
    if (IsOfUser(program.file)) {
        if (!QFile::moveToTrash(program.file))
            QMessageBox::warning(nullptr, Tr("Confirm Shortcut Delete"), Tr("The shortcut could not be deleted."));
        // One of the system may lie below it.
        auto const other = program.id.isEmpty() ? QString() : QStandardPaths::locate(QStandardPaths::ApplicationsLocation, program.id);
        if (other.isEmpty())
            return;
    }
    auto settings = Settings();
    auto hidden = List(settings, "StartMenu", "Hidden");
    if (hidden.contains(program.id))
        return;
    hidden << program.id;
    settings.Set("StartMenu", "Hidden", hidden.join(QLatin1Char(',')).toStdString());
    settings.Save(XdgPaths::SettingsFile());
}

// One of the system gets a copy in the directory of the user, which comes first.
static void Rename(ProgramShortcut const& program)
{
    QInputDialog dialog;
    dialog.setWindowTitle(Tr("Rename"));
    dialog.setLabelText(Tr("&New name:"));
    dialog.setTextValue(program.name);
    MarkAsDialog(dialog);
    if (dialog.exec() != QDialog::Accepted)
        return;
    auto const name = dialog.textValue().trimmed();
    if (name.isEmpty() || name == program.name)
        return;
    auto const fail = [] { QMessageBox::warning(nullptr, Tr("Rename"), Tr("The shortcut could not be renamed. Perhaps that name is taken.")); };
    if (program.id.isEmpty()) {
        QFileInfo const file(program.file);
        if (name.contains(QLatin1Char('/')) || !QFile::rename(program.file, file.path() + QLatin1Char('/') + name + QLatin1Char('.') + file.suffix()))
            fail();
        return;
    }
    auto entry = ConfigFile::Load(program.file.toStdString());
    if (!entry)
        return fail();
    // In the language of the user as well, which would win
    auto const language = QLocale().name();
    for (auto const& key : entry->Keys("Desktop Entry")) {
        if (key == "Name[" + language.toStdString() + "]" || key == "Name[" + language.section(QLatin1Char('_'), 0, 0).toStdString() + "]" || key.starts_with("X-Vitre32-Name"))
            entry->Set("Desktop Entry", key, name.toStdString());
    }
    entry->Set("Desktop Entry", "Name", name.toStdString());
    auto const directory = QString::fromStdString((XdgPaths::DataHome() / "applications").string());
    if (!QDir().mkpath(directory) || !entry->Save((directory + QLatin1Char('/') + program.id).toStdString()))
        fail();
}

// Whatever opens a window waits until the menus are gone.
static QAction* Add(QMenu& menu, QString const& text, std::function<void()> act, QIcon const& icon = {})
{
    return menu.addAction(icon, text, qApp, [act = std::move(act)] {
        for (int i = 0; i < 20; ++i) {
            if (auto* popup = QApplication::activePopupWidget())
                popup->close();
        }
        QTimer::singleShot(0, qApp, act);
    });
}

static void RunExplorer(QStringList const& arguments) { Launcher::Run(QStringList { QCoreApplication::applicationDirPath() + QStringLiteral("/FileManager") } + arguments); }

// Asks for another name; empty if there is none
static QString AskForName(QString const& now)
{
    QInputDialog dialog;
    dialog.setWindowTitle(Tr("Rename"));
    dialog.setLabelText(Tr("&New name:"));
    dialog.setTextValue(now);
    MarkAsDialog(dialog);
    if (dialog.exec() != QDialog::Accepted)
        return {};
    auto const name = dialog.textValue().trimmed();
    return name == now || name.contains(QLatin1Char('/')) ? QString() : name;
}

static void ChangeIcon(std::string const& key, std::optional<std::string> const& value)
{
    auto settings = Settings();
    if (value)
        settings.Set("DesktopIcons", key, *value);
    else
        settings.Remove("DesktopIcons", key);
    settings.Save(XdgPaths::SettingsFile());
}

static std::optional<DesktopIcon> IconOf(char const* id)
{
    for (auto const& icon : DesktopIcon::All(Settings())) {
        if (qstrcmp(icon.id, id) == 0)
            return icon;
    }
    return {};
}

QString NameOfIcon(char const* id, QString const& usual)
{
    auto const icon = IconOf(id);
    return icon && icon->name != icon->usualName ? icon->name : usual;
}

void FillPlaceMenu(QMenu& menu, StartPlace const& place, std::function<void()> open, std::function<void()> properties, std::function<void()> changed)
{
    using Kind = StartPlace::Kind;
    bool const isSeven = XdgPaths::IsSince("7");
    bool const isXp = !XdgPaths::IsSince("Vista");
    auto const documents = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    bool const isFolder = place.kind == Kind::Home || place.kind == Kind::Folder;
    auto const address = isFolder ? place.path : place.kind == Kind::Computer ? QStringLiteral("computer:/") : place.kind == Kind::ControlPanel && isXp ? QStringLiteral("control:/") : QString();
    // The icon on the desktop that is the same
    char const* const id = place.kind == Kind::Home && !isXp ? "Home" : place.kind == Kind::Computer ? "Computer" : place.kind == Kind::ControlPanel && isSeven ? "ControlPanel" : isXp && place.path == documents ? "Documents" : nullptr;
    auto const icon = id ? IconOf(id) : std::nullopt;

    menu.setDefaultAction(Add(menu, Tr("&Open"), std::move(open)));
    if (!isSeven && !address.isEmpty())
        Add(menu, Tr("E&xplore"), [address] { RunExplorer({ QStringLiteral("--explore"), address }); });
    if (isXp && !address.isEmpty() && place.kind != Kind::ControlPanel)
        Add(menu, Tr("S&earch..."), [folder = isFolder ? address : QStringLiteral("/")] { RunExplorer({ QStringLiteral("--search-in"), folder }); });
    if (place.kind == Kind::Computer)
        Add(menu, Tr("Mana&ge"), [] { Launcher::Run({ QCoreApplication::applicationDirPath() + QStringLiteral("/Console"), QStringLiteral("computer") }); }, isSeven ? Launcher::AdministratorIcon() : QIcon());
    if (isSeven && isFolder) {
        auto* include = menu.addMenu(Tr("&Include in library"));
        for (auto const& library : Library::All()) {
            auto* action = include->addAction(library.Icon(), QString(library.name).replace(QLatin1Char('&'), QLatin1String("&&")), qApp, [included = library, folder = place.path] {
                auto library = included;
                library.folders << folder;
                if (library.save.isEmpty())
                    library.save = folder;
                Library::Save(library);
            });
            action->setEnabled(!library.folders.contains(place.path));
        }
    }
    auto const library = place.kind == Kind::Library ? Library::Find(place.path) : std::nullopt;
    if (library) {
        menu.addSeparator();
        menu.addAction(library->isShown ? Tr("Don't sho&w in navigation pane") : Tr("Sho&w in navigation pane"), qApp, [now = *library] {
            auto library = now;
            library.isShown = !library.isShown;
            Library::Save(library);
        });
    }
    // What a library stands for is the folder where new files go.
    auto const folder = isFolder ? place.path : library ? library->SaveFolder() : QString();
    if (!folder.isEmpty()) {
        if (place.kind != Kind::Home && !id) {
            menu.addSeparator();
            auto* to = menu.addMenu(isSeven ? Tr("Se&nd to") : Tr("Se&nd To"));
            to->addAction(QIcon::fromTheme(QStringLiteral("user-desktop")), Tr("Desktop (create shortcut)"), qApp, [folder] { MakeShortcuts({ folder }, QStandardPaths::writableLocation(QStandardPaths::DesktopLocation)); });
        }
        menu.addSeparator();
        menu.addAction(Tr("&Copy"), qApp, [folder] { FileClipboard::Set({ folder }, false); });
    }
    if (icon) {
        menu.addSeparator();
        auto* shown = menu.addAction(Tr("Show on &Desktop"), qApp, [icon = *icon] { ChangeIcon(icon.id, icon.isShown ? "false" : "true"); });
        shown->setCheckable(true);
        shown->setChecked(icon->isShown);
        if (place.kind != Kind::Home && place.kind != Kind::ControlPanel) {
            Add(menu, Tr("Rena&me"), [icon = *icon, changed] {
                if (auto const name = AskForName(icon.name); !name.isEmpty()) {
                    ChangeIcon(std::string(icon.id) + "Name", name == icon.usualName ? std::nullopt : std::optional(name.toStdString()));
                    changed();
                }
            });
        }
    } else if (library) {
        menu.addSeparator();
        Add(menu, Tr("Rena&me"), [now = *library, changed] {
            auto library = now;
            if (auto const name = AskForName(library.name); !name.isEmpty()) {
                library.name = name;
                Library::Save(library);
                changed();
            }
        });
    }
    if (properties) {
        menu.addSeparator();
        Add(menu, Tr("P&roperties"), std::move(properties));
    }
}

void FillFileMenu(QMenu& menu, Launcher& launcher, QString const& path)
{
    QFileInfo const file(path);
    bool const isProgram = ProgramTypeOf(file) != ProgramType::None || Launcher::IsLauncher(file);
    menu.setDefaultAction(Add(menu, Tr("&Open"), [&launcher, file] { launcher.OpenFile(file); }));
    if (isProgram)
        Add(menu, Launcher::AdministratorText(), [&launcher, file] { launcher.RunAsAdministrator(file); }, Launcher::AdministratorIcon());
    if (file.isFile() && !isProgram) {
        auto* with = menu.addMenu(Tr("Open wit&h"));
        for (auto const& entry : launcher.ProgramsFor(file))
            Add(*with, QString::fromStdString(entry.name).replace(QLatin1Char('&'), QLatin1String("&&")), [&launcher, entry, path] { launcher.Launch(entry, { path }); }, Launcher::IconFor(&entry));
        with->addSeparator();
        Add(*with, Tr("&Choose Default Program..."), [&launcher, file] { launcher.AskAndOpen(file); });
    }
    Add(menu, Tr("Open f&ile location"), [path] { RunExplorer({ QStringLiteral("--select"), path }); });
    menu.addSeparator();
    menu.addAction(Tr("Cu&t"), qApp, [path] { FileClipboard::Set({ path }, true); });
    menu.addAction(Tr("&Copy"), qApp, [path] { FileClipboard::Set({ path }, false); });
    menu.addSeparator();
    Add(menu, Tr("&Delete"), [path] { RunExplorer({ QStringLiteral("--trash"), path }); });
    menu.addSeparator();
    Add(menu, Tr("P&roperties"), [path] { RunExplorer({ QStringLiteral("--properties"), path }); });
}

void FillProgramMenu(QMenu& menu, Launcher& launcher, ProgramShortcut const& program, ProgramMenuOptions const& options)
{
    bool const isNew = XdgPaths::IsSince("Vista");
    auto const add = [&](QString const& text, std::function<void()> act, QIcon const& icon = {}) { return Add(menu, text, std::move(act), icon); };
    auto const own = RunExplorer;
    menu.setDefaultAction(add(Tr("&Open"), options.open));
    if (!program.IsValid())
        return;
    add(Launcher::AdministratorText(), [&launcher, program] {
        if (auto const* entry = program.id.isEmpty() ? nullptr : launcher.Find(program.id))
            launcher.LaunchAsAdministrator(*entry);
        else
            launcher.RunAsAdministrator(QFileInfo(program.target));
    }, Launcher::AdministratorIcon())->setEnabled(!program.id.isEmpty() || QFileInfo::exists(program.target));
    if (options.isInAllPrograms && isNew)
        add(Tr("Open f&ile location"), [own, program] { own({ QFileInfo(program.file).path() }); });
    if (!program.id.isEmpty()) {
        menu.addSeparator();
        // Quick Launch before Windows 7
        bool const isSeven = HasSevenLook();
        if (ProgramPins::has && ProgramPins::set) {
            bool const isPinned = ProgramPins::has(program.id);
            auto const text = isSeven ? isPinned ? Tr("Unpin from Tas&kbar") : Tr("Pin to Tas&kbar") : isPinned ? Tr("Remove from &Quick Launch") : Tr("Add to &Quick Launch");
            menu.addAction(text, qApp, [id = program.id, isPinned] { ProgramPins::set(id, !isPinned); });
        }
        if (options.pin)
            menu.addAction(options.isPinned ? Tr("&Unpin from Start Menu") : Tr("P&in to Start Menu"), qApp, [pin = options.pin, isPinned = options.isPinned] { pin(!isPinned); });
    }
    if (options.isInAllPrograms) {
        menu.addSeparator();
        auto* to = menu.addMenu(isNew ? Tr("Se&nd to") : Tr("Se&nd To"));
        to->addAction(QIcon::fromTheme(QStringLiteral("user-desktop")), isNew ? Tr("Desktop (create shortcut)") : Tr("Desktop (create shortcut)"), qApp, [program] {
            // A copy, which can also be started without this file
            auto const directory = QStandardPaths::writableLocation(QStandardPaths::DesktopLocation);
            QFileInfo const file(program.file);
            auto target = QDir(directory).filePath(file.fileName());
            for (int i = 2; QFileInfo::exists(target); ++i)
                target = QDir(directory).filePath(QStringLiteral("%1 (%2).%3").arg(file.completeBaseName()).arg(i).arg(file.suffix()));
            if (QFile::copy(program.file, target))
                QFile::setPermissions(target, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner | QFile::ReadGroup | QFile::ReadOther);
        });
        menu.addSeparator();
        menu.addAction(Tr("Cu&t"), qApp, [program] { FileClipboard::Set({ program.file }, true); });
        menu.addAction(Tr("&Copy"), qApp, [program] { FileClipboard::Set({ program.file }, false); });
        menu.addSeparator();
        add(Tr("&Delete"), [program] { Delete(program); });
        add(Tr("Rena&me"), [program] { Rename(program); });
    }
    if (options.removeFromList) {
        menu.addSeparator();
        menu.addAction(isNew ? Tr("Remove from this li&st") : Tr("Remove from This Li&st"), qApp, options.removeFromList);
    }
    menu.addSeparator();
    add(Tr("P&roperties"), [own, program] { own({ QStringLiteral("--properties"), program.file }); });
}

}
