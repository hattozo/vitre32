// SPDX-License-Identifier: BSD-2-Clause
#include "Importer.h"

#include "BitmapFont.h"
#include "Character.h"
#include "FontWidths.h"
#include "Image.h"
#include "RegistryHive.h"
#include "ResourcePatcher.h"
#include "Scheme.h"
#include "SevenZip.h"
#include "Texts.h"
#include "VisualStyle.h"

#include <LibVitreCore/Language.h>
#include <LibVitreCore/XdgPaths.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <span>
#include <sstream>
#include <thread>

namespace Vitre::Import {

namespace fs = std::filesystem;

// Raise it when an earlier import lacks something that programs rely on.
static constexpr char const* s_formatVersion = "41"; // raise it when an import gives more than before

static std::optional<fs::path> FindIn(fs::path const& directory, std::string_view name)
{
    std::error_code ec;
    for (fs::directory_iterator it(directory, ec), end; !ec && it != end; it.increment(ec)) {
        if (EqualsIgnoringCase(it->path().filename().string(), name))
            return it->path();
    }
    return {};
}

// The version in the resources of a program, such as 6.1.
static std::pair<int, int> VersionOf(Bytes data)
{
    PortableExecutable const program(data);
    for (auto const& resource : program.Resources()) {
        if (resource.type.id != 16)
            continue;
        // VS_FIXEDFILEINFO begins with this, after a name of 32 bytes.
        for (std::size_t at = 0; at + 24 <= resource.data.Size(); at += 4) {
            if (resource.data.U32(at) == 0xfeef04bd)
                return { resource.data.U16(at + 18), resource.data.U16(at + 16) };
        }
    }
    return {};
}

static std::string EditionOf(fs::path const& iso, fs::path const& directory)
{
    // One for the versions up to XP, the other for those since Vista.
    SevenZip::Extract(iso, { "I386/TXTSETUP.SIF", "sources/setup.exe" }, directory);
    if (auto const file = FindIn(directory, "txtsetup.sif")) {
        auto const setup = SetupInf::Parse(ReadFile(*file));
        auto const version = setup.Entry("MajorVersion").value_or("") + "." + setup.Entry("MinorVersion").value_or("");
        return version == "5.0" ? "2000" : version == "5.1" ? "XP" : "";
    }
    if (auto const file = FindIn(directory, "setup.exe")) {
        auto const data = ReadFile(*file);
        auto const version = VersionOf(data);
        return version == std::pair(6, 0) ? "Vista" : version == std::pair(6, 1) ? "7" : "";
    }
    return {};
}

bool IsSupported(std::string_view edition) { return IsReady(edition); }

bool IsReady(std::string_view edition) { return edition == "2000" || edition == "XP" || edition == "Vista" || edition == "7"; }

std::string Identify(fs::path const& iso)
{
    try {
        TemporaryDirectory const directory(fs::temp_directory_path());
        return EditionOf(iso, directory.Path());
    } catch (std::exception const&) {
        return {};
    }
}

namespace {

class Importer {
public:
    Importer(fs::path iso, fs::path const& target, std::function<void(std::string const&, int)> progress)
        : m_iso(std::move(iso))
        , m_target(target)
        , m_progress(std::move(progress))
        , m_work(target)
        , m_out(m_work.Path() / "Result")
    {
    }

    Result Run()
    {
        FindEdition();
        Unpack();
        ReadTranslations();
        Report("Converting icons", 40);
        Icons();
        Report("Converting cursors", 65);
        Cursors();
        Report("Copying sounds, fonts and wallpapers", 75);
        Files("Sounds");
        SoundFolders();
        Files("Fonts");
        PixelFonts();
        Files("Wine");
        Pictures("Wallpapers");
        Pictures("UserPictures");
        CountryThemes();
        Bitmaps();
        Resources();
        Pointers();
        BootPictures();
        RecoveryPicture();
        Games();
        WineGames();
        Gadgets();
        Characters();
        Textures();
        Report("Reading color schemes", 90);
        Schemes();
        VisualStyles();
        EnglishFonts();
        SoundSchemes();
        SaveTexts();
        Finish();
        Report("Done", 100);
        return std::move(m_result);
    }

private:
    struct Program {
        std::vector<std::uint8_t> data;
        std::unique_ptr<PortableExecutable> resources;
    };

    void Report(std::string const& what, int percent) const
    {
        if (m_progress)
            m_progress(what, percent);
    }
    void Problem(std::string text) { m_result.problems.push_back(std::move(text)); }

    void FindEdition()
    {
        Report("Looking at the ISO", 0);
        if (!fs::is_regular_file(m_iso) && !fs::is_directory(m_iso))
            throw Error(m_iso.string() + " is neither a file nor a disc");
        m_result.edition = EditionOf(m_iso, m_work.Path() / "Version");
        if (m_result.edition.empty())
            throw Error("this is no ISO of a known version of Windows");
        if (!IsSupported(m_result.edition))
            throw Error("this is Windows " + m_result.edition + ", which is not supported yet");

        auto const table = XdgPaths::FindResource("Import/" + m_result.edition + ".ini");
        auto const config = table ? ConfigFile::Load(*table) : std::nullopt;
        if (!config)
            throw Error("the table Import/" + m_result.edition + ".ini is missing. Is Vitre32 installed correctly?");
        // One table may continue that of another version, and then has only what is
        // new or different. "name = -" is no longer there.
        if (auto const before = config->Get("Same", "As")) {
            auto const other = XdgPaths::FindResource("Import/" + *before + ".ini");
            auto const same = other ? ConfigFile::Load(*other) : std::nullopt;
            if (!same)
                throw Error("the table Import/" + *before + ".ini is missing. Is Vitre32 installed correctly?");
            ReadTable(*same);
        }
        ReadTable(*config);
        for (auto& [section, items] : m_items)
            std::erase_if(items, [](Item const& item) { return item.file == "-"; });
    }

    // Every section maps names to a file and, except for whole files, to the
    // name of a resource in it.
    void ReadTable(ConfigFile const& table)
    {
        std::istringstream lines(table.ToString());
        std::string line;
        std::string section;
        while (std::getline(lines, line)) {
            if (line.empty() || line[0] == '#' || line[0] == ';')
                continue;
            if (line[0] == '[') {
                section = line.substr(1, line.find(']') - 1);
                continue;
            }
            auto const equals = line.find('=');
            if (equals == std::string::npos)
                continue;
            Item item;
            std::istringstream names(line.substr(0, equals));
            for (std::string name; names >> name;)
                item.names.push_back(name);
            std::istringstream source(line.substr(equals + 1));
            source >> item.file >> item.resource >> item.position >> item.last;
            // Long names may contain spaces.
            if (section == "Sounds" || section == "Wallpapers" || section == "Fonts") {
                item.names = { line.substr(0, line.find_last_not_of(' ', equals - 1) + 1) };
                if (IsInImage())
                    item.file = line.substr(std::min(line.find_first_not_of(' ', equals + 1), line.size()));
            }
            if (section == "Resources")
                item.names = { line.substr(0, line.find_last_not_of(' ', equals - 1) + 1) };
            if (section == "Places")
                item.file = line.substr(std::min(line.find_first_not_of(' ', equals + 1), line.size()));
            if (item.names.empty())
                continue;
            auto& items = m_items[section];
            // Several ranges may go to the same place.
            auto const same = item.names[0].ends_with("/*") ? items.end() : std::find_if(items.begin(), items.end(), [&](Item const& other) { return !other.names.empty() && other.names[0] == item.names[0]; });
            if (same == items.end()) {
                items.push_back(std::move(item));
                continue;
            }
            // What had several names keeps those that get nothing new.
            Item others = *same;
            std::erase_if(others.names, [&](auto const& name) { return std::ranges::find(item.names, name) != item.names.end(); });
            bool const isGone = item.file == "-";
            *same = std::move(item);
            if (!isGone && !others.names.empty())
                items.push_back(std::move(others));
        }
    }

    // HIVEDEF.INF, or the compressed name of a file: SHELL32.DL_.
    static std::string PackedName(std::string name, bool plainInf)
    {
        if (!(plainInf && name.ends_with(".inf")) && !name.empty())
            name.back() = '_';
        std::transform(name.begin(), name.end(), name.begin(), [](char c) { return c >= 'a' && c <= 'z' ? char(c - 32) : c; });
        return name;
    }

    // Since Vista, all of Windows is in one large file, sources/install.wim, as it
    // will be on the disk.
    bool IsInImage() const { return m_result.edition != "2000" && m_result.edition != "XP"; }

    // The number of the most complete edition among those in the file
    static std::string BestImage(Bytes xml)
    {
        auto const text = FromUtf16(xml, 2, xml.Size() / 2 - 1);
        std::string best;
        static constexpr char const* start = "<IMAGE INDEX=\"";
        for (auto at = text.find(start); at != std::string::npos;) {
            auto const next = text.find(start, at + 1);
            auto const image = text.substr(at, next == std::string::npos ? next : next - at);
            auto const from = std::string_view(start).size();
            auto const number = image.substr(from, image.find_first_not_of("0123456789", from) - from);
            if (!number.empty() && (best.empty() || image.find("ULTIMATE") != std::string::npos))
                best = number;
            at = next;
        }
        if (best.empty())
            throw Error("the ISO does not say which editions of Windows it has");
        return best;
    }

    void UnpackImage()
    {
        // It is unpacked for a moment, and is the largest part of the ISO.
        std::error_code ec;
        auto const space = fs::space(m_work.Path(), ec);
        std::error_code sizeError;
        auto const size = fs::is_directory(m_iso) ? fs::file_size(m_iso / "sources/install.wim", sizeError) : fs::file_size(m_iso, sizeError);
        auto const needed = std::max((sizeError ? 0 : size) + (std::uintmax_t(3) << 29), std::uintmax_t(4) << 30);
        if (!ec && space.available < needed)
            throw Error("unpacking Windows " + m_result.edition + " needs " + std::to_string((needed >> 30) + 1) + " GB of free space for a moment, in " + m_target.string() + ", which has " + std::to_string(space.available >> 30) + " GB");
        Report("Unpacking Windows from the ISO", 5);
        auto const packed = m_work.Path() / "Packed";
        SevenZip::Extract(m_iso, { "sources/install.wim" }, packed);
        auto const image = FindIn(packed, "install.wim");
        if (!image)
            throw Error("the ISO has no sources/install.wim");
        Report("Unpacking files", 20);
        SevenZip::Extract(*image, { "[1].xml" }, packed);
        // Some with only one edition have no list of them.
        auto const list = FindIn(packed, "[1].xml");
        auto const number = list ? BestImage(ReadFile(*list)) : "1";

        // Files are in System32 if [Places] has nothing about them or the section.
        std::map<std::string, std::string> places;
        for (auto const& item : m_items["Places"])
            places[ToLower(item.names[0])] = item.file;
        std::set<std::string> names { "Users/Default/NTUSER.DAT", "Windows/System32/config/DEFAULT", "Windows/Resources/Themes/aero.theme",
            // Texts are in a directory called like the language.
            "Windows/System32/*/themeui.dll.mui", "Windows/Resources/Themes/Aero/*/aero.msstyles.mui",
            "Program Files/Microsoft Games/*/*/*.exe.mui" };
        // Themes for countries, whatever ones this Windows has
        if (m_result.edition != "Vista")
            names.insert({ "Windows/Globalization/MCT/*/Theme/*.theme", "Windows/Globalization/MCT/*/Wallpaper/*.jpg", "Windows/System32/*/mctres.dll.mui" });
        for (auto const& [section, items] : m_items) {
            if (section == "Places")
                continue;
            if (section == "SoundFolders" || section == "Gadgets")
                continue;
            for (auto const& item : items) {
                auto place = places.find(ToLower(item.file));
                if (place == places.end())
                    place = places.find(ToLower(section));
                names.insert((place == places.end() ? "Windows/System32" : place->second) + "/" + item.file);
            }
        }
        for (auto const& item : m_items["WineGames"]) {
            // Only for those that are nowhere else, as the store has links to the others,
            // which 7-Zip can't unpack beside each other.
            auto const place = places.find(ToLower(item.file));
            if (item.file.ends_with(".exe") && place != places.end() && place->second.starts_with("Windows/winsxs/"))
                names.insert("Windows/winsxs/*.resources_*/" + item.file + ".mui");
        }
        // 7-Zip leaves the number out if there is only one.
        std::vector<std::string> paths;
        for (auto const& name : names) {
            paths.push_back(number + "/" + name);
            paths.push_back(name);
        }
        try {
            SevenZip::Extract(*image, paths, m_work.Path() / "Files");
        } catch (Error const& error) {
            // One damaged file is no reason to do without all others.
            if (!FindIn(m_work.Path() / "Files", "imageres.dll"))
                throw;
            Problem(error.what());
        }
        // Those of other sound schemes have the same names, so each needs a directory.
        for (auto const& item : m_items["SoundFolders"]) {
            auto const& name = item.names[0];
            if (name.find('/') != std::string::npos || name[0] == '.')
                continue;
            auto const place = "Windows/Media/" + name + "/*.wav";
            try {
                SevenZip::Extract(*image, { number + "/" + place, place }, m_work.Path() / "Media" / name);
            } catch (Error const& error) {
                Problem(name + ": " + error.what());
            }
        }
        // So have those of the gadgets.
        std::vector<std::string> gadgets;
        for (auto const& item : m_items["Gadgets"]) {
            for (auto const* files : { "/*.png", "/images/*" }) {
                auto const place = "Program Files/Windows Sidebar/Gadgets/" + item.file + files;
                gadgets.push_back(number + "/" + place);
                gadgets.push_back(place);
            }
        }
        if (!gadgets.empty()) {
            try {
                SevenZip::ExtractTree(*image, gadgets, m_work.Path() / "Gadgets");
            } catch (Error const& error) {
                Problem(std::string("Gadgets: ") + error.what());
            }
        }
        // What repairs Windows when it can't start is in another one.
        try {
            SevenZip::Extract(m_iso, { "sources/boot.wim" }, packed);
            if (auto const recovery = FindIn(packed, "boot.wim"))
                SevenZip::Extract(*recovery, { "2/sources/recovery/RecEnv.exe", "2/Windows/System32/setup.bmp", "2/Windows/System32/winpe.bmp" }, m_work.Path() / "Recovery");
        } catch (Error const& error) {
            Problem(std::string("the files of the recovery: ") + error.what());
        }
        UnpackTexts(*image, number, packed);
        fs::remove_all(packed);
        FindFiles();
    }

    // The files that have the texts of our programs, each in its directory. The table has
    // stars where the names differ, and "Boot/" before those of sources/boot.wim.
    void UnpackTexts(fs::path const& image, std::string const& number, fs::path const& packed)
    {
        ReadTextTable();
        // The library of the shell says which language it is.
        try {
            SevenZip::ExtractTree(image, { number + "/Windows/System32/*/shell32.dll.mui", "Windows/System32/*/shell32.dll.mui" }, m_work.Path() / "Texts");
            FindLanguage();
            if (m_result.language.empty())
                return;
            std::vector<std::string> paths;
            std::vector<std::string> bootPaths;
            for (auto const& [path, texts] : m_texts) {
                if (path.starts_with("Boot/")) {
                    bootPaths.push_back(path.substr(5));
                } else {
                    paths.push_back(number + "/" + path);
                    paths.push_back(path);
                }
            }
            if (auto const fonts = LanguageFonts().Get(m_result.language, "Files")) {
                std::istringstream names(*fonts);
                for (std::string name; std::getline(names >> std::ws, name, ',');) {
                    paths.push_back(number + "/Windows/Fonts/" + name);
                    paths.push_back("Windows/Fonts/" + name);
                }
            }
            SevenZip::ExtractTree(image, paths, m_work.Path() / "Texts");
            if (auto const boot = FindIn(packed, "boot.wim"); boot && !bootPaths.empty())
                SevenZip::ExtractTree(*boot, bootPaths, m_work.Path() / "Texts/Boot");
        } catch (Error const& error) {
            Problem(std::string("some texts: ") + error.what());
        }
    }

    void FindLanguage()
    {
        std::uint32_t id = 0;
        auto const look = [&](fs::path const& path) {
            auto const data = ReadFile(path);
            auto const language = PortableExecutable(data).Language();
            // English ones are often there as well.
            if (id == 0 || (id & 0x3ff) == 9)
                id = language;
        };
        if (IsInImage()) {
            std::error_code ec;
            for (fs::recursive_directory_iterator it(m_work.Path() / "Texts", ec), end; !ec && it != end; it.increment(ec)) {
                if (it->symlink_status().type() == fs::file_type::regular && EqualsIgnoringCase(it->path().filename().string(), "shell32.dll.mui")) {
                    look(it->path());
                }
            }
        } else if (auto const shell = m_files.find("shell32.dll"); shell != m_files.end()) {
            look(shell->second);
        }
        m_languageId = id;
        m_result.language = LanguageOf(id);
    }

    // As in the names of locales
    static std::string LanguageOf(std::uint32_t id)
    {
        static std::map<std::uint32_t, char const*> const whole { { 0x404, "zh_TW" }, { 0xc04, "zh_TW" }, { 0x804, "zh_CN" }, { 0x1004, "zh_CN" }, { 0x416, "pt_BR" }, { 0x816, "pt" }, { 0x41a, "hr" }, { 0x81a, "sr" }, { 0x241a, "sr" } };
        static std::map<std::uint32_t, char const*> const primary { { 1, "ar" }, { 2, "bg" }, { 3, "ca" }, { 5, "cs" }, { 6, "da" }, { 7, "de" }, { 8, "el" }, { 10, "es" }, { 11, "fi" }, { 12, "fr" }, { 13, "he" },
            { 14, "hu" }, { 16, "it" }, { 17, "ja" }, { 18, "ko" }, { 19, "nl" }, { 20, "nb" }, { 21, "pl" }, { 24, "ro" }, { 25, "ru" }, { 27, "sk" }, { 29, "sv" }, { 30, "th" }, { 31, "tr" }, { 34, "uk" },
            { 36, "sl" }, { 37, "et" }, { 38, "lv" }, { 39, "lt" } };
        if (auto const found = whole.find(id); found != whole.end())
            return found->second;
        auto const found = primary.find(id & 0x3ff);
        return found == primary.end() ? "" : found->second;
    }

    static ConfigFile const& LanguageFonts()
    {
        static ConfigFile const file = [] {
            auto const path = XdgPaths::FindResource("Languages/Fonts.ini");
            return (path ? ConfigFile::Load(*path) : std::nullopt).value_or(ConfigFile {});
        }();
        return file;
    }

    // Which text of ours is where: see Tools/FindTexts.py. Not an ordinary file of
    // settings, as one place may have several.
    void ReadTextTable()
    {
        auto const path = XdgPaths::FindResource("Languages/" + m_result.edition + ".ini");
        std::ifstream file(path.value_or(fs::path()));
        std::string section;
        for (std::string line; std::getline(file, line);) {
            if (line.empty() || line[0] == '#')
                continue;
            if (line[0] == '[' && line.back() == ']')
                section = line.substr(1, line.size() - 2);
            else if (auto const equals = line.find(" = "); equals != std::string::npos)
                m_texts[section].emplace_back(line.substr(0, equals), line.substr(equals + 3));
        }
    }

    // "Windows/System32/*/shell32.dll.mui", with any number of the image before it
    static bool IsPlace(std::string const& pattern, std::string const& path)
    {
        std::vector<std::string> wanted;
        std::vector<std::string> parts;
        for (auto const& [text, to] : { std::pair { &pattern, &wanted }, { &path, &parts } }) {
            std::istringstream stream(ToLower(*text));
            for (std::string part; std::getline(stream, part, '/');)
                to->push_back(part);
        }
        if (parts.size() < wanted.size())
            return false;
        parts.erase(parts.begin(), parts.end() - std::ptrdiff_t(wanted.size()));
        for (std::size_t i = 0; i < wanted.size(); ++i) {
            auto const star = wanted[i].find('*');
            if (star == std::string::npos ? wanted[i] != parts[i] : wanted[i] != "*" && parts[i].find(wanted[i].substr(1, wanted[i].size() - 2)) == std::string::npos)
                return false;
        }
        return true;
    }

    // Translations for our programs, if this Windows is not an English one
    void ReadTranslations()
    {
        if (!IsInImage())
            FindLanguage();
        if (m_result.language.empty() || m_texts.empty())
            return;
        auto& files = m_textFiles;
        std::error_code ec;
        for (fs::recursive_directory_iterator it(m_work.Path() / "Texts", ec), end; !ec && it != end; it.increment(ec)) {
            if (it->symlink_status().type() == fs::file_type::regular)
                files.push_back(it->path());
        }
        for (auto const& [place, texts] : m_texts) {
            std::vector<fs::path> found;
            if (IsInImage()) {
                for (auto const& path : files) {
                    if (IsPlace(place, path.lexically_relative(m_work.Path() / "Texts").string()))
                        found.push_back(path);
                }
            } else if (auto const file = m_files.find(ToLower(place)); file != m_files.end()) {
                found.push_back(file->second);
            }
            for (auto const& path : found) {
                try {
                    auto const data = ReadFile(path);
                    PortableExecutable const program(data);
                    if (program.Language() != m_languageId && program.Language() != 0)
                        continue;
                    auto const theirs = ReadTexts(program);
                    for (auto const& [where, ours] : texts) {
                        auto const text = theirs.find(where);
                        auto const fitted = text == theirs.end() ? std::string() : Fitted(UnescapedText(ours), text->second);
                        if (!fitted.empty()) {
                            m_translations[{ place, where + ' ' + ours }] = { ours, EscapedText(fitted) };
                        }
                    }
                    break;
                } catch (Error const& error) {
                    Problem(place + ": " + error.what());
                }
            }
        }
    }

    // They stay when another version is imported.
    void SaveTexts()
    {
        if (m_translations.empty())
            return;
        std::string out = "# What Windows " + m_result.edition + " says in this language, from its ISO\n";
        for (auto const& [place, texts] : m_translations)
            out += texts.first + '\t' + texts.second + '\n';
        auto const directory = m_target.parent_path() / "Languages" / m_result.language;
        fs::create_directories(directory / "Fonts");
        for (auto const& path : m_textFiles) {
            if (path.parent_path().filename() != "Fonts")
                continue;
            fs::rename(path, directory / "Fonts" / (path.filename().string() + ".new"));
            fs::rename(directory / "Fonts" / (path.filename().string() + ".new"), directory / "Fonts" / path.filename());
        }
        Write(m_work.Path() / "Texts.txt", out);
        fs::rename(m_work.Path() / "Texts.txt", directory / (m_result.edition + ".txt"));
    }

    void FindFiles()
    {
        for (auto const* directory : { "Packed", "Files", "Recovery" }) {
            std::error_code ec;
            for (fs::directory_iterator it(m_work.Path() / directory, ec), end; !ec && it != end; it.increment(ec))
                m_files.emplace(ToLower(it->path().filename().string()), it->path());
        }
    }

    void Unpack()
    {
        if (IsInImage()) {
            UnpackImage();
            return;
        }
        Report("Unpacking files from the ISO", 5);
        std::set<std::string> names { "I386/HIVEDEF.INF" };
        ReadTextTable();
        for (auto const& [file, texts] : m_texts)
            names.insert("I386/" + PackedName(file, true));
        for (auto const& [section, items] : m_items) {
            for (auto const& item : items)
                names.insert("I386/" + PackedName(item.file, section != "SoundSchemes"));
        }
        auto const packed = m_work.Path() / "Packed";
        SevenZip::Extract(m_iso, { names.begin(), names.end() }, packed);
        Report("Unpacking files from the ISO", 25);
        std::vector<fs::path> cabinets;
        for (auto const& entry : fs::directory_iterator(packed)) {
            if (entry.path().string().ends_with('_') && entry.symlink_status().type() == fs::file_type::regular)
                cabinets.push_back(entry.path());
        }
        SevenZip::ExpandAll(cabinets, m_work.Path() / "Files");
        FindFiles();
    }

    std::vector<std::uint8_t> Read(std::string const& name) const
    {
        auto const found = m_files.find(ToLower(name.substr(name.rfind('/') + 1)));
        if (found == m_files.end())
            throw Error("the ISO has no " + name);
        return ReadFile(found->second);
    }

    PortableExecutable const& Open(std::string const& name)
    {
        auto& program = m_programs[name];
        if (!program.resources) {
            program.data = Read(name);
            program.resources = std::make_unique<PortableExecutable>(program.data);
        }
        return *program.resources;
    }

    static PortableExecutable::Name ResourceName(std::string const& text)
    {
        bool const isNumber = !text.empty() && std::all_of(text.begin(), text.end(), [](char c) { return c >= '0' && c <= '9'; }) && text.size() < 7;
        return isNumber ? PortableExecutable::Name { std::uint32_t(std::stoi(text)), {} } : PortableExecutable::Name { 0, text };
    }

    // One missing file must not stop the others.
    template<typename F>
    void ForEach(char const* section, F const& convert)
    {
        for (auto const& item : m_items[section]) {
            try {
                convert(item);
            } catch (Error const& error) {
                Problem((item.names.empty() ? item.file : item.names[0]) + ": " + error.what());
            }
        }
    }

    static void Link(fs::path const& directory, std::vector<std::string> const& names, std::string const& suffix)
    {
        for (std::size_t i = 1; i < names.size(); ++i) {
            std::error_code ec;
            fs::remove(directory / (names[i] + suffix), ec);
            fs::create_symlink(names[0] + suffix, directory / (names[i] + suffix), ec);
        }
    }

    // See XdgPaths::IconTheme().
    fs::path IconTheme() const { return m_out / "Icons" / ("Vitre32-" + m_result.edition); }

    // One picture out of a row of them.
    Image FromStrip(std::string const& file, std::string const& resource, int position, int size)
    {
        auto const data = Open(file).Find({ PortableExecutable::Bitmap, {} }, ResourceName(resource));
        if (!data)
            throw Error(file + " has no bitmap " + resource);
        auto const strip = ReadDib(*data);
        if (strip.height != size || position < 0 || (position + 1) * size > strip.width)
            throw Error(file + " has another bitmap " + resource + " than expected");
        Image image(size, size);
        for (int y = 0; y < size; ++y) {
            for (int x = 0; x < size; ++x) {
                auto const pixel = strip.At(position * size + x, y);
                image.At(x, y) = pixel == 0xffff00ff ? 0 : pixel; // magenta stands for nothing
            }
        }
        return image;
    }

    void Icons()
    {
        // Large ones came with Vista. Nobody before has those of 24 pixels.
        static constexpr int all[] = { 16, 24, 32, 48, 256 };
        bool const hasLarge = IsInImage();
        auto const sizes = std::span(all).first(hasLarge ? 5 : 4);
        auto const theme = IconTheme();
        std::string directories;
        std::string sections;
        for (int const size : sizes) {
            auto const name = std::to_string(size) + "x" + std::to_string(size);
            fs::create_directories(theme / name);
            directories += (directories.empty() ? "" : ",") + name;
            // With 16, Qt takes those of 48 pixels for 32, too. Before Vista that stays as it always was.
            sections += "\n[" + name + "]\nSize=" + std::to_string(size) + "\nType=" + (size == 256 ? "Scalable\nMinSize=65\nMaxSize=512\n" : size == 48 ? std::string("Threshold\nThreshold=") + (hasLarge ? "15" : "16") + "\n" : "Fixed\n");
        }
        ForEach("Icons", [&](Item const& item) {
            // Those for web pages are whole files.
            auto const page = item.resource.ends_with(".ICO") ? Open(item.file).Find({ PortableExecutable::Html, {} }, ResourceName(item.resource)) : std::nullopt;
            auto const images = page ? ReadIco(*page) : ReadGroup(Open(item.file), ResourceName(item.resource), false);
            if (images.empty())
                throw Error(item.file + " has no icon " + item.resource);
            for (int const size : sizes) {
                auto const* image = size == 24 && !hasLarge ? nullptr : Best(images, size);
                if (!image)
                    continue; // the theme lookup scales another
                auto const directory = theme / (std::to_string(size) + "x" + std::to_string(size));
                WritePng(*image, directory / (item.names[0] + ".png"));
                Link(directory, item.names, ".png");
            }
        });
        ForEach("Strips", [&](Item const& item) {
            WritePng(FromStrip(item.file, item.resource, item.position, 16), theme / "16x16" / (item.names[0] + ".png"));
            Link(theme / "16x16", item.names, ".png");
        });
        ForEach("LargeStrips", [&](Item const& item) {
            WritePng(FromStrip(item.file, item.resource, item.position, 32), theme / "32x32" / (item.names[0] + ".png"));
        });
        ForEach("Toolbar", [&](Item const& item) {
            // Those of Windows XP are larger.
            int const size = m_result.edition == "2000" ? 16 : 24;
            auto const directory = theme / (std::to_string(size) + "x" + std::to_string(size));
            WritePng(FromStrip(item.file, item.resource, item.last, size), directory / (item.names[0] + ".png"));
            WritePng(FromStrip(item.file, std::to_string(item.position), item.last, size), directory / (item.names[0] + "-hot.png"));
        });
        Write(theme / "index.theme", "[Icon Theme]\nName=Windows " + m_result.edition + "\nInherits=Vitre32,Adwaita,hicolor\nDirectories=" + directories + "\n" + sections);
    }

    // Those of the version, and since Windows Vista also those that it had before
    void Cursors()
    {
        Cursors("Cursors", "");
        if (m_result.edition != "2000" && m_result.edition != "XP")
            Cursors("ClassicCursors", "-Classic");
    }

    void Cursors(char const* section, std::string const& suffix)
    {
        auto const theme = IconTheme().string() + suffix;
        auto const directory = fs::path(theme) / "cursors";
        fs::create_directories(directory);
        // For those who want no shadows: see XdgPaths::CursorTheme().
        auto const plain = fs::path(theme + "-NoShadow") / "cursors";
        fs::create_directories(plain);
        Write(plain.parent_path() / "index.theme", "[Icon Theme]\nName=Windows " + m_result.edition + " (no shadow)\nInherits=Vitre32-" + m_result.edition + "\n");
        if (!suffix.empty())
            Write(directory.parent_path() / "index.theme", "[Icon Theme]\nName=Windows " + m_result.edition + " (classic)\nInherits=Vitre32-" + m_result.edition + "\n");
        ForEach(section, [&](Item const& item) {
            Animation animation;
            if (!item.resource.empty()) {
                animation.frames.push_back({ ReadGroup(Open(item.file), ResourceName(item.resource), true), 0 });
            } else {
                auto const data = Read(item.file);
                if (Bytes(data).StartsWith("RIFF"))
                    animation = ReadAni(data);
                else
                    animation.frames.push_back({ ReadIco(data), 0 });
            }
            WriteXcursor(animation, plain / item.names[0]);
            Link(plain, item.names, "");
            // Those that Windows inverts what is below with have none.
            if (item.names[0] != "text" && item.names[0] != "crosshair") {
                for (auto& frame : animation.frames) {
                    if (frame.images.empty())
                        continue;
                    auto const* best = Best(frame.images, 32);
                    frame.images = { WithShadow(best ? *best : frame.images.front()) };
                }
            }
            WriteXcursor(animation, directory / item.names[0]);
            Link(directory, item.names, "");
        });
    }

    void Copy(std::string const& file, fs::path const& to)
    {
        fs::create_directories(to.parent_path());
        auto const data = Read(file);
        Write(to, { reinterpret_cast<char const*>(data.data()), data.size() });
    }

    void Files(char const* section)
    {
        ForEach(section, [&](Item const& item) {
            auto const to = m_out / section / item.names[0];
            Copy(item.file, to);
            // Before Windows Vista, FreeType already has the right ones.
            if (IsInImage() && to.extension() == ".ttf") {
                auto const data = WithDeviceWidths(ReadFile(to));
                Write(to, { reinterpret_cast<char const*>(data.data()), data.size() });
            }
        });
    }

    void SoundFolders()
    {
        ForEach("SoundFolders", [&](Item const& item) {
            auto const& name = item.names[0];
            std::error_code ec;
            for (fs::directory_iterator it(m_work.Path() / "Media" / name, ec), end; !ec && it != end; it.increment(ec)) {
                if (it->symlink_status().type() != fs::file_type::regular)
                    continue;
                auto const data = ReadFile(it->path());
                fs::create_directories(m_out / "Sounds" / name);
                Write(m_out / "Sounds" / name / it->path().filename(), { reinterpret_cast<char const*>(data.data()), data.size() });
            }
        });
    }

    // Windows makes the bold letters of these itself, in a way of its own.
    void PixelFonts()
    {
        ForEach("BoldFonts", [&](Item const& item) {
            WriteTrueType(Emboldened(PixelFont(item)), "Microsoft Sans Serif", true, m_out / "Fonts" / item.names[0]);
        });
        ForEach("ConsoleFonts", [&](Item const& item) {
            auto const font = PixelFont(item);
            WriteTrueType(font, "Terminal", false, m_out / "Fonts" / (item.names[0] + ".ttf"));
            WriteTrueType(Emboldened(font), "Terminal", true, m_out / "Fonts" / (item.names[0] + "bd.ttf"));
        });
    }

    void Pictures(char const* section)
    {
        ForEach(section, [&](Item const& item) {
            auto const to = m_out / section / item.names[0];
            fs::create_directories(to.parent_path());
            if (to.extension() == ".png")
                WritePng(ReadBmp(Read(item.file)), to);
            else
                Copy(item.file, to);
        });
    }

    // Windows 7 has themes for some countries, each with six wallpapers.
    void CountryThemes()
    {
        ConfigFile list;
        bool isAny = false;
        auto const isPlain = [](std::string const& name) { return !name.empty() && name.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_.") == std::string::npos && name[0] != '.'; };
        for (auto const& [name, path] : m_files) {
            // Such as "us.theme"
            if (name.size() != 8 || !name.ends_with(".theme"))
                continue;
            auto const data = ReadFile(path);
            std::istringstream lines(std::string(data.begin(), data.end()));
            auto const country = path.stem().string();
            std::string wallpapers;
            std::string title = country;
            std::string color;
            std::string sounds;
            for (std::string line; std::getline(lines, line);) {
                while (!line.empty() && (line.back() == '\r' || line.back() == ' '))
                    line.pop_back();
                auto const equals = line.find('=');
                if (equals == std::string::npos || line[0] == ';')
                    continue;
                auto const key = line.substr(0, equals);
                auto const value = line.substr(equals + 1);
                if (key == "DisplayName") {
                    // "@%SystemRoot%\System32\mctres.dll,-200000", of which only 16 bits count
                    auto const* texts = Texts("mctres.dll");
                    auto const comma = value.rfind(",-");
                    if (texts && comma != std::string::npos) {
                        if (auto const text = texts->Text(std::uint32_t(std::atoi(value.c_str() + comma + 2)) & 0xffff); !text.empty())
                            title = text;
                    }
                } else if (key == "ColorizationColor" && value.size() == 10 && value.find_first_not_of("0123456789abcdefABCDEF", 2) == std::string::npos) {
                    color = value.substr(2);
                } else if (key == "SchemeName") {
                    // "@%SystemRoot%\System32\mmres.dll,-814". The names of the schemes are those of
                    // their directories, in every language.
                    static constexpr std::array schemes { "Afternoon", "Calligraphy", "Characters", "Cityscape", "Delta", "Festival", "Garden", "Heritage", "Landscape", "Quirky", "Raga", "Savanna", "Sonata" };
                    auto const comma = value.rfind(",-");
                    int const number = comma == std::string::npos ? 0 : std::atoi(value.c_str() + comma + 2);
                    if (number >= 810 && number < 810 + int(schemes.size()))
                        sounds = schemes[std::size_t(number - 810)];
                } else if (key.starts_with("Item") && key.ends_with("Path")) {
                    auto const file = value.substr(value.find_last_of("\\/") + 1);
                    auto const found = m_files.find(ToLower(file));
                    if (!isPlain(file) || found == m_files.end())
                        continue;
                    fs::create_directories(m_out / "Wallpapers");
                    fs::copy_file(found->second, m_out / "Wallpapers" / file, fs::copy_options::overwrite_existing);
                    wallpapers += (wallpapers.empty() ? "" : ",") + file;
                }
            }
            if (wallpapers.empty() || color.empty() || !isPlain(country))
                continue;
            list.Set(country, "Name", title);
            list.Set(country, "Glass", color);
            list.Set(country, "Sounds", sounds.empty() ? "Windows Default" : sounds);
            list.Set(country, "Wallpapers", wallpapers);
            isAny = true;
        }
        if (isAny && !list.Save(m_out / "CountryThemes.ini"))
            throw Error("could not write to " + m_out.string());
    }

    // Those that belong to one program
    void Pointers()
    {
        ConfigFile places;
        ForEach("Pointers", [&](Item const& item) {
            for (auto const& image : ReadGroup(Open(item.file), ResourceName(item.resource), true)) {
                if (image.width != 32)
                    continue;
                fs::create_directories(m_out / "Pointers");
                WritePng(image, m_out / "Pointers" / (item.names[0] + ".png"));
                places.Set("Points", item.names[0], std::to_string(image.hotX) + "," + std::to_string(image.hotY));
                return;
            }
            throw Error(item.file + " has no pointer " + item.resource);
        });
        if (!m_items["Pointers"].empty() && !places.Save(m_out / "Pointers/Pointers.ini"))
            throw Error("could not write to " + m_out.string());
    }

    void Bitmaps()
    {
        fs::create_directories(m_out / "Bitmaps");
        // "Player/* = wmploc.dll 1869 1873" takes all in between, under their numbers.
        auto& all = m_items["Bitmaps"];
        for (std::size_t i = 0; i < all.size(); ++i) {
            if (!all[i].names[0].ends_with("/*"))
                continue;
            auto const range = all[i];
            auto const first = ResourceName(range.resource).id;
            std::vector<Item> found;
            try {
                for (auto const& name : Open(range.file).Names({ PortableExecutable::Bitmap, {} })) {
                    if (!name.text.empty() || name.id < first || int(name.id) > range.position)
                        continue;
                    auto& one = found.emplace_back();
                    one.names = { range.names[0].substr(0, range.names[0].size() - 1) + std::to_string(name.id) };
                    one.file = range.file;
                    one.resource = std::to_string(name.id);
                }
            } catch (Error const& error) {
                Problem(range.names[0] + ": " + error.what());
            }
            all.erase(all.begin() + std::ptrdiff_t(i));
            all.insert(all.end(), found.begin(), found.end());
            --i;
        }
        ForEach("Bitmaps", [&](Item const& item) {
            // Those for web pages are whole files.
            auto const& file = Open(item.file);
            auto data = file.Find({ PortableExecutable::Bitmap, {} }, ResourceName(item.resource));
            bool const isFile = !data && item.resource.ends_with(".BMP");
            if (isFile)
                data = file.Find({ PortableExecutable::Html, {} }, ResourceName(item.resource));
            if (!data)
                throw Error(item.file + " has no bitmap " + item.resource);
            auto const to = m_out / "Bitmaps" / (item.names[0] + ".png");
            fs::create_directories(to.parent_path());
            // Those that Windows shows while it starts have no colors of their own. They have
            // those of another one, in which they begin somewhere.
            std::vector<std::uint8_t> colored;
            if (item.position > 0) {
                auto const colors = file.Find({ PortableExecutable::Bitmap, {} }, { std::uint32_t(item.position), {} });
                if (!colors || item.last < 0 || item.last >= 16 || data->U32(0) != 40 || colors->U32(0) != 40 || data->U16(14) != 4 || colors->U16(14) != 4)
                    throw Error(item.file + " has other colors for the bitmap " + item.resource + " than expected");
                auto const unused = std::size_t(item.last);
                auto const table = colors->Slice(40 + 4 * unused, 4 * (16 - unused));
                (void)data->Slice(40, 64);
                colored.assign(data->Data(), data->Data() + data->Size());
                std::copy_n(table.Data(), table.Size(), colored.begin() + 40);
            }
            WritePng(isFile ? ReadBmp(*data) : ReadDib(colored.empty() ? *data : Bytes(colored)), to);
        });
    }

    // Since Windows Vista, the games keep whole files inside of a library: pictures, and
    // texts that say where the tiles of Mahjong are. How transparent the points of a
    // picture are is in another one, black and white and in a cabinet.
    void Games()
    {
        auto const directory = m_work.Path() / "Games";
        ForEach("Games", [&](Item const& item) {
            auto const& file = Open(item.file);
            auto const data = file.Find({ 0, "DATA" }, { 0, item.resource });
            if (!data)
                throw Error(item.file + " has no " + item.resource);
            if (item.resource.ends_with(".WMA")) {
                auto const place = directory / "Sound.wma";
                fs::create_directories(directory);
                fs::create_directories(m_out / "Sounds/Games");
                Write(place, { reinterpret_cast<char const*>(data->Data()), data->Size() });
                // Without it, the games are silent.
                ConvertSound(place, m_out / "Sounds/Games" / (item.names[0] + ".wav"));
                return;
            }
            auto const to = m_out / "Bitmaps/Games" / item.names[0];
            fs::create_directories(to.parent_path());
            if (item.resource.ends_with(".XML")) {
                Write(to.string() + ".xml", { reinterpret_cast<char const*>(data->Data()), data->Size() });
                return;
            }
            if (data->StartsWith("\x89PNG")) {
                WritePng(ReadPng(*data), to.string() + ".png");
                return;
            }
            if (!data->StartsWith("\xff\xd8"))
                throw Error(item.file + " has something else as " + item.resource + " than expected");
            Write(to.string() + ".jpg", { reinterpret_cast<char const*>(data->Data()), data->Size() });
            auto const alpha = file.Find({ 0, "DATA" }, { 0, item.resource.substr(0, item.resource.rfind('.')) + ".BMP.CAB" });
            if (!alpha)
                return; // it has no holes
            auto const place = directory / item.names[0];
            fs::create_directories(place);
            Write(place / "alpha.cab", { reinterpret_cast<char const*>(alpha->Data()), alpha->Size() });
            SevenZip::ExpandAll({ place / "alpha.cab" }, place / "out");
            for (auto const& entry : fs::directory_iterator(place / "out")) {
                WritePng(ReadBmp(ReadFile(entry.path())), to.string() + "Alpha.png");
                return;
            }
            throw Error(item.file + " has nothing in " + item.resource);
        });
    }

    // The pictures of the gadgets, with their own names in small letters
    void Gadgets()
    {
        for (auto const& item : m_items["Gadgets"]) {
            auto const wanted = ToLower(item.file);
            std::error_code ec;
            for (fs::recursive_directory_iterator it(m_work.Path() / "Gadgets", ec), end; !ec && it != end; it.increment(ec)) {
                if (it->is_symlink() || !it->is_directory() || ToLower(it->path().filename().string()) != wanted)
                    continue;
                GadgetPictures(it->path(), m_out / "Gadgets" / item.names[0]);
                break;
            }
        }
    }

    void GadgetPictures(fs::path const& from, fs::path const& to)
    {
        std::error_code ec;
        for (fs::recursive_directory_iterator it(from, ec), end; !ec && it != end; it.increment(ec)) {
            if (it->symlink_status().type() != fs::file_type::regular)
                continue;
            auto name = ToLower(fs::relative(it->path(), from).generic_string());
            // Those for other resolutions are not needed.
            if (name.find("dpi/") != std::string::npos || !std::ranges::all_of(name, [](unsigned char c) { return std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '/'; }))
                continue;
            if (name.starts_with("images/"))
                name.erase(0, 7);
            fs::create_directories((to / name).parent_path());
            try {
                auto const data = ReadFile(it->path());
                if (name.ends_with(".png"))
                    WritePng(ReadPng(Bytes(data)), to / name);
                else if (name.ends_with(".jpg") || name.ends_with(".gif"))
                    Write(to / name, { reinterpret_cast<char const*>(data.data()), data.size() });
            } catch (Error const& error) {
                Problem(name + ": " + error.what());
            }
        }
    }

    // The figures of the Search Companion: one picture with all of their frames beside
    // each other, and a text that says when each is seen
    // Of the 3D Maze: "Maze/rat = ssmaze.scr 105". Those whose colors move are there in
    // parts, too.
    void Textures()
    {
        ForEach("Textures", [&](Item const& item) {
            static constexpr std::uint32_t plain = 100, packed = 101;
            auto const to = (m_out / "Bitmaps" / item.names[0]).string();
            fs::create_directories(fs::path(to).parent_path());
            auto const& file = Open(item.file);
            if (auto const bitmap = file.Find({ plain, {} }, ResourceName(item.resource))) {
                WritePng(ReadBmp(*bitmap), to + ".png");
                return;
            }
            auto const data = file.Find({ packed, {} }, ResourceName(item.resource));
            if (!data)
                throw Error(item.file + " has no texture " + item.resource);
            auto const texture = ReadPackedTexture(*data);
            WritePng(texture.picture, to + ".png");
            if (item.position == 0)
                return;
            WritePng(texture.places, to + "-places.png");
            WritePng(texture.colors, to + "-colors.png");
        });
    }

    void Characters()
    {
        ForEach("Characters", [&](Item const& item) {
            static constexpr int columns = 32;
            auto const file = Read(item.file);
            auto const character = ReadCharacter(file);
            auto const to = m_out / "Characters" / item.names[0];
            fs::create_directories(to);
            int const count = int(character.images.size());
            Image sheet(columns * character.width, (count + columns - 1) / columns * character.height);
            for (int i = 0; i < count; ++i) {
                for (int y = 0; y < character.height; ++y)
                    std::copy_n(character.images[std::size_t(i)].pixels.begin() + y * character.width, character.width, sheet.pixels.begin() + std::ptrdiff_t(i / columns * character.height + y) * sheet.width + i % columns * character.width);
            }
            WritePng(sheet, to / "Frames.png");
            ConfigFile text;
            text.Set("Character", "Name", character.name);
            text.Set("Character", "Description", character.description);
            text.Set("Character", "Width", std::to_string(character.width));
            text.Set("Character", "Height", std::to_string(character.height));
            text.Set("Character", "Columns", std::to_string(columns));
            for (auto const& motion : character.motions) {
                // Picture, milliseconds, sound, exit and then where else it may go on,
                // with how likely that is in percent
                std::string frames;
                for (auto const& frame : motion.frames) {
                    if (!frames.empty())
                        frames += ' ';
                    frames += std::to_string(frame.image) + ',' + std::to_string(frame.milliseconds) + ',' + std::to_string(frame.sound) + ',' + std::to_string(frame.exit);
                    for (auto const& branch : frame.branches)
                        frames += ',' + std::to_string(branch.frame) + ',' + std::to_string(branch.percent);
                }
                text.Set("Motions", motion.name, frames);
            }
            for (std::size_t i = 0; i < character.sounds.size(); ++i) {
                auto const& sound = character.sounds[i];
                if (!sound.StartsWith("RIFF"))
                    continue;
                // Some are packed in a way that few players know.
                auto const plain = to / (std::to_string(i) + ".wav");
                auto const packed = m_work.Path() / "Character.wav";
                Write(packed, { reinterpret_cast<char const*>(sound.Data()), sound.Size() });
                if (!ConvertSound(packed, plain))
                    Write(plain, { reinterpret_cast<char const*>(sound.Data()), sound.Size() });
            }
            if (!text.Save(to / "Character.ini"))
                throw Error("could not write to " + to.string());
        });
    }

    void Resources()
    {
        ForEach("Resources", [&](Item const& item) {
            auto const data = Open(item.file).Find(ResourceName(item.resource), { std::uint32_t(std::max(item.position, 0)), {} });
            if (!data)
                throw Error(item.file + " has no " + item.resource + " " + std::to_string(item.position));
            auto const to = m_out / item.names[0];
            fs::create_directories(to.parent_path());
            bool const isPng = data->StartsWith("\x89PNG");
            // The film in the header of a window, which has 400x40 pixels (HeaderFilm)
            bool const isFilm = data->Size() > 36 && data->U32(0) == 0 && data->U32(4) == 0 && data->U32(8) == 400 * 20 && data->U32(12) == 40 * 20;
            if (to.extension() != (isFilm ? ".ftr" : isPng ? ".png" : data->StartsWith("\xff\xd8") ? ".jpg" : data->StartsWith("RIFF") ? ".wav" : ""))
                throw Error(item.file + " has something else as " + item.resource + " " + std::to_string(item.position) + " than expected");
            if (isPng)
                WritePng(ReadPng(*data), to);
            else
                Write(to, { reinterpret_cast<char const*>(data->Data()), data->Size() });
        });
    }

    // Their sounds are in Windows Media's format, for which Wine needs a plugin of
    // GStreamer that many computers don't have. By name, and only those that ffmpeg
    // could convert.
    std::map<std::string, std::vector<std::uint8_t>> ConvertedSounds(PortableExecutable const& file)
    {
        static constexpr std::string_view start = "\x30\x26\xb2\x75\x8e\x66\xcf\x11";
        std::vector<PortableExecutable::Resource const*> found;
        for (auto const& resource : file.Resources()) {
            if (!resource.name.text.empty() && resource.data.StartsWith(start))
                found.push_back(&resource);
        }
        std::map<std::string, std::vector<std::uint8_t>> sounds;
        auto const directory = m_work.Path() / "Sounds";
        fs::create_directories(directory);
        std::atomic<std::size_t> next { 0 };
        std::mutex mutex;
        auto const work = [&] {
            for (std::size_t i = next++; i < found.size(); i = next++) {
                auto const from = directory / (std::to_string(i) + ".wma");
                auto const to = directory / (std::to_string(i) + ".wav");
                try {
                    auto const& data = found[i]->data;
                    Write(from, { reinterpret_cast<char const*>(data.Data()), data.Size() });
                    if (!ConvertSound(from, to))
                        continue;
                    auto sound = ReadFile(to);
                    std::lock_guard const lock(mutex);
                    sounds[found[i]->name.text] = std::move(sound);
                } catch (std::exception const&) { // it stays as it is
                }
            }
        };
        {
            std::vector<std::jthread> threads;
            for (unsigned i = 0; i < std::clamp(std::thread::hardware_concurrency() / 2, 1u, 8u); ++i)
                threads.emplace_back(work);
        }
        fs::remove_all(directory);
        return sounds;
    }

    // Those that Wine runs, with their texts put into them
    void WineGames()
    {
        ForEach("WineGames", [&](Item const& item) {
            auto const to = m_out / "WineGames" / item.names[0];
            auto const* texts = Texts(item.file);
            auto data = Read(item.file);
            if (texts) {
                ResourcePatcher patcher(std::move(data));
                patcher.AddTexts(*texts);
                data = patcher.Finish();
            } else if (auto const sounds = ConvertedSounds(Open(item.file)); !sounds.empty()) {
                ResourcePatcher patcher(std::move(data));
                patcher.ReplaceAll([&](PortableExecutable::Resource const& resource) -> std::optional<std::vector<std::uint8_t>> {
                    auto const found = sounds.find(resource.name.text);
                    return found == sounds.end() ? std::nullopt : std::optional(found->second);
                });
                data = patcher.Finish();
            }
            fs::create_directories(to.parent_path());
            Write(to, { reinterpret_cast<char const*>(data.data()), data.size() });
        });
    }

    // The library for the language of the ISO. Null without one
    PortableExecutable const* Texts(std::string const& file)
    {
        try {
            return &Open(file + ".mui");
        } catch (Error const&) {
            return nullptr;
        }
    }

    // "@themeui.dll,-855" is a text of that library.
    std::string SchemeName(std::string const& name)
    {
        static constexpr std::string_view start = "@themeui.dll,-";
        if (!name.starts_with(start))
            return name;
        int const id = std::atoi(name.c_str() + start.size());
        // Programs look for these, whatever the language is.
        if (id == 854 || id == 855)
            return id == 854 ? "Windows Classic" : "Windows Standard";
        auto const* texts = Texts("themeui.dll");
        auto text = texts ? texts->Text(std::uint32_t(id)) : "";
        return text.empty() ? "Scheme " + std::to_string(id) : text;
    }

    void VisualStyles()
    {
        ForEach("VisualStyles", [&](Item const& item) {
            StyleOptions options;
            if (IsInImage()) {
                options.texts = Texts(item.file);
                options.glassName = "Windows Aero";
                options.basicName = "Windows " + m_result.edition + " Basic";
                // Such as "ColorizationColor=0x45409efe"
                auto const theme = m_files.find("aero.theme");
                auto const data = theme == m_files.end() ? std::vector<std::uint8_t> {} : ReadFile(theme->second);
                std::string const text(data.begin(), data.end());
                static constexpr std::string_view key = "ColorizationColor=0x";
                if (auto const at = text.find(key); at != std::string::npos) {
                    auto const color = text.substr(at + key.size(), 8);
                    if (color.size() == 8 && color.find_first_not_of("0123456789abcdefABCDEF") == std::string::npos)
                        options.glassColor = "#" + color;
                }
            }
            ImportVisualStyle(Open(item.file), item.names[0], m_out / "Styles", m_out / "Schemes", options);
            if (m_result.edition != "2000" && m_result.edition != "XP" && m_result.edition != "Vista")
                AddStartButton();
        });
    }

    // Since Windows 7, the round button is no longer in the visual style, but the
    // programs still look for it there.
    void AddStartButton()
    {
        auto const picture = Open("explorer.exe").Find({ PortableExecutable::Bitmap, {} }, { 6801, {} });
        if (!picture)
            throw Error("explorer.exe has no Start button");
        for (auto const& entry : fs::directory_iterator(m_out / "Styles")) {
            if (!entry.is_directory())
                continue;
            WritePng(ReadDib(*picture), entry.path() / "startbutton.png");
            std::ofstream(entry.path() / "Style.ini", std::ios::app) << "\n[startmiddle::button]\nbgtype=imagefile\nimagecount=3\nimagefile=startbutton.png\nimagelayout=vertical\nsizingtype=truesize\ntransparent=true\n";
        }
    }

    void Schemes()
    {
        fs::create_directories(m_out / "Schemes");
        auto const inf = IsInImage() ? ReadHive(Read("default"), "Control Panel\\Appearance\\Schemes") : SetupInf::Parse(Read("hivedef.inf"));
        auto const save = [&](std::string const& name, ConfigFile const& scheme) {
            // Names come from the ISO and become the names of files.
            std::string file;
            for (char const c : name)
                file += c == '/' || c == '\0' ? '-' : c;
            if (file.empty() || file[0] == '.' || !scheme.Save(m_out / "Schemes" / (file + ".ini")))
                Problem("the color scheme " + name + " could not be saved");
        };
        auto const english = EnglishSchemes();
        for (auto const& value : inf.Values()) {
            if (!EqualsIgnoringCase(value.key, "Control Panel\\Appearance\\Schemes") || value.binary.empty())
                continue;
            try {
                auto name = SchemeName(value.name);
                if (auto const known = english.find(name); known != english.end())
                    name = known->second;
                save(name, ReadScheme(name, value.binary));
            } catch (Error const& error) {
                Problem("the color scheme " + value.name + ": " + error.what());
            }
        }
        if (IsInImage())
            return;
        // After the others, as one of them has the same name.
        save("Windows Standard", ReadDefaultScheme("Windows Standard", inf));
    }

    // Color schemes keep their English names, by which programs know them, and are only
    // shown with others.
    std::map<std::string, std::string> EnglishSchemes()
    {
        std::map<std::string, std::string> names;
        if (m_result.language.empty())
            return names;
        for (auto const& [ours, theirs] : m_translations) {
            if (ours.second.starts_with("S8") && ours.second.find(' ') == 4 && ToLower(ours.first).find("themeui.dll") != std::string::npos)
                names.emplace(theirs.second, theirs.first);
        }
        return names;
    }

    // So do fonts: FontForLanguage() finds those for the language.
    void EnglishFonts()
    {
        if (m_result.language.empty())
            return;
        auto const* family = IsInImage() ? "Segoe UI" : "Tahoma";
        std::error_code ec;
        for (fs::directory_iterator it(m_out / "Schemes", ec), end; !ec && it != end; it.increment(ec)) {
            auto scheme = ConfigFile::Load(it->path());
            if (!scheme)
                continue;
            for (auto const& key : scheme->Keys("Fonts")) {
                auto const font = scheme->Get("Fonts", key).value_or("");
                if (auto const comma = font.find(','); comma != std::string::npos)
                    scheme->Set("Fonts", key, family + font.substr(comma));
            }
            if (!scheme->Save(it->path()))
                Problem("the fonts of " + it->path().filename().string());
        }
    }

    // The pictures of the start of Windows 7 lie in an image within a library.
    void BootPictures()
    {
        ForEach("Boot", [&](Item const& item) {
            auto const file = m_files.find(ToLower(item.file));
            if (file == m_files.end())
                throw Error("the ISO has no " + item.file);
            auto const place = m_work.Path() / "Boot";
            SevenZip::Extract(file->second, { item.resource }, place);
            WritePng(ReadBmp(ReadFile(place / item.resource)), m_out / "Bitmaps" / (item.names[0] + ".png"));
        });
    }

    // What lies behind the tools of the recovery: that of the setup, if it has one of its own
    void RecoveryPicture()
    {
        for (auto const* name : { "setup.bmp", "winpe.bmp" }) {
            auto const file = m_files.find(name);
            if (file == m_files.end())
                continue;
            try {
                WritePng(ReadBmp(ReadFile(file->second)), m_out / "Bitmaps" / "Recovery.png");
            } catch (Error const& error) {
                Problem(std::string(name) + ": " + error.what());
            }
            return;
        }
    }

    // Windows keeps AppEvents\Schemes\Apps\<program>\<event>\<scheme>, with
    // the name of a file, and AppEvents\Schemes\Names\<scheme>.
    void SoundSchemes()
    {
        std::map<std::string, std::string> names;
        std::map<std::string, ConfigFile> schemes;
        auto const readValues = [&](SetupInf const& inf) {
            for (auto const& value : inf.Values()) {
                std::vector<std::string> parts;
                std::istringstream key(value.key);
                for (std::string part; std::getline(key, part, '\\');)
                    parts.push_back(part);
                if (parts.size() < 4 || !EqualsIgnoringCase(parts[0], "AppEvents") || !EqualsIgnoringCase(parts[1], "Schemes") || value.text.empty())
                    continue;
                if (parts.size() == 4 && EqualsIgnoringCase(parts[2], "Names")) {
                    if (!value.text.starts_with('@') || parts[3] == ".Default")
                        names[parts[3]] = value.text.starts_with('@') ? "Windows Default" : value.text;
                } else if (parts.size() == 6 && EqualsIgnoringCase(parts[2], "Apps") && (parts[3] == ".Default" || EqualsIgnoringCase(parts[3], "Explorer"))) {
                    auto const event = parts[4] == ".Default" ? "SystemDefault" : parts[4];
                    auto const id = IsInImage() && EqualsIgnoringCase(parts[5], ".Default") ? ".Default" : parts[5];
                    auto const end = value.text.find_last_of('\\');
                    auto file = value.text.substr(end + 1);
                    // "...\\Media\\Raga\\Windows Ding.wav" is of the scheme "Raga".
                    if (IsInImage() && end != std::string::npos && end > 0) {
                        auto const folder = value.text.substr(value.text.find_last_of('\\', end - 1) + 1, end - value.text.find_last_of('\\', end - 1) - 1);
                        auto const& folders = m_items["SoundFolders"];
                        if (std::any_of(folders.begin(), folders.end(), [&](Item const& item) { return item.names[0] == folder; })) {
                            file = folder + "/" + file;
                            names[id] = folder;
                        }
                    }
                    schemes[id].Set("Sounds", event, file);
                }
            }
        };
        auto const read = [&](std::string const& file) { readValues(SetupInf::Parse(Read(file))); };
        if (IsInImage()) {
            readValues(ReadHive(Read("ntuser.dat"), "AppEvents\\Schemes"));
            // Only a short one is an event. The login screen has the other (StartSound.wav),
            // which nobody can change.
            if (auto const start = "Windows Startup.wav"; fs::exists(m_out / "Sounds" / start))
                schemes[".Default"].Set("Sounds", "SystemStart", start);
        } else {
            read("hivedef.inf");
        }
        ForEach("SoundSchemes", [&](Item const& item) { read(item.file); });
        // Windows 2000 has a sound for this, but does not use it by default.
        if (auto const logoff = "Windows Logoff Sound.wav"; fs::exists(m_out / "Sounds" / logoff) && !schemes[".Default"].Get("Sounds", "SystemExit"))
            schemes[".Default"].Set("Sounds", "SystemExit", logoff);
        // Browseui.dll registers this one itself.
        if (fs::exists(m_out / "Sounds/start.wav") && !schemes[".Default"].Get("Sounds", "Navigating"))
            schemes[".Default"].Set("Sounds", "Navigating", "start.wav");
        fs::create_directories(m_out / "SoundSchemes");
        for (auto const& [id, scheme] : schemes) {
            auto const name = names.find(id);
            if (name == names.end() || name->second.empty())
                continue; // .Current, the one in use
            if (name->second[0] == '.' || name->second.find('/') != std::string::npos || !scheme.Save(m_out / "SoundSchemes" / (name->second + ".ini")))
                Problem("the sound scheme " + name->second + " could not be saved");
        }
    }

    static void Write(fs::path const& path, std::string_view text)
    {
        std::ofstream file(path, std::ios::binary);
        if (!file.write(text.data(), std::streamsize(text.size())).flush())
            throw Error("could not write " + path.string());
    }

    void Finish()
    {
        ConfigFile manifest;
        manifest.Set("Import", "Edition", m_result.edition);
        manifest.Set("Import", "Format", s_formatVersion);
        std::error_code absolute;
        manifest.Set("Import", "Iso", fs::absolute(m_iso, absolute).string());
        if (!manifest.Save(m_out / "Manifest.ini"))
            throw Error("could not write to " + m_out.string());
        m_result.directory = m_target / m_result.edition;
        std::error_code ec;
        fs::rename(m_result.directory, m_work.Path() / "Old", ec); // there may be none
        fs::rename(m_out, m_result.directory, ec);
        if (ec) {
            std::error_code ignored;
            fs::rename(m_work.Path() / "Old", m_result.directory, ignored);
            throw Error("could not write to " + m_result.directory.string());
        }
    }

    struct Item {
        std::vector<std::string> names;
        std::string file;
        std::string resource;
        int position { 0 }; // in a strip; for toolbars, the other strip
        int last { 0 };     // for toolbars, the position
    };

    BitmapFont PixelFont(Item const& item)
    {
        for (auto& font : ReadFon(Read(item.file))) {
            if (std::to_string(font.points) == item.resource)
                return font;
        }
        throw Error(item.file + " has no size of " + item.resource + " points");
    }


    fs::path m_iso;
    fs::path m_target;
    std::function<void(std::string const&, int)> m_progress;
    TemporaryDirectory m_work;
    fs::path m_out;
    std::map<std::string, std::vector<Item>> m_items;
    std::map<std::string, fs::path> m_files; // by the name in lower case
    std::map<std::string, std::vector<std::pair<std::string, std::string>>> m_texts; // by file: the place and our text
    std::map<std::pair<std::string, std::string>, std::pair<std::string, std::string>> m_translations; // by place: our text and theirs
    std::vector<fs::path> m_textFiles;
    std::uint32_t m_languageId { 0 };
    std::map<std::string, Program> m_programs;
    Result m_result;
};

}

Result ImportIso(fs::path const& iso, fs::path const& target, std::function<void(std::string const&, int)> const& progress)
{
    try {
        return Importer(iso, target.empty() ? XdgPaths::DataHome() / "Vitre32" / "Windows" : target, progress).Run();
    } catch (fs::filesystem_error const& error) {
        throw Error(error.what());
    }
}

static std::vector<fs::path> FindIsos()
{
    std::vector<fs::path> found;
    auto const home = XdgPaths::Home();
    auto const look = [&](fs::path const& directory, auto const& self, int depth) -> void {
        std::error_code ec;
        for (fs::directory_iterator it(directory, ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code ignored;
            if (ToLower(it->path().extension().string()) == ".iso" && it->is_regular_file(ignored))
                found.push_back(it->path());
            else if (depth > 0 && it->is_directory(ignored) && !it->is_symlink(ignored))
                self(it->path(), self, depth - 1);
        }
    };
    for (auto const* place : { "", "Documents", "Downloads", "Desktop" })
        look(home / place, look, *place ? 1 : 0);
    return found;
}

char const* FormatVersion() { return s_formatVersion; }

static fs::path PreparedDirectory() { return XdgPaths::DataHome() / "Vitre32/NextImport"; }

bool UsePrepared()
{
    bool isUsed = false;
    std::error_code ec;
    for (auto const* edition : { "2000", "XP", "Vista", "7" }) {
        auto const from = PreparedDirectory() / edition;
        auto const to = XdgPaths::DataHome() / "Vitre32/Windows" / edition;
        auto const manifest = ConfigFile::Load(from / "Manifest.ini");
        // The user may have removed that version since, or imported it anew.
        auto const current = ConfigFile::Load(to / "Manifest.ini");
        // One that is prepared may be older than what this version makes. It is still
        // better than the current one, and the newest follows in the background.
        auto const format = [](ConfigFile const& of) { return std::atoi(of.Get("Import", "Format").value_or("").c_str()); };
        if (!manifest || !current || format(*manifest) <= format(*current))
            continue;
        auto const old = PreparedDirectory() / (std::string("Old") + edition);
        fs::rename(to, old, ec);
        if (ec)
            continue;
        fs::rename(from, to, ec);
        if (ec)
            fs::rename(old, to, ec);
        else
            isUsed = true;
    }
    // With the old ones, and what an import left behind that the end of the session
    // interrupted
    fs::remove_all(PreparedDirectory(), ec);
    return isUsed;
}

bool Update()
{
    auto const edition = XdgPaths::Edition();
    auto const directory = XdgPaths::DataHome() / "Vitre32/Windows" / edition;
    auto const manifest = ConfigFile::Load(directory / "Manifest.ini");
    if (!manifest || manifest->Get("Import", "Format") == s_formatVersion || !IsSupported(edition))
        return false;
    // Older ones do not say where the ISO is.
    std::vector<fs::path> isos;
    if (auto const iso = manifest->Get("Import", "Iso"))
        isos.emplace_back(*iso);
    std::error_code ec;
    if (isos.empty() || !fs::is_regular_file(isos.front(), ec))
        isos = FindIsos();
    for (auto const& iso : isos) {
        if (Identify(iso) != edition)
            continue;
        std::error_code ignored;
        fs::remove_all(PreparedDirectory(), ignored);
        ImportIso(iso, PreparedDirectory());
        return true;
    }
    return false;
}

void DumpResources(fs::path const& program, fs::path const& directory)
{
    using PE = PortableExecutable;
    fs::create_directories(directory);
    auto const data = ReadFile(program);
    PE const file(data);
    auto const text = [](PE::Name const& name) { return name.text.empty() ? std::to_string(name.id) : name.text; };
    for (auto const type : { PE::GroupIcon, PE::GroupCursor, PE::Bitmap }) {
        for (auto const& name : file.Names({ std::uint32_t(type), {} })) {
            if (text(name).find('/') != std::string::npos)
                continue;
            try {
                if (type == PE::Bitmap) {
                    WritePng(ReadDib(*file.Find({ PE::Bitmap, {} }, name)), directory / ("Bitmap-" + text(name) + ".png"));
                    continue;
                }
                for (auto const& image : ReadGroup(file, name, type == PE::GroupCursor))
                    WritePng(image, directory / ((type == PE::GroupIcon ? "Icon-" : "Cursor-") + text(name) + "-" + std::to_string(image.width) + "-" + std::to_string(image.depth) + ".png"));
            } catch (Error const&) {
            }
        }
    }
}

}
