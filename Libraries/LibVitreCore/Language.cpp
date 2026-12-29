// SPDX-License-Identifier: BSD-2-Clause
#include "Language.h"

#include "ConfigFile.h"
#include "XdgPaths.h"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <optional>
#include <sstream>
#include <unordered_map>

namespace Vitre {

namespace fs = std::filesystem;

static std::vector<fs::path> Places()
{
    std::vector<fs::path> places { XdgPaths::DataHome() / "Vitre32/Languages" };
    if (!std::getenv("VITRE_TEST_NOT_INSTALLED")) {
        for (auto const& directory : XdgPaths::DataDirs())
            places.push_back(directory / "Vitre32/Languages");
    }
    return places;
}

static bool IsName(std::string const& name)
{
    return name.size() >= 2 && name.size() <= 12 && std::all_of(name.begin(), name.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; });
}

fs::path LanguageDirectory(std::string const& language)
{
    std::error_code ec;
    if (IsName(language)) {
        for (auto const& place : Places()) {
            if (fs::is_directory(place / language, ec))
                return place / language;
        }
    }
    return {};
}

std::vector<std::string> ImportedLanguages()
{
    std::vector<std::string> names;
    for (auto const& place : Places()) {
        std::error_code ec;
        for (fs::directory_iterator it(place, ec), end; !ec && it != end; it.increment(ec)) {
            auto const name = it->path().filename().string();
            std::error_code ignored;
            if (IsName(name) && it->is_directory(ignored) && std::ranges::find(names, name) == names.end())
                names.push_back(name);
        }
    }
    std::ranges::sort(names);
    return names;
}

std::string const& Language()
{
    static std::string const language = [] {
        auto const settings = ConfigFile::Load(XdgPaths::SettingsFile());
        auto wanted = settings ? settings->Get("Shell", "Language").value_or("") : "";
        for (auto const* name : { "LC_ALL", "LC_MESSAGES", "LANG" }) {
            if (auto const* value = std::getenv(name); wanted.empty() && value)
                wanted = value;
        }
        // ja_JP.UTF-8 is "ja" for everybody, but Chinese has two that are not the same.
        wanted = wanted.substr(0, wanted.find_first_of(".@"));
        for (auto const& name : { wanted, wanted.substr(0, wanted.find('_')) }) {
            if (!LanguageDirectory(name).empty())
                return name;
        }
        return std::string();
    }();
    return language;
}

std::string EscapedText(std::string_view text)
{
    std::string out;
    for (char const c : text) {
        if (c == '\n')
            out += "\\n";
        else if (c == '\t')
            out += "\\t";
        else if (c == '\\')
            out += "\\\\";
        else if (c != '\r')
            out += c;
    }
    return out;
}

std::string UnescapedText(std::string_view text)
{
    std::string out;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '\\' || i + 1 == text.size()) {
            out += text[i];
            continue;
        }
        char const c = text[++i];
        out += c == 'n' ? '\n' : c == 't' ? '\t' : c;
    }
    return out;
}

namespace {

class Dictionary {
public:
    Dictionary()
    {
        auto const& language = Language();
        if (language.empty())
            return;
        // Ours comes first, as it only has what Windows says differently or not at all.
        if (auto const own = XdgPaths::FindResource("Languages/" + language + ".txt"))
            Add(*own);
        // Then the current version, and any other if that was imported in English
        auto const edition = XdgPaths::Edition();
        for (auto const& name : { edition, std::string("7"), std::string("Vista"), std::string("XP"), std::string("2000") }) {
            for (auto const& place : Places())
                Add(place / language / (name + ".txt"));
        }
    }

    std::optional<std::string_view> Find(std::string const& escaped) const
    {
        auto const found = m_texts.find(escaped);
        return found == m_texts.end() ? std::nullopt : std::optional(found->second);
    }

private:
    void Add(fs::path const& path)
    {
        std::ifstream file(path, std::ios::binary);
        if (!file)
            return;
        auto const& data = *m_files.insert(m_files.end(), std::make_unique<std::string const>(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()));
        std::string_view rest = *data;
        while (!rest.empty()) {
            auto const end = rest.find('\n');
            auto const line = rest.substr(0, end);
            if (auto const tab = line.find('\t'); tab != std::string_view::npos && tab > 0 && line[0] != '#' && tab + 1 < line.size())
                m_texts.emplace(line.substr(0, tab), line.substr(tab + 1));
            rest = end == std::string_view::npos ? std::string_view {} : rest.substr(end + 1);
        }
    }

    std::vector<std::unique_ptr<std::string const>> m_files;
    std::unordered_map<std::string_view, std::string_view> m_texts;
};

}

std::string TranslationOf(std::string_view english)
{
    static Dictionary const dictionary;
    if (english.empty())
        return {};
    auto const found = dictionary.Find(EscapedText(english));
    if (!found) {
        // To see what is still missing
        static auto const* const missing = std::getenv("VITRE_TEST_MISSING_TEXTS");
        if (missing && !Language().empty())
            std::ofstream(missing, std::ios::app) << EscapedText(english) << '\n';
        return {};
    }
    return UnescapedText(*found);
}

std::string Translated(std::string_view english)
{
    auto text = TranslationOf(english);
    return text.empty() ? std::string(english) : text;
}

static std::optional<ConfigFile> const& Fonts()
{
    static auto const file = [] {
        auto const path = XdgPaths::FindResource("Languages/Fonts.ini");
        return path ? ConfigFile::Load(*path) : std::nullopt;
    }();
    return file;
}

fs::path FontFileForLanguage()
{
    if (Language().empty() || !Fonts())
        return {};
    auto const files = Fonts()->Get(Language(), "Files").value_or("");
    auto const path = LanguageDirectory(Language()) / "Fonts" / files.substr(0, files.find(','));
    std::error_code ec;
    return !files.empty() && fs::is_regular_file(path, ec) ? path : fs::path();
}

std::vector<std::string> LinkedFonts(std::string const& family)
{
    std::vector<std::string> families;
    std::istringstream list(Fonts() ? Fonts()->Get("Linked", family).value_or("") : "");
    for (std::string name; std::getline(list >> std::ws, name, ',');)
        families.push_back(name);
    return families;
}

FontOfLanguage FontForLanguage(std::string const& family, int pixels)
{
    if (Language().empty())
        return { family, pixels };
    auto const& file = Fonts();
    auto const other = file ? file->Get(Language(), family) : std::nullopt;
    if (!other)
        return { family, pixels };
    // "MS UI Gothic, 12" is never smaller than that, as its letters can't be read then.
    auto const comma = other->find(',');
    int const least = comma == std::string::npos ? 0 : std::atoi(other->c_str() + comma + 1);
    return { other->substr(0, comma), pixels > 0 ? std::max(pixels, least) : pixels };
}

}
