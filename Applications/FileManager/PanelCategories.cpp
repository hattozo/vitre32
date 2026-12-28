// SPDX-License-Identifier: BSD-2-Clause
#include "PanelCategories.h"

#include <LibVitreShell/Launcher.h>

#include <QCoreApplication>
#include <QStandardPaths>

namespace Vitre {

static QString Tr(char const* text) { return QCoreApplication::translate("PanelCategory", text); }
static QIcon Icon(char const* name) { return QIcon::fromTheme(QLatin1String(name)); }

// One of our own programs: "Applets fonts"
static std::function<void()> Run(QString const& command)
{
    return [command] {
        auto words = command.split(QLatin1Char(' '));
        words.first().prepend(QCoreApplication::applicationDirPath() + QLatin1Char('/'));
        Launcher::Run(words);
    };
}

// The first of these that is installed
static std::function<void()> RunOther(std::initializer_list<QStringList> commands)
{
    for (auto const& command : commands) {
        if (!QStandardPaths::findExecutable(command.first()).isEmpty())
            return [command] { Launcher::Run(command); };
    }
    return {};
}

PanelCategory PanelCategory::Of(QString const& id, QList<CategoryPage::Link> const& programs, Context const& context)
{
    PanelCategory category;
    category.programs = programs;
    auto const task = [&](char const* text, std::function<void()> action) {
        if (action)
            category.tasks << CategoryPage::Link { {}, Tr(text), {}, std::move(action) };
    };
    auto const program = [&](char const* icon, char const* text, std::function<void()> action) {
        // Those that open here come instead of the program that shows them elsewhere.
        category.programs.removeIf([&](auto const& other) { return other.text == Tr(text); });
        if (action)
            category.programs << CategoryPage::Link { Icon(icon), Tr(text), {}, std::move(action) };
    };
    auto const also = [&](char const* icon, char const* text, std::function<void()> action) {
        if (action)
            category.seeAlso << TaskPane::Task { Icon(icon), Tr(text), std::move(action) };
    };
    auto const open = [&](char const* other) { return [go = context.open, page = QString::fromLatin1(other)] { go(page); }; };
    auto const run = [](char const* command) { return Run(QString::fromLatin1(command)); };

    if (id == QLatin1String("appearance")) {
        task("Change the computer's theme", run("DisplaySettings -t themes"));
        task("Change the desktop background", run("DisplaySettings -t background"));
        task("Choose a screen saver", run("DisplaySettings -t screensaver"));
        task("Change the screen resolution", run("DisplaySettings -t settings"));
        program("folder-options", "Folder Options", context.folderOptions);
        also("preferences-desktop-font", "Fonts", run("Applets fonts"));
        also("input-mouse", "Mouse Pointers", run("MouseSettings -t pointers"));
        also("preferences-desktop-accessibility", "High Contrast", run("Applets accessibility display"));
        also("system-users", "User Account Picture", run("Applets users picture"));
    } else if (id == QLatin1String("network")) {
        task("Set up or change your Internet connection", open("connections"));
        task("Create a connection to the network at your workplace", RunOther({ { QStringLiteral("nm-connection-editor"), QStringLiteral("--create"), QStringLiteral("--type=vpn") } }));
        auto const firewall = RunOther({ { QStringLiteral("firewall-config") }, { QStringLiteral("gufw") } });
        task("Change Windows Firewall settings", firewall);
        program("network-connections", "Network Connections", open("connections"));
        also("printer", "Printers and Other Hardware", open("hardware"));
        also("network-workgroup", "Remote Desktop", RunOther({ { QStringLiteral("remmina") }, { QStringLiteral("krdc") }, { QStringLiteral("gnome-connections") } }));
    } else if (id == QLatin1String("sounds")) {
        task("Adjust the system volume", run("SoundSettings volume"));
        task("Change the sound scheme", run("SoundSettings sounds"));
        task("Change the speaker settings", run("SoundSettings volume speakers"));
        also("audio-volume-high", "Advanced Volume Controls", run("VolumeMixer"));
        also("preferences-desktop-accessibility", "Accessibility Options", run("Applets accessibility"));
    } else if (id == QLatin1String("performance")) {
        task("See basic information about your computer", run("SystemProperties -t general"));
        task("Adjust visual effects", run("Applets performance"));
        task("Free up space on your hard disk", run("Applets cleanup"));
        program("administrative-tools", "Administrative Tools", run("Console computer"));
        program("scheduled-tasks", "Scheduled Tasks", run("Console tasks"));
        also("folder-options", "File Types", run("FileManager --folder-options types"));
        also("device-manager", "Device Manager", run("DeviceManager"));
    } else if (id == QLatin1String("hardware")) {
        task("View installed printers or fax printers", run("Applets printers"));
        task("Add a printer", run("Applets printers add"));
        program("game-controllers", "Game Controllers", run("Applets controllers"));
        program("scanners-cameras", "Scanners and Cameras", RunOther({ { QStringLiteral("simple-scan") }, { QStringLiteral("skanlite") }, { QStringLiteral("skanpage") }, { QStringLiteral("xsane") } }));
        also("add-hardware", "Add Hardware", run("DeviceManager"));
        also("preferences-desktop-display", "Display", run("DisplaySettings"));
        also("preferences-desktop-sound", "Sounds, Speech, and Audio Devices", open("sounds"));
        also("power-options", "Power Options", run("Applets power"));
        also("computer", "System", run("SystemProperties"));
    } else if (id == QLatin1String("regional")) {
        task("Change the date and time", run("ClockSettings -t date"));
        task("Change the format of numbers, dates, and times", run("Applets regional"));
        task("Add other languages", run("Applets keyboard locales"));
        also("scheduled-tasks", "Scheduled Tasks", run("Console tasks"));
    } else if (id == QLatin1String("accessibility")) {
        task("Adjust the contrast for text and colors on your screen", run("Applets accessibility display"));
        task("Configure Windows to work for your vision, hearing, and mobility needs", run("Applets accessibility"));
        also("accessories-magnifier", "Magnifier", run("Applets magnifier"));
    }
    // Each of them once
    category.programs.removeIf([&](auto const& program) { return std::ranges::any_of(category.seeAlso, [&](auto const& other) { return other.text == program.text; }); });
    std::ranges::stable_sort(category.programs, [](auto const& a, auto const& b) { return a.text.localeAwareCompare(b.text) < 0; });
    return category;
}

}
