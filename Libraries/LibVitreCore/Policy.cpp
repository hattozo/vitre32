// SPDX-License-Identifier: BSD-2-Clause
#include "Policy.h"

#include "ConfigFile.h"
#include "XdgPaths.h"

#include <algorithm>
#include <cstdlib>
#include <mutex>
#include <utility>
#include <sys/stat.h>

namespace Vitre::Policy {

namespace {

std::vector<std::string> Split(std::string_view text, char between)
{
    std::vector<std::string> parts;
    for (;;) {
        auto const end = text.find(between);
        parts.emplace_back(text.substr(0, end));
        if (end == std::string_view::npos)
            return parts;
        text.remove_prefix(end + 1);
    }
}

// While policies are read, the settings must not ask for them.
thread_local bool s_isBusy = false;

void ReadDefinitions(std::vector<Info>& all, std::filesystem::path const& path, bool isOfUser)
{
    auto const file = ConfigFile::Load(path);
    if (!file)
        return;
    for (auto const& id : file->Sections()) {
        auto const text = [&](char const* key) { return file->Get(id, key).value_or(""); };
        // The first file that has one wins, so nobody can replace those of the desktop.
        if (id.empty() || text("Name").empty() || std::any_of(all.begin(), all.end(), [&](auto const& info) { return info.id == id; }))
            continue;
        Info info;
        info.id = id;
        info.folder = text("Folder");
        info.name = text("Name");
        info.help = text("Help");
        for (std::size_t at = 0; (at = info.help.find("\\n", at)) != std::string::npos; ++at)
            info.help.replace(at, 2, "\n");
        info.since = file->Get(id, "Since").value_or("2000");
        info.only = text("Only");
        auto const scope = text("Scope");
        info.isForComputer = scope != "User";
        info.isForUser = scope != "Computer";
        if (auto const needs = text("Needs"); !needs.empty())
            info.needs = Split(needs, ';');
        info.setting = text("Setting");
        info.target = text("Target");
        info.key = text("Key");
        info.hasSiblings = text("Siblings") == "true";
        info.whenEnabled = text("Enabled");
        info.whenDisabled = text("Disabled");
        info.saysDisabled = !info.whenDisabled.empty();
        auto const kind = text("Option");
        using Kind = Option::Kind;
        info.option.kind = kind == "Text" ? Kind::Text : kind == "Number" ? Kind::Number : kind == "List" ? Kind::List : kind == "Choice" ? Kind::Choice : Kind::None;
        info.option.label = text("OptionLabel");
        info.option.fallback = text("OptionDefault");
        if (auto const choices = text("Choices"); !choices.empty()) {
            for (auto const& choice : Split(choices, ';')) {
                auto const equals = choice.rfind('=');
                info.option.choices.emplace_back(choice.substr(0, equals), equals == std::string::npos ? choice : choice.substr(equals + 1));
            }
        }
        // What a user has written must never decide about a file that root writes.
        if (isOfUser)
            info.isForComputer = false;
        // Files of the user are "~/...", and nothing else is written for a user.
        auto const place = info.target.substr(std::min(info.target.find(':') + 1, info.target.size()));
        if (!info.target.empty()) {
            bool const isHome = place.starts_with("~/") && place.find("..") == std::string::npos;
            info.isForUser = info.isForUser && isHome;
            info.isForComputer = info.isForComputer && place.starts_with('/') && place.find("..") == std::string::npos;
            if (info.key.empty())
                continue;
        }
        if (info.isForComputer || info.isForUser)
            all.push_back(std::move(info));
    }
}

}

std::vector<Info> const& All()
{
    static std::vector<Info> const s_all = [] {
        bool const wasBusy = std::exchange(s_isBusy, true);
        std::vector<Info> all;
        auto directories = XdgPaths::ResourceDirs();
        directories.emplace_back("/etc/xdg/Vitre32");
        auto const own = XdgPaths::DataHome() / "Vitre32";
        std::erase(directories, own);
        directories.push_back(own); // last
        for (auto const& directory : directories) {
            std::error_code ec;
            std::vector<std::filesystem::path> files;
            for (auto const& entry : std::filesystem::directory_iterator(directory / "PolicyDefinitions", ec)) {
                if (entry.path().extension() == ".ini")
                    files.push_back(entry.path());
            }
            std::sort(files.begin(), files.end(), [](auto const& a, auto const& b) { return std::pair(a.filename() != "Vitre32.ini", a) < std::pair(b.filename() != "Vitre32.ini", b); });
            for (auto const& file : files)
                ReadDefinitions(all, file, directory.string().starts_with(XdgPaths::DataHome().string()));
        }
        s_isBusy = wasBusy;
        return all;
    }();
    return s_all;
}

bool IsForThis(Info const& info) { return XdgPaths::IsSince(info.since) && (info.only.empty() || info.only == XdgPaths::Edition()); }

Info const* Find(std::string_view id)
{
    auto const it = std::find_if(All().begin(), All().end(), [&](auto const& info) { return info.id == id; });
    return it == All().end() ? nullptr : &*it;
}

std::filesystem::path FileOf(Scope scope)
{
    if (scope == Scope::User)
        return XdgPaths::SettingsFile().parent_path() / "Policies.ini";
    auto const* test = std::getenv("VITRE_TEST_POLICIES");
    return test && *test ? test : "/etc/xdg/Vitre32/Policies.ini";
}

static ConfigFile Load(Scope scope) { return ConfigFile::Load(FileOf(scope)).value_or(ConfigFile {}); }

static Value ValueIn(ConfigFile const& file, std::string_view id)
{
    Value value;
    auto const state = file.Get("Policies", id);
    value.state = state == "Enabled" ? State::Enabled : state == "Disabled" ? State::Disabled : State::NotConfigured;
    value.option = file.Get("Options", id).value_or("");
    value.comment = file.Get("Comments", id).value_or("");
    return value;
}

bool IsOff(Scope scope) { return Load(scope).GetBool("General", "Off").value_or(false); }

std::string TextWithOff(Scope scope, bool isOff)
{
    auto file = Load(scope);
    isOff ? file.Set("General", "Off", "true") : file.Remove("General", "Off");
    return file.ToString();
}

Value Read(Scope scope, std::string_view id) { return ValueIn(Load(scope), id); }

std::string TextWith(Scope scope, std::string_view id, Value const& value)
{
    auto file = Load(scope);
    if (value.state == State::NotConfigured)
        file.Remove("Policies", id);
    else
        file.Set("Policies", id, value.state == State::Enabled ? "Enabled" : "Disabled");
    for (auto const& [section, text] : { std::pair { "Options", value.option }, { "Comments", value.comment } }) {
        if (text.empty() || (value.state != State::Enabled && std::string_view(section) == "Options"))
            file.Remove(section, id);
        else
            file.Set(section, id, text);
    }
    return file.ToString();
}

namespace {

struct Known {
    std::string signature;
    std::vector<std::pair<std::string, Value>> values; // what counts
    Overlay overlay;
};

void Fill(Known& state)
{
    auto const read = [](Scope scope) {
        auto file = Load(scope);
        return file.GetBool("General", "Off").value_or(false) ? ConfigFile {} : file;
    };
    auto const computer = read(Scope::Computer);
    auto const user = read(Scope::User);
    state.values.clear();
    state.overlay = {};
    if (computer.Keys("Policies").empty() && user.Keys("Policies").empty())
        return; // as nearly always, without a look at the definitions
    for (auto const& info : All()) {
        auto value = info.isForComputer ? ValueIn(computer, info.id) : Value {};
        if (value.state == State::NotConfigured && info.isForUser)
            value = ValueIn(user, info.id);
        if (value.state == State::NotConfigured || !IsForThis(info))
            continue;
        state.values.emplace_back(info.id, value);
        if (info.setting.empty())
            continue;
        std::string_view const chosen = value.state == State::Enabled ? info.whenEnabled : info.whenDisabled;
        auto const values = Split(chosen, ';');
        std::size_t number = 0;
        for (auto const& setting : Split(info.setting, ';')) {
            auto const at = number++;
            auto const slash = setting.find('/');
            auto const section = setting.substr(0, slash);
            auto key = setting.substr(slash + 1);
            if (key.ends_with('=')) {
                key.pop_back();
                if (value.state == State::Enabled)
                    state.overlay.frozen.emplace_back(section, key);
                continue;
            }
            // Nothing is said for "disabled", so it is as if it were not there.
            if (value.state == State::Disabled && chosen.empty())
                continue;
            auto text = at < values.size() ? values[at] : std::string();
            if (auto const place = text.find("%1"); place != std::string::npos)
                text.replace(place, 2, value.option);
            state.overlay.forced.push_back({ section, key, text });
        }
    }
}

std::mutex s_mutex;
struct Busy {
    std::lock_guard<std::mutex> lock { s_mutex };
    Busy() { s_isBusy = true; }
    ~Busy() { s_isBusy = false; }
};

Known const& Current()
{
    static Known s_state;
    std::string signature = XdgPaths::Edition();
    for (auto const scope : { Scope::Computer, Scope::User }) {
        struct stat info {};
        if (::stat(FileOf(scope).c_str(), &info) == 0)
            signature += ':' + std::to_string(info.st_ino) + '.' + std::to_string(info.st_size) + '.' + std::to_string(info.st_mtim.tv_sec) + '.' + std::to_string(info.st_mtim.tv_nsec);
        else
            signature += ":-";
    }
    if (s_state.signature != signature) {
        s_state.signature = signature;
        Fill(s_state);
    }
    return s_state;
}

std::optional<Value> ValueOf(std::string_view id)
{
    Busy const busy;
    for (auto const& [name, value] : Current().values) {
        if (name == id)
            return value;
    }
    return {};
}

std::string Plain(std::string_view name)
{
    std::string text(name.substr(name.find_last_of("/\\") + 1));
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    if (text.ends_with(".exe"))
        text.resize(text.size() - 4);
    return text;
}

}

Overlay Now()
{
    Busy const busy;
    return Current().overlay;
}

bool IsBusy() { return s_isBusy; }

bool IsEnabled(std::string_view id)
{
    auto const value = ValueOf(id);
    return value && value->state == State::Enabled;
}

std::optional<std::string> OptionOf(std::string_view id)
{
    auto const value = ValueOf(id);
    return value && value->state == State::Enabled ? std::optional(value->option) : std::nullopt;
}

bool MayRun(std::string_view program)
{
    auto const name = Plain(program);
    auto const has = [&](std::string const& list) {
        auto const names = Split(list, '|');
        return std::any_of(names.begin(), names.end(), [&](auto const& each) { return !each.empty() && Plain(each) == name; });
    };
    if (auto const list = OptionOf("DisallowRun"); list && has(*list))
        return false;
    auto const only = OptionOf("RestrictRun");
    return !only || only->empty() || has(*only);
}

}
