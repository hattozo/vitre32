// SPDX-License-Identifier: BSD-2-Clause
#include "Phrases.h"

#include "Language.h"

#include <vector>

namespace Vitre {

// Tools/FindTexts.py takes all of these.
static constexpr char const* s_phrases[] = {
    "System Recovery Options",
    "Choose a recovery tool",
    "Startup Repair",
    "Automatically fix problems that are preventing the system from starting",
    "System Restore",
    "Restore the system to an earlier point in time",
    "System Image Recovery",
    "Recover your computer using a system image you created earlier",
    "Windows Memory Diagnostic",
    "Check your computer for memory hardware errors",
    "Command Prompt",
    "Open a command prompt",
    "&Shut Down",
    "&Restart",
    "< &Back",
    "Cancel",
    "Scanning for system image disks...",
    "Windows is restoring your computer from the system image. This might take from a few minutes to a few hours.",
    "Connect the drive with the system image to this computer, if it isn't there yet.",
    "Do not turn the computer off meanwhile.",
    "Searching for system image backups...",
    "Preparing...",
    "&Next >",
    "System Restore is running...",
    "Startup Repair is repairing your system...",
    "Startup Repair is checking your system for problems...",
    "Nothing is changed before you have agreed to it.",
    "This might take several minutes.",
    "No changes will be made to your personal files or information. This might take several minutes.",
    "Restoring files...",
    "Attempting repairs...",
    "Searching for problems...",
    "Startup Repair cannot repair this computer automatically",
    "Startup Repair found problems with your system.",
    "These problems were found:",
    "Do you want to apply these repairs and restart your computer?",
    "View diagnostic and repair details",
    "Re&pair",
    "To restart immediately, click Finish.",
    "If repairs were successful, your system will start correctly.",
    "If repairs were not successful, run Startup Repair again, or go back to an earlier point in time with System Restore.",
    "One of the repairs failed.",
    "Click here for diagnostic and repair details",
    "&Finish",
    "Startup Repair could not detect a problem",
    "If you have recently attached a device to this computer, such as a camera or portable music player, remove it and restart your computer. If your computer still doesn't start, System Restore can undo what was changed last.",
    "Click Finish to restart your computer.",
    "View advanced options for system recovery and support",
    "Restore your computer to the state it was in before the selected event",
    "Personal files are not touched. What was installed since then stays, but older.",
    "Date and Time",
    "Description",
    "Type",
    "Re-image your computer",
    "Select a system image backup",
    "This computer will be restored using the system image. Everything on this computer will be replaced with the information in the system image. If you're not sure which one to restore, choose the most recent one.",
    "Date and time",
    "Computer",
    "Operating system",
    "Size",
    "Refresh",
    "Choose additional restore options",
    "&Format and repartition disks",
    "Select this to delete any existing partitions and reformat the disk to match the layout of the system image. Otherwise only the partitions that are in the system image are formatted.",
    "Restore the system image to this disk:",
    "Disk",
    "Name",
    "Your computer will be restored from the following system image:",
    "Date and time:",
    "Computer:",
    "Drives to restore:",
    "To the disk:",
    "Everything on this disk will be erased.",
    "It had these when the image was made, which are not in the image:",
    "Everything on these drives will be replaced. Other partitions of the disk stay as they are.",
    "Diagnosis and repair details:",
    "Nothing was done yet.",
    "&Close",
    "Are you sure you want to exit and restart your computer?",
    "&Yes",
    "&No",
    "The current repair operation cannot be cancelled.",
    "OK",
    "Once started, System Restore cannot be interrupted. Do you want to continue?",
    "Your computer goes back to the state before this event:",
    "Windows will format the disks you chose to restore, which will erase all existing data.",
    "Windows will erase all data on the drives you chose to restore.",
    "Do you want to continue?",
    "Unknown",
    "Completed successfully.",
    "Failed.",
    "The tool failed to run. Try choosing another tool.",
    "Not all repairs could be completed.",
    "Restart your computer to complete the repairs.",
    "No restore points have been created on your computer's system drive.",
    "They are snapshots of the disk (Btrfs, made by Snapper or Timeshift) and updates whose older packages are still there.",
    "System Restore completed successfully.",
    "Click Restart to restart your computer.",
    "&Details",
    "System Restore did not complete successfully.",
    "No system images could be found.",
    "Connect the drive with the backup to this computer and try again. Backup and Restore in the Control Panel makes system images.",
    "No disk of this computer is large enough for the system image.",
    "Restore completed successfully.",
    "Do you want to restart your computer now?",
    "&Restart now",
    "The system image restore failed.",
    "Operating system: %1 on (%2) Local Disk",
    "%1 of the repairs failed.",
    "Root cause found: %1",
    "Repair action: %1",
    "Result: %1",
    "none. System Restore may help.",
    "Snapshot",
    "Update",
    "%1 could not be mounted.",
    "Checking disk for errors. This might take over an hour to complete.",
    "The file system on %1 has errors. It is checked and repaired with the next start.",
    "The file system on %1 is damaged.",
    "Check and repair the file system (e2fsck). Files that were damaged are in lost+found afterwards",
    "Check and repair the file system (xfs_repair)",
    "The file system on %1 is damaged or lacks a part: %2",
    "Checking which disks the system needs...",
    "There is no /etc/fstab.",
    "Line %1 of /etc/fstab cannot be read: %2",
    "Turn this line into a comment. The old file stays as fstab.before-repair",
    "The swap space %1 is not there, for which the system waits 90 seconds.",
    "/etc/fstab names another disk for the system: %1",
    "Change it to that of %1. The old file stays as fstab.before-repair",
    "The disk for %1 is not there: %2. The system waits for it and then gives up.",
    "Start without it from now on (option \"nofail\" in /etc/fstab). The old file stays as fstab.before-repair",
    "Checking users...",
    "The list of users /etc/%1 is missing or damaged.",
    "Take the copy that was made before the last change (/etc/%1-)",
    "The list of users /etc/%1 is missing or damaged, and there is no copy.",
    "Checking the kernel...",
    "The kernel that starts (%1) is not the one that is installed (%2), so its drivers are missing. That happens if the boot partition was not mounted during an update.",
    "Copy the installed kernel to the boot partition and make the initramfs anew",
    "There are no drivers for the kernel that starts (%1).",
    "%1 is missing or empty.",
    "Checking boot configuration...",
    "The boot configuration names a disk that is not there (%1). The system was found on %2.",
    "Change the boot configuration to %1. The old files stay as *.before-repair",
    "The boot entry %1 needs files that are missing: %2",
    "None of the entries of the boot menu can start: their files are missing.",
    "Checking what the system starts...",
    "The system should start %1, which is not there.",
    "Start the usual one (graphical.target)",
    "The login screen %1 is not installed any more.",
    "Start with a text console",
    "%1 of Vitre32 is missing. It has to be installed again.",
    "The login screen cannot start, as %1 lacks a library: %2This happens if Vitre32 is older than the last update of the system.",
    "An update was interrupted. Some packages may be damaged or missing.",
    "Unlock pacman and make the initramfs anew. Update the system once it has started",
    "The disk is full (%1 MB are left), which keeps programs from starting. Delete something with the Command Prompt.",
    "The disk of the system (%1) is encrypted and was not unlocked. Restart and type its password.",
    "The disk with the system was not found: %1. If it is a disk that can be plugged in, check its cable.",
    "System disk = %1 (%2)",
    "No operating system files were found on %1.",
    "Operating system = %1",
    "Making the initramfs...",
    "The disk with the system was not found.",
    "Repairing disk errors. This might take over an hour to complete.",
    "File system repair",
    "The disk of the system cannot be changed: %1",
    "The disk with the system cannot be read: %1",
    "There is no such restore point.",
    "The disk of the system cannot be changed.",
    "The package %1 is not there any more.",
    "Restoring %1 packages...",
    "The system could not be prepared.",
    "pacman could not install the older packages.",
    "The snapshots cannot be reached.",
    "The snapshot could not be copied.",
    "The system could not be moved away.",
    "The snapshot could not take the place of the system.",
    "%1 stays in %2.",
    "The kernel could not be renewed. Run Startup Repair if the system doesn't start.",
    "The system from before is kept as %1. To get the space back: btrfs subvolume delete",
    "The program %1 is needed for this, which is not installed.",
    "%1 could not be made.",
    "The programs findmnt and lsblk are needed for this.",
    "Not all files could be read.",
    "There is not enough space on this drive to save the backup. Free up space by deleting older backups and unnecessary data or change your backup settings.",
    "The backup location cannot be found.",
    "GNU tar is needed for this.",
    "Preparing to create backup...",
    "%1 is not mounted.",
    "The file system of the system is of a kind that can't be saved.",
    "The backup location is on the drive %1 itself. Choose another one.",
    "%1 is on an encrypted, combined or logical volume (%2). Images of these can't be made yet.",
    "The backup location cannot be written to.",
    "The partitions of %1 could not be read.",
    "The beginning of %1 could not be read.",
    "%1 could not be read.",
    "Backing up %1...",
    "Finishing the backup...",
    "Deleting %1...",
    "This needs systemd, which this computer doesn't use.",
    "The settings could not be saved.",
    "The backup schedule cannot be enabled right now, try again later.",
    "%1 is no drive that can be taken out, or the system is on it.",
    "Turn on Windows Recovery first: vitre32 recovery on",
    "The files needed to create a system repair disc were not found on this computer.",
    "Computers of this kind can't start from a repair disc of Vitre32.",
    "Preparing files...",
    "There is no disk space available to store temporary files.",
    "The files for the repair disc could not be made.",
    "Preparing disc...",
    "The disc in the selected drive cannot be written to.",
    "Creating disc...",
    "The drive with the system image cannot be read.",
    "There is no system image at this place.",
    "This system image was made by a newer version of Vitre32.",
    "The system image doesn't fit on %1.",
    "Each disk of the system image needs a disk of its own.",
    "The program that makes file systems of the kind %1 is not here. A system repair disc has it.",
    "The partition %1 is not there any more. Choose to format and repartition the disks.",
    "The partition %1 is smaller than before. Choose to format and repartition the disks.",
    "Checking the system image (%1 of %2)...",
    "The system image is damaged. Nothing on this computer was changed.",
    "%1 is in use. Restart the computer, press F8 while the boot screen is shown, and restore the system image from there.",
    "Formatting %1...",
    "%1 could not be partitioned.",
    "The partition %1 did not appear.",
    "%1 could not be written.",
    "%1 could not be formatted.",
    "Restoring %1...",
    "The subvolume %1 could not be made.",
    "Not all files of %1 could be restored.",
    "Preparing the computer to start...",
    "Change of line %1 in /etc/fstab",
    "Restoring /etc/%1",
    "Kernel and initramfs",
    "Boot configuration",
    "What the system starts",
    "Interrupted update",
    "Snapshot %1",
    "Snapshot of Timeshift",
    "Update of %1 packages (%2)",
    "Update of 1 package (%1)",
    "The login screen cannot start, as %1 lacks a library: %2 This happens if Vitre32 is older than the last update of the system.",
    "partition %1 \"%2\" (%3, %4 MB)",
    "partition %1 (%2, %3 MB)",
    "Windows Memory Diagnostics Tool",
    "Windows has finished checking for memory problems.",
    "Windows is checking for memory problems...",
    "Running test pass  %1 of  %2: %3% complete",
    "Overall test status: %1% complete",
    "Status:",
    "Hardware problems were detected. To identify and repair these problems, you will need to contact the computer manufacturer.",
    "No problems have been detected.",
    "No problems have been detected yet.",
    "Although the test may appear inactive at times, it is still running. Please wait until testing is complete...",
    "%1 MB of %2 MB are tested, as the rest is in use.",
    "ESC=Exit",
    "Preparing to backup",
    "Scanning files to backup",
    "There is no space for temporary files.",
    "The backup location cannot be found. Make sure that the drive is connected, or change your backup settings.",
    "The backup file is corrupted or missing. Check your hardware configuration or restore from a different backup.",
};

Phrases Phrases::ForLanguage()
{
    Map map;
    for (auto const* phrase : s_phrases) {
        if (auto translation = TranslationOf(phrase); !translation.empty())
            map.emplace(phrase, std::move(translation));
    }
    return Phrases(std::move(map));
}

namespace {

// "The file system on %1 is damaged." as its fixed parts, and which of the places lies
// before each but the first
struct Pattern {
    std::vector<std::string_view> parts;
    std::vector<int> places;
    std::size_t length { 0 }; // of all that is fixed
};

Pattern PatternOf(std::string_view text)
{
    Pattern pattern;
    std::size_t from = 0;
    for (std::size_t i = 0; i + 1 < text.size(); ++i) {
        if (text[i] != '%' || text[i + 1] < '1' || text[i + 1] > '9')
            continue;
        pattern.parts.push_back(text.substr(from, i - from));
        pattern.places.push_back(text[i + 1] - '0');
        from = i + 2;
        ++i;
    }
    pattern.parts.push_back(text.substr(from));
    for (auto const& part : pattern.parts)
        pattern.length += part.size();
    return pattern;
}

// What stands at the places, or false
bool Match(Pattern const& pattern, std::string_view text, std::array<std::string, 10>& found)
{
    if (!text.starts_with(pattern.parts.front()) || !text.ends_with(pattern.parts.back()) || text.size() < pattern.length)
        return false;
    auto const end = text.size() - pattern.parts.back().size();
    std::size_t at = pattern.parts.front().size();
    for (std::size_t i = 0; i < pattern.places.size(); ++i) {
        bool const isLast = i + 1 == pattern.places.size();
        auto const next = isLast ? end : text.find(pattern.parts[i + 1], at);
        if (next == std::string_view::npos || next < at || next > end)
            return false;
        found[std::size_t(pattern.places[i])] = std::string(text.substr(at, next - at));
        at = next + (isLast ? 0 : pattern.parts[i + 1].size());
    }
    return true;
}

}

std::string Phrases::Of(std::string const& text) const
{
    if (m_map.empty() || text.empty())
        return text;
    if (auto const found = m_map.find(text); found != m_map.end())
        return found->second;
    // Each line and column for itself
    std::string out;
    std::size_t from = 0;
    for (;;) {
        auto const end = text.find_first_of("\n\t", from);
        out += OfLine(text.substr(from, end - from), 0);
        if (end == std::string::npos)
            return out;
        out += text[end];
        from = end + 1;
    }
}

std::string Phrases::OfLine(std::string const& line, int depth) const
{
    auto const first = line.find_first_not_of(' ');
    if (first == std::string::npos)
        return line;
    if (first > 0)
        return line.substr(0, first) + OfLine(line.substr(first), depth);
    if (auto const found = m_map.find(line); found != m_map.end())
        return found->second;
    // The one that says most
    std::string const* best = nullptr;
    std::size_t length = 2;
    std::array<std::string, 10> values;
    for (auto const& [phrase, translation] : m_map) {
        if (phrase.find('%') == std::string::npos)
            continue;
        auto const pattern = PatternOf(phrase);
        std::array<std::string, 10> found;
        if (pattern.length > length && Match(pattern, line, found)) {
            length = pattern.length;
            best = &translation;
            values = found;
        }
    }
    if (!best)
        return line;
    std::string out;
    for (std::size_t i = 0; i < best->size(); ++i) {
        if ((*best)[i] == '%' && i + 1 < best->size() && (*best)[i + 1] >= '1' && (*best)[i + 1] <= '9') {
            auto const& value = values[std::size_t((*best)[++i] - '0')];
            out += depth < 3 ? OfLine(value, depth + 1) : value;
        } else {
            out += (*best)[i];
        }
    }
    return out;
}

}
