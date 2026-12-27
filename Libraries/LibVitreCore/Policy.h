// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// What the Local Group Policy Editor sets. Those of the computer are for all of its users
// and need an administrator (/etc/xdg/Vitre32/Policies.ini); those of a user lie beside
// the settings. The computer's come first.
//
// Most policies replace a setting for as long as they are there: ConfigFile then gives the
// value of the policy, and what the user had chosen stays in the file for later. Others are
// asked for by the programs with IsEnabled(). They keep people from changing something by
// accident or against the wish of whoever set up the computer, but someone who can write
// files and start programs finds a way around them.
namespace Vitre::Policy {

enum class State { NotConfigured, Enabled, Disabled };

struct Option {
    enum class Kind { None, Text, Number, List, Choice }; // a list has | between its lines
    Kind kind { Kind::None };
    std::string label;
    std::string fallback; // what is there at first
    std::vector<std::pair<std::string, std::string>> choices; // names and values
};

// From the files in PolicyDefinitions; Base/Res/PolicyDefinitions/Vitre32.ini explains them.
enum class Scope { Computer, User };
struct Info {
    std::string id;
    std::string folder; // "System/Ctrl+Alt+Del Options"
    std::string name;
    std::string help;
    std::string since;
    std::string only; // the one version that has it, if it isn't for later ones, too
    bool isForComputer { true };
    bool isForUser { true };
    std::vector<std::string> needs; // one of these programs
    std::string setting;
    std::string target; // a file of another program
    std::string key;
    bool hasSiblings { false }; // the program reads all files beside it, too
    std::string whenEnabled;
    std::string whenDisabled;
    bool saysDisabled { false }; // whether there is something for that
    Option option;
};

std::vector<Info> const& All();
Info const* Find(std::string_view id);
bool IsForThis(Info const&); // version of Windows

std::filesystem::path FileOf(Scope);

struct Value {
    State state { State::NotConfigured };
    std::string option;
    std::string comment;
    bool operator==(Value const&) const = default;
};
Value Read(Scope, std::string_view id);
// The new text of the file
std::string TextWith(Scope, std::string_view id, Value const&);

// Whether all of them are left out for now, in Properties
bool IsOff(Scope);
std::string TextWithOff(Scope, bool isOff);

// For the programs
bool IsEnabled(std::string_view id);
std::optional<std::string> OptionOf(std::string_view id); // only if it is enabled
// Whether "Don't run" and "Run only" allow this name of a program
bool MayRun(std::string_view program);

struct Overlay {
    struct Forced {
        std::string section;
        std::string key;
        std::string value;
    };
    std::vector<Forced> forced;
    std::vector<std::pair<std::string, std::string>> frozen; // an empty key is all of the section
};
bool IsBusy(); // whether this thread is just reading them, for which it needs the settings
Overlay Now(); // read again when a file has changed

}
