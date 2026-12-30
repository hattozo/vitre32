// SPDX-License-Identifier: BSD-2-Clause
#include "SettingsTasks.h"

#include "Launcher.h"

#include <LibVitreCore/XdgPaths.h>

#include <QCoreApplication>

#include <algorithm>

namespace Vitre {

namespace {

// Where something is. A place that begins with ":" is a page of the Control Panel.
struct Applet {
    char const* name;
    char const* icon;
    char const* otherIcon;
    char const* place;    // before Windows Vista, or for all
    char const* newPlace; // since Vista, or null for the same
    char const* words;    // for all that belongs to it
};

struct Task {
    char const* name;
    char const* place; // null for that of the applet
    char const* words; // others under which people look for it
    char const* since { "2000" };
    bool needsRoot { false };
};

struct Group {
    Applet applet;
    std::initializer_list<Task> tasks;
};

#define T(text) QT_TRANSLATE_NOOP("Vitre::SettingsTasks", text)

std::initializer_list<Group> const s_groups = {
    { { T("Display"), "display-settings", "preferences-desktop-display", "DisplaySettings -t settings", ":ScreenResolution", "screen monitor display video" },
        {
            { T("Adjust screen resolution"), nullptr, "size pixels dpi width height" },
            { T("Change display settings"), nullptr, "configure options" },
            { T("Set up computer to use multiple monitors"), nullptr, "second dual two extend desktop external projector" },
            { T("Connect to an external display"), nullptr, "second projector tv television" },
            { T("How to correct monitor flicker (refresh rate)"), nullptr, "hertz hz frequency" },
            { T("Make text and other items larger or smaller"), ":Display", "zoom scale dpi font size big small", "7" },
            { T("Adjust ClearType text"), "DisplaySettings -t effects", "font smooth antialias letters blurry" },
            { T("Adjust screen brightness"), ":PowerOptions", "bright dark dim light", "7" },
        } },
    { { T("Personalization"), "preferences-desktop-theme", "preferences-desktop-theme", "DisplaySettings -t background", ":Personalization", "personalize customize appearance look style" },
        {
            { T("Change the theme"), nullptr, "themes aero classic basic skin" },
            { T("Change desktop background"), "@Background", "wallpaper picture image slide show" },
            { T("Change window glass colors"), ":WindowColor", "aero transparent transparency color tint", "Vista" },
            { T("Enable or disable transparent glass on windows"), ":WindowColor", "aero transparency blur opaque", "Vista" },
            { T("Change window colors and metrics"), "DisplaySettings -t appearance", "scheme fonts title bars borders size" },
            { T("Change screen saver"), "DisplaySettings -t screensaver", "idle lock screensaver" },
            { T("Change sound effects"), "SoundSettings -t sounds", "sounds scheme audio" },
            { T("Personalize your computer"), nullptr, "theme" },
            { T("Change the background and version of the login screen"), ":LoginScreen", "logon log on welcome picture", "Vista", true },
            { T("Change what is shown while the computer starts"), ":BootScreen", "boot screen startup kernel messages quiet", "Vista", true },
        } },
    { { T("Performance Options"), "performance-options", "utilities-system-monitor", "Applets performance", nullptr, "performance speed fast slow effects" },
        {
            { T("Adjust the appearance and performance of Windows"), nullptr, "visual animations animate" },
            { T("Turn off unnecessary animations"), nullptr, "animate fade slide effects" },
            { T("How to change the size of virtual memory"), "Applets performance -t advanced", "swap page paging file ram" },
        } },
    { { T("System"), "my-computer", "computer", "SystemProperties", ":SystemInformation", "system computer" },
        {
            { T("View basic information about your computer"), nullptr, "properties specs version" },
            { T("View amount of RAM and processor speed"), nullptr, "memory cpu ghz hardware" },
            { T("Check processor speed"), nullptr, "cpu ghz" },
            { T("Show how much RAM is on this computer"), nullptr, "memory gigabytes" },
            { T("See the name of this computer"), nullptr, "hostname host" },
            { T("Show which operating system your computer is running"), nullptr, "version os linux windows" },
            { T("View advanced system settings"), "SystemProperties -t advanced", "properties environment startup" },
            { T("Edit environment variables for your account"), "SystemProperties -t advanced", "path" },
        } },
    { { T("Device Manager"), "device-manager", "device-manager", "DeviceManager", nullptr, "device hardware driver drivers" },
        {
            { T("View hardware and devices"), nullptr, "usb pci card" },
            { T("Update device drivers"), nullptr, "install" },
            { T("View the name of the video card"), "DeviceManager", "graphics gpu nvidia amd intel" },
        } },
    { { T("Devices and Printers"), "printer", "printer", "Applets printers", ":DevicesAndPrinters", "printer device scanner" },
        {
            { T("View devices and printers"), nullptr, "print", "Vista" },
        } },
    { { T("Game Controllers"), "game-controllers", "input-gaming", "Applets controllers", nullptr, "game joystick gamepad controller xbox playstation" },
        {
            { T("Set up USB game controllers"), nullptr, "test calibrate" },
        } },
    { { T("Mouse"), "preferences-desktop-mouse", "input-mouse", "MouseSettings", nullptr, "mouse pointer cursor" },
        {
            { T("Change mouse settings"), nullptr, "touchpad" },
            { T("Change mouse click settings"), "MouseSettings -t buttons", "double click speed" },
            { T("Customize the mouse buttons"), "MouseSettings -t buttons", "left right handed swap" },
            { T("Change how the mouse pointer looks"), "MouseSettings -t pointers", "cursor theme" },
            { T("Change the mouse pointer display or speed"), "MouseSettings -t motion", "fast slow acceleration sensitivity" },
        } },
    { { T("Tablet Properties"), "input-tablet", nullptr, "TabletSettings", nullptr, "drawing tablet pen stylus wacom" },
        {
            { T("Choose what the buttons of the pen do"), nullptr, "stylus right click" },
            { T("Choose which screen the tablet reaches"), "TabletSettings mapping", "area monitor" },
            { T("Change how the pen follows your pressure"), nullptr, "tip feel eraser tilt" },
            { T("Change tablet pen settings"), "TabletSettings pen", "double tap press hold touch", "Vista" },
            { T("Change how flicks work"), "TabletSettings pen flicks", "gesture", "Vista" },
        } },
    { { T("Keyboard"), "preferences-desktop-keyboard", "input-keyboard", "Applets keyboard", nullptr, "keyboard keys typing" },
        {
            { T("Change cursor blink rate"), nullptr, "text blinking" },
            { T("Change keyboards or other input methods"), nullptr, "layout language" },
        } },
    { { T("Sound"), "preferences-desktop-sound", "audio-speakers", "SoundSettings", nullptr, "sound audio" },
        {
            { T("Adjust system volume"), "VolumeMixer", "loud quiet mute speaker mixer" },
            { T("Change system sounds"), "SoundSettings -t sounds", "startup scheme beep noise" },
            { T("Manage audio devices"), "SoundSettings -t playback", "speakers headphones output playback" },
            { T("Change sound card settings"), "SoundSettings -t playback", "speakers headphones" },
            { T("Set up a microphone"), "SoundSettings -t recording", "recording input mic" },
        } },
    { { T("Power Options"), "power-options", "battery", "Applets power", ":PowerOptions", "power energy battery" },
        {
            { T("Choose a power plan"), nullptr, "scheme saver performance balanced" },
            { T("Edit power plan"), "@Plan", "settings" },
            { T("Change battery settings"), "Applets power", "low critical laptop" },
            { T("Change what the power buttons do"), "Applets power", "shut down sleep button" },
            { T("Change what closing the lid does"), "Applets power", "laptop sleep" },
            { T("Change when the computer sleeps"), "@Plan", "standby suspend hibernate idle" },
            { T("Choose when to turn off display"), "@Plan", "screen off idle blank" },
        } },
    { { T("Windows Mobility Center"), "mobility-center", "power-options", "Applets mobility", nullptr, "laptop" },
        {
            { T("Adjust commonly used mobility settings"), nullptr, "brightness volume battery", "7" },
        } },
    { { T("Programs and Features"), "add-remove-programs", "add-remove-programs", "PackageManager", nullptr, "program programs software application apps package" },
        {
            { T("Uninstall a program"), nullptr, "remove delete" },
            { T("Add or remove programs"), nullptr, "install uninstall" },
            { T("Install a program"), nullptr, "add get download" },
            { T("Show which programs are installed on your computer"), nullptr, "list view" },
            { T("Check for updates"), nullptr, "update upgrade windows automatic" },
            { T("View installed updates"), nullptr, "update" },
        } },
    { { T("Default Programs"), "preferences-desktop-default-applications", "preferences-desktop-default-applications", "Applets defaults", ":DefaultPrograms", "default program browser mail" },
        {
            { T("Set your default programs"), "@DefaultPrograms", "web standard" },
            { T("Make a file type always open in a specific program"), "@Associations", "extension association open with" },
            { T("Set program access and computer defaults"), "Applets defaults", "standard browser mail" },
            { T("Change default settings for media or devices"), ":AutoPlay", "autoplay cd dvd usb drive insert", "Vista" },
        } },
    { { T("User Accounts"), "system-users", "system-users", "Applets users", ":UserAccounts", "user account" },
        {
            { T("Change your account picture"), ":ChangePicture", "photo avatar profile", "Vista" },
            { T("Change the picture on the Start menu"), ":ChangePicture", "photo avatar profile", "Vista" },
            { T("Change your Windows password"), "@Password", "security" },
            { T("Create or remove your account password"), "@Password", "security" },
            { T("Log on automatically"), "Applets users list", "autologon autologin auto login logon password start", "2000", true },
            { T("Add or remove user accounts"), ":ManageAccounts", "new create delete", "Vista", true },
            { T("Create an account"), ":CreateAccount", "new add", "Vista", true },
            { T("Create administrator account"), ":CreateAccount", "new add admin", "Vista", true },
            { T("Create standard user account"), ":CreateAccount", "new add", "Vista", true },
            { T("Change account type"), ":ManageAccounts", "administrator standard admin", "Vista", true },
            { T("Make changes to accounts"), ":ManageAccounts", "manage", "Vista", true },
        } },
    { { T("Network and Sharing Center"), "network-workgroup", "network-workgroup", "Applets network", ":NetworkCenter", "network internet connection" },
        {
            { T("View network status and tasks"), nullptr, "online" },
            { T("Connect to a network"), "Applets network", "wifi wi-fi wireless wlan" },
            { T("Manage wireless networks"), "Applets network", "wifi wi-fi wlan" },
            { T("View network connections"), "Applets network", "adapter ethernet cable ip" },
        } },
    { { T("Date and Time"), "preferences-system-time", "preferences-system-time", "ClockSettings", nullptr, "date time clock" },
        {
            { T("Set the time and date"), nullptr, "change hour" },
            { T("Change the time zone"), nullptr, "region summer daylight" },
            { T("Add clocks for different time zones"), "ClockSettings -t clocks", "additional world", "7" },
            { T("Automatically adjust for daylight saving time"), nullptr, "summer winter" },
        } },
    { { T("Region and Language"), "regional-options", "preferences-desktop-locale", "Applets regional", nullptr, "region language country format" },
        {
            { T("Change the date, time, or number format"), nullptr, "decimal" },
            { T("Change display language"), nullptr, "translation" },
            { T("Change the way currency is displayed"), nullptr, "money dollar euro" },
            { T("Change location"), nullptr, "home" },
        } },
    { { T("Taskbar and Start Menu"), "taskbar-settings", "preferences-desktop", "TaskbarSettings", nullptr, "taskbar start menu bar" },
        {
            { T("Customize the taskbar"), nullptr, "small icons position" },
            { T("Customize the Start menu"), "TaskbarSettings -t start", "programs power button" },
            { T("Auto-hide the taskbar"), nullptr, "disappear" },
            { T("Lock or unlock the taskbar"), nullptr, "move" },
            { T("Group similar windows on the taskbar"), nullptr, "combine buttons labels" },
            { T("Turn toolbars on the taskbar on or off"), "TaskbarSettings -t toolbars", "address links", "7" },
        } },
    { { T("Notification Area Icons"), "notification-icons", "taskbar-settings", ":NotificationAreaIcons", nullptr, "tray notification icon" },
        {
            { T("Customize icons on the taskbar"), nullptr, "system hide show", "7" },
            { T("Show or hide volume (speaker) icon on the taskbar"), ":SystemIcons", "sound", "7" },
            { T("Show or hide clock icon on the taskbar"), ":SystemIcons", "time", "7" },
            { T("Show or hide battery icon on the taskbar"), ":SystemIcons", "power", "7" },
            { T("Show or hide inactive icons on the taskbar"), nullptr, "system", "7" },
        } },
    { { T("Folder Options"), "folder-options", "folder", "FileManager --folder-options", nullptr, "folder file files explorer" },
        {
            { T("Show hidden files and folders"), nullptr, "invisible dot" },
            { T("Specify single- or double-click to open"), nullptr, "mouse" },
            { T("Change the file type associated with a file extension"), nullptr, "association open with" },
        } },
    { { T("Fonts"), "folder-fonts", "preferences-desktop-font", "Applets fonts", nullptr, "font letters typeface" },
        {
            { T("View installed fonts"), nullptr, "show list" },
            { T("Preview, delete, or show and hide fonts"), nullptr, "install remove add" },
        } },
    { { T("Ease of Access Center"), "preferences-desktop-accessibility", "preferences-desktop-accessibility", "Applets accessibility", "@Access", "accessibility disability ease access" },
        {
            { T("Change how your keyboard works"), "@AccessKeys", "sticky filter toggle" },
            { T("Change how your mouse works"), "@AccessMouse", "keypad" },
            { T("Move the pointer with the keypad using MouseKeys"), "@AccessMouse", "numeric" },
            { T("Press key combinations one at a time"), "@AccessKeys", "sticky keys stickykeys shift" },
            { T("Ignore repeated keystrokes using FilterKeys"), "@AccessKeys", "bounce slow" },
            { T("Hear a tone when keys are pressed"), "@AccessKeys", "toggle keys togglekeys caps lock" },
            { T("Turn High Contrast on or off"), "@AccessSee", "colors black white" },
            { T("Optimize visual display"), "@AccessSee", "see eyes vision" },
        } },
    { { T("Action Center"), "action-center", "dialog-information", ":ActionCenter", nullptr, "security problems messages maintenance" },
        {
            { T("Review your computer's status and resolve issues"), nullptr, "health", "7" },
            { T("View recent messages about your computer"), nullptr, "warnings", "7" },
            { T("Check security status"), nullptr, "firewall protection", "7" },
        } },
    { { T("Backup and Restore"), "vitre32-backup-restore", "drive-harddisk", "Backup", ":BackupAndRestore", "backup back up save copy recovery" },
        {
            { T("Back up your computer"), nullptr, "files" },
            { T("Restore files from backup"), "Backup restore", "bring back lost" },
            { T("Create a system image"), "Backup image", "whole disk" },
            { T("Create a system repair disc"), "Backup repair-disc", "usb rescue" },
        } },
    { { T("Recovery"), "vitre32-restore-files", "drive-harddisk", ":Recovery", nullptr, "system restore reset repair" },
        {
            { T("Restore your computer to an earlier time"), nullptr, "startup repair system image", "Vista" },
        } },
    { { T("Administrative Tools"), "administrative-tools", "preferences-system", "Applets sysinfo", nullptr, "administrator administrative tools" },
        {
            { T("Free up disk space by deleting unnecessary files"), "Applets cleanup", "disk cleanup clean delete temporary" },
            { T("Defragment your hard drive"), "FileManager --properties /", "disk optimize trim ssd" },
            { T("View running processes with Task Manager"), "SystemMonitor", "cpu memory kill end" },
            { T("View local services"), "SystemMonitor -t services", "daemon systemd" },
            { T("View system information"), "Applets sysinfo", "msinfo hardware report" },
        } },
};

#undef T

QString Tr(char const* text) { return QCoreApplication::translate("Vitre::SettingsTasks", text); }

// Names that stand for another place in each version
QString PlaceOf(QString const& place)
{
    bool const isVista = XdgPaths::IsSince("Vista");
    bool const isSeven = XdgPaths::IsSince("7");
    auto const pick = [](bool is, char const* yes, char const* no) { return QString::fromLatin1(is ? yes : no); };
    if (place == QLatin1String("@Background"))
        return pick(isSeven, ":DesktopBackground", "DisplaySettings -t background");
    if (place == QLatin1String("@DefaultPrograms"))
        return pick(isVista, ":SetDefaultPrograms", "Applets defaults");
    if (place == QLatin1String("@Associations"))
        return pick(isVista, ":SetAssociations", "Applets defaults");
    if (place == QLatin1String("@Plan"))
        return pick(isVista, ":PlanSettings", "Applets power");
    if (place == QLatin1String("@Password"))
        return pick(isVista, ":ChangePassword", "Applets users");
    if (place == QLatin1String("@Access"))
        return pick(isSeven, ":EaseOfAccess", "Applets accessibility");
    if (place == QLatin1String("@AccessKeys"))
        return pick(isSeven, ":EaseOfAccessKeyboard", "Applets accessibility");
    if (place == QLatin1String("@AccessMouse"))
        return pick(isSeven, ":EaseOfAccessMouse", "Applets accessibility");
    if (place == QLatin1String("@AccessSee"))
        return pick(isSeven, ":EaseOfAccessSee", "Applets accessibility");
    // In Windows Vista, the screens are still in the window of versions before.
    if (place == QLatin1String(":ScreenResolution") && !isSeven)
        return QStringLiteral("DisplaySettings -t settings");
    return place;
}

QStringList CommandOf(QString const& place)
{
    if (place.startsWith(QLatin1Char(':')))
        return { QStringLiteral("FileManager"), QStringLiteral("control:/") + place.mid(1) };
    return place.split(QLatin1Char(' '), Qt::SkipEmptyParts);
}

struct Known {
    SettingsTask task;
    QString words; // small letters, each after a space
};

QString Spaced(QString const& text)
{
    QString result(QLatin1Char(' '));
    for (auto const letter : text.toLower())
        result += letter.isLetterOrNumber() ? letter : QLatin1Char(' ');
    return result;
}

QList<Known> const& All()
{
    static QList<Known> s_all;
    static std::string s_edition;
    if (auto const edition = XdgPaths::Edition(); s_edition != edition) {
        s_edition = edition;
        s_all.clear();
        for (auto const& [applet, tasks] : s_groups) {
            auto const usual = PlaceOf(QString::fromLatin1(applet.newPlace && XdgPaths::IsSince("Vista") ? applet.newPlace : applet.place));
            auto const icon = QIcon::fromTheme(QLatin1String(applet.icon), QIcon::fromTheme(QLatin1String(applet.otherIcon)));
            for (auto const& task : tasks) {
                if (!XdgPaths::IsSince(task.since))
                    continue;
                SettingsTask found { Tr(task.name), Tr(applet.name), icon, CommandOf(task.place ? PlaceOf(QString::fromLatin1(task.place)) : usual), task.needsRoot, 0 };
                s_all << Known { found, Spaced(found.name) + Spaced(found.applet) + Spaced(QString::fromLatin1(applet.words)) + Spaced(QString::fromLatin1(task.words)) };
            }
        }
    }
    return s_all;
}

}

QList<SettingsTask> const& SettingsTasks()
{
    static QList<SettingsTask> s_tasks;
    s_tasks.clear();
    for (auto const& known : All())
        s_tasks << known.task;
    return s_tasks;
}

QList<SettingsTask> FindSettings(QString const& text)
{
    auto const words = Spaced(text).split(QLatin1Char(' '), Qt::SkipEmptyParts);
    QList<SettingsTask> found;
    if (words.isEmpty())
        return found;
    auto const whole = text.trimmed().toLower();
    for (auto const& known : All()) {
        if (!std::ranges::all_of(words, [&](auto const& word) { return known.words.contains(QLatin1Char(' ') + word); }))
            continue;
        auto task = known.task;
        auto const name = Spaced(task.name);
        task.rank = task.name.toLower().startsWith(whole)                                                                                      ? 0
            : std::ranges::all_of(words, [&](auto const& word) { return name.contains(QLatin1Char(' ') + word); })                             ? 1
            : std::ranges::any_of(words, [&](auto const& word) { return name.contains(QLatin1Char(' ') + word); })                             ? 2
            : std::ranges::all_of(words, [&](auto const& word) { return Spaced(task.applet).contains(QLatin1Char(' ') + word); })              ? 3
                                                                                                                                             : 4;
        found << task;
    }
    std::ranges::stable_sort(found, {}, &SettingsTask::rank);
    return found;
}

void OpenSettings(SettingsTask const& task)
{
    auto command = task.command;
    command[0].prepend(QCoreApplication::applicationDirPath() + QLatin1Char('/'));
    Launcher::Run(command);
}

}
