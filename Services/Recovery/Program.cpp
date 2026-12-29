// SPDX-License-Identifier: BSD-2-Clause
#include "Program.h"

#include <algorithm>
#include <sstream>
#include <utility>

namespace Vitre::Recovery {

using Kind = Item::Kind;

// Places in the dialogs of Windows are in units of its font.
static Rect At(int x, int y, int width, int height) { return { x * 3 / 2, y * 13 / 8, width * 3 / 2, height * 13 / 8 }; }

Program::Program() = default;

void Program::Start(Work work, std::vector<std::string> arguments)
{
    m_work = work;
    m_error.clear();
    if (run)
        run(std::move(arguments));
}

// "System Recovery Options" of RecEnv.exe: dialog 406
void Program::ShowOptions()
{
    Window window { "options", "System Recovery Options", "startup-repair", 319 * 3 / 2, 208 * 13 / 8, {}, "exit" };
    window.items.push_back({ Kind::Headline, { 15, 11, 300, 18 }, "Choose a recovery tool", {} });
    window.items.push_back({ Kind::Text, { 20, 33, 450, 14 }, "Operating system: " + m_system + " on (" + m_device + ") Local Disk", "system" });
    struct Tool {
        char const* id;
        char const* icon;
        char const* name;
        char const* about;
    };
    int y = 36;
    auto const units = [](int value) { return (value * 13 + 4) / 8; };
    for (auto const& tool : std::initializer_list<Tool> {
             { "tool-repair", "startup-repair", "Startup Repair", "Automatically fix problems that are preventing the system from starting" },
             { "tool-restore", "system-restore", "System Restore", "Restore the system to an earlier point in time" },
             { "tool-image", "system-image", "System Image Recovery", "Recover your computer using a system image you created earlier" },
             { "tool-memory", "memory-diagnostic", "Windows Memory Diagnostic", "Check your computer for memory hardware errors" },
             { "tool-prompt", "command-prompt", "Command Prompt", "Open a command prompt" } }) {
        window.items.push_back({ Kind::Picture, { 20, units(y + 1), 32, 32 }, std::string(tool.icon) + "-32", {} });
        window.items.push_back({ Kind::Link, { 66, units(y), 375, 17 }, tool.name, tool.id });
        window.items.push_back({ Kind::Text, { 68, units(y + 12), 400, 14 }, tool.about, {} });
        y += 30;
    }
    window.items.push_back({ Kind::Button, At(195, 186, 54, 14), "&Shut Down", "shutdown" });
    window.items.push_back({ Kind::Button, At(257, 186, 54, 14), "&Restart", "restart" });
    m_desk.Replace(std::move(window));
}

void Program::Begin()
{
    ShowOptions();
    Start(Work::System, { "system" });
}

// The pages of StartRep.exe: a wizard with a white head
static Window Page(std::string const& id, std::string const& title, std::string const& headline)
{
    Window window { id, title, "startup-repair", 496, 360, {}, "cancel" };
    if (id == "restore")
        window.icon = "system-restore";
    else if (id == "image")
        window.icon = "system-image";
    window.items.push_back({ Kind::White, { 0, 0, 496, 59 }, {}, {} });
    window.items.push_back({ Kind::Bold, { 22, 12, 450, 40 }, headline, "headline" });
    window.items.push_back({ Kind::Line, { 0, 59, 496, 2 }, {}, {} });
    window.items.push_back({ Kind::Line, { 0, 313, 496, 2 }, {}, {} });
    return window;
}

static void AddButtons(Window& window, std::string const& next, std::string const& nextId, bool isNextEnabled)
{
    window.items.push_back({ Kind::Button, { 252, 327, 75, 23 }, "< &Back", "back", false });
    window.items.push_back({ Kind::Button, { 327, 327, 75, 23 }, next, nextId, isNextEnabled, isNextEnabled });
    window.items.push_back({ Kind::Button, { 412, 327, 75, 23 }, "Cancel", "cancel", true });
}

void Program::ShowBusy(std::string const& title, std::string const& name)
{
    if (name == "image") {
        bool const isSearch = m_work != Work::Reimage;
        auto window = Page(name, title, isSearch ? "Scanning for system image disks..." : "Windows is restoring your computer from the system image. This might take from a few minutes to a few hours.");
        window.items.push_back({ Kind::Text, { 22, 74, 452, 30 }, isSearch ? "Connect the drive with the system image to this computer, if it isn't there yet." : "Do not turn the computer off meanwhile.", {} });
        window.items.push_back({ Kind::Busy, { 101, 179, 296, 16 }, {}, "bar" });
        window.items.push_back({ Kind::Text, { 101, 202, 375, 90 }, isSearch ? "Searching for system image backups..." : "Preparing...", "status" });
        AddButtons(window, "&Next >", "next", false);
        m_desk.Replace(std::move(window));
        return;
    }
    bool const isRestore = name == "restore";
    auto window = Page(name, title, isRestore ? "System Restore is running..." : m_work == Work::Repair ? "Startup Repair is repairing your system..." : "Startup Repair is checking your system for problems...");
    window.items.push_back({ Kind::Text, { 22, 74, 452, 30 }, isRestore || m_work == Work::Repair ? "Do not turn the computer off meanwhile." : "Nothing is changed before you have agreed to it.", {} });
    window.items.push_back({ Kind::Text, { 22, 111, 452, 30 }, isRestore ? "This might take several minutes." : "No changes will be made to your personal files or information. This might take several minutes.", {} });
    window.items.push_back({ Kind::Busy, { 101, 179, 296, 16 }, {}, {} });
    window.items.push_back({ Kind::Text, { 101, 202, 375, 90 }, isRestore ? "Restoring files..." : m_work == Work::Repair ? "Attempting repairs..." : "Searching for problems...", "status" });
    AddButtons(window, "&Next >", "next", false);
    m_desk.Replace(std::move(window));
}

std::vector<std::string> Program::Repairable() const
{
    std::vector<std::string> ids;
    for (auto const& problem : m_problems) {
        if (!problem.repair.empty())
            ids.push_back(problem.id);
    }
    return ids;
}

void Program::ShowFound()
{
    auto const repairable = Repairable();
    auto window = Page("repair", "Startup Repair", repairable.empty() ? "Startup Repair cannot repair this computer automatically" : "Startup Repair found problems with your system.");
    window.items.push_back({ Kind::Text, { 22, 70, 452, 14 }, repairable.empty() ? "These problems were found:" : "Do you want to apply these repairs and restart your computer?", {} });
    std::string text;
    for (auto const& problem : m_problems) {
        text += (text.empty() ? "" : "\n\n") + problem.text;
        text += "\n    Repair action: " + (problem.repair.empty() ? std::string("none. System Restore may help.") : problem.repair);
    }
    window.items.push_back({ Kind::Edit, { 22, 90, 452, 186 }, text, "text" });
    window.items.push_back({ Kind::Link, { 22, 287, 250, 14 }, "View diagnostic and repair details", "details" });
    AddButtons(window, "Re&pair", "repair", !repairable.empty());
    m_desk.Replace(std::move(window));
}

// Dialog 102
void Program::ShowFinish(std::string const& headline)
{
    auto window = Page("repair", "Startup Repair", headline);
    window.items.push_back({ Kind::Text, { 22, 74, 452, 14 }, "To restart immediately, click Finish.", {} });
    window.items.push_back({ Kind::Text, { 22, 98, 452, 14 }, "If repairs were successful, your system will start correctly.", {} });
    window.items.push_back({ Kind::Text, { 22, 122, 452, 28 }, "If repairs were not successful, run Startup Repair again, or go back to an earlier point in time with System Restore.", {} });
    if (m_failed)
        window.items.push_back({ Kind::Text, { 22, 160, 452, 28 }, m_failed == 1 ? "One of the repairs failed." : std::to_string(m_failed) + " of the repairs failed.", {} });
    window.items.push_back({ Kind::Link, { 22, 269, 250, 14 }, "Click here for diagnostic and repair details", "details" });
    AddButtons(window, "&Finish", "restart", true);
    m_desk.Replace(std::move(window));
}

// Dialog 229
void Program::ShowNothingFound()
{
    auto window = Page("repair", "Startup Repair", "Startup Repair could not detect a problem");
    window.items.push_back({ Kind::Text, { 22, 74, 452, 56 }, "If you have recently attached a device to this computer, such as a camera or portable music player, remove it and restart your computer. If your computer still doesn't start, System Restore can undo what was changed last.", {} });
    window.items.push_back({ Kind::Text, { 22, 140, 452, 14 }, "Click Finish to restart your computer.", {} });
    window.items.push_back({ Kind::Link, { 22, 245, 300, 14 }, "View diagnostic and repair details", "details" });
    window.items.push_back({ Kind::Link, { 22, 269, 300, 14 }, "View advanced options for system recovery and support", "cancel" });
    AddButtons(window, "&Finish", "restart", true);
    m_desk.Replace(std::move(window));
}

void Program::ShowPoints()
{
    auto window = Page("restore", "System Restore", "Restore your computer to the state it was in before the selected event");
    window.items.push_back({ Kind::Text, { 22, 70, 452, 14 }, "Personal files are not touched. What was installed since then stays, but older.", {} });
    window.items.push_back({ Kind::List, { 22, 92, 452, 188 }, "Date and Time\tDescription\tType", "points", true, false, { 112, 262, 78 }, m_points });
    AddButtons(window, "&Next >", "next", true);
    m_desk.Replace(std::move(window));
}

// "123 GB"
static std::string SizeOf(std::string const& bytes)
{
    double const size = std::atof(bytes.c_str());
    char text[40];
    std::snprintf(text, sizeof(text), size >= 1e9 ? "%.1f GB" : "%.0f MB", size >= 1e9 ? size / (1 << 30) : size / (1 << 20));
    return text;
}

// Dialogs 138 and 144 in one
void Program::ShowImages()
{
    auto window = Page("image", "Re-image your computer", "Select a system image backup");
    window.items.push_back({ Kind::Text, { 22, 70, 452, 42 }, "This computer will be restored using the system image. Everything on this computer will be replaced with the information in the system image. If you're not sure which one to restore, choose the most recent one.", {} });
    window.items.push_back({ Kind::List, { 22, 116, 452, 164 }, "Date and time\tComputer\tOperating system\tSize", "images", true, false, { 112, 110, 150, 76 }, m_images, int(m_image) });
    window.items.push_back({ Kind::Link, { 22, 287, 100, 14 }, "Refresh", "refresh" });
    AddButtons(window, "&Next >", "next", true);
    m_desk.Replace(std::move(window));
}

bool Program::WillFormat() const { return m_format || !m_isSameDisk || m_target != 0; }

std::string Program::Target() const { return m_target < m_targets.size() ? m_targets[m_target].id : std::string(); }

// Dialog 1221
void Program::ShowImageOptions()
{
    auto window = Page("image", "Re-image your computer", "Choose additional restore options");
    window.items.push_back({ Kind::Check, { 22, 72, 440, 16 }, "&Format and repartition disks", "format", m_isSameDisk && m_target == 0, false, {}, {}, WillFormat() });
    window.items.push_back({ Kind::Text, { 40, 90, 434, 42 }, "Select this to delete any existing partitions and reformat the disk to match the layout of the system image. Otherwise only the partitions that are in the system image are formatted.", {} });
    window.items.push_back({ Kind::Text, { 22, 142, 452, 14 }, "Restore the system image to this disk:", {} });
    window.items.push_back({ Kind::List, { 22, 160, 452, 120 }, "Disk\tSize\tName", "targets", true, false, { 110, 80, 258 }, m_targets, int(m_target) });
    AddButtons(window, "&Next >", "options", true);
    if (auto& back = window.items[window.items.size() - 3]; true) {
        back.isEnabled = true;
        back.id = "images-back";
    }
    m_desk.Replace(std::move(window));
}

// Dialog 139
void Program::ShowImageSummary()
{
    auto const& image = m_images[m_image];
    auto window = Page("image", "Re-image your computer", "Your computer will be restored from the following system image:");
    int y = 74;
    auto const add = [&](std::string const& name, std::string const& value) {
        window.items.push_back({ Kind::Text, { 22, y, 120, 14 }, name, {} });
        window.items.push_back({ Kind::Text, { 145, y, 330, 28 }, value, {} });
        y += 22;
    };
    add("Date and time:", image.cells[0]);
    add("Computer:", image.cells[1]);
    add("Drives to restore:", m_contents);
    add("To the disk:", Target() + "  " + m_targets[m_target].cells[1] + "  " + m_targets[m_target].cells[2]);
    if (WillFormat())
        window.items.push_back({ Kind::Bold, { 22, y + 10, 452, 90 }, "Everything on this disk will be erased." + (m_erased.empty() ? std::string() : "\n\nIt had these when the image was made, which are not in the image:\n" + m_erased), {} });
    else
        window.items.push_back({ Kind::Bold, { 22, y + 10, 452, 60 }, "Everything on these drives will be replaced. Other partitions of the disk stay as they are.", {} });
    AddButtons(window, "&Finish", "finish", true);
    if (auto& back = window.items[window.items.size() - 3]; true) {
        back.isEnabled = true;
        back.id = "options-back";
    }
    m_desk.Replace(std::move(window));
}

// Dialog 212
void Program::ShowDetails()
{
    Window window { "details", "Startup Repair", {}, 317 * 3 / 2, 143 * 13 / 8, {}, "close" };
    window.items.push_back({ Kind::Text, At(7, 1, 303, 10), "Diagnosis and repair details:", {} });
    window.items.push_back({ Kind::Edit, At(7, 11, 303, 103), m_details.empty() ? "Nothing was done yet." : m_details, "text" });
    window.items.push_back({ Kind::Button, At(260, 121, 50, 15), "&Close", "close", true, true });
    m_desk.Replace(std::move(window));
}

// A message box: white above, gray with the buttons below
void Program::Ask(std::string const& id, std::string const& icon, std::string const& text, std::vector<std::pair<std::string, std::string>> const& buttons)
{
    int const lines = 1 + int(std::ranges::count(text, '\n')) + int(text.size() / 62);
    int const height = std::max(84, 48 + lines * 13);
    Window window { id, "System Recovery Options", {}, 397, height + 42, {}, buttons.back().second };
    window.items.push_back({ Kind::White, { 0, 0, 397, height }, {}, {} });
    window.items.push_back({ Kind::Picture, { 23, 26, 32, 32 }, icon + "-32", {} });
    window.items.push_back({ Kind::Text, { 62, 26, 322, height - 30 }, text, {} });
    int x = 397 - 9 - 85 * int(buttons.size()) + 10;
    for (auto const& [label, item] : buttons) {
        window.items.push_back({ Kind::Button, { x, height + 9, 75, 23 }, label, item, true, x == 397 - 9 - 85 * int(buttons.size()) + 10 });
        x += 85;
    }
    m_desk.Replace(std::move(window));
}

void Program::Handle(Event const& event)
{
    if (m_work == Work::Leave)
        return;
    auto const chosen = m_desk.Handle(event);
    if (auto const space = chosen.find(' '); space != std::string::npos)
        Do(chosen.substr(0, space), chosen.substr(space + 1));
}

void Program::Do(std::string const& window, std::string const& item)
{
    if (item == "details") {
        ShowDetails();
        return;
    }
    if (item == "close" || item == "no") {
        m_desk.Close(window);
        return;
    }
    if (item == "restart" || item == "shutdown") {
        Start(Work::Leave, { item });
        return;
    }
    if (window == "options") {
        // Asking what is on the disk takes a moment.
        if (item != "exit" && m_work != Work::None)
            return;
        if (item == "tool-repair") {
            m_problems.clear();
            m_details.clear();
            m_failed = 0;
            m_work = Work::Check;
            ShowBusy("Startup Repair", "repair");
            Start(Work::Check, { "check" });
        } else if (item == "tool-restore") {
            m_points.clear();
            Start(Work::Points, { "points" });
        } else if (item == "tool-image") {
            m_images.clear();
            m_image = 0;
            m_details.clear();
            m_work = Work::Images;
            ShowBusy("Re-image your computer", "image");
            Start(Work::Images, { "image", "images" });
        } else if (item == "tool-memory") {
            if (testMemory)
                testMemory();
        } else if (item == "tool-prompt") {
            if (openPrompt)
                openPrompt();
        } else if (item == "exit") {
            Ask("leave", "question", "Are you sure you want to exit and restart your computer?", { { "&Yes", "restart" }, { "&No", "no" } });
        }
    } else if (item == "cancel") {
        if (m_work == Work::Repair || m_work == Work::Restore || m_work == Work::Reimage) {
            Ask("message", "information", "The current repair operation cannot be cancelled.", { { "OK", "close" } });
            return;
        }
        if (m_work != Work::None && stop)
            stop();
        m_work = Work::None;
        m_desk.Close(window);
    } else if (window == "repair" && item == "repair") {
        auto arguments = Repairable();
        arguments.insert(arguments.begin(), "repair");
        m_work = Work::Repair;
        ShowBusy("Startup Repair", "repair");
        Start(Work::Repair, std::move(arguments));
    } else if (window == "restore" && item == "next") {
        auto const* list = m_desk.Find("restore", "points");
        if (list && std::size_t(list->chosen) < m_points.size())
            Ask("confirm", "warning", "Once started, System Restore cannot be interrupted. Do you want to continue?\n\nYour computer goes back to the state before this event:\n" + m_points[std::size_t(list->chosen)].cells[0] + "  " + m_points[std::size_t(list->chosen)].cells[1], { { "&Yes", "begin" }, { "&No", "no" } });
    } else if (window == "image") {
        if (item == "refresh") {
            Do("options", "tool-image");
        } else if (item == "next" && m_work == Work::None && !m_images.empty()) {
            auto const* list = m_desk.Find("image", "images");
            m_image = list ? std::size_t(list->chosen) : 0;
            m_targets.clear();
            m_otherTargets.clear();
            m_disks = 0;
            m_isSameDisk = false;
            m_target = 0;
            m_erased.clear();
            m_contents.clear();
            Start(Work::Describe, { "image", "describe", m_images[m_image].id });
        } else if (item == "images-back") {
            ShowImages();
        } else if (item == "options-back") {
            ShowImageOptions();
        } else if (item == "format") {
            m_format = m_desk.Find("image", "format")->chosen;
        } else if (item == "options") {
            auto const* list = m_desk.Find("image", "targets");
            m_target = list ? std::size_t(list->chosen) : 0;
            ShowImageSummary();
        } else if (item == "finish") {
            Ask("reimage", "warning", (WillFormat() ? "Windows will format the disks you chose to restore, which will erase all existing data." : "Windows will erase all data on the drives you chose to restore.") + std::string("\n\nDo you want to continue?"), { { "&Yes", "begin" }, { "&No", "no" } });
        }
    } else if (window == "reimage" && item == "begin") {
        m_desk.Close("reimage");
        m_work = Work::Reimage;
        m_details.clear();
        ShowBusy("Re-image your computer", "image");
        std::vector<std::string> arguments { "image", "restore", m_images[m_image].id, WillFormat() ? "format" : "keep", Target() };
        arguments.insert(arguments.end(), m_otherTargets.begin(), m_otherTargets.end());
        Start(Work::Reimage, std::move(arguments));
    } else if (window == "confirm" && item == "begin") {
        auto const* list = m_desk.Find("restore", "points");
        auto const id = list ? m_points[std::size_t(list->chosen)].id : std::string();
        m_desk.Close("confirm");
        m_work = Work::Restore;
        m_details.clear();
        ShowBusy("System Restore", "restore");
        Start(Work::Restore, { "restore", id });
    }
}

void Program::Line(std::string const& line)
{
    std::vector<std::string> words;
    std::istringstream stream(line);
    for (std::string word; std::getline(stream, word, '\t');)
        words.push_back(word);
    words.resize(std::max<std::size_t>(words.size(), 6));
    auto const& what = words[0];
    auto const note = [&](std::string const& text) { m_details += (m_details.empty() ? "" : "\n") + text; };
    if (what == "system") {
        m_system = words[1].empty() ? "Unknown" : words[1];
        m_device = words[2].empty() ? "Unknown" : words[2];
        if (auto* item = m_desk.Find("options", "system")) {
            item->text = "Operating system: " + m_system + " on (" + m_device + ") Local Disk";
            m_desk.Changed();
        }
    } else if (what == "status") {
        for (auto const* window : { "repair", "restore", "image" }) {
            if (auto* item = m_desk.Find(window, "status")) {
                item->text = words[1];
                m_desk.Changed();
            }
        }
        note(words[1]);
    } else if (what == "problem") {
        m_problems.push_back({ words[1], words[2], words[3] });
        note("    Root cause found: " + words[2]);
    } else if (what == "repaired" || what == "failed") {
        bool const isGood = what == "repaired";
        m_failed += !isGood;
        note("    Repair action: " + words[2] + "\n    Result: " + (isGood ? "Completed successfully." : "Failed."));
    } else if (what == "found") {
        m_images.push_back({ words[1], { words[2], words[3], words[4], SizeOf(words[5]) } });
    } else if (what == "disk") {
        ++m_disks;
    } else if (what == "target") {
        if (words[1] == "0") {
            m_isSameDisk = m_isSameDisk || words[5] == "same";
            m_targets.push_back({ words[2], { words[2], SizeOf(words[3]), words[4] == "-" ? "" : words[4] } });
        } else if (std::size_t(std::atoi(words[1].c_str())) == m_otherTargets.size() + 1) {
            m_otherTargets.push_back(words[2]);
        }
    } else if (what == "erases") {
        m_erased += (m_erased.empty() ? "" : "\n") + words[2];
    } else if (what == "contents") {
        m_contents += (m_contents.empty() ? "" : ", ") + words[1] + " (" + SizeOf(words[2]) + ")";
    } else if (what == "progress") {
        if (auto* item = m_desk.Find("image", "bar")) {
            item->chosen = std::clamp(int(std::atof(words[1].c_str()) * 100 / std::max(1.0, std::atof(words[2].c_str()))), 1, 100);
            m_desk.Changed();
        }
    } else if (what == "point") {
        m_points.push_back({ words[1], { words[2], words[3], words[4] } });
    } else if (what == "error") {
        m_error = words[1];
        note("    " + words[1]);
    } else if (what == "detail") {
        note("    " + words[1]);
    }
}

void Program::Ended(int code)
{
    auto const work = std::exchange(m_work, Work::None);
    auto const why = m_error.empty() ? "The tool failed to run. Try choosing another tool." : m_error;
    switch (work) {
    case Work::Check:
        m_desk.Close("message");
        if (code != 0 && m_problems.empty()) {
            m_desk.Close("repair");
            Ask("message", "error", why, { { "OK", "close" } });
        } else if (m_problems.empty()) {
            ShowNothingFound();
        } else {
            ShowFound();
        }
        break;
    case Work::Repair:
        m_desk.Close("message");
        m_failed += code != 0 && !m_failed;
        ShowFinish(m_failed ? "Not all repairs could be completed." : "Restart your computer to complete the repairs.");
        break;
    case Work::Points:
        if (m_points.empty())
            Ask("message", "information", m_error.empty() ? "No restore points have been created on your computer's system drive.\n\nThey are snapshots of the disk (Btrfs, made by Snapper or Timeshift) and updates whose older packages are still there." : m_error, { { "OK", "close" } });
        else
            ShowPoints();
        break;
    case Work::Restore:
        m_desk.Close("message");
        m_desk.Close("restore");
        if (code == 0)
            Ask("restored", "information", "System Restore completed successfully.\n\nClick Restart to restart your computer.", { { "&Restart", "restart" }, { "&Details", "details" }, { "&Close", "close" } });
        else
            Ask("message", "error", "System Restore did not complete successfully.\n\n" + why, { { "OK", "close" }, { "&Details", "details" } });
        break;
    case Work::Images:
        if (m_images.empty()) {
            m_desk.Close("image");
            Ask("message", "information", m_error.empty() ? "No system images could be found.\n\nConnect the drive with the backup to this computer and try again. Backup and Restore in the Control Panel makes system images." : m_error, { { "OK", "close" } });
        } else {
            ShowImages();
        }
        break;
    case Work::Describe:
        if (code != 0 || m_targets.empty() || int(m_otherTargets.size()) + 1 < m_disks) {
            Ask("message", "error", m_error.empty() ? "No disk of this computer is large enough for the system image." : m_error, { { "OK", "close" } });
        } else {
            m_format = !m_isSameDisk;
            ShowImageOptions();
        }
        break;
    case Work::Reimage:
        m_desk.Close("message");
        m_desk.Close("image");
        if (code == 0)
            Ask("restored", "information", "Restore completed successfully.\n\nDo you want to restart your computer now?", { { "&Restart now", "restart" }, { "&Details", "details" }, { "&Close", "close" } });
        else
            Ask("message", "error", "The system image restore failed.\n\n" + why, { { "OK", "close" }, { "&Details", "details" } });
        break;
    case Work::Leave:
        if (code != 0)
            Ask("message", "error", why, { { "OK", "close" } });
        break;
    case Work::System:
    case Work::None:
        break;
    }
}

}
