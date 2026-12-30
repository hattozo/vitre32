// SPDX-License-Identifier: BSD-2-Clause
#include "ProgramAliases.h"

#include "About.h"
#include "Launcher.h"
#include "MissingParts.h"

#include <LibVitreCore/XdgPaths.h>

#include <QCoreApplication>
#include <QDialog>
#include <QDir>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>

#include <algorithm>

namespace Vitre {

namespace {

struct Entry {
    char const* names; // separated by spaces
    char const* id;    // of the .desktop file, without "org.vitre32."
    char const* page { nullptr };    // of the Control Panel since Windows Vista
    char const* program { nullptr }; // another of ours, with an argument
};

// Those of Windows 2000 to 7. A page is only for versions that have it.
constexpr Entry s_entries[] = {
    { "cmd command command.com powershell powershell_ise wt", "Terminal" },
    { "notepad", "Notepad" },
    { "mspaint pbrush paintbrush", "Paint" },
    { "calc", "Calculator" },
    { "explorer iexplorer", "FileManager" },
    { "taskmgr resmon procexp", "SystemMonitor" },
    { "perfmon perfmon.msc", "PerformanceMonitor" },
    { "gpedit gpedit.msc gpedit.dll secpol.msc", "GroupPolicy" },
    { "taskschd.msc schtasks", "TaskScheduler" },
    { "mmc mmc.exe compmgmt.msc compmgmtlauncher", "ComputerManagement" },
    { "lusrmgr lusrmgr.msc", "LocalUsers" },
    { "diskmgmt diskmgmt.msc diskpart", "DiskManagement" },
    { "control", "ControlPanel" },
    { "wmplayer mplayer2 mplay32", "MediaPlayer" },
    { "charmap", "CharacterMap" },
    { "cleanmgr", "DiskCleanup" },
    { "sdclt ntbackup recdisc rstrui", "Backup", "BackupAndRestore" },
    { "winmine minesweeper", "Minesweeper" },
    { "sol solitaire", "Solitaire" },
    { "freecell", "FreeCell" },
    { "spider spidersolitaire", "Spider" },
    { "mshearts hearts", "Hearts" },
    { "mahjong", "Mahjong" },
    { "chess", "ChessTitans" },
    { "purbleplace", "PurblePlace" },
    { "snippingtool", "SnippingTool" },
    { "stikynot", "StickyNotes" },
    { "sndvol sndvol32", "VolumeMixer" },
    { "sidebar", "Sidebar" },
    { "photoviewer kodakimg", "ImageViewer" },
    { "msinfo32 dxdiag", "SystemInformation" },
    { "msconfig", "SystemConfiguration" },
    { "mblctr", "MobilityCenter" },
    { "services services.msc", "Services" },
    { "eventvwr eventvwr.msc eventvwr.exe", "EventViewer" },
    { "soundrecorder sndrec32", "SoundRecorder" },
    { "srchadmin.dll", "IndexingOptions" },
    { "wordpad write", "WordPad" },
    { "everything", "SearchEverything" },
    { "magnify", "Magnifier" },
    { "devmgmt.msc hdwwiz hdwwiz.cpl", "DeviceManager" },
    { "appwiz.cpl optionalfeatures", "PackageManager" },
    { "desk.cpl", "DisplaySettings", "Personalization" },
    { "dpiscaling", "DisplaySettings", "Display" },
    { "timedate.cpl", "ClockSettings" },
    { "main.cpl", "MouseSettings" },
    { "tabletpc.cpl", "TabletSettings" },
    { "mmsys.cpl", "SoundSettings" },
    { "sysdm.cpl", "SystemProperties" },
    { "ncpa.cpl", "NetworkConnections" },
    { "powercfg.cpl", "PowerOptions", "PowerOptions" },
    { "intl.cpl", "RegionalOptions" },
    { "access.cpl utilman", "AccessibilityOptions", "EaseOfAccess" },
    { "joy.cpl", "GameControllers" },
    { "nusrmgr.cpl", "UserAccounts", "UserAccounts" },
    { "netplwiz userpasswords2", "UserAccounts" },
    { "wscui.cpl", "ControlPanel", "ActionCenter" },
    { "computerdefaults", "DefaultPrograms" },
    { "fontview", "Fonts" },
    { "systempropertiesperformance", "PerformanceOptions" },
};

QString IdOf(Entry const& entry) { return QStringLiteral("org.vitre32.%1.desktop").arg(QLatin1String(entry.id)); }
QString Own(char const* program) { return QCoreApplication::applicationDirPath() + QLatin1Char('/') + QLatin1String(program); }

std::optional<ProgramAlias> AliasOf(Launcher& launcher, Entry const& entry, QString const& name)
{
    ProgramAlias alias { name, IdOf(entry), {} };
    if (!launcher.Find(alias.id))
        return {};
    if (entry.page && XdgPaths::IsSince(qstrcmp(entry.page, "ActionCenter") == 0 || qstrcmp(entry.page, "UserAccounts") == 0 || qstrcmp(entry.page, "EaseOfAccess") == 0 || qstrcmp(entry.page, "Display") == 0 ? "7" : "Vista"))
        alias.command = { Own("FileManager"), QStringLiteral("control:/") + QLatin1String(entry.page) };
    if (name == QLatin1String("netplwiz") || name == QLatin1String("userpasswords2"))
        alias.command = { Own("Applets"), QStringLiteral("users"), QStringLiteral("list") };
    return alias;
}

// "C:\Windows\System32\CMD.EXE" is "cmd".
QString NameIn(QString const& word)
{
    auto name = word.mid(std::max(word.lastIndexOf(QLatin1Char('\\')), word.startsWith(QLatin1Char('/')) ? qsizetype(-1) : word.lastIndexOf(QLatin1Char('/'))) + 1).toLower();
    if (name.endsWith(QLatin1String(".exe")))
        name.chop(4);
    return name;
}

// The first word, and what follows it
std::pair<QString, QString> Split(QString const& text)
{
    auto const all = text.trimmed();
    if (all.startsWith(QLatin1Char('"'))) {
        auto const end = all.indexOf(QLatin1Char('"'), 1);
        return end < 0 ? std::pair { all.mid(1), QString() } : std::pair { all.mid(1, end - 1), all.mid(end + 1).trimmed() };
    }
    static QRegularExpression const s_space(QStringLiteral("\\s"));
    auto const end = all.indexOf(s_space);
    return end < 0 ? std::pair { all, QString() } : std::pair { all.left(end), all.mid(end + 1).trimmed() };
}

QString PathIn(QString text)
{
    if (text.size() > 1 && text.startsWith(QLatin1Char('"')) && text.endsWith(QLatin1Char('"')))
        text = text.mid(1, text.size() - 2);
    if (text == QLatin1Char('~') || text.startsWith(QLatin1String("~/")))
        text.replace(0, 1, QDir::homePath());
    return QDir(QDir::homePath()).absoluteFilePath(text);
}

}

QList<ProgramAlias> FindAliases(Launcher& launcher, QString const& text)
{
    auto const typed = NameIn(text.trimmed());
    QList<ProgramAlias> exact;
    QList<ProgramAlias> others;
    if (typed.size() < 2)
        return {};
    for (auto const& entry : s_entries) {
        for (auto const& name : QString::fromLatin1(entry.names).split(QLatin1Char(' '))) {
            bool const isExact = name == typed;
            // Few letters would show programs that nobody has asked for.
            if (!isExact && (typed.size() < 3 || !name.startsWith(typed)))
                continue;
            if (auto const alias = AliasOf(launcher, entry, name))
                (isExact ? exact : others) << *alias;
            break;
        }
    }
    return exact + others;
}

bool RunAlias(Launcher& launcher, QString const& text)
{
    auto const [word, rest] = Split(text);
    auto const name = NameIn(word);
    if (name.isEmpty() || word.startsWith(QLatin1Char('/')))
        return false;
    // "mmc gpedit.msc" and "control printers"
    if (name == QLatin1String("mmc") && !rest.isEmpty() && RunAlias(launcher, rest))
        return true;
    if (name == QLatin1String("control") && rest.toLower() == QLatin1String("printers")) {
        Launcher::Run(XdgPaths::IsSince("Vista") ? QStringList { Own("FileManager"), QStringLiteral("control:/DevicesAndPrinters") } : QStringList { Own("Applets"), QStringLiteral("printers") });
        return true;
    }
    if (name == QLatin1String("netplwiz") || (name == QLatin1String("control") && (rest.toLower() == QLatin1String("userpasswords") || rest.toLower() == QLatin1String("userpasswords2")))) {
        // The first one is User Accounts since Windows XP.
        bool const isPage = rest.toLower() == QLatin1String("userpasswords");
        Launcher::Run(QStringList { Own("Applets"), QStringLiteral("users") } + (isPage ? QStringList {} : QStringList { QStringLiteral("list") }));
        return true;
    }
    if (name == QLatin1String("winver")) {
        auto* about = CreateAboutDialog(nullptr);
        about->setAttribute(Qt::WA_DeleteOnClose);
        about->show();
        return true;
    }
    if (name == QLatin1String("regedit") || name == QLatin1String("regedt32")) {
        if (MissingParts::Require(QStringLiteral("wine")))
            Launcher::Run({ QStringLiteral("wine"), QStringLiteral("regedit") });
        return true;
    }
    if (name == QLatin1String("iexplore") || name == QLatin1String("msedge")) {
        auto const* browser = launcher.DefaultForType(QStringLiteral("x-scheme-handler/https"));
        if (!browser)
            return false;
        launcher.Launch(*browser, rest.isEmpty() ? QStringList {} : QStringList { rest });
        return true;
    }
    if (name == QLatin1String("wordpad") || name == QLatin1String("winword")) {
        auto const* editor = launcher.DefaultForType(name == QLatin1String("wordpad") ? QStringLiteral("application/rtf") : QStringLiteral("application/vnd.openxmlformats-officedocument.wordprocessingml.document"));
        if (!editor)
            return false;
        launcher.Launch(*editor, rest.isEmpty() ? QStringList {} : QStringList { PathIn(rest) });
        return true;
    }
    Entry const* found = nullptr;
    for (auto const& entry : s_entries) {
        if (QString::fromLatin1(entry.names).split(QLatin1Char(' ')).contains(name))
            found = &entry;
    }
    if (!found)
        return false;
    // "control desk.cpl" opens what "desk.cpl" does.
    if (name == QLatin1String("control") && !rest.isEmpty()) {
        auto const page = Split(rest).first.section(QLatin1Char(','), 0, 0);
        if (NameIn(page) != name && RunAlias(launcher, page))
            return true;
    }
    auto const alias = AliasOf(launcher, *found, name);
    if (!alias)
        return false;
    if (qstrcmp(found->id, "Terminal") == 0 && !rest.isEmpty()) {
        // cmd /c ends with the command, and /k stays.
        static QRegularExpression const s_option(QStringLiteral("^[/-]([ck]|command)\\s+"), QRegularExpression::CaseInsensitiveOption);
        auto const option = s_option.match(rest);
        auto const command = option.hasMatch() ? rest.mid(option.capturedLength()) : QString();
        if (!command.isEmpty()) {
            QStringList run { Own("Terminal") };
            if (option.captured(1).compare(QLatin1String("k"), Qt::CaseInsensitive) == 0)
                run << QStringLiteral("-k");
            return Launcher::Run(run << QStringLiteral("-e") << QStringLiteral("/bin/sh") << QStringLiteral("-c") << command);
        }
    }
    if (!alias->command.isEmpty())
        return Launcher::Run(alias->command);
    auto const* entry = launcher.Find(alias->id);
    // Options such as /e are for the original.
    launcher.Launch(*entry, rest.isEmpty() || (rest.startsWith(QLatin1Char('/')) && !QFileInfo::exists(PathIn(rest))) ? QStringList {} : QStringList { PathIn(rest) });
    return true;
}

QString ExpandVariables(QString const& text)
{
    static QRegularExpression const s_variable(QStringLiteral("%([A-Za-z_()0-9]+)%"));
    using Paths = QStandardPaths;
    QString expanded;
    qsizetype at = 0;
    for (auto it = s_variable.globalMatch(text); it.hasNext();) {
        auto const match = it.next();
        auto const name = match.captured(1).toLower();
        QString const value = name == QLatin1String("userprofile") || name == QLatin1String("homepath") ? QDir::homePath()
            : name == QLatin1String("appdata")                                                           ? Paths::writableLocation(Paths::GenericConfigLocation)
            : name == QLatin1String("localappdata")                                                      ? Paths::writableLocation(Paths::GenericDataLocation)
            : name == QLatin1String("temp") || name == QLatin1String("tmp")                              ? QDir::tempPath()
            : name == QLatin1String("username")                                                          ? qEnvironmentVariable("USER")
            : name == QLatin1String("computername")                                                      ? QSysInfo::machineHostName()
            : name == QLatin1String("programfiles")                                                      ? QStringLiteral("/usr")
            : name == QLatin1String("systemdrive") || name == QLatin1String("systemroot") || name == QLatin1String("windir") ? QStringLiteral("/")
                                                                                                         : qEnvironmentVariable(match.captured(1).toUtf8().constData());
        expanded += text.mid(at, match.capturedStart() - at) + (value.isEmpty() ? match.captured() : value);
        at = match.capturedEnd();
    }
    return (expanded + text.mid(at)).replace(QLatin1String("//"), text.contains(QLatin1String("://")) ? QLatin1String("//") : QLatin1String("/"));
}

}
