// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Desk.h"

#include <functional>
#include <string>
#include <vector>

namespace Vitre::Recovery {

// What the recovery does, without a screen or other programs. RecoveryTools does all work;
// what it says are lines with words that tabs separate:
//   system NAME DEVICE           what was found on the disk
//   status TEXT                  what it is doing
//   problem ID TEXT REPAIR       REPAIR says what would be done; without it nobody can
//   repaired ID TEXT, failed ID TEXT
//   point ID DATE TEXT KIND      something to go back to, the newest first
//   detail TEXT                  for those who want to know
// and of ImageTools, which has all about system images:
//   found IMAGE DATE COMPUTER SYSTEM BYTES
//   disk NUMBER BYTES MODEL      one of the image, whose place can be on
//   target NUMBER DEVICE BYTES MODEL same|other
//   erases NUMBER TEXT           what else is lost with it
//   contents MOUNT BYTES
//   progress DONE ALL
//   error TEXT                   why it could not go on
class Program {
public:
    Program();

    // Starts RecoveryTools with these arguments, or ends it. Its lines and its end are told
    // with Line() and Ended().
    std::function<void(std::vector<std::string>)> run;
    std::function<void()> stop;
    std::function<void()> openPrompt;
    std::function<void()> testMemory;

    void Begin();
    void Handle(Event const&);
    void Line(std::string const&);
    void Ended(int code);

    Vitre::Recovery::Desk& Desk() { return m_desk; }
    bool IsBusy() const { return m_work != Work::None; }

private:
    enum class Work { None, System, Check, Repair, Points, Restore, Images, Describe, Reimage, Leave };
    struct Problem {
        std::string id;
        std::string text;
        std::string repair;
    };

    void Start(Work, std::vector<std::string> arguments);
    void Do(std::string const& window, std::string const& item);
    void ShowOptions();
    void ShowBusy(std::string const& title, std::string const& name);
    void ShowFound();
    void ShowFinish(std::string const& headline);
    void ShowNothingFound();
    void ShowPoints();
    void ShowDetails();
    void ShowImages();
    void ShowImageOptions();
    void ShowImageSummary();
    bool WillFormat() const;
    std::string Target() const; // of the first disk
    void Ask(std::string const& id, std::string const& icon, std::string const& text, std::vector<std::pair<std::string, std::string>> const& buttons);
    std::vector<std::string> Repairable() const;

    Vitre::Recovery::Desk m_desk;
    Work m_work { Work::None };
    std::string m_system { "Unknown" };
    std::string m_device { "Unknown" };
    std::vector<Problem> m_problems;
    std::vector<Row> m_points;
    std::vector<Row> m_images;
    std::size_t m_image { 0 };
    std::vector<Row> m_targets; // for the first disk of it
    std::vector<std::string> m_otherTargets; // for the others, as proposed
    int m_disks { 0 };
    bool m_isSameDisk { false };
    bool m_format { true };
    std::size_t m_target { 0 };
    std::string m_erased;
    std::string m_contents;
    std::string m_details;
    std::string m_error;
    int m_failed { 0 };
};

}
